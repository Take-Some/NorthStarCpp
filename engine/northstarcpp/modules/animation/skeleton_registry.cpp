#include <northstarcpp/skeleton_registry.hpp>
#include <northstarcpp/assets.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace northstarcpp {
namespace {
bool valid_id(std::string const& id) {
    if(id.empty() || id.size()>96)return false;
    for(char c:id)
        if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||
             c=='_'||c=='-'||c=='.'))return false;
    return true;
}
bool valid_asset(std::string const& path) {
    constexpr char prefix[]="characters/";
    if(path.size()<sizeof(prefix)+4 || path.compare(0,sizeof(prefix)-1,prefix)!=0 ||
       path.substr(path.size()-4)!=".ymt" || path.find("..")!=std::string::npos ||
       path.find('\\')!=std::string::npos || path.find(':')!=std::string::npos)
        return false;
    for(char c:path)
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'||c=='/'))
            return false;
    return true;
}
}
SkeletonRegistry SkeletonRegistry::from_assets(AssetStore const& assets,
    std::string const& catalog)
{
    auto const bytes=assets.read(catalog);
    if(bytes.empty() || bytes.size()>1024*1024)
        throw std::runtime_error("Invalid skeleton registry size");
    std::istringstream input(std::string(bytes.begin(),bytes.end()));
    boost::property_tree::ptree json;
    boost::property_tree::read_json(input,json);
    if(json.get<std::string>("schema","")!="northstar.skeleton-registry.v1")
        throw std::runtime_error("Unsupported skeleton registry schema");
    SkeletonRegistry registry;
    std::unordered_set<std::string> ids;
    for(auto const& node:json.get_child("skeletons")) {
        if(!node.first.empty())
            throw std::runtime_error("Skeleton registry expects an array");
        SkeletonPreset item;
        auto const& n=node.second;
        item.id=n.get<std::string>("id");
        item.asset=n.get<std::string>("asset");
        item.archetype=n.get<std::string>("archetype","");
        item.source=n.get<std::string>("source","");
        item.available=n.get<bool>("available",true);
        item.source_hierarchy_verified=n.get<bool>("source_hierarchy_verified",false);
        item.source_bind_pose_verified=n.get<bool>("source_bind_pose_verified",false);
        item.mesh_skin_binding_verified=n.get<bool>("mesh_skin_binding_verified",false);
        item.gpu_skinning_verified=n.get<bool>("gpu_skinning_verified",false);
        if(!valid_id(item.id)||!valid_asset(item.asset)||
           !ids.insert(item.id).second||registry.entries_.size()>=4096)
            throw std::runtime_error("Duplicate or invalid skeleton registry entry");
        registry.entries_.push_back(std::move(item));
    }
    if(registry.entries_.empty())
        throw std::runtime_error("Empty skeleton registry");
    std::sort(registry.entries_.begin(),registry.entries_.end(),
        [](auto const& a,auto const& b){return a.id<b.id;});
    return registry;
}
SkeletonPreset const* SkeletonRegistry::find(std::string_view id) const noexcept
{
    auto const it=std::lower_bound(entries_.begin(),entries_.end(),id,
        [](SkeletonPreset const& a,std::string_view b){return a.id<b;});
    return it!=entries_.end()&&it->id==id ? &*it : nullptr;
}
Skeleton SkeletonRegistry::instantiate(AssetStore const& assets,
    std::string_view id) const
{
    auto const* item=find(id);
    if(!item)throw std::runtime_error("Unknown skeleton preset");
    if(!item->available)throw std::runtime_error("Skeleton preset is not installed");
    return load_skeleton(assets,item->asset);
}
}
