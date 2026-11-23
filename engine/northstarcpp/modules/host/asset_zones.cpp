// NorthStarCpp
// Author: Kayla Verner
#include <northstarcpp/assets.hpp>
#include "asset_list_file.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace northstarcpp {
namespace {

using Asset = shared_assets::DrawableResources;
using shared_assets::detail::require;
constexpr std::size_t max_active_zone_assets = 256;

std::array<float, 3> point(shared_assets::detail::Tree const& tree)
{
    require(tree.size() == 3, "Asset zone requires three coordinates");
    std::array<float, 3> result{};
    std::size_t i = 0;
    for (auto const& component : tree) {
        auto const value = component.second.get_value<float>();
        require(component.first.empty() && std::isfinite(value), "Invalid asset zone coordinate");
        result[i++] = value;
    }
    return result;
}

float distance_to_zone(std::array<float, 3> const& position, AssetZone const& zone)
{
    float distance = 0.f;
    for (std::size_t i = 0; i < position.size(); ++i)
        distance = std::max(distance, std::max(zone.min[i] - position[i], position[i] - zone.max[i]));
    return distance;
}

AssetZoneKind parse_kind(std::string const& type)
{
    if (type == "drawable") return AssetZoneKind::drawable;
    if (type == "material") return AssetZoneKind::material;
    if (type == "texture") return AssetZoneKind::texture;
    if (type == "audio") return AssetZoneKind::audio;
    if (type == "bytes") return AssetZoneKind::bytes;
    throw std::invalid_argument("Unsupported streaming zone asset type: " + type);
}

} // namespace

std::vector<AssetZone> parse_asset_zones(std::string const& json)
{
    require(json.size() <= 1024 * 1024, "Asset zone manifest exceeds 1 MiB");
    auto const tree = shared_assets::detail::parse_json(json);
    const auto version = tree.get<unsigned>("version");
    require(version == 1 || version == 2, "Unsupported asset zone version");
    auto const& list = tree.get_child("zones");
    require(list.size() <= 512, "Too many asset zones");
    std::vector<AssetZone> zones;
    for (auto const& entry : list) {
        require(entry.first.empty(), "Expected an array of asset zones");
        AssetZone zone;
        zone.min = point(entry.second.get_child("min"));
        zone.max = point(entry.second.get_child("max"));
        for (std::size_t i = 0; i < zone.min.size(); ++i)
            require(zone.min[i] <= zone.max[i], "Inverted asset zone bounds");
        const auto drawables = entry.second.get_child_optional("drawables");
        const auto items = entry.second.get_child_optional("assets");
        require(version == 2 || (!items && drawables), "Expected v1 drawable list");
        const auto drawable_count = drawables ? drawables->size() : 0;
        const auto item_count = items ? items->size() : 0;
        require(drawable_count + item_count <= 128, "Too many references in an asset zone");
        if (drawables) for (auto const& asset : *drawables) {
            require(asset.first.empty(), "Expected an array of drawable references");
            auto reference = asset.second.get_value<std::string>();
            shared_assets::detail::validate_reference(reference);
            auto const path = reference.substr(0, reference.find('@'));
            require(shared_assets::detail::extension(path) == ".ydd", "Asset zone requires YDD drawable references");
            zone.drawables.push_back(std::move(reference));
        }
        if (items) for (auto const& asset : *items) {
            require(asset.first.empty(), "Expected an array of streaming zone assets");
            const auto kind = parse_kind(asset.second.get<std::string>("type"));
            auto path = asset.second.get<std::string>("path");
            if (kind == AssetZoneKind::audio || kind == AssetZoneKind::bytes)
                shared_assets::detail::validate_asset_path(path);
            else
                shared_assets::detail::validate_reference(path);
            zone.assets.push_back({kind, std::move(path)});
        }
        zones.push_back(std::move(zone));
    }
    return zones;
}

AssetZones::AssetZones(AssetStore const& store, std::vector<AssetZone> zones, float prefetch_distance)
    : assets(store), zones(std::move(zones)), prefetch(prefetch_distance)
{
    require(std::isfinite(prefetch) && prefetch >= 0.f, "Invalid asset zone prefetch distance");
}

void AssetZones::update(std::array<float, 3> const& focus)
{
    update(focus, focus);
}

void AssetZones::update(std::array<float, 3> const& focus,
                        std::array<float, 3> const& lookahead)
{
    const auto finite = [](float value) { return std::isfinite(value); };
    require(std::all_of(focus.begin(), focus.end(), finite) &&
            std::all_of(lookahead.begin(), lookahead.end(), finite),
            "Invalid asset streaming focus");

    struct Demand {
        AssetPriority priority;
        float distance;
    };
    std::map<Key, Demand> desired;
    for (auto const& zone : zones) {
        const auto current = distance_to_zone(focus, zone);
        const auto predicted = distance_to_zone(lookahead, zone);
        const auto distance = std::min(current, predicted);
        if (distance > prefetch + 5.f)
            continue;
        const auto priority = current == 0.f ? AssetPriority::critical :
            predicted == 0.f ? AssetPriority::normal : AssetPriority::background;
        const auto select = [&](AssetZoneKind kind, std::string const& path) {
            Key key{kind, path};
            // Retained entries use a small exit margin; new work uses the
            // authored prefetch radius.
            const auto limit = prefetch + (active.count(key) ? 5.f : 0.f);
            if (distance <= limit) {
                auto result = desired.emplace(std::move(key), Demand{priority, distance});
                auto& value = result.first->second;
                if (priority > value.priority ||
                    (priority == value.priority && distance < value.distance))
                    value = {priority, distance};
            }
        };
        for (auto const& path : zone.drawables)
            select(AssetZoneKind::drawable, path);
        for (auto const& item : zone.assets)
            select(item.kind, item.path);
    }
    if (desired.size() > max_active_zone_assets) {
        std::vector<decltype(desired)::iterator> ranked;
        ranked.reserve(desired.size());
        for (auto it=desired.begin(); it!=desired.end(); ++it)
            ranked.push_back(it);
        const auto cutoff = ranked.begin() + max_active_zone_assets;
        std::partial_sort(ranked.begin(), cutoff, ranked.end(), [](auto a, auto b) {
            if (a->second.priority != b->second.priority)
                return a->second.priority > b->second.priority;
            if (a->second.distance != b->second.distance)
                return a->second.distance < b->second.distance;
            return a->first < b->first;
        });
        for (auto it=cutoff; it!=ranked.end(); ++it)
            desired.erase(*it);
    }

    auto const previous_count = active.size();
    for (auto item = active.begin(); item != active.end();) {
        if (desired.count(item->first))
            ++item;
        else
            item = active.erase(item);
    }
    if (active.size() != previous_count)
        assets.streaming_stats();

    // The spatial planner may demand hundreds of objects at once during a
    // teleport. Admit only a small decode batch per update rather than
    // flooding the global I/O queue. Critical zone assets are visited first,
    // and already-started jobs can still be promoted immediately.
    auto const pressure=assets.streaming_stats();
    constexpr std::size_t normal_starts=8, pressure_starts=2;
    constexpr std::size_t queue_soft_limit=48;
    constexpr std::size_t memory_soft_limit=256u*1024u*1024u;
    auto const admission=(pressure.queued>=queue_soft_limit ||
                          pressure.resident_bytes>=memory_soft_limit)?
                          pressure_starts:normal_starts;
    std::size_t started=0;
    for (auto priority : {AssetPriority::critical, AssetPriority::normal, AssetPriority::background}) {
        for (auto const& item : desired) {
            if (item.second.priority != priority)
                continue;
            auto const previous = active.find(item.first);
            const bool new_request=previous==active.end() ||
                std::visit([](auto const& r) { return r.stale(); }, previous->second.request);
            if (previous != active.end() && priority <= previous->second.priority &&
                !new_request)
                continue;
            if (new_request && started>=admission)
                continue; // Next update retries without blocking the frame.
            auto request = request_asset(item.first, priority);
            if (std::visit([](auto const& r) { return bool(r); }, request)) {
                active.insert_or_assign(item.first, Active{priority, std::move(request)});
                if (new_request)++started;
            }
        }
    }
}

AssetZones::Request AssetZones::request_asset(Key const& key, AssetPriority priority) const
{
    const auto& [kind, path] = key;
    switch (kind) {
    case AssetZoneKind::drawable: return assets.request_drawable_resources(path, priority);
    case AssetZoneKind::material: return assets.request_material(path, priority);
    case AssetZoneKind::texture: return assets.request_texture(path, priority);
    case AssetZoneKind::audio: return assets.request_audio_clip(path, priority);
    case AssetZoneKind::bytes: return assets.request_bytes(path, priority);
    }
    throw std::invalid_argument("Invalid streaming zone asset kind");
}

bool AssetZones::requested(AssetZoneKind kind, std::string const& path) const
{
    return active.count({kind, path}) != 0;
}

AssetRequest<Asset> AssetZones::find(std::string const& reference) const
{
    auto const found = active.find({AssetZoneKind::drawable, reference});
    return found == active.end() ? AssetRequest<Asset>{} :
        std::get<AssetRequest<Asset>>(found->second.request);
}

void AssetZones::wait() const
{
    for (auto const& item : active) {
        try {
            std::visit([](auto const& request) { (void)request.get(); }, item.second.request);
        } catch (std::exception const& error) {
            throw std::runtime_error(item.first.second + ": " + error.what());
        }
    }
}

} // namespace northstarcpp
