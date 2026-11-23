// NorthStarCpp
// Author: Kayla Verner
#include <northstarcpp/assets.hpp>
#include <northstarcpp/shared_assets.hpp>
#include <northstarcpp/character.hpp>
#include "asset_list_file.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace northstarcpp::shared_assets {
namespace {

using detail::extension;
using detail::require;
namespace fs = std::filesystem;

bool valid_utf8(std::string const& text)
{
    unsigned remaining = 0;
    unsigned minimum = 0x80, maximum = 0xbf;
    for (unsigned char ch : text) {
        if (remaining != 0) {
            if (ch < minimum || ch > maximum)
                return false;
            --remaining;
            minimum = 0x80;
            maximum = 0xbf;
        } else if (ch >= 0xc2 && ch <= 0xdf) {
            remaining = 1;
        } else if (ch >= 0xe0 && ch <= 0xef) {
            remaining = 2;
            minimum = ch == 0xe0 ? 0xa0 : 0x80;
            maximum = ch == 0xed ? 0x9f : 0xbf;
        } else if (ch >= 0xf0 && ch <= 0xf4) {
            remaining = 3;
            minimum = ch == 0xf0 ? 0x90 : 0x80;
            maximum = ch == 0xf4 ? 0x8f : 0xbf;
        } else if (ch >= 0x80 || (ch < 32 && ch != 9 && ch != 10 && ch != 13)) {
            return false;
        }
    }
    return remaining == 0;
}

template<class Asset>
Asset* find(std::map<std::string, std::vector<Asset>>& cache, std::string const& reference)
{
    auto const at = reference.find('@');
    auto const dictionary = cache.find(reference.substr(0, at));
    if (dictionary == cache.end())
        return nullptr;
    auto const name = reference.substr(at + 1);
    auto& list = dictionary->second;
    auto const selected = std::find_if(list.begin(), list.end(),
        [&](Asset const& asset) { return asset.name == name; });
    return selected == list.end() ? nullptr : &*selected;
}

template<class Asset, class Loader>
Asset* resolve(AssetStore const& assets, std::map<std::string, std::vector<Asset>>& cache,
                     std::string const& reference, Loader loader)
{
    detail::validate_reference(reference);
    auto const path = reference.substr(0, reference.find('@'));
    if (cache.find(path) == cache.end())
        cache.emplace(path, loader(assets, path));
    return find(cache, reference);
}

template<class Asset, class Loader>
Asset selected(AssetStore const& assets, std::string const& reference, Loader loader)
{
    detail::validate_reference(reference);
    auto const separator = reference.find('@');
    auto list = loader(assets, reference.substr(0, separator));
    auto const name = reference.substr(separator + 1);
    auto const item = std::find_if(list.begin(), list.end(),
        [&](Asset const& asset) { return asset.name == name; });
    if (item == list.end())
        throw std::runtime_error("Asset entry not found: " + reference);
    return std::move(*item);
}

// Traverse every texture-bearing part of a native YMAT. The regular
// Material::textures array alone is not the complete multilayer dependency
// graph; authored masks and per-layer texture slots must also be resolved.
template<class Visitor>
void visit_material_dependencies(Material const& material, Visitor&& visit)
{
    for (auto const& texture : material.textures)
        visit(texture.reference, "surface slot=" + texture.slot, true);
    for (auto const& layer : material.layers) {
        for (auto const& texture : layer.textures)
            visit(texture.reference,
                "layer=" + layer.id + " slot=" + texture.slot, true);
        if (!layer.mask_reference.empty()) {
            auto const path=layer.mask_reference.substr(
                0,layer.mask_reference.find('@'));
            visit(layer.mask_reference, "layer=" + layer.id + " mask",
                  extension(path)==".ytd");
        }
    }
}

} // namespace

std::string load_source(AssetStore const& assets, std::string const& path)
{
    auto const ext = extension(path);
    require(ext == ".ysc" || ext == ".js" || ext == ".mjs" || ext == ".vert" || ext == ".frag", "Expected a script or shader source");
    require(assets.size(path) <= 4u * 1024u * 1024u, "Asset source exceeds 4 MiB");
    auto const bytes = assets.read(path);
    require(bytes.size() <= 4u * 1024u * 1024u, "Asset source exceeds 4 MiB");
    std::string result(bytes.begin(), bytes.end());
    require(!result.empty() && valid_utf8(result), "Asset source must be nonempty UTF-8 text");
    return result;
}

Inventory inspect_directory(fs::path const& root)
{
    AssetManager assets;
    assets.mount_shared_assets(root);
    Inventory result;
    std::map<std::string, std::vector<Material>> materials;
    // Store mesh dependencies, not every geometry buffer, during an inventory.
    std::vector<std::pair<std::string,bool>> model_material_references;
    // Keep only dictionary names: do not retain multi-hundred-MiB YTD payloads.
    std::map<std::string, std::set<std::string>> textures;
    for (auto const& entry : fs::recursive_directory_iterator(root)) {
        if (entry.is_symlink() || !entry.is_regular_file())
            continue;
        auto const path = entry.path().lexically_relative(root).generic_u8string();
        auto const ext = extension(path);
        try {
            if (ext == ".ymat") {
                auto const source=detail::read_list_file(assets,path);
                auto list=detail::parse_materials(source,path);
                result.materials+=list.size();
                materials.emplace(path,std::move(list));
            } else if (ext == ".ymt") {
                auto const file = detail::read_list_file(assets, path);
                if (detail::legacy_material_library(file))
                    throw std::runtime_error("Legacy .ymt material: convert to .ymat");
                if(file.kind==10) {
                    (void)load_skeleton(assets,path);
                } else ++result.unsupported_skeletons;
            } else if (ext == ".ydd" || ext == ".ydr") {
                // Native NVRM drawables can carry binary NEF16 outer metadata.
                // Match load_drawables(): never parse that metadata as JSON.
                auto const file=detail::parse_list_file(assets.read(path),false);
                if (file.kind==2 && file.body.size()>=40 &&
                    detail::Bytes(file.body).integer(0,4)==5) {
                    auto const geometry=detail::Bytes(file.body).integer(32,8);
                    if (geometry<=file.body.size()-8 &&
                        detail::Bytes(file.body).integer(geometry+4,4)!=1) {
                        // Opaque attachment/shell records are not mesh
                        // dictionaries; keep them accounted for, not rendered
                        // as a fabricated cube or rejected from the catalog.
                        ++result.unsupported_skeletons;
                        continue;
                    }
                }
                // Binary YDD is a first-class drawable. A matching .ymt
                // skeleton enables the optional skeletal path; it must not
                // be required for static rendering of an otherwise valid YDD.
                auto skeleton_path=fs::path(path).replace_extension(".ymt").generic_u8string();
                bool has_skeleton=false;
                try { (void)assets.size(skeleton_path); has_skeleton=true; }
                catch (std::runtime_error const&) {}
                if(file.kind==2 && has_skeleton && file.body.size()>=4 &&
                   detail::Bytes(file.body).integer(0,4)==4) {
                    auto rig=load_skeleton(assets,skeleton_path);
                    auto model=load_character_model(assets,path,rig);
                    result.drawables+=model.parts.size();
                } else {
                    auto list=load_drawables(assets,path);
                    result.drawables+=list.size();
                    for(auto const& drawable:list)
                        for(auto const& mesh:drawable.meshes)
                            if(!mesh.material.empty())
                                model_material_references.emplace_back(
                                    mesh.material,mesh.material_required);
                }
            } else if (ext == ".ytd") {
                auto list = list_dictionary_entries(assets,path);
                result.textures += list.size();
                auto& entries=textures[path];
                for (auto const& item : list)
                    entries.insert(item.name);
            } else if (ext == ".ysc" || ext == ".js" || ext == ".mjs" || ext == ".vert" || ext == ".frag") {
                load_source(assets, path);
                if (ext == ".ysc" || ext == ".js" || ext == ".mjs")
                    ++result.scripts;
                else
                    ++result.shaders;
            }
        } catch (std::exception const& error) {
            // Inventory must report ALL bad resources rather than aborting
            // at the first malformed model or material dictionary.
            result.invalid_assets.push_back(path + ": " + error.what());
        }
    }
    for(auto const& [reference,required] : model_material_references) {
        if(find(materials,reference))
            ++result.resolved_materials;
        else if(required)
            result.missing_references.push_back("model material missing=" +
                reference);
        else
            result.optional_missing_references.push_back(
                "optional model material missing=" + reference +
                " (neutral PBR fallback)");
    }
    for (auto const& library : materials)
        for (auto const& material : library.second)
            visit_material_dependencies(material, [&](std::string const& reference,
                    std::string const& role, bool native_ytd) {
                bool present=false;
                if (native_ytd) {
                    auto const separator=reference.find('@');
                    auto const dictionary=textures.find(
                        reference.substr(0,separator));
                    present=dictionary!=textures.end() &&
                        dictionary->second.count(
                            reference.substr(separator+1))!=0;
                } else {
                    // RED4-exported masklist entries are decoded by the
                    // material loader, not the native NETD texture decoder.
                    auto const path=reference.substr(0,reference.find('@'));
                    try { (void)assets.size(path); present=true; }
                    catch (std::exception const&) {}
                }
                if (present) {
                    ++result.resolved_textures;
                } else {
                    result.missing_references.push_back(
                        "material=" + library.first + "@" + material.name +
                        " " + role + " missing=" + reference);
                }
            });
    std::sort(result.optional_missing_references.begin(),
        result.optional_missing_references.end());
    result.optional_missing_references.erase(
        std::unique(result.optional_missing_references.begin(),
                    result.optional_missing_references.end()),
        result.optional_missing_references.end());
    std::sort(result.invalid_assets.begin(), result.invalid_assets.end());
    std::sort(result.missing_references.begin(), result.missing_references.end());
    result.missing_references.erase(std::unique(result.missing_references.begin(),
        result.missing_references.end()), result.missing_references.end());
    return result;
}

} // namespace northstarcpp::shared_assets

namespace northstarcpp {

void AssetStore::mount_shared_assets(std::filesystem::path const& root)
{
    if (root.extension()==".nsp" && std::filesystem::is_regular_file(root)) {
        mount_archive("",root,root,-100);
    } else {
        mount_directory("",root,-80); // unpacked source overrides base NSP (-100)
    }
}

shared_assets::Material AssetStore::load_material(std::string const& reference) const
{
    return shared_assets::selected<shared_assets::Material>(*this, reference, shared_assets::load_materials);
}

shared_assets::Drawable AssetStore::load_drawable(std::string const& reference) const
{
    return shared_assets::selected<shared_assets::Drawable>(*this, reference, shared_assets::load_drawables);
}

shared_assets::Texture AssetStore::load_texture(std::string const& reference) const
{
    return shared_assets::selected<shared_assets::Texture>(*this, reference, shared_assets::load_textures);
}

shared_assets::DrawableResources AssetStore::load_drawable_resources(std::string const& reference) const
{
    using namespace shared_assets;
    DrawableResources result;
    result.drawable = load_drawable(reference);
    std::map<std::string, std::vector<Material>> materials;
    std::map<std::string, std::vector<Texture>> textures;
    std::set<std::string> included_materials, included_textures;
    for (auto const& mesh : result.drawable.meshes) {
        if (mesh.material.empty() || included_materials.count(mesh.material))
            continue;
        auto const path = mesh.material.substr(0, mesh.material.find('@'));
        if (!mesh.material_required) {
            try {
                size(path);
            } catch (std::runtime_error const&) {
                continue;
            }
        }
        auto const* material = resolve(*this, materials, mesh.material, load_materials);
        if (!material && !mesh.material_required)
            continue;
        if (!material)
            throw std::runtime_error("Material entry not found: " + mesh.material);
        included_materials.insert(mesh.material);
        // The temporary dictionary cache is local to this resolution.
        // Move the selected material instead of deep-copying its graph,
        // parameters and texture bindings into the final asset graph.
        result.materials.push_back({mesh.material, std::move(*material)});
        visit_material_dependencies(result.materials.back().asset,
            [&](std::string const& dependency, std::string const& role,
                bool native_ytd) {
                if (!included_textures.insert(dependency).second)
                    return;
                auto const context="Drawable " + reference + " material " +
                    mesh.material + " " + role + " dependency " + dependency;
                if (!native_ytd) {
                    // Masklists use a separate decoder in MaterialLoadSession.
                    // They are not NETD/YTD dictionaries and must not be fed
                    // into load_textures(). Verify the source file exists.
                    auto const path=dependency.substr(0,dependency.find('@'));
                    try { (void)size(path); }
                    catch (std::exception const& error) {
                        throw std::runtime_error(context +
                            ": masklist source unavailable: " + error.what());
                    }
                    return;
                }
                try {
                    auto* texture=resolve(*this,textures,dependency,load_textures);
                    if (!texture)
                        throw std::runtime_error("YTD dictionary entry missing");
                    // Reuse the decoded BCn buffer; no extra byte copies.
                    result.textures.push_back({dependency,std::move(*texture)});
                }catch(std::exception const& error) {
                    throw std::runtime_error(context + ": " + error.what());
                }
            });
    }
    return result;
}

} // namespace northstarcpp
