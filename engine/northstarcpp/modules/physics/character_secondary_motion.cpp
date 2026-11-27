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
    if(prefix(name,"jacket")||prefix(name,"coat")||prefix(name,"shirt")||
       prefix(name,"outfit")||prefix(name,"skirt")||prefix(name,"dress")||
       prefix(name,"cape")||prefix(name,"scarf")||prefix(name,"sleeve")||
       prefix(name,"vest")||prefix(name,"pants")||prefix(name,"hood")||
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
void validate(CharacterSecondaryMotionConfig const& c) {
    if(!std::isfinite(c.gravity)||c.gravity<0||c.gravity>30 ||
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
       c.self_collision_budget>40000)
        throw std::invalid_argument("Unsafe secondary-motion physics settings");
}
} // namespace

std::vector<CharacterBodyCapsule> character_animated_body_capsules(
    Skeleton const& skeleton,
    std::vector<math::float4x4> const& mesh_skin_palette,
    math::float4x4 const& mesh_to_skeleton) {
    std::vector<CharacterBodyCapsule> output;
    if(mesh_skin_palette.size()!=skeleton.joints.size() ||
       skeleton.inverse_bind.size()!=skeleton.joints.size())return output;
    math::float4x4 skeleton_to_mesh;
    if(!skeleton_to_mesh.try_invert(mesh_to_skeleton))return output;
    auto joint_point=[&](std::string_view name)->std::optional<Vector3> {
        auto const i=skeleton.joint_index(name);
        if(i>=skeleton.joints.size())return std::nullopt;
        math::float4x4 bind_global;
        if(!bind_global.try_invert(skeleton.inverse_bind[i]))return std::nullopt;
        auto const rest_skel=bind_global.transform_position({0,0,0});
        auto const rest_mesh=skeleton_to_mesh.transform_position(rest_skel);
        auto const posed=mesh_skin_palette[i].transform_position(rest_mesh);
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
    return output;
}

bool character_secondary_motion_candidate(MeshAsset const& mesh) noexcept {
    for(auto const& section:mesh.sections)
        if(section_type(section.name)!=SoftRegion::none)return true;
    return false;
}
void CharacterSecondaryMotion::set_config(CharacterSecondaryMotionConfig const& cfg) {
    validate(cfg);
    config_=cfg;
}
void CharacterSecondaryMotion::reset() noexcept {
    particles_.clear();edges_.clear();
    neighboring_vertices_.clear();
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
    std::unordered_set<std::uint64_t> unique;
    unique.reserve(std::min(mesh.indices.size(),std::size_t(400000)));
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
        if(hi-lo<.002f)continue;
        for(std::size_t i=section.first_index;
            i<section.first_index+section.index_count;++i) {
            auto const v=mesh.indices[i];
            if(vertex_to_particle_[v]>=0)continue;
            auto const y=mesh.vertices[v].position.y;
            const float height=(y-lo)/(hi-lo);
            // Top seam/scalp roots follow the native YCD pose precisely.
            // Lower hair tips / garment hems are the free particles.
            const float lower=type==SoftRegion::hair?.40f:.33f;
            const float upper=type==SoftRegion::hair?.88f:.90f;
            float mobility=std::clamp((upper-height)/(upper-lower),0.f,1.f);
            if(mobility<.12f)mobility=0.f;
            auto const index=static_cast<std::int32_t>(particles_.size());
            vertex_to_particle_[v]=index;
            particles_.push_back({v,
                type==SoftRegion::hair?Region::hair:Region::cloth,
                mesh.vertices[v].position,mesh.vertices[v].position,
                mesh.vertices[v].position,mesh.vertices[v].position,mobility});
            if(mobility==0)++stats_.anchored;
            if(type==SoftRegion::hair)++stats_.hair_vertices;
            else ++stats_.cloth_vertices;
        }
    }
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
                    edges_.push_back({static_cast<std::uint32_t>(first),
                                      static_cast<std::uint32_t>(second)});
                    neighboring_vertices_.insert(canonical);
                }
            }
        }
    }
    normal_accum_.resize(particles_.size());
    stats_.vertices=particles_.size();
    stats_.edges=edges_.size();
}
void CharacterSecondaryMotion::step(
    MeshAsset& mesh,float dt,Vector3 const& world_motion,
    std::vector<CharacterBodyCapsule> const& animated_body) {
    if(particles_.empty())return;
    if(!std::isfinite(dt)||dt<0||!finite(world_motion))
        throw std::invalid_argument("Invalid character secondary-motion time/movement");
    if(mesh.vertices.size()!=vertex_to_particle_.size())
        throw std::invalid_argument("Secondary-motion source topology changed");
    for(auto const& capsule:animated_body)
        if(!finite(capsule.start)||!finite(capsule.end)||
           !std::isfinite(capsule.radius)||capsule.radius<=0.f||
           capsule.radius>.5f)
            throw std::invalid_argument("Invalid animated cloth body capsule");
    // Avoid exploding simulations on loading pauses, camera cuts or teleports.
    const bool reset_frame=first_step_||dt>.12f||length(world_motion)>1.2f;
    dt=std::clamp(dt,0.f,1.f/30.f);
    elapsed_+=dt;
    stats_.max_offset=0.f;
    stats_.body_contacts=0;
    stats_.self_contacts=0;
    for(auto& particle:particles_) {
        const Vector3 next_skin=mesh.vertices[particle.vertex].position;
        if(!finite(next_skin))
            throw std::invalid_argument("Non-finite YCD skin vertex");
        // Every NPC garment/hair particle MUST inherit the current YCD pose
        // before solving its small secondary displacement. Previously the
        // solver retained last-frame world/model-space positions when the
        // skeleton moved, leaving cloth behind by up to the full displacement
        // envelope and causing body/garment interpenetration.
        const auto pose_delta=sub(next_skin,particle.skin);
        particle.skin=next_skin;
        if(reset_frame ||particle.mobility==0) {
            particle.position=particle.previous=particle.skin;
            continue;
        }
        particle.position=add(particle.position,pose_delta);
        particle.previous=add(particle.previous,pose_delta);
        auto const displacement=sub(particle.position,particle.previous);
        particle.previous=particle.position;
        const float mobility=particle.mobility;
        const float wind=std::sin(elapsed_*1.71f+particle.vertex*.017f)*
                         config_.wind*mobility;
        const Vector3 acceleration{wind,-config_.gravity*mobility,
                                   wind*.44f};
        particle.position=add(particle.position,
            add(mul(displacement,std::pow(config_.damping,dt*60.f)),
                mul(acceleration,dt*dt)));
        // World velocity affects free hair/cloth without breaking the base
        // character transform, and never accumulates across teleports.
        particle.position=sub(particle.position,
             mul(world_motion,.11f*mobility));
        particle.position=add(particle.position,
             mul(sub(particle.skin,particle.position),
                 config_.follow*(1.f-mobility*.46f)));
    }
    if(!reset_frame) {
        for(unsigned iteration=0;iteration<config_.iterations;++iteration) {
            for(auto const& edge:edges_) {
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
                            if(j<=i||neighboring_vertices_.count(key(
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
            for(auto& particle:particles_) {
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
                if(config_.body_collision)for(auto const& capsule:animated_body) {
                    auto axis=sub(capsule.end,capsule.start);
                    auto delta=sub(particle.position,capsule.start);
                    float len2=axis.x*axis.x+axis.y*axis.y+axis.z*axis.z;
                    float along=len2>1.e-8f ?std::clamp(
                        (delta.x*axis.x+delta.y*axis.y+delta.z*axis.z)/len2,
                        0.f,1.f):0.f;
                    auto nearest=add(capsule.start,mul(axis,along));
                    auto d=sub(particle.position,nearest);
                    float dist2=d.x*d.x+d.y*d.y+d.z*d.z;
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
                    float radius=std::min(capsule.radius+
                        config_.body_contact_margin,authored_distance);
                    if(dist2>=radius*radius)continue;
                    float dist=std::sqrt(dist2);
                    if(dist<1.e-6f) {
                        d=mesh.vertices[particle.vertex].normal;
                        dist=length(d);
                        if(dist<1.e-6f){d={1.f,0.f,0.f};dist=1.f;}
                    }
                    particle.position=add(nearest,mul(d,radius/dist));
                    ++stats_.body_contacts;
                }
                // A body-aware protective contact plane: original YDD skin
                // normals define the outward hemisphere of each animated
                // cloth/hair surface. Reject inward secondary motion so a
                // moving skeleton cannot pull the fabric through its own
                // authored surface. Full Jolt body-shape contacts are separate.
                const auto normal=mesh.vertices[particle.vertex].normal;
                const float nlen=length(normal);
                if(nlen>1.e-4f&&finite(normal)) {
                    const auto unit=mul(normal,1.f/nlen);
                    offset=sub(particle.position,particle.skin);
                    const float normal_offset=offset.x*unit.x+
                        offset.y*unit.y+offset.z*unit.z;
                    constexpr float inward_allowance=.003f;
                    if(normal_offset< -inward_allowance)
                        particle.position=add(particle.position,mul(
                            unit,-inward_allowance-normal_offset));
                }
            }
        }
    }
    for(auto const& particle:particles_) {
        mesh.vertices[particle.vertex].position=particle.position;
        stats_.max_offset=std::max(stats_.max_offset,
             length(sub(particle.position,particle.skin)));
    }
    // Rebuild normals for simulated vertices using the *deformed* triangles.
    // Retain the authored normals on rigid head, skin and accessories.
    std::fill(normal_accum_.begin(),normal_accum_.end(),Vector3{});
    for(std::size_t t=0;t+2<mesh.indices.size();t+=3) {
        auto const a=mesh.indices[t],b=mesh.indices[t+1],c=mesh.indices[t+2];
        if(a>=vertex_to_particle_.size()||b>=vertex_to_particle_.size()||
           c>=vertex_to_particle_.size())continue;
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
    first_step_=false;
}
} // namespace northstarcpp
