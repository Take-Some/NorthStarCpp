// NorthStar Engine - provider-neutral modular skinned character appearances.
// Shared by Editor, Player, V8 API and native render providers. No game names.
#pragma once
#include <northstarcpp/native_model.hpp>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace northstarcpp {
enum class AppearanceSlot : std::uint8_t {
    Head, Hair, UpperBody, LowerBody, Footwear, Accessories, Count
};
inline constexpr std::size_t appearance_slot_count=6;
std::optional<AppearanceSlot> parse_appearance_slot(std::string_view) noexcept;
std::string_view appearance_slot_name(AppearanceSlot) noexcept;

// Sections are selected from real skinned YDDs. An empty selector means the
// native anatomical slot rule; a nonempty selector picks one exact mesh section.
struct AppearancePart {
    std::string model;
    std::string section;
    // C++17 baseline: explicitly compare the two source selectors.
    bool operator==(AppearancePart const& other) const {
        return model==other.model && section==other.section;
    }
};
struct AppearanceSnapshot {
    std::array<AppearancePart,appearance_slot_count> parts{};
    std::string virtual_path;
};
class CharacterAppearanceRegistry final {
public:
    // The first equipped slot inherits all five anatomical slots from the
    // existing YDD; this makes per-slot updates safe on ordinary characters.
    std::string equip(std::uint64_t entity_id, std::string const& baseline,
        AppearanceSlot slot, AppearancePart part);
    std::string unequip(std::uint64_t entity_id,AppearanceSlot slot);
    std::string path(std::uint64_t entity_id) const;
    using ActivePaths = std::unordered_map<std::uint64_t, std::string>;
    ActivePaths active_paths() const;
    // Immutable lookup shared by frame readers until the active paths change.
    std::shared_ptr<ActivePaths const> active_paths_snapshot() const;
    std::optional<AppearanceSnapshot> snapshot(std::string_view path) const;
    std::optional<AppearanceSnapshot> inspect(std::uint64_t entity_id) const;
    std::string serialize(std::uint64_t entity_id) const;
    std::string restore(std::uint64_t entity_id,std::string_view payload);
    void erase(std::uint64_t entity_id);
    void clear();
private:
    mutable std::mutex mutex_;
    void activate_locked(std::uint64_t entity_id, AppearanceSnapshot const& next);

    ActivePaths active_;
    mutable std::shared_ptr<ActivePaths const> active_snapshot_;
    // Immutable snapshots: queued asynchronous workers keep their own
    // version, while later slot edits never mutate a pending decode.
    std::unordered_map<std::string,AppearanceSnapshot> versions_;
};
using AppearanceModelLoader=std::function<NativeModelResource(std::string const&)>;
// Shared compatibility contract for changing a rendered model without
// resetting an existing native YCD/AnimationGraph/IK pose.
bool compatible_appearance_skeletons(
    Skeleton const& first,math::float4x4 const& first_basis,
    Skeleton const& second,math::float4x4 const& second_basis);
inline constexpr std::string_view character_appearance_component_type="engine.character.appearance";
std::string serialize_appearance_snapshot(AppearanceSnapshot const& snapshot);
AppearanceSnapshot parse_appearance_snapshot(std::string_view payload);
// Reconciles actual mesh sections into ONE rig and ONE contiguous skinned mesh.
// The existing YCD/AnimationGraph/IK scene entity retains its ID and timeline.
NativeModelResource compose_native_character_appearance(
    AppearanceSnapshot const&,AppearanceModelLoader const&);
} // namespace northstarcpp
