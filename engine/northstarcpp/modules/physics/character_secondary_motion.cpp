#include <northstarcpp/character_secondary_motion.hpp>
#include <algorithm>
#include <cmath>
#include <cctype>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <unordered_map>
#include <array>
#include <optional>
#include <mutex>
#include <chrono>
#include <condition_variable>
#include <thread>
#include <functional>
#include <string_view>
#include <northstarcpp/skeleton.hpp>

namespace northstarcpp {
namespace {
Vector3 add(Vector3 a,Vector3 b) {return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vector3 sub(Vector3 a,Vector3 b) {return {a.x-b.x,a.y-b.y,a.z-b.z};}
Vector3 mul(Vector3 a,float m) {return {a.x*m,a.y*m,a.z*m};}
float length(Vector3 a) {return std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z);}
Vector3 cross(Vector3 a,Vector3 b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
float dot(Vector3 a,Vector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
bool finite(Vector3 a) {
    return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);
}
std::string lowercase(std::string value) {
    std::transform(value.begin(),value.end(),value.begin(),
                   [](unsigned char c){return static_cast<char>(std::tolower(c));});
    return value;
}
bool prefix(std::string const& name,char const* part) {
    return name.rfind(part,0)==0;
}
enum class SoftRegion {none,cloth,hair};
SoftRegion section_type(std::string const& raw) {
    auto name=lowercase(raw);
    // CharacterAppearanceRegistry prefixes real source section names with
    // their six-slot label. Normalize that prefix BEFORE anatomical checks,
    // or all composed UpperBody/LowerBody cloth silently becomes rigid.
    for(auto const* slot:{"upperbody_","lowerbody_","accessories_"}) {
        if(prefix(name,slot)) {
            name.erase(0,std::char_traits<char>::length(slot));
            break;
        }
    }
    if(prefix(name,"hair")||prefix(name,"ponytail")||prefix(name,"braid"))
        return SoftRegion::hair;
    // The modular Accessories slot can contain flexible scarves and hanging
    // fabric alongside rigid necklaces/glasses. Only the former deform.
    if(prefix(name,"accessory_") &&
       (name.find("scarf")!=name.npos||name.find("fabric")!=name.npos||
        name.find("tassel")!=name.npos))
        return SoftRegion::cloth;
    // Fitted legwear follows both legs' skin weights. The generic top-hem
    // cloth model cannot represent two independently articulated legs.
    // Loose garments require an explicitly authored simulation region.
    if(prefix(name,"pants_loose_")||prefix(name,"trousers_loose_"))return SoftRegion::cloth;
    if(prefix(name,"pants")||prefix(name,"jeans")||prefix(name,"trousers")||
       prefix(name,"leggings")||prefix(name,"tights"))return SoftRegion::none;
    if(prefix(name,"jacket")||prefix(name,"coat")||prefix(name,"shirt")||
       prefix(name,"outfit")||prefix(name,"skirt")||prefix(name,"dress")||
       prefix(name,"cape")||prefix(name,"scarf")||prefix(name,"sleeve")||
       prefix(name,"vest")||prefix(name,"hood")||
       prefix(name,"tassel")||prefix(name,"fabric"))
        return SoftRegion::cloth;
    return SoftRegion::none;
}
struct ClothCell {
    int x=0,y=0,z=0;
    bool operator==(ClothCell const& b) const noexcept {
        return x==b.x&&y==b.y&&z==b.z;
    }
};
struct ClothCellHash {
    std::size_t operator()(ClothCell const& c) const noexcept {
        std::uint64_t h=14695981039346656037ull;
        for(auto v:{c.x,c.y,c.z}) {
            h^=static_cast<std::uint32_t>(v);h*=1099511628211ull;
        }
        return static_cast<std::size_t>(h);
    }
};
std::uint64_t key(std::uint32_t a,std::uint32_t b) {
    if(a>b)std::swap(a,b);
    return (std::uint64_t(a)<<32u)|b;
}
struct HairAttachment {
    float mobility=-1.f; // Negative => unsupported component, legacy fallback.
    bool tip=false;
    std::uint32_t card=UINT32_MAX;
};
std::vector<HairAttachment> hair_card_attachments(
    MeshAsset const& mesh,MeshSection const& section,std::size_t& card_count) {
    // This UV convention is explicitly authored by hair_card_roots. Topology
    // must prove that each component is a two-column ribbon: height and equal-V
    // grouping cannot identify roots on curled, swept or upward-pointing cards.
    std::vector<HairAttachment> result(mesh.vertices.size());
    std::vector<std::uint32_t> parent(mesh.vertices.size());
    for(std::size_t i=0;i<parent.size();++i)parent[i]=static_cast<std::uint32_t>(i);
    auto find=[&](std::uint32_t i){
        while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}
        return i;
    };
    std::vector<std::array<std::uint32_t,3>> triangles;
    std::vector<std::uint32_t> used;
    for(std::size_t i=section.first_index;i<section.first_index+section.index_count;i+=3){
        std::array<std::uint32_t,3> t{mesh.indices[i],mesh.indices[i+1],mesh.indices[i+2]};
        triangles.push_back(t);
        for(auto v:t)used.push_back(v);
        parent[find(t[1])]=find(t[0]);parent[find(t[2])]=find(t[0]);
    }
    std::sort(used.begin(),used.end());used.erase(std::unique(used.begin(),used.end()),used.end());
    struct Component {
        std::vector<std::uint32_t> vertices;
        std::vector<std::array<std::uint32_t,3>> triangles;
    };
    std::unordered_map<std::uint32_t,Component> groups;
    for(auto v:used)groups[find(v)].vertices.push_back(v);
    for(auto t:triangles)groups[find(t[0])].triangles.push_back(t);
    for(auto const& item:groups){
        auto const& component=item.second;
        auto const& verts=component.vertices;auto const& tris=component.triangles;
        auto bind=[&]()->bool{
            if(verts.size()<4||verts.size()%2||tris.size()!=verts.size()-2)return false;
            std::unordered_map<std::uint64_t,unsigned> edges;
            std::vector<std::array<std::uint32_t,3>> faces;
            for(auto t:tris){
                std::sort(t.begin(),t.end());
                if(t[0]==t[1]||t[1]==t[2])return false;
                faces.push_back(t);
                for(auto e:{key(t[0],t[1]),key(t[1],t[2]),key(t[0],t[2])})
                    if(++edges[e]>2)return false;
            }
            std::sort(faces.begin(),faces.end());
            if(std::adjacent_find(faces.begin(),faces.end())!=faces.end())return false;
            std::unordered_map<std::uint32_t,std::vector<std::uint32_t>> boundary;
            for(auto const& e:edges)if(e.second==1){
                auto a=static_cast<std::uint32_t>(e.first>>32u),b=static_cast<std::uint32_t>(e.first);
                boundary[a].push_back(b);boundary[b].push_back(a);
            }
            float min_v=std::numeric_limits<float>::infinity();
            for(auto v:verts){
                if(boundary[v].size()!=2||!finite(mesh.vertices[v].position)||
                   !std::isfinite(mesh.vertices[v].u)||!std::isfinite(mesh.vertices[v].v))return false;
                min_v=std::min(min_v,mesh.vertices[v].v);
            }
            std::vector<std::uint32_t> roots;
            for(auto v:verts)if(std::abs(mesh.vertices[v].v-min_v)<=1.e-7f)roots.push_back(v);
            if(roots.size()!=2||edges[key(roots[0],roots[1])]!=1)return false;
            std::vector<std::uint32_t> path{roots[0]};
            std::unordered_set<std::uint32_t> visited{roots[0]};
            auto previous=roots[1],current=roots[0];
            while(current!=roots[1]){
                auto const& adjacent=boundary[current];
                auto next=adjacent[0]==previous?adjacent[1]:adjacent[0];
                if(!visited.insert(next).second)return false;
                path.push_back(next);previous=current;current=next;
            }
            if(path.size()!=verts.size())return false;
            std::size_t const rows=path.size()/2;
            std::unordered_map<std::uint32_t,std::size_t> row_index;
            std::vector<float> arc(rows,0.f);
            Vector3 prior{};
            for(std::size_t r=0;r<rows;++r){
                auto a=path[r],b=path[path.size()-1-r];
                if(!edges.count(key(a,b)))return false;
                row_index[a]=row_index[b]=r;
                auto const pa=mesh.vertices[a].position,pb=mesh.vertices[b].position;
                if(length(sub(pa,pb))<=1.e-9f)return false;
                auto const center=mul(add(pa,pb),.5f);
                if(r){
                    float const segment=length(sub(center,prior));
                    if(segment<=1.e-9f||!std::isfinite(segment))return false;
                    arc[r]=arc[r-1]+segment;
                }
                prior=center;
            }
            std::vector<unsigned> cells(rows-1,0);
            for(auto t:tris){
                auto a=row_index[t[0]],b=row_index[t[1]],c=row_index[t[2]];
                auto lo=std::min({a,b,c}),hi=std::max({a,b,c});
                if(hi!=lo+1)return false;
                ++cells[lo];
            }
            if(std::any_of(cells.begin(),cells.end(),[](unsigned n){return n!=2;}))return false;
            if(!std::isfinite(arc.back())||arc.back()<=1.e-6f)return false;
            for(std::size_t r=0;r<rows;++r){
                HairAttachment attachment{arc[r]/arc.back(),r+1==rows,
                    static_cast<std::uint32_t>(card_count)};
                result[path[r]]=result[path[path.size()-1-r]]=attachment;
            }
            return true;
        };
        if(bind())++card_count;
    }
    return result;
}
// A single persistent helper thread for the experimental colored CPU
// schedule. Submissions are serialized, each color is a strict barrier.
class ClothColorWorker {
    std::mutex gate_,mutex_;
    std::condition_variable ready_,done_;
    std::function<void()> task_;
    bool pending_=false,stop_=false;
    std::thread thread_;
public:
    ClothColorWorker():thread_([this]{
        std::unique_lock lock(mutex_);
        for(;;){
            ready_.wait(lock,[&]{return pending_||stop_;});
            if(stop_)return;
            lock.unlock();task_();lock.lock();
            pending_=false;done_.notify_one();
        }
    }){}
    ~ClothColorWorker(){
        {std::lock_guard lock(mutex_);stop_=true;}
        ready_.notify_one();thread_.join();
    }
    template<class F> void run(F&& f,std::size_t size){
        std::lock_guard gate(gate_);
        auto half=size/2;
        {std::lock_guard lock(mutex_);task_=[&]{f(half,size);};pending_=true;}
        ready_.notify_one();f(0,half);
        std::unique_lock lock(mutex_);
        done_.wait(lock,[&]{return !pending_;});task_={};
    }
};
void validate(CharacterSecondaryMotionConfig const& c) {
    if(!std::isfinite(c.simulation_cell_size)||c.simulation_cell_size<0.f||c.simulation_cell_size>.10f||
       (c.simulation_cell_size>0.f&&(c.simulation_cell_size<.002f||!c.xpbd||!c.orientation_guard))||
       (c.parallel_constraints&&!c.colored_constraints)||(!c.xpbd&&c.colored_constraints)||!std::isfinite(c.gravity)||c.gravity<0||c.gravity>30 ||
       !std::isfinite(c.damping)||c.damping<0||c.damping>1 ||
       !std::isfinite(c.stiffness)||c.stiffness<0||c.stiffness>1 ||
       !std::isfinite(c.follow)||c.follow<0||c.follow>1 ||
       !std::isfinite(c.wind)||c.wind<0||c.wind>10 ||
       !std::isfinite(c.max_displacement)||c.max_displacement<.01f||
       c.max_displacement>1.f||c.iterations<1||c.iterations>12 ||
       !std::isfinite(c.body_contact_margin)||c.body_contact_margin<0.f||
       c.body_contact_margin>.04f ||
       !std::isfinite(c.self_collision_distance)||
       c.self_collision_distance<.003f||c.self_collision_distance>.08f||
       c.self_collision_budget>40000 ||
       !std::isfinite(c.min_projected_area_ratio)||c.min_projected_area_ratio<=0.f||c.min_projected_area_ratio>1.f ||
       !std::isfinite(c.stretch_compliance)||c.stretch_compliance<0.f||c.stretch_compliance>1.f ||
       !std::isfinite(c.bend_compliance)||c.bend_compliance<0.f||c.bend_compliance>1.f ||
       !std::isfinite(c.max_relative_stretch_error)||c.max_relative_stretch_error<=0.f||c.max_relative_stretch_error>1.f)
        throw std::invalid_argument("Unsafe secondary-motion physics settings");
}
} // namespace

std::vector<CharacterBodyCapsule> character_animated_body_capsules(
    Skeleton const& skeleton,
    std::vector<math::float4x4> const& mesh_skin_palette,
    math::float4x4 const& mesh_to_skeleton,bool full_head) {
    std::vector<CharacterBodyCapsule> output;
    if(mesh_skin_palette.size()!=skeleton.joints.size() ||
       skeleton.inverse_bind.size()!=skeleton.joints.size())return output;
    math::float4x4 skeleton_to_mesh;
    if(!skeleton_to_mesh.try_invert(mesh_to_skeleton))return output;
    auto rest_joint_point=[&](std::string_view name)->std::optional<Vector3> {
        auto const i=skeleton.joint_index(name);
        if(i>=skeleton.joints.size())return std::nullopt;
        math::float4x4 bind_global;
        if(!bind_global.try_invert(skeleton.inverse_bind[i]))return std::nullopt;
        auto const rest_skel=bind_global.transform_position({0,0,0});
        auto const rest_mesh=skeleton_to_mesh.transform_position(rest_skel);
        Vector3 const p{rest_mesh.x,rest_mesh.y,rest_mesh.z};
        if(!finite(p))return std::nullopt;
        return p;
    };
    auto joint_point=[&](std::string_view name)->std::optional<Vector3> {
        auto const rest=rest_joint_point(name);
        if(!rest)return std::nullopt;
        auto const i=skeleton.joint_index(name);
        auto const posed=mesh_skin_palette[i].transform_position({rest->x,rest->y,rest->z});
        Vector3 const p{posed.x,posed.y,posed.z};
        if(!finite(p))return std::nullopt;
        return p;
    };
    // Each endpoint is calculated from the actual skinning palette, so
    // collisions follow YCD locomotion, turns and blended partial-body poses.
    // Radii are conservative and intentionally remain configurable per rig
    // in a future authored physics-profile asset.
    struct Pair {char const* a;char const* b;float radius;};
    constexpr std::array<Pair,14> pairs{{
        {"Hips","Spine2",.13f},{"Spine2","Spine3",.145f},
        {"Spine3","Neck",.10f},{"Neck","Head",.092f},
        {"LeftUpLeg","LeftLeg",.085f},{"LeftLeg","LeftFoot",.065f},
        {"RightUpLeg","RightLeg",.085f},{"RightLeg","RightFoot",.065f},
        {"LeftShoulder","LeftArm",.075f},{"LeftArm","LeftForeArm",.072f},
        {"LeftForeArm","LeftHand",.052f},
        {"RightShoulder","RightArm",.075f},
        {"RightArm","RightForeArm",.072f},
        {"RightForeArm","RightHand",.052f}
    }};
    for(auto const& pair:pairs) {
        auto a=joint_point(pair.a),b=joint_point(pair.b);
        if(a&&b&&length(sub(*a,*b))<1.2f)
            output.push_back({*a,*b,pair.radius});
    }
    if(full_head){
        auto head=rest_joint_point("Head"),neck=rest_joint_point("Neck1");
        if(!neck)neck=rest_joint_point("Neck");
        auto left=rest_joint_point("LeftEye"),right=rest_joint_point("RightEye");
        if(head&&neck&&left&&right){
            auto const axis=sub(*head,*neck);
            float const length_axis=length(axis),eye_spacing=length(sub(*left,*right));
            // Declared humanoid hair profile: eye spacing sets skull radius,
            // and the neck/head bind axis supplies its upper center. Derive in
            // rest mesh space, then transform BOTH endpoints by Head so looking
            // or nodding rotates the skull even when the Head joint is fixed.
            if(length_axis>.005f&&length_axis<.4f&&eye_spacing>.025f&&eye_spacing<.12f){
                float const radius=1.5f*eye_spacing;
                auto const top=add(*head,mul(axis,radius/length_axis));
                auto const& palette=mesh_skin_palette[skeleton.joint_index("Head")];
                auto const a=palette.transform_position({head->x,head->y,head->z});
                auto const b=palette.transform_position({top.x,top.y,top.z});
                Vector3 const start{a.x,a.y,a.z},end{b.x,b.y,b.z};
                if(finite(start)&&finite(end))output.push_back({start,end,radius});
            }
        }
    }
    return output;
}

bool character_secondary_motion_candidate(MeshAsset const& mesh) noexcept {
    for(auto const& section:mesh.sections)
        if(section_type(section.name)!=SoftRegion::none)return true;
    return false;
}
void CharacterSecondaryMotion::set_config(CharacterSecondaryMotionConfig const& cfg) {
    validate(cfg);
    if(active()&&(cfg.simulation_cell_size!=config_.simulation_cell_size||cfg.cloth!=config_.cloth||cfg.hair!=config_.hair||cfg.hair_card_roots!=config_.hair_card_roots))
        throw std::invalid_argument("Cloth topology configuration requires initialize");
    config_=cfg;
    if(reduced_){auto inner=cfg;inner.simulation_cell_size=0;reduced_->set_config(inner);}
}
void CharacterSecondaryMotion::reset() noexcept {
    reduced_.reset();reduced_mesh_={};cluster_.clear();cluster_count_.clear();reduced_skin_.clear();transfer_offsets_.clear();transfer_sum_.clear();transfer_count_.clear();reset_reduced_=false;
    particles_.clear();archetype_.reset();invalid_particles_.clear();
    stretch_lambda_.clear();bend_lambda_.clear();stretch_targets_.clear();bend_targets_.clear();
    face_reference_.clear();face_area2_.clear();contact_normals_.clear();previous_dt_=0.f;
    vertex_to_particle_.clear();
    normal_accum_.clear();
    stats_={};
    elapsed_=0.f;
    first_step_=true;
}
void CharacterSecondaryMotion::initialize(
    MeshAsset const& mesh,CharacterSecondaryMotionConfig const& config) {
    validate(config);
    reset();
    config_=config;
    if(mesh.vertices.size()>300000 ||mesh.indices.size()>1800000)
        throw std::length_error("Secondary motion exceeds safe mesh capacity");
    vertex_to_particle_.assign(mesh.vertices.size(),-1);

    for(auto const& section:mesh.sections) {
        const auto type=section_type(section.name);
        if(type==SoftRegion::none ||
           (type==SoftRegion::cloth&&!config.cloth)||
           (type==SoftRegion::hair&&!config.hair))continue;
        if(section.first_index>mesh.indices.size() ||
           section.index_count>mesh.indices.size()-section.first_index ||
           section.index_count%3)
            throw std::invalid_argument("Invalid soft-body mesh section indices");
        float lo=std::numeric_limits<float>::infinity();
        float hi=-std::numeric_limits<float>::infinity();
        for(std::size_t i=section.first_index;
            i<section.first_index+section.index_count;++i) {
            auto const v=mesh.indices[i];
            if(v>=mesh.vertices.size())throw std::out_of_range("Cloth index out of bounds");
            lo=std::min(lo,mesh.vertices[v].position.y);
            hi=std::max(hi,mesh.vertices[v].position.y);
        }
        std::vector<HairAttachment> hair_bindings;
        if(type==SoftRegion::hair&&config.hair_card_roots)
            hair_bindings=hair_card_attachments(mesh,section,stats_.hair_cards);
        if(hi-lo<.002f&&hair_bindings.empty())continue;
        for(std::size_t i=section.first_index;
            i<section.first_index+section.index_count;++i) {
            auto const v=mesh.indices[i];
            if(vertex_to_particle_[v]>=0)continue;
            auto const y=mesh.vertices[v].position.y;
            const float height=hi-lo>=.002f?(y-lo)/(hi-lo):1.f;
            // Top seam/scalp roots follow the native YCD pose precisely.
            // Lower hair tips / garment hems are the free particles.
            const float lower=type==SoftRegion::hair?.40f:.33f;
            const float upper=type==SoftRegion::hair?.88f:.90f;
            float mobility=std::clamp((upper-height)/(upper-lower),0.f,1.f);
            if(mobility<.12f)mobility=0.f;
            bool const rooted_hair=!hair_bindings.empty()&&hair_bindings[v].mobility>=0.f;
            bool const hair_tip=rooted_hair&&hair_bindings[v].tip;
            if(rooted_hair)mobility=hair_bindings[v].mobility;
            auto const index=static_cast<std::int32_t>(particles_.size());
            vertex_to_particle_[v]=index;
            particles_.push_back({v,
                type==SoftRegion::hair?Region::hair:Region::cloth,
                mesh.vertices[v].position,mesh.vertices[v].position,
                mesh.vertices[v].position,mesh.vertices[v].position,mobility,
                rooted_hair,hair_tip,rooted_hair?hair_bindings[v].card:UINT32_MAX});
            if(mobility==0)++stats_.anchored;
            if(type==SoftRegion::hair){
                ++stats_.hair_vertices;
                if(!rooted_hair)++stats_.hair_fallback_vertices;
                if(rooted_hair&&mobility==0.f)++stats_.hair_root_vertices;
                if(hair_tip)++stats_.hair_tip_vertices;
            }
            else ++stats_.cloth_vertices;
        }
    }
    // Topology sharing is exact, not keyed by display name or pointer.
    // Pose-derived mobilities and rest positions remain private to each instance.
    std::vector<std::array<std::size_t,2>> ranges;
    for(auto const& section:mesh.sections){
        auto type=section_type(section.name);
        if(type!=SoftRegion::none&&(type!=SoftRegion::cloth||config.cloth)&&(type!=SoftRegion::hair||config.hair))
            ranges.push_back({section.first_index,section.index_count});
    }
    std::uint64_t hash=14695981039346656037ull;
    auto mix=[&](std::uint64_t n){hash^=n;hash*=1099511628211ull;};
    for(auto v:mesh.indices)mix(v);
    for(auto v:vertex_to_particle_)mix(std::uint32_t(v));
    for(auto const& range:ranges){mix(range[0]);mix(range[1]);}
    static std::mutex cache_mutex;
    static std::vector<std::weak_ptr<Archetype const>> cache;
    std::unique_lock lock(cache_mutex);
    cache.erase(std::remove_if(cache.begin(),cache.end(),[](auto const& p){return p.expired();}),cache.end());
    for(auto const& weak:cache)if(auto entry=weak.lock()){
        if(entry->signature==hash&&entry->source_indices==mesh.indices&&entry->mapping==vertex_to_particle_&&entry->ranges==ranges){
            archetype_=std::move(entry);stats_.archetype_reused=true;break;
        }
    }
    if(!archetype_){
    auto graph=std::make_shared<Archetype>();
    graph->signature=hash;graph->source_indices=mesh.indices;graph->mapping=vertex_to_particle_;graph->ranges=std::move(ranges);
    std::unordered_set<std::uint64_t> unique;
    unique.reserve(std::min(mesh.indices.size(),std::size_t(400000)));
    for(auto const& section:mesh.sections) {
        const auto type=section_type(section.name);
        if(type==SoftRegion::none ||
           (type==SoftRegion::cloth&&!config.cloth)||
           (type==SoftRegion::hair&&!config.hair))continue;
        for(std::size_t i=section.first_index;
            i+2<section.first_index+section.index_count;i+=3) {
            const auto a=mesh.indices[i],b=mesh.indices[i+1],c=mesh.indices[i+2];
            for(auto const pair:{std::pair{a,b},std::pair{b,c},std::pair{c,a}}) {
                if(pair.first>=vertex_to_particle_.size() ||
                   pair.second>=vertex_to_particle_.size())continue;
                auto const first=vertex_to_particle_[pair.first];
                auto const second=vertex_to_particle_[pair.second];
                if(first<0||second<0||first==second)continue;
                auto const canonical=key(static_cast<std::uint32_t>(first),
                                         static_cast<std::uint32_t>(second));
                if(unique.insert(canonical).second) {
                    graph->edges.push_back({static_cast<std::uint32_t>(first),
                                      static_cast<std::uint32_t>(second)});
                    graph->neighbors.insert(canonical);
                }
            }
        }
    }
    // Cache the actual affected face topology once per appearance.
    for(std::size_t t=0;t+2<mesh.indices.size();t+=3){
        auto a=mesh.indices[t],b=mesh.indices[t+1],c=mesh.indices[t+2];
        if(a>=vertex_to_particle_.size()||b>=vertex_to_particle_.size()||
           c>=vertex_to_particle_.size())continue;
        if(vertex_to_particle_[a]>=0||vertex_to_particle_[b]>=0||vertex_to_particle_[c]>=0)
            graph->faces.push_back({a,b,c});
    }
    // Opposite vertices of manifold adjacent triangles form an optional
    // bending-distance constraint. Nonmanifold edges are deliberately skipped.
    struct Adjacent {std::uint32_t first=0,second=0,count=0;};
    std::unordered_map<std::uint64_t,Adjacent> adjacency;
    for(auto const& f:graph->faces){
        auto a=vertex_to_particle_[f[0]],b=vertex_to_particle_[f[1]],c=vertex_to_particle_[f[2]];
        if(a<0||b<0||c<0||a==b||b==c||c==a)continue;
        for(auto const& tri:{std::array<int,3>{a,b,c},{b,c,a},{c,a,b}}){
            auto& e=adjacency[key(tri[0],tri[1])];
            if(e.count==0)e.first=tri[2];
            else if(e.count==1)e.second=tri[2];
            ++e.count;
        }
    }
    std::vector<std::uint64_t> bends;
    for(auto const& entry:adjacency){
        auto const& a=entry.second;
        if(a.count==2&&a.first!=a.second&&!unique.count(key(a.first,a.second)))
            bends.push_back(key(a.first,a.second));
    }
    std::sort(bends.begin(),bends.end());bends.erase(std::unique(bends.begin(),bends.end()),bends.end());
    for(auto k:bends)graph->bending_edges.push_back({std::uint32_t(k>>32),std::uint32_t(k)});
    // Deterministic greedy edge coloring; no shared particle within a color.
    auto color=[&](std::vector<Edge> const& edges){
        std::vector<std::vector<std::uint32_t>> colors,used(particles_.size());
        std::vector<std::uint32_t> marks;
        for(std::uint32_t i=0;i<edges.size();++i){
            auto const& e=edges[i];
            auto stamp=i+1;
            for(auto c:used[e.a])marks[c]=stamp;
            for(auto c:used[e.b])marks[c]=stamp;
            std::uint32_t c=0;while(c<marks.size()&&marks[c]==stamp)++c;
            if(c==marks.size()){marks.push_back(0);colors.emplace_back();}
            colors[c].push_back(i);used[e.a].push_back(c);used[e.b].push_back(c);
        }
        std::vector<std::uint32_t> seen(particles_.size(),0);
        for(std::uint32_t c=0;c<colors.size();++c)for(auto i:colors[c]){
            auto const& e=edges[i];
            if(seen[e.a]==c+1||seen[e.b]==c+1)throw std::logic_error("Cloth color conflict");
            seen[e.a]=seen[e.b]=c+1;
        }
        return colors;
    };
    graph->stretch_colors=color(graph->edges);
    graph->bend_colors=color(graph->bending_edges);
    archetype_=graph;
    if(cache.size()<128)cache.push_back(archetype_);
    }
    stats_.stretch_colors=archetype_->stretch_colors.size();
    stats_.bend_colors=archetype_->bend_colors.size();
    stretch_targets_.resize(archetype_->edges.size());bend_targets_.resize(archetype_->bending_edges.size());
    face_reference_.resize(archetype_->faces.size());face_area2_.resize(archetype_->faces.size());
    stretch_lambda_.resize(archetype_->edges.size());bend_lambda_.resize(archetype_->bending_edges.size());
    stats_.bending_edges=archetype_->bending_edges.size();
    invalid_particles_.resize(particles_.size());
    normal_accum_.resize(particles_.size());contact_normals_.resize(particles_.size());
    stats_.vertices=particles_.size();
    stats_.edges=archetype_->edges.size();
    stats_.simulation_vertices=stats_.vertices;stats_.simulation_edges=stats_.edges;
    lock.unlock();
    if(config.simulation_cell_size>0.f)initialize_reduced(mesh);
}
void CharacterSecondaryMotion::initialize_reduced(MeshAsset const& mesh){
    // Merge only connected cloth vertices of the same source section and
    // voxel, with the same pinned/mobile classification. Hair stays dense.
    std::vector<std::uint32_t> parent(particles_.size());
    std::vector<int> owner(particles_.size(),-1);
    std::vector<ClothCell> cells(particles_.size());
    const float size=config_.simulation_cell_size;
    for(std::uint32_t i=0;i<particles_.size();++i){
        parent[i]=i;auto p=particles_[i].rest;
        if(!finite(p)||std::max({std::abs(p.x),std::abs(p.y),std::abs(p.z)})>1000.f)throw std::invalid_argument("Invalid reduced mesh position");
        cells[i]={int(std::floor(p.x/size)),int(std::floor(p.y/size)),int(std::floor(p.z/size))};
    }
    for(int i=0;i<int(mesh.sections.size());++i){
        auto const& s=mesh.sections[i];
        if(section_type(s.name)==SoftRegion::none)continue;
        if(s.first_index>mesh.indices.size()||s.index_count>mesh.indices.size()-s.first_index)continue;
        for(size_t j=s.first_index;j<s.first_index+s.index_count;++j){
            auto v=mesh.indices[j];if(v>=vertex_to_particle_.size())continue;
            auto k=vertex_to_particle_[v];if(k<0)continue;
            if(owner[k]==-1)owner[k]=i;else if(owner[k]!=i)owner[k]=-2;
        }
    }
    auto root=[&](std::uint32_t i){while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}return i;};
    for(auto e:archetype_->edges){
        auto const& a=particles_[e.a];auto const& b=particles_[e.b];
        if(a.region!=Region::cloth||b.region!=Region::cloth||owner[e.a]<0||owner[e.a]!=owner[e.b]||
           (a.mobility==0)!=(b.mobility==0)||!(cells[e.a]==cells[e.b]))continue;
        auto x=root(e.a),y=root(e.b);if(x!=y)parent[std::max(x,y)]=std::min(x,y);
    }
    std::vector<std::uint32_t> ids(particles_.size(),UINT32_MAX);
    cluster_.resize(particles_.size());std::vector<float> mobility;
    for(std::uint32_t i=0;i<particles_.size();++i){
        auto k=root(i);if(ids[k]==UINT32_MAX){
            ids[k]=std::uint32_t(reduced_mesh_.vertices.size());
            MeshVertex v;v.position={0,0,0};v.normal={0,0,0};reduced_mesh_.vertices.push_back(v);
            cluster_count_.push_back(0);mobility.push_back(1.f);
        }
        auto c=ids[k];cluster_[i]=c;++cluster_count_[c];
        auto& v=reduced_mesh_.vertices[c];
        v.position=add(v.position,particles_[i].rest);
        v.normal=add(v.normal,mesh.vertices[particles_[i].vertex].normal);
        mobility[c]=std::min(mobility[c],particles_[i].mobility);
    }
    for(size_t i=0;i<cluster_count_.size();++i){
        auto& v=reduced_mesh_.vertices[i];
        v.position=mul(v.position,1.f/cluster_count_[i]);
        auto n=length(v.normal);v.normal=n>1.e-5f?mul(v.normal,1.f/n):Vector3{0,1,0};
    }
    for(auto const& s:mesh.sections){
        if(section_type(s.name)==SoftRegion::none||s.first_index>mesh.indices.size()||s.index_count>mesh.indices.size()-s.first_index)continue;
        auto section=s;section.first_index=reduced_mesh_.indices.size();
        for(size_t i=s.first_index;i+2<s.first_index+s.index_count;i+=3){
            if(mesh.indices[i]>=vertex_to_particle_.size()||mesh.indices[i+1]>=vertex_to_particle_.size()||mesh.indices[i+2]>=vertex_to_particle_.size())continue;
            auto a=vertex_to_particle_[mesh.indices[i]],b=vertex_to_particle_[mesh.indices[i+1]],c=vertex_to_particle_[mesh.indices[i+2]];
            if(a<0||b<0||c<0)continue;
            auto x=cluster_[a],y=cluster_[b],z=cluster_[c];if(x==y||y==z||x==z)continue;
            reduced_mesh_.indices.insert(reduced_mesh_.indices.end(),{x,y,z});
        }
        section.index_count=reduced_mesh_.indices.size()-section.first_index;
        if(section.index_count)reduced_mesh_.sections.push_back(std::move(section));
    }
    if(reduced_mesh_.indices.empty()||cluster_count_.size()>=particles_.size())return;
    auto inner=config_;inner.simulation_cell_size=0;
    reduced_=std::make_unique<CharacterSecondaryMotion>();reduced_->initialize(reduced_mesh_,inner);
    if(!reduced_->active()){reduced_.reset();return;}
    reduced_->stats_.anchored=0;
    for(auto& p:reduced_->particles_){p.mobility=mobility[p.vertex];if(!p.mobility)++reduced_->stats_.anchored;}
    reduced_skin_.resize(cluster_count_.size());
    transfer_offsets_.resize(particles_.size());transfer_sum_.resize(particles_.size());transfer_count_.resize(particles_.size());
    stats_.simulation_vertices=reduced_->stats_.vertices;stats_.simulation_edges=reduced_->stats_.edges;stats_.stretch_colors=reduced_->stats_.stretch_colors;stats_.bend_colors=reduced_->stats_.bend_colors;
}
CharacterGpuClothTopology CharacterSecondaryMotion::gpu_cloth_topology() const {
    CharacterGpuClothTopology out;
    if(!archetype_||particles_.empty())return out;
    if(config_.hair)throw std::logic_error("GPU cloth topology requires hair disabled");
    // Use the existing connected-cell reduction, retaining every original
    // triangle for surface transfer and orientation checks.
    const bool reduced=bool(reduced_);
    const auto count=reduced?cluster_count_.size():particles_.size();
    std::vector<std::vector<uint32_t>> members(count);
    out.mobility.assign(count,1.f);
    out.vertex_group.assign(vertex_to_particle_.size(),UINT32_MAX);
    for(uint32_t i=0;i<particles_.size();++i){
        auto g=reduced?cluster_[i]:i;auto const& p=particles_[i];
        members.at(g).push_back(p.vertex);out.mobility[g]=std::min(out.mobility[g],p.mobility);
        out.vertex_group.at(p.vertex)=g;
    }
    for(auto const& group:members){
        if(group.empty())throw std::logic_error("Empty GPU simulation group");
        out.groups.push_back({uint32_t(out.members.size()),uint32_t(group.size())});
        out.members.insert(out.members.end(),group.begin(),group.end());
    }
    std::vector<std::vector<uint32_t>> adj(vertex_to_particle_.size());
    for(auto t:archetype_->faces){
        auto id=uint32_t(out.triangles.size());
        out.triangles.push_back({t[0],t[1],t[2],0});
        for(auto v:t)adj.at(v).push_back(id);
    }
    for(auto const& a:adj){
        out.adjacency.push_back({uint32_t(out.faces.size()),uint32_t(a.size())});
        out.faces.insert(out.faces.end(),a.begin(),a.end());
    }
    // Rebuild edges from original connectivity so collapsed cells cannot
    // introduce constraints between disconnected or overlapping garments.
    std::vector<Vector3> center(count,{0,0,0});
    for(uint32_t i=0;i<particles_.size();++i){
        auto g=reduced?cluster_[i]:i;center[g]=add(center[g],particles_[i].rest);
    }
    for(size_t i=0;i<count;++i)center[i]=mul(center[i],1.f/float(members[i].size()));
    std::unordered_set<uint64_t> unique;
    std::vector<std::unordered_set<unsigned>> used(count);
    std::vector<std::vector<NorthStarDeformEdge>> buckets;
    auto append_edges=[&](auto const& list,uint32_t type){
        buckets.clear();for(auto& u:used)u.clear();
        for(auto e:list){
            uint32_t a=reduced?cluster_[e.a]:e.a,b=reduced?cluster_[e.b]:e.b;
            if(a==b||!unique.insert(key(a,b)).second)continue;
            float rest=length(sub(center[a],center[b]));if(rest<.0005f)continue;
            unsigned c=0;while(used[a].count(c)||used[b].count(c))++c;
            used[a].insert(c);used[b].insert(c);
            if(c>=buckets.size())buckets.resize(c+1);
            buckets[c].push_back({a,b,rest,type});
        }
        for(auto const& bucket:buckets){
            out.colors.push_back({uint32_t(out.edges.size()),uint32_t(bucket.size())});
            out.edges.insert(out.edges.end(),bucket.begin(),bucket.end());
        }
    };
    append_edges(archetype_->edges,0);
    // Opposite-vertex distance bending on manifold source triangles.
    // Reduction can merge opposite vertices or turn a bend into a stretch;
    // both cases are removed by the shared unique-pair set.
    if(config_.bend_distances)append_edges(archetype_->bending_edges,1);
    return out;
}
void CharacterSecondaryMotion::step(
    MeshAsset& mesh,float dt,Vector3 const& model_motion,
    std::vector<CharacterBodyCapsule> const& animated_body,
    math::float4x4 const* previous_to_current_model) {
    if(particles_.empty())return;
    if(!std::isfinite(dt)||dt<0||!finite(model_motion))
        throw std::invalid_argument("Invalid character secondary-motion time/movement");
    if(previous_to_current_model){
        for(auto const& row:previous_to_current_model->elements)
            for(float value:row)if(!std::isfinite(value))
                throw std::invalid_argument("Non-finite secondary-motion frame transform");
        if(std::abs(previous_to_current_model->elements[0][3])>1.e-5f||
           std::abs(previous_to_current_model->elements[1][3])>1.e-5f||
           std::abs(previous_to_current_model->elements[2][3])>1.e-5f||
           std::abs(previous_to_current_model->elements[3][3]-1.f)>1.e-5f)
            throw std::invalid_argument("Non-affine secondary-motion frame transform");
    }
    if(mesh.vertices.size()!=vertex_to_particle_.size()||mesh.indices!=archetype_->source_indices)
        throw std::invalid_argument("Secondary-motion source topology changed");
    for(auto const& capsule:animated_body)
        if(!finite(capsule.start)||!finite(capsule.end)||
           !std::isfinite(capsule.radius)||capsule.radius<=0.f||
           capsule.radius>.5f)
            throw std::invalid_argument("Invalid animated cloth body capsule");
    // Avoid exploding simulations on loading pauses, camera cuts or teleports.
    const bool reset_frame=first_step_||dt>.12f||length(model_motion)>1.2f||(config_.xpbd&&dt<=1.e-6f);
    dt=std::clamp(dt,0.f,1.f/30.f);
    elapsed_+=dt;
    stats_.max_offset=0.f;
    stats_.body_contacts=0;
    stats_.hair_body_contacts=0;
    stats_.hair_card_fallbacks=stats_.hair_reset_vertices=0;
    stats_.hair_max_offset=stats_.hair_root_max_error=0.f;
    stats_.hair_tip_max_offset=stats_.hair_tip_rms_offset=0.f;
    stats_.hair_tip_max_relative_speed=stats_.hair_max_capsule_penetration=0.f;
    stats_.self_contacts=0;
    stats_.orientation_corrections=0;
    stats_.orientation_fallbacks=0;
    stats_.xpbd_projections=0;stats_.max_relative_edge_error=0.f;stats_.strain_guard_hits=0;
    stats_.parallel_batches=0;
    stats_.integrate_ms=stats_.project_ms=stats_.contact_ms=stats_.guard_ms=stats_.normals_ms=0;
    stats_.self_contact_ms=stats_.body_contact_ms=0;
    using Clock=std::chrono::steady_clock;
    auto stamp=[&]{return config_.profile?Clock::now():Clock::time_point{};};
    auto measure=[&](Clock::time_point start,double& dst){if(config_.profile)dst+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();};
    auto start=stamp();
    const float retention=std::pow(config_.damping,dt*60.f)*(config_.xpbd&&previous_dt_>1.e-6f?dt/previous_dt_:1.f);

    stats_.transfer_ms=0;stats_.simulation_fallbacks=0;stats_.transfer_contact_rejections=0;
    if(reduced_){
        // Rebuild only posed cluster centroids. High-resolution UVs, skin
        // and index buffers remain untouched; transfer only displacement.
        for(auto& v:reduced_mesh_.vertices){v.position={0,0,0};v.normal={0,0,0};}
        for(size_t i=0;i<particles_.size();++i){
            auto& p=particles_[i];auto const& v=mesh.vertices[p.vertex];
            if(!finite(v.position))throw std::invalid_argument("Non-finite reduced cloth input");
            p.skin=v.position;auto& target=reduced_mesh_.vertices[cluster_[i]];
            target.position=add(target.position,v.position);target.normal=add(target.normal,v.normal);
        }
        for(size_t i=0;i<cluster_count_.size();++i){
            auto& v=reduced_mesh_.vertices[i];v.position=mul(v.position,1.f/cluster_count_[i]);reduced_skin_[i]=v.position;
            float n=length(v.normal);v.normal=n>1.e-5f&&finite(v.normal)?mul(v.normal,1.f/n):Vector3{0,1,0};
        }
        measure(start,stats_.transfer_ms);
        reduced_->step(reduced_mesh_,reset_frame||reset_reduced_?0.f:dt,model_motion,animated_body,previous_to_current_model);
        reset_reduced_=false;
        auto st=reduced_->stats();
        stats_.xpbd_projections=st.xpbd_projections;stats_.parallel_batches=st.parallel_batches;
        stats_.body_contacts=st.body_contacts;stats_.self_contacts=st.self_contacts;
        stats_.simulation_fallbacks=st.orientation_fallbacks;
        stats_.integrate_ms=st.integrate_ms;stats_.project_ms=st.project_ms;
        stats_.contact_ms=st.contact_ms;stats_.self_contact_ms=st.self_contact_ms;stats_.body_contact_ms=st.body_contact_ms;
        stats_.guard_ms=st.guard_ms;stats_.normals_ms=st.normals_ms;
        start=stamp();
        for(size_t i=0;i<particles_.size();++i)
            transfer_offsets_[i]=sub(reduced_mesh_.vertices[cluster_[i]].position,reduced_skin_[cluster_[i]]);
        // Topology-local smoothing of the piecewise cluster displacement.
        // Hair is not reduced and is not smoothed with cloth.
        for(unsigned pass=0;pass<2;++pass){
            std::fill(transfer_sum_.begin(),transfer_sum_.end(),Vector3{0,0,0});
            std::fill(transfer_count_.begin(),transfer_count_.end(),0);
            for(auto e:archetype_->edges){
                if(particles_[e.a].region!=Region::cloth||particles_[e.b].region!=Region::cloth)continue;
                transfer_sum_[e.a]=add(transfer_sum_[e.a],transfer_offsets_[e.b]);++transfer_count_[e.a];
                transfer_sum_[e.b]=add(transfer_sum_[e.b],transfer_offsets_[e.a]);++transfer_count_[e.b];
            }
            for(size_t i=0;i<particles_.size();++i)if(transfer_count_[i])
                transfer_offsets_[i]=add(mul(transfer_offsets_[i],.5f),mul(transfer_sum_[i],.5f/transfer_count_[i]));
        }
        for(size_t i=0;i<particles_.size();++i){
            auto& p=particles_[i];auto d=transfer_offsets_[i];
            if(reset_frame||p.mobility==0)d={0,0,0};
            auto const n=mesh.vertices[p.vertex].normal;float nl=length(n);
            if(nl>1.e-5f&&finite(n)){
                auto unit=mul(n,1.f/nl);auto inward=dot(d,unit);
                if(inward<-.003f)d=add(d,mul(unit,-.003f-inward));
            }
            float l=length(d),limit=config_.max_displacement*p.mobility;
            if(l>limit&&l>1.e-6f)d=mul(d,limit/l);
            p.position=p.previous=add(p.skin,d);
        }
        measure(start,stats_.transfer_ms);start=stamp();
    }else for(auto& particle:particles_) {
        const Vector3 next_skin=mesh.vertices[particle.vertex].position;
        if(!finite(next_skin))
            throw std::invalid_argument("Non-finite YCD skin vertex");
        // Legacy garments inherit the current YCD pose to avoid leaving fitted
        // cloth behind. Authored root-bound hair instead retains physical
        // positions: its pinned roots transmit head movement through constraints.
        const auto pose_delta=sub(next_skin,particle.skin);
        particle.skin=next_skin;
        if(reset_frame ||particle.mobility==0) {
            particle.position=particle.previous=particle.skin;
            particle.reported_offset={0.f,0.f,0.f};
            continue;
        }
        if(particle.rooted_hair){
            if(previous_to_current_model){
                auto point=[&](Vector3 p){
                    auto q=previous_to_current_model->transform_position({p.x,p.y,p.z});
                    return Vector3{q.x,q.y,q.z};
                };
                particle.position=point(particle.position);
                particle.previous=point(particle.previous);
                auto const offset=previous_to_current_model->transform_direction(
                    {particle.reported_offset.x,particle.reported_offset.y,particle.reported_offset.z});
                particle.reported_offset={offset.x,offset.y,offset.z};
            }else{
                // Translation-only callers still get true inertial transport.
                particle.position=sub(particle.position,model_motion);
                particle.previous=sub(particle.previous,model_motion);
            }
        }else{
            particle.position=add(particle.position,pose_delta);
            particle.previous=add(particle.previous,pose_delta);
        }
        auto const displacement=sub(particle.position,particle.previous);
        particle.previous=particle.position;
        const float mobility=particle.mobility;
        const float wind=std::sin(elapsed_*1.71f+particle.vertex*.017f)*
                         config_.wind*mobility;
        const Vector3 acceleration{wind,-config_.gravity*mobility,
                                   wind*.44f};
        particle.position=add(particle.position,
            add(mul(displacement,retention),
                mul(acceleration,dt*dt)));
        // Keep the established small velocity response for legacy garments.
        // Root-bound hair already received the full actor-frame transport.
        if(!particle.rooted_hair)particle.position=sub(particle.position,
             mul(model_motion,.11f*mobility));
        float const follow=config_.follow*(1.f-mobility*.46f);
        float const target_follow=particle.rooted_hair?
            1.f-std::pow(1.f-follow,dt*60.f):follow;
        particle.position=add(particle.position,
             mul(sub(particle.skin,particle.position),
                 target_follow));
    }
    // Pose-relative quantities are immutable until the next skinned frame.
    auto targets=[&](auto const& edges,auto& values){
        for(std::size_t i=0;i<edges.size();++i){auto const& e=edges[i];values[i]=length(sub(particles_[e.b].skin,particles_[e.a].skin));}
    };
    if(config_.xpbd){
        targets(archetype_->edges,stretch_targets_);
        if(config_.bend_distances)targets(archetype_->bending_edges,bend_targets_);
    }
    if(config_.orientation_guard&&!reset_frame)for(std::size_t i=0;i<archetype_->faces.size();++i){
        auto const& f=archetype_->faces[i];
        auto a=mesh.vertices[f[0]].position,b=mesh.vertices[f[1]].position,c=mesh.vertices[f[2]].position;
        face_reference_[i]=cross(sub(b,a),sub(c,a));face_area2_[i]=dot(face_reference_[i],face_reference_[i]);
    }
    struct CapsuleProxy {
        Vector3 start,axis,lo,hi;
        float len2,radius,radius2;
    };
    // Bounds are conservative: an expanded capsule's AABB contains every
    // possible narrow-phase contact. Do not prune by the skinned origin.
    std::vector<CapsuleProxy> capsules;
    if(!reset_frame){
        if(config_.body_collision){
            capsules.reserve(animated_body.size());
            for(auto const& c:animated_body){
                auto const axis=sub(c.end,c.start);
                float const radius=c.radius+config_.body_contact_margin;
                float const pad=radius+1.e-6f;
                capsules.push_back({c.start,axis,
                    {std::min(c.start.x,c.end.x)-pad,std::min(c.start.y,c.end.y)-pad,std::min(c.start.z,c.end.z)-pad},
                    {std::max(c.start.x,c.end.x)+pad,std::max(c.start.y,c.end.y)+pad,std::max(c.start.z,c.end.z)+pad},
                    dot(axis,axis),radius,radius*radius});
            }
        }
        if(!reduced_)for(std::size_t i=0;i<particles_.size();++i){
            auto const n=mesh.vertices[particles_[i].vertex].normal;
            auto const l=length(n);
            contact_normals_[i]=l>1.e-4f&&finite(n)?mul(n,1.f/l):Vector3{0,0,0};
        }
    }
    struct TransferContact {std::uint32_t particle,capsule;float min_distance2;};
    std::vector<TransferContact> transfer_contacts;
    auto distance2=[](Vector3 p,CapsuleProxy const& c){
        auto delta=sub(p,c.start);
        float t=c.len2>1.e-8f?std::clamp(dot(delta,c.axis)/c.len2,0.f,1.f):0.f;
        auto d=sub(p,add(c.start,mul(c.axis,t)));return dot(d,d);
    };
    if((reduced_||stats_.hair_cards)&&!reset_frame){
        for(std::uint32_t i=0;i<particles_.size();++i){
            auto const& p=particles_[i];if(p.mobility==0)continue;
            if(!reduced_&&!p.rooted_hair)continue;
            float reach=(p.rooted_hair?config_.max_displacement*p.mobility:
                         length(sub(p.position,p.skin)))+1.e-6f;
            if(reach<=1.e-6f)continue;
            for(std::uint32_t j=0;j<capsules.size();++j){
                auto const& c=capsules[j];auto s=p.skin;
                if(s.x<c.lo.x-reach||s.x>c.hi.x+reach||s.y<c.lo.y-reach||s.y>c.hi.y+reach||s.z<c.lo.z-reach||s.z>c.hi.z+reach)continue;
                auto d2=std::min(c.radius2,distance2(s,c));
                if(d2>1.e-9f)transfer_contacts.push_back({i,j,d2});
            }
        }
    }
    measure(start,stats_.integrate_ms);
    if(!reset_frame&&!reduced_) {
        // XPBD multipliers persist between constraint iterations within the
        // current step, not across changing skeletal targets or time steps.
        std::fill(stretch_lambda_.begin(),stretch_lambda_.end(),0.f);
        std::fill(bend_lambda_.begin(),bend_lambda_.end(),0.f);
        auto project_xpbd=[&](std::vector<Edge> const& constraints,std::vector<float>& lambdas,
                std::vector<float> const& targets,std::vector<std::vector<std::uint32_t>> const& colors,float compliance){
            const float alpha=compliance/(dt*dt);
            auto project=[&](std::size_t i)->std::size_t{
                auto const& edge=constraints[i];
                auto& a=particles_[edge.a];auto& b=particles_[edge.b];
                float const w=a.mobility+b.mobility;
                if(w<=1.e-6f)return 0;
                auto const d=sub(b.position,a.position);
                float const l=length(d),target=targets[i];
                if(l<=1.e-6f||target<=1.e-6f)return 0;
                float const dl=(-(l-target)-alpha*lambdas[i])/(w+alpha);
                lambdas[i]+=dl;
                auto const correction=mul(d,dl/l);
                a.position=sub(a.position,mul(correction,a.mobility));
                b.position=add(b.position,mul(correction,b.mobility));
                return 1;
            };
            if(!config_.colored_constraints){
                for(std::size_t i=0;i<constraints.size();++i)stats_.xpbd_projections+=project(i);
            }else for(auto const& batch:colors){
                if(config_.parallel_constraints&&batch.size()>=2048){
                    static ClothColorWorker worker;
                    std::array<std::size_t,2> count{};
                    worker.run([&](std::size_t begin,std::size_t end){
                        std::size_t local=0;
                        for(auto i=begin;i<end;++i)local+=project(batch[i]);
                        count[begin?1:0]=local;
                    },batch.size());
                    stats_.xpbd_projections+=count[0]+count[1];++stats_.parallel_batches;
                }else for(auto i:batch)stats_.xpbd_projections+=project(i);
            }
        };
        for(unsigned iteration=0;iteration<config_.iterations;++iteration) {
            start=stamp();
            if(config_.xpbd){
                project_xpbd(archetype_->edges,stretch_lambda_,stretch_targets_,archetype_->stretch_colors,config_.stretch_compliance);
                if(config_.bend_distances)project_xpbd(archetype_->bending_edges,bend_lambda_,bend_targets_,archetype_->bend_colors,config_.bend_compliance);
            }else for(auto const& edge:archetype_->edges) {
                auto& a=particles_[edge.a];
                auto& b=particles_[edge.b];
                if(a.mobility<=0&&b.mobility<=0)continue;
                auto const target=sub(b.skin,a.skin);
                auto const desired=length(target);
                if(desired<=1.e-6f)continue;
                auto const direction=sub(b.position,a.position);
                auto const actual=length(direction);
                if(actual<=1.e-6f)continue;
                const float deviation=(actual-desired)/actual;
                const float total=a.mobility+b.mobility;
                if(total<=1.e-6f)continue;
                auto correction=mul(direction,deviation*config_.stiffness);
                a.position=add(a.position,mul(correction,a.mobility/total));
                b.position=sub(b.position,mul(correction,b.mobility/total));
            }
            measure(start,stats_.project_ms);start=stamp();
            // Sparse spatial hash resolves contacts only between distant
            // source vertices, not adjacent triangles or authored close seams.
            if(config_.self_collision && config_.self_collision_budget>1 &&
               iteration+1==config_.iterations) {
                float const clearance=config_.self_collision_distance;
                float const clearance_squared = clearance * clearance;
                float const seam_distance = clearance * 1.5f;
                float const seam_distance_squared = seam_distance * seam_distance;
                std::size_t const stride=std::max(std::size_t{1},
                    (particles_.size()+config_.self_collision_budget-1)/
                     config_.self_collision_budget);
                auto cell_of=[&](Vector3 p)->ClothCell {
                    return {static_cast<int>(std::floor(p.x/clearance)),
                            static_cast<int>(std::floor(p.y/clearance)),
                            static_cast<int>(std::floor(p.z/clearance))};
                };
                std::unordered_map<ClothCell,std::vector<std::uint32_t>,
                                   ClothCellHash> grid;
                grid.reserve(particles_.size()/stride);
                for(std::size_t i=0;i<particles_.size();i+=stride) {
                    auto const& part=particles_[i];
                    if(part.region!=Region::cloth||part.mobility<=0)continue;
                    grid[cell_of(part.position)].push_back(
                        static_cast<std::uint32_t>(i));
                }
                for(std::size_t i=0;i<particles_.size();i+=stride) {
                    auto& a=particles_[i];
                    if(a.region!=Region::cloth||a.mobility<=0)continue;
                    auto cell=cell_of(a.position);
                    for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy)
                    for(int dz=-1;dz<=1;++dz) {
                        ClothCell loc{cell.x+dx,cell.y+dy,cell.z+dz};
                        auto bucket=grid.find(loc);
                        if(bucket==grid.end())continue;
                        for(auto const j:bucket->second) {
                            if(j<=i||archetype_->neighbors.count(key(
                               static_cast<std::uint32_t>(i),j)))continue;
                            auto& b=particles_[j];
                            auto const rest_delta = sub(b.rest, a.rest);
                            if (dot(rest_delta, rest_delta) < seam_distance_squared)
                                continue;
                            auto direction = sub(b.position, a.position);
                            float const distance_squared = dot(direction, direction);
                            if (distance_squared >= clearance_squared) continue;
                            float const distance = std::sqrt(distance_squared);
                            float direction_length = distance;
                            if (distance < 1.e-6f) {
                                // Coincidence removes the contact normal, but penetration
                                // still comes from the simulated positions.
                                direction = sub(b.skin, a.skin);
                                direction_length = length(direction);
                                if (direction_length < 1.e-6f) {
                                    direction = rest_delta;
                                    direction_length = length(rest_delta);
                                }
                            }
                            float const total=a.mobility+b.mobility;
                            if(total<=1.e-6f)continue;
                            auto correction = mul(direction, (clearance - distance) / direction_length);
                            a.position=sub(a.position,mul(
                                correction,a.mobility/total));
                            b.position=add(b.position,mul(
                                correction,b.mobility/total));
                            ++stats_.self_contacts;
                        }
                    }
                }
            }
            measure(start,stats_.self_contact_ms);
            auto body_start=stamp();
            for(std::size_t particle_index=0;particle_index<particles_.size();++particle_index) {
                auto& particle=particles_[particle_index];
                if(particle.mobility==0) {
                    particle.position=particle.skin;
                    continue;
                }
                auto offset=sub(particle.position,particle.skin);
                float const distance=length(offset);
                float const limit=config_.max_displacement*particle.mobility;
                if(distance>limit&&distance>1.e-6f)
                    particle.position=add(particle.skin,mul(offset,limit/distance));
                // Collide mobile cloth/hair with anatomical capsules from the
                // exact animated YCD bone palette, not the actor's static body.
                for(auto const& capsule:capsules) {
                    auto const p=particle.position;
                    if(p.x<capsule.lo.x||p.x>capsule.hi.x||p.y<capsule.lo.y||p.y>capsule.hi.y||p.z<capsule.lo.z||p.z>capsule.hi.z)continue;
                    auto const axis=capsule.axis;
                    auto delta=sub(p,capsule.start);
                    float len2=capsule.len2;
                    float along=len2>1.e-8f ?std::clamp(
                        (delta.x*axis.x+delta.y*axis.y+delta.z*axis.z)/len2,
                        0.f,1.f):0.f;
                    auto nearest=add(capsule.start,mul(axis,along));
                    auto d=sub(particle.position,nearest);
                    float dist2=d.x*d.x+d.y*d.y+d.z*d.z;
                    if(dist2>=capsule.radius2)continue;
                    // A fitted proxy may be wider than the actual RED4
                    // garment. Never expand the original skinned silhouette
                    // to a guessed capsule: preserve the source pose as the
                    // minimum admissible distance and reject only *additional*
                    // penetration caused by secondary cloth motion.
                    auto const skin_delta=sub(particle.skin,capsule.start);
                    float skin_along=len2>1.e-8f ?std::clamp(
                        (skin_delta.x*axis.x+skin_delta.y*axis.y+
                         skin_delta.z*axis.z)/len2,0.f,1.f):0.f;
                    auto const skin_nearest=add(capsule.start,mul(axis,skin_along));
                    float const authored_distance=length(
                        sub(particle.skin,skin_nearest));
                    float radius=std::min(capsule.radius,authored_distance);
                    if(dist2>=radius*radius)continue;
                    float dist=std::sqrt(dist2);
                    if(dist<1.e-6f) {
                        d=mesh.vertices[particle.vertex].normal;
                        dist=length(d);
                        if(dist<1.e-6f){d={1.f,0.f,0.f};dist=1.f;}
                    }
                    particle.position=add(nearest,mul(d,radius/dist));
                    ++stats_.body_contacts;
                    if(particle.region==Region::hair)++stats_.hair_body_contacts;
                }
                // A body-aware protective contact plane: original YDD skin
                // normals define the outward hemisphere of each animated
                // cloth/hair surface. Reject inward secondary motion so a
                // moving skeleton cannot pull the fabric through its own
                // authored surface. Full Jolt body-shape contacts are separate.
                const auto unit=contact_normals_[particle_index];
                if(unit.x!=0.f||unit.y!=0.f||unit.z!=0.f) {
                    offset=sub(particle.position,particle.skin);
                    const float normal_offset=offset.x*unit.x+
                        offset.y*unit.y+offset.z*unit.z;
                    constexpr float inward_allowance=.003f;
                    if(normal_offset< -inward_allowance)
                        particle.position=add(particle.position,mul(
                            unit,-inward_allowance-normal_offset));
                }
            }
            measure(body_start,stats_.body_contact_ms);measure(start,stats_.contact_ms);
        }
    }
    start=stamp();
    // Relative to the CURRENT skinned pose, not the bind pose. A valid
    // rigid skeletal rotation must never be rejected as a cloth inversion.
    // Restore only offending particle offsets; clear their Verlet velocity
    // so a rejected step cannot reintroduce the same unstable impulse.
    if((config_.orientation_guard||config_.xpbd)&&!reset_frame){
        auto scan=[&](){
            std::fill(invalid_particles_.begin(),invalid_particles_.end(),0);
            bool bad=false;
            auto position=[&](std::uint32_t v){
                auto i=vertex_to_particle_[v];
                return i<0?mesh.vertices[v].position:particles_[i].position;
            };
            if(config_.orientation_guard)for(std::size_t i=0;i<archetype_->faces.size();++i){
                auto const& f=archetype_->faces[i];
                auto const reference=face_reference_[i];
                auto const area2=face_area2_[i];
                if(area2<=1.e-18f)continue;
                auto candidate=cross(sub(position(f[1]),position(f[0])),sub(position(f[2]),position(f[0])));
                if(finite(candidate)&&dot(reference,candidate)>=config_.min_projected_area_ratio*area2)continue;
                bad=true;
                for(auto v:f){auto i=vertex_to_particle_[v];if(i>=0)invalid_particles_[i]=1;}
            }
            // Contact projection and orientation repair can stretch edges
            // after the last XPBD iteration. Validate the final surface.
            if(config_.xpbd)for(std::size_t i=0;i<archetype_->edges.size();++i){
                auto const& e=archetype_->edges[i];
                auto const& a=particles_[e.a];auto const& b=particles_[e.b];
                auto const ref=stretch_targets_[i];
                if(ref<=.0005f)continue;
                auto const actual=length(sub(b.position,a.position));
                if(std::isfinite(actual)&&std::abs(actual/ref-1.f)<=config_.max_relative_stretch_error)continue;
                invalid_particles_[e.a]=invalid_particles_[e.b]=1;
                ++stats_.strain_guard_hits;bad=true;
            }
            for(auto const& c:transfer_contacts){
                float actual=distance2(particles_[c.particle].position,capsules[c.capsule]);
                if(std::isfinite(actual)&&actual+1.e-8f>=c.min_distance2)continue;
                invalid_particles_[c.particle]=2;bad=true;++stats_.transfer_contact_rejections;
            }
            return bad;
        };
        bool safe=false;
        for(unsigned pass=0;pass<(config_.xpbd?16u:8u);++pass){
            if(!scan()){safe=true;break;}
            for(std::size_t i=0;i<particles_.size();++i)if(invalid_particles_[i]){
                auto& p=particles_[i];
                p.position=invalid_particles_[i]==2?p.skin:mul(add(p.position,p.skin),.5f);
                p.previous=p.position;
                ++stats_.orientation_corrections;
            }
        }
        if(!safe&&scan()){
            // Authored ribbon cards are disconnected constraint islands. A
            // difficult strand must not erase every other strand's history.
            // Restore the whole affected card, so its incident faces, stretch
            // edges and capsules all return to the valid fresh source surface.
            std::vector<unsigned char> unsafe_cards(stats_.hair_cards,0);
            bool legacy_fallback=false;
            for(std::size_t i=0;i<particles_.size();++i)if(invalid_particles_[i]){
                auto const& p=particles_[i];
                if(!p.rooted_hair||p.hair_card>=unsafe_cards.size())legacy_fallback=true;
                else unsafe_cards[p.hair_card]=1;
            }
            if(legacy_fallback){
                // Preserve the established conservative fallback for connected
                // cloth meshes and undeclared hair attachments.
                for(auto& p:particles_)p.position=p.previous=p.skin;
            }else{
                for(auto bad:unsafe_cards)stats_.hair_card_fallbacks+=bad!=0;
                for(auto& p:particles_)if(p.rooted_hair&&unsafe_cards[p.hair_card]){
                    p.position=p.previous=p.skin;
                    ++stats_.hair_reset_vertices;
                }
            }
            ++stats_.orientation_fallbacks;
            if(reduced_)reset_reduced_=true;
        }
    }
    measure(start,stats_.guard_ms);start=stamp();
    float tip_offset_squared=0.f;
    for(auto& particle:particles_) {
        mesh.vertices[particle.vertex].position=particle.position;
        auto const offset=sub(particle.position,particle.skin);
        float const offset_length=length(offset);
        stats_.max_offset=std::max(stats_.max_offset,offset_length);
        if(particle.region==Region::hair){
            stats_.hair_max_offset=std::max(stats_.hair_max_offset,offset_length);
            if(particle.rooted_hair&&particle.mobility==0.f)
                stats_.hair_root_max_error=std::max(stats_.hair_root_max_error,offset_length);
            if(particle.hair_tip){
                stats_.hair_tip_max_offset=std::max(stats_.hair_tip_max_offset,offset_length);
                tip_offset_squared+=dot(offset,offset);
                if(!reset_frame&&dt>1.e-6f)
                    stats_.hair_tip_max_relative_speed=std::max(stats_.hair_tip_max_relative_speed,
                        length(sub(offset,particle.reported_offset))/dt);
            }
            if(particle.mobility>0.f)for(auto const& capsule:capsules){
                auto const p=particle.position;
                if(p.x<capsule.lo.x||p.x>capsule.hi.x||p.y<capsule.lo.y||
                   p.y>capsule.hi.y||p.z<capsule.lo.z||p.z>capsule.hi.z)continue;
                float const admissible=std::min(capsule.radius,
                    std::sqrt(distance2(particle.skin,capsule)));
                float const actual=std::sqrt(distance2(particle.position,capsule));
                stats_.hair_max_capsule_penetration=std::max(stats_.hair_max_capsule_penetration,
                    std::max(0.f,admissible-actual));
            }
        }
        particle.reported_offset=offset;
    }
    if(stats_.hair_tip_vertices)
        stats_.hair_tip_rms_offset=std::sqrt(tip_offset_squared/float(stats_.hair_tip_vertices));
    // Rebuild normals for simulated vertices using the *deformed* triangles.
    // Retain the authored normals on rigid head, skin and accessories.
    std::fill(normal_accum_.begin(),normal_accum_.end(),Vector3{0.f,0.f,0.f});
    for(auto const& f:archetype_->faces) {
        auto const a=f[0],b=f[1],c=f[2];
        const int ia=vertex_to_particle_[a],ib=vertex_to_particle_[b],
                  ic=vertex_to_particle_[c];
        if(ia<0&&ib<0&&ic<0)continue;
        const auto p0=mesh.vertices[a].position;
        const auto p1=mesh.vertices[b].position;
        const auto p2=mesh.vertices[c].position;
        const auto norm=cross(sub(p1,p0),sub(p2,p0));
        if(ia>=0)normal_accum_[ia]=add(normal_accum_[ia],norm);
        if(ib>=0)normal_accum_[ib]=add(normal_accum_[ib],norm);
        if(ic>=0)normal_accum_[ic]=add(normal_accum_[ic],norm);
    }
    for(std::size_t i=0;i<particles_.size();++i) {
        auto const& p=particles_[i];
        const auto n=normal_accum_[i];
        const float len=length(n);
        if(len>1.e-5f&&finite(n))
            mesh.vertices[p.vertex].normal=mul(n,1.f/len);
    }
    if(config_.xpbd)for(std::size_t i=0;i<archetype_->edges.size();++i){
        auto const& e=archetype_->edges[i];
        auto const& a=particles_[e.a];auto const& b=particles_[e.b];
        float const target=stretch_targets_[i];
        if(target>.0005f)stats_.max_relative_edge_error=std::max(stats_.max_relative_edge_error,
            std::abs(length(sub(b.position,a.position))-target)/target);
    }
    measure(start,stats_.normals_ms);
    previous_dt_=dt;
    first_step_=false;
}
} // namespace northstarcpp
