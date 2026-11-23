// Player-only VFS mod index, separate from editor extensions.
#pragma once
#include <northstarcpp/player_mod_host.hpp>
#include <northstarcpp/assets.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <sstream>
#include <string_view>
#include <stdexcept>
#include <string>
#include <vector>
#include <unordered_set>
namespace northstarcpp::player_mods {
inline constexpr char index_path[]="scripts/player_mods/index.json";
inline std::vector<Manifest> parse_index(std::string_view bytes) {
    if(bytes.empty() || bytes.size()>65536)
        throw std::length_error("Player mod index must be 1-65536 bytes");
    boost::property_tree::ptree root;
    std::istringstream stream(std::string{bytes});
    boost::property_tree::read_json(stream,root);
    if(root.get<std::string>("schema","")!="northstar.player.mods.v1")
        throw std::invalid_argument("Unsupported Player mod index schema");
    auto extensions=root.get_child_optional("extensions");
    if(!extensions)throw std::invalid_argument("Missing Player mod entries");
    if(extensions->size()>16)throw std::length_error("Too many Player mods");
    std::vector<Manifest> result;
    result.reserve(extensions->size());
    std::unordered_set<std::string> ids;
    for(auto const& [key,node]:*extensions) {
        if(!key.empty())
            throw std::invalid_argument("Player mod entries must be an array");
        Manifest mod;
        auto& entry=mod.source;
        entry.id=node.get<std::string>("id","");
        entry.version=node.get<std::string>("version","");
        entry.entry=node.get<std::string>(
            "entry","scripts/extensions/"+entry.id+"/main.js");
        entry.enabled=node.get<bool>("enabled",true);
        if(auto const deps=node.get_child_optional("dependencies")) {
            if(deps->size()>16)throw std::length_error("Too many dependencies");
            for(auto const& [depkey,dep]:*deps) {
                if(!depkey.empty() || !dep.empty())
                    throw std::invalid_argument("Invalid mod dependency ID");
                entry.dependencies.push_back(dep.get_value<std::string>());
            }
        }
        if(auto const grants=node.get_child_optional("permissions")) {
            if(grants->size()>8)throw std::length_error("Too many permissions");
            std::unordered_set<std::string> seen;
            for(auto const& [permkey,perm]:*grants) {
                if(!permkey.empty() || !perm.empty())
                    throw std::invalid_argument("Player permissions must be names");
                auto const name=perm.get_value<std::string>();
                if(!seen.insert(name).second)
                    throw std::invalid_argument("Duplicate Player permission");
                if(name=="game.scene.read")mod.permissions.scene_read=true;
                else if(name=="game.input.read")mod.permissions.input_read=true;
                else throw std::invalid_argument(
                    "Unrecognized or unsupported Player permission");
            }
        }
        script_extensions::Host::check_manifest(entry);
        if(!ids.insert(entry.id).second)
            throw std::invalid_argument("Duplicate Player mod ID");
        result.push_back(std::move(mod));
    }
    return result;
}
inline std::vector<Manifest> load_index(AssetStore const& vfs) {
    std::size_t size=0;
    try {size=vfs.size(index_path);}
    catch(std::runtime_error const&) {return {};}
    if(!size || size>65536)
        throw std::length_error("Invalid Player mod index size");
    auto const data=vfs.read(index_path);
    if(data.size()!=size)
        throw std::runtime_error("Incomplete Player mod index VFS read");
    return parse_index(std::string_view(
        reinterpret_cast<char const*>(data.data()),data.size()));
}
} // namespace northstarcpp::player_mods
