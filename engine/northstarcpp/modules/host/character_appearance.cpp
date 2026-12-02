#include <northstarcpp/character_appearance.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace northstarcpp {
namespace {
constexpr std::array<std::string_view,appearance_slot_count> names{
    "Head","Hair","UpperBody","LowerBody","Footwear","Accessories"
};
bool safe_model(std::string_view path) {
    if(path.size()<20 || path.size()>256 || path.front()=='/' ||
       path.find("..")!=path.npos || path.find("//")!=path.npos ||
       path.find('\\')!=path.npos || path.find(':')!=path.npos ||
       path.find('@')!=path.npos || path.find('\0')!=path.npos ||
       path.substr(path.size()-4)!=".ydd")return false;
    return path.substr(0,sizeof("characters/")-1)=="characters/" ||
           path.substr(0,sizeof("assets/")-1)=="assets/" ||
           path.substr(0,sizeof("models/")-1)=="models/";
}
bool safe_section(std::string_view section) {
    if(section.size()>96)return false;
    for(auto c:section)
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||c=='_'||c=='-'))return false;
    return true;
}
bool section_in_slot(AppearanceSlot slot,std::string_view name) {
    const auto prefix=[&](std::string_view term) {
        return name.size()>=term.size() && name.substr(0,term.size())==term;
    };
    switch(slot) {
    case AppearanceSlot::Head:
        return prefix("head") || prefix("face") || prefix("neck");
    case AppearanceSlot::Hair:
        return prefix("hair");
    case AppearanceSlot::UpperBody:
        // Imported garment packages may bundle original naked torso
        // fragments as upper_skin_chest/stomach/hips/shoulders/forearms.
        // Rendering these *inside* an opaque sweater/jacket makes the body
        // flicker and penetrate the garment at animated joints. Body exposure
        // must be explicitly authored, not guessed from the "upper_" prefix.
        if(prefix("upper_exposed_skin_"))return true;
        if(prefix("upper_skin_") ||prefix("skin_"))return false;
        return prefix("outfit") || prefix("upper") || prefix("sweater") ||
               prefix("vest") || prefix("shirt") || prefix("torso") ||
               prefix("jacket") || prefix("hands") || prefix("arms");
    case AppearanceSlot::LowerBody:
        return prefix("legwear") || prefix("pants") ||
               prefix("jeans") || prefix("skirt") || prefix("lower");
    case AppearanceSlot::Footwear:
        return prefix("footwear") || prefix("sneakers") ||
               prefix("boots") || prefix("shoes");
    case AppearanceSlot::Accessories:
        return prefix("accessory") || prefix("glasses") ||
               prefix("hat") || prefix("necklace") || prefix("bag");
    default:return false;
    }
}
std::string snapshot_key(AppearanceSnapshot const& snapshot) {
    // Deterministic across characters to share decoded geometry/materials.
    // The byte-encoded version tag makes future schema changes cache-safe.
    std::uint64_t hash=14695981039346656037ull;
    auto mix=[&](std::string_view s) {
        for(unsigned char c:s) {hash^=c;hash*=1099511628211ull;}
        hash^=0xffu;hash*=1099511628211ull;
    };
    mix("northstar.appearance.v1");
    for(std::size_t i=0;i<appearance_slot_count;++i) {
        mix(names[i]);mix(snapshot.parts[i].model);mix(snapshot.parts[i].section);
    }
    std::ostringstream key;
    key<<"characters/_appearance/composite_"<<std::hex<<std::setw(16)
       <<std::setfill('0')<<hash<<".ydd";
    return key.str();
}
void validate_part(AppearancePart const& part) {
    if(!part.model.empty() && !safe_model(part.model))
        throw std::invalid_argument("Modular appearance requires a safe skinned YDD path");
    if(!safe_section(part.section) || (part.model.empty()&&!part.section.empty()))
        throw std::invalid_argument("Invalid modular appearance mesh section selector");
}
bool same_appearance(AppearanceSnapshot const& a,AppearanceSnapshot const& b) {
    return a.parts==b.parts;
}
} // namespace

bool compatible_appearance_skeletons(
    Skeleton const& first,math::float4x4 const& first_basis,
    Skeleton const& second,math::float4x4 const& second_basis) {
    if(first.joints.empty() ||first.joints.size()>256 ||
       first.joints.size()!=second.joints.size())return false;
    auto near=[](float x,float y) {
        return std::isfinite(x) &&std::isfinite(y) &&std::abs(x-y)<1.e-5f;
    };
    auto xyz_equal=[&](auto const& a,auto const& b) {
        return near(a.x,b.x) &&near(a.y,b.y) &&near(a.z,b.z);
    };
    for(std::size_t i=0;i<first.joints.size();++i) {
        auto const& a=first.joints[i];auto const& b=second.joints[i];
        if(a.name!=b.name ||a.parent!=b.parent ||
           !xyz_equal(a.bind.position,b.bind.position) ||
           !xyz_equal(a.bind.scale,b.bind.scale) ||
           !near(a.bind.rotation.x,b.bind.rotation.x) ||
           !near(a.bind.rotation.y,b.bind.rotation.y) ||
           !near(a.bind.rotation.z,b.bind.rotation.z) ||
           !near(a.bind.rotation.w,b.bind.rotation.w))return false;
    }
    for(int row=0;row<4;++row)
        for(int col=0;col<4;++col)
            if(!near(first_basis.elements[row][col],
                     second_basis.elements[row][col]))return false;
    return true;
}
namespace {
bool compatible_rig(NativeModelResource const& base,NativeModelResource const& part) {
    // Two VFS companion files may encode identical original 71-joint rig.
    return base.has_skin() &&part.has_skin() &&
        compatible_appearance_skeletons(*base.skeleton,base.mesh_to_skeleton,
                                        *part.skeleton,part.mesh_to_skeleton);
}
} // namespace

std::optional<AppearanceSlot> parse_appearance_slot(std::string_view value) noexcept {
    for(std::size_t i=0;i<names.size();++i)
        if(names[i]==value)return static_cast<AppearanceSlot>(i);
    return std::nullopt;
}
std::string_view appearance_slot_name(AppearanceSlot slot) noexcept {
    auto const i=static_cast<std::size_t>(slot);
    return i<names.size()?names[i]:std::string_view{};
}
std::string CharacterAppearanceRegistry::equip(
    std::uint64_t entity_id,std::string const& baseline,
    AppearanceSlot slot,AppearancePart part) {
    if(!entity_id || static_cast<std::size_t>(slot)>=appearance_slot_count ||
       !safe_model(baseline))
        throw std::invalid_argument("Invalid appearance entity/baseline");
    validate_part(part);
    if(part.model.empty())
        throw std::invalid_argument("Equip needs a nonempty model");
    std::lock_guard lock(mutex_);
    AppearanceSnapshot next;
    auto found=active_.find(entity_id);
    if(found!=active_.end()) {
        auto const& current=versions_.at(found->second);
        if(current.parts[static_cast<std::size_t>(slot)]==part)
            return found->second;
        next=current;
    } else {
        for(std::size_t i=0;i<appearance_slot_count-1;++i)
            next.parts[i].model=baseline;
    }
    next.parts[static_cast<std::size_t>(slot)]=std::move(part);
    next.virtual_path=snapshot_key(next);
    activate_locked(entity_id, next);
    return next.virtual_path;
}
std::string CharacterAppearanceRegistry::unequip(
    std::uint64_t entity_id,AppearanceSlot slot) {
    if(static_cast<std::size_t>(slot)>=appearance_slot_count)
        throw std::invalid_argument("Invalid appearance slot");
    std::lock_guard lock(mutex_);
    auto actor=active_.find(entity_id);
    if(actor==active_.end())return {};
    auto const& current=versions_.at(actor->second);
    if(current.parts[static_cast<std::size_t>(slot)].model.empty())return actor->second;
    AppearanceSnapshot next=current;
    next.parts[static_cast<std::size_t>(slot)]={};
    if(std::none_of(next.parts.begin(),next.parts.end(),
                    [](auto const& p){return !p.model.empty();})) {
        active_.erase(actor);
        active_snapshot_.reset();
        return {};
    }
    next.virtual_path=snapshot_key(next);
    activate_locked(entity_id, next);
    return next.virtual_path;
}
std::string CharacterAppearanceRegistry::path(std::uint64_t id) const {
    std::lock_guard lock(mutex_);
    auto it=active_.find(id);
    return it==active_.end()?std::string{}:it->second;
}
CharacterAppearanceRegistry::ActivePaths
CharacterAppearanceRegistry::active_paths() const {
    std::lock_guard lock(mutex_);
    return active_;
}
std::shared_ptr<CharacterAppearanceRegistry::ActivePaths const>
CharacterAppearanceRegistry::active_paths_snapshot() const {
    std::lock_guard lock(mutex_);
    if (!active_snapshot_)
        active_snapshot_ = std::make_shared<ActivePaths const>(active_);
    return active_snapshot_;
}
std::optional<AppearanceSnapshot> CharacterAppearanceRegistry::snapshot(
    std::string_view ref) const {
    std::lock_guard lock(mutex_);
    auto it=versions_.find(std::string(ref));
    if(it==versions_.end())return std::nullopt;
    return it->second;
}
std::optional<AppearanceSnapshot> CharacterAppearanceRegistry::inspect(
    std::uint64_t id) const {
    std::lock_guard lock(mutex_);
    auto a=active_.find(id);
    if(a==active_.end())return std::nullopt;
    auto found=versions_.find(a->second);
    return found==versions_.end()?std::nullopt:std::optional<AppearanceSnapshot>{found->second};
}
std::string CharacterAppearanceRegistry::serialize(std::uint64_t entity_id) const {
    auto current=inspect(entity_id);
    return current?serialize_appearance_snapshot(*current):std::string{};
}
std::string CharacterAppearanceRegistry::restore(
    std::uint64_t entity_id,std::string_view payload) {
    if(!entity_id)throw std::invalid_argument("Appearance restore requires entity");
    if(payload.empty()) {erase(entity_id);return {};}
    AppearanceSnapshot next=parse_appearance_snapshot(payload);
    // Serialize-restore never trusts the generated key in external data.
    next.virtual_path=snapshot_key(next);
    std::lock_guard lock(mutex_);
    activate_locked(entity_id, next);
    return next.virtual_path;
}
void CharacterAppearanceRegistry::activate_locked(
    std::uint64_t entity_id, AppearanceSnapshot const& next) {
    auto const version = versions_.find(next.virtual_path);
    if (version != versions_.end() && !same_appearance(version->second, next))
        throw std::runtime_error("Appearance snapshot hash collision");
    if (version == versions_.end())
        versions_.emplace(next.virtual_path, next);

    auto const active = active_.find(entity_id);
    if (active != active_.end() && active->second == next.virtual_path)
        return;
    active_.insert_or_assign(entity_id, next.virtual_path);
    active_snapshot_.reset();
}
void CharacterAppearanceRegistry::erase(std::uint64_t id) {
    std::lock_guard lock(mutex_);
    if (active_.erase(id))
        active_snapshot_.reset();
}
void CharacterAppearanceRegistry::clear() {
    std::lock_guard lock(mutex_);
    active_.clear();
    versions_.clear();
    active_snapshot_.reset();
}
NativeModelResource compose_native_character_appearance(
    AppearanceSnapshot const& snapshot,AppearanceModelLoader const& load) {
    if(!load)throw std::invalid_argument("Modular appearance loader missing");
    std::unordered_map<std::string,NativeModelResource> sources;
    NativeModelResource result;
    bool found_first=false;
    std::size_t slots=0;
    for(std::size_t index=0;index<appearance_slot_count;++index) {
        auto const& part=snapshot.parts[index];
        if(part.model.empty())continue;
        validate_part(part);
        auto found=sources.find(part.model);
        if(found==sources.end())
            found=sources.emplace(part.model,load(part.model)).first;
        auto const& src=found->second;
        if(!src.has_skin() ||src.skeleton_reference.empty())
            throw std::invalid_argument("Appearance section requires 8-weight native skinned YDD");
        if(!found_first) {
            result.skeleton_reference=src.skeleton_reference;
            result.skeleton=src.skeleton;
            result.mesh_to_skeleton=src.mesh_to_skeleton;
            found_first=true;
        } else if(!compatible_rig(result,src)) {
            throw std::invalid_argument("Modular appearance skeleton or bind basis mismatch");
        }
        bool matched=false;
        for(auto const& section:src.mesh.sections) {
            const bool selected=part.section.empty()?
                section_in_slot(static_cast<AppearanceSlot>(index),section.name):
                part.section==section.name;
            if(!selected)continue;
            matched=true;
            if(section.first_index>src.mesh.indices.size() ||
               section.index_count>src.mesh.indices.size()-section.first_index ||
               section.index_count%3!=0 ||section.index_count==0)
                throw std::invalid_argument("Malformed source appearance mesh section");
            std::unordered_map<std::uint32_t,std::uint32_t> mapped;
            mapped.reserve(section.index_count);
            auto const first_index=result.mesh.indices.size();
            for(auto offset=section.first_index;
                offset<section.first_index+section.index_count;++offset) {
                auto const original=src.mesh.indices[offset];
                if(original>=src.mesh.vertices.size() ||
                   original>=src.vertex_skin.size())
                    throw std::invalid_argument("Appearance source index out of range");
                auto [it,inserted]=mapped.try_emplace(original,
                    static_cast<std::uint32_t>(result.mesh.vertices.size()));
                if(inserted) {
                    if(result.mesh.vertices.size()>=1000000)
                        throw std::length_error("Modular appearance exceeds vertex budget");
                    result.mesh.vertices.push_back(src.mesh.vertices[original]);
                    result.vertex_skin.push_back(src.vertex_skin[original]);
                }
                if(result.mesh.indices.size()>=3000000)
                    throw std::length_error("Modular appearance exceeds index budget");
                result.mesh.indices.push_back(it->second);
            }
            result.mesh.sections.push_back({
                std::string(appearance_slot_name(static_cast<AppearanceSlot>(index)))+
                    "_"+section.name,
                section.material_reference,first_index,section.index_count,
                section.material_required
            });
            if(auto material=src.materials.find(section.material_reference);
                material!=src.materials.end())
                result.materials.try_emplace(material->first,material->second);
            else if(section.material_required)
                result.unresolved_materials.push_back(section.material_reference);
        }
        if(!matched && (index!=static_cast<std::size_t>(AppearanceSlot::Accessories) ||
                        !part.section.empty()))
            throw std::invalid_argument("Modular appearance has no matching section for "+
                                        std::string(names[index])+": "+part.model);
        ++slots;
    }
    if(!found_first ||!slots ||result.mesh.vertices.empty() ||
       result.mesh.indices.empty() ||
       result.vertex_skin.size()!=result.mesh.vertices.size())
        throw std::invalid_argument("Incomplete modular appearance skinned mesh");
    result.mesh.minimum=result.mesh.maximum=result.mesh.vertices.front().position;
    for(auto const& v:result.mesh.vertices) {
        auto& lo=result.mesh.minimum;
        auto& hi=result.mesh.maximum;
        lo.x=std::min(lo.x,v.position.x);lo.y=std::min(lo.y,v.position.y);
        lo.z=std::min(lo.z,v.position.z);
        hi.x=std::max(hi.x,v.position.x);hi.y=std::max(hi.y,v.position.y);
        hi.z=std::max(hi.z,v.position.z);
    }
    return result;
}
} // namespace northstarcpp
