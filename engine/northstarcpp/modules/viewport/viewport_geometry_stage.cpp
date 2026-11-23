#include "viewport_geometry_stage.hpp"
#include "viewport_internal.hpp"
#include <cstdlib>
#include <cstring>
namespace northstarcpp::viewport_detail {
GeometryFrameSnapshot prepare_geometry_frame(Scene const& scene,
    bool physics_active, bool editor_mode,
    std::unordered_set<std::string> const& invalid_meshes) {
    // Build dynamic visual-yaw lookup once for this submitted frame.
    // The previous per-dynamic-actor find_if(scene.components) was O(D*C),
    // which degraded crowded traffic/physics scenes. Preserve FIRST valid
    // matching record semantics even if its float is malformed.
    GeometryFrameSnapshot out{};
    auto& visual_yaw_by_id=out.visual_yaw_by_id;
    if(physics_active && scene.version==3) {
        for(auto const& component:scene.components)
            if(component.entity_id &&
               component.type=="engine.model.visual_yaw" &&
               component.version==1 &&
               component.payload.size()==sizeof(float))
                visual_yaw_by_id.try_emplace(component.entity_id,&component);
    }
    auto& character_entities=out.character_entities;
    if(editor_mode) for(auto const& c:scene.components)
        if(c.type==player_character::pawn_type && c.entity_id)
            character_entities.insert(c.entity_id);
    // A visualized Pawn must not render a solid placeholder capsule on top of
    // its own SkeletalMesh. Its collider is drawn separately by the collision
    // debug overlay, and its child visual owns the render/picking triangles.
    auto& visualized_pawns=out.visualized_pawns;
    if(editor_mode && !character_entities.empty()) {
        std::unordered_map<std::uint64_t,std::uint64_t> parents;
        parents.reserve(scene.objects.size());
        for(auto const& object:scene.objects)
            parents.emplace(object.node.id,object.node.parent);
        for(auto const& object:scene.objects) {
            if(!object.node.visible || object.node.asset.empty() ||
               invalid_meshes.count(object.node.asset))continue;
            auto parent=object.node.parent;
            for(std::size_t depth=0;parent && depth<scene.objects.size();++depth) {
                if(character_entities.count(parent)) {
                    visualized_pawns.insert(parent);
                    break;
                }
                auto it=parents.find(parent);
                if(it==parents.end() || it->second==parent)break;
                parent=it->second;
            }
        }
    }

    return out;
}
NorthStarRenderCube prepare_actor_transform(Scene const& scene,std::size_t index,
    PhysicsScene const* physics,
    std::unordered_map<std::uint64_t,SceneComponentBlob const*> const& visual_yaw_by_id,
    FirstPersonVisual const* view,CameraPose const* camera_pose)
{
    auto const& object=scene.objects[index];
    Vector3 position=object.position;
    const bool camera_aligned_arms=view && camera_pose && !view->full_body;
    if(camera_aligned_arms) {
        auto const yaw=camera_pose->yaw,pitch=camera_pose->pitch;
        auto const d=view->forward;
        // The camera is a separate scene/rig entity. Only the submitted
        // mesh transform follows its view; the actor remains at its Pawn.
        position={
            camera_pose->position.x+std::sin(yaw)*std::cos(pitch)*d,
            camera_pose->position.y-view->drop+std::sin(pitch)*d,
            camera_pose->position.z+std::cos(yaw)*std::cos(pitch)*d
        };
    }
    NorthStarRenderCube cube{position.x, position.y, position.z, object.size, object.color,
        {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f}};
    // V3 static bodies use the authored Euler transform below. Querying
    // Jolt orientation for every unmoving city prop and then immediately
    // overwriting it was a hot-path provider roundtrip per object/frame.
    if (physics && (scene.version!=3 || object.mass>0.f)) {
        auto const rotation = physics->orientation(index);
        for (unsigned axis = 0; axis < 3; ++axis)
            for (unsigned component = 0; component < 3; ++component)
                cube.rotation[axis * 3 + component] = rotation.elements[axis][component];
    }
    if (scene.version == 3) {
        // Dynamic bodies may carry a temporary mesh-only facing yaw.
        // Physics retains the Jolt capsule transform (no teleport/rotate).
        if(physics && object.mass>0.f) {
            const auto override=visual_yaw_by_id.find(object.node.id);
            if(override!=visual_yaw_by_id.end()) {
                float yaw=0.f;
                std::memcpy(&yaw,override->second->payload.data(),sizeof(yaw));
                if(std::isfinite(yaw) && std::abs(yaw)<=6.284f) {
                    auto const sn=std::sin(yaw),cs=std::cos(yaw);
                    const float basis[9]{
                        cs,0.f,sn, 0.f,1.f,0.f, -sn,0.f,cs};
                    std::copy(std::begin(basis),std::end(basis),
                              std::begin(cube.rotation));
                }
            }
        }
        // Static authored transforms use Euler XYZ. Dynamic bodies retain
        // their provider-authoritative physics orientation.
        if ((!physics || object.mass == 0.f) &&
            (object.node.rotation.x!=0.f ||
             object.node.rotation.y!=0.f ||
             object.node.rotation.z!=0.f)) {
            constexpr float radians = 0.01745329251994329577f;
            float const x = object.node.rotation.x * radians;
            float const y = object.node.rotation.y * radians;
            float const z = object.node.rotation.z * radians;
            float const sx = std::sin(x), cx = std::cos(x);
            float const sy = std::sin(y), cy = std::cos(y);
            float const sz = std::sin(z), cz = std::cos(z);
            float const basis[9] = {
                cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx,
                sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx,
                -sy, cy * sx, cy * cx
            };
            std::copy(std::begin(basis), std::end(basis),
                      std::begin(cube.rotation));
        }
        if(camera_aligned_arms) {
            // Same authored mesh and skeletal animation; only view-space
            // orientation changes. No second arms asset is loaded.
            auto const yaw=camera_pose->yaw;
            auto const pitch=view->arm_pitch*0.01745329251994329577f
                -camera_pose->pitch;
            float const sx=std::sin(pitch),cx=std::cos(pitch);
            float const sy=std::sin(yaw),cy=std::cos(yaw);
            float const basis[9]={
                cy, sy*sx, sy*cx,
                0.f, cx, -sx,
                -sy, cy*sx, cy*cx
            };
            std::copy(std::begin(basis),std::end(basis),
                      std::begin(cube.rotation));
        }
        float const scale[3] = {object.node.scale.x, object.node.scale.y,
                                object.node.scale.z};
        for (unsigned row = 0; row != 3; ++row)
            for (unsigned column = 0; column != 3; ++column)
                cube.rotation[row * 3 + column] *= scale[column];
    }
    return cube;
}

} // namespace northstarcpp::viewport_detail

namespace northstarcpp {

bool Viewport::State::try_stage_rigid_section(std::string const& resource_path,
    MeshAsset const& mesh,std::string const& material,std::size_t begin,std::size_t count,
    std::uint64_t entity_id,NorthStarRenderCube const& cube,Vector3 position,float size)
{
    if(rigid_api && !material.empty() &&
       mesh.indices.size()<=NORTHSTARCPP_RIGID_MAX_MESH_INDICES &&
       mesh.vertices.size()<=NORTHSTARCPP_RIGID_MAX_MESH_VERTICES &&
       !rejected_rigid_meshes.count(resource_path)) {
        auto mat=cached_materials.find(material);
        if(mat!=cached_materials.end()) {
            auto const& pbr=mat->second;
            // The deferred opaque shader samples albedo RGB
            // only (material_hlsl.hpp). For blend_mode == 0 the
            // source texture alpha is not a coverage mask, so
            // scanning every texel and rejecting GPU residency
            // changed no pixels but forced expensive CPU triangle
            // expansion on otherwise opaque city materials.
            // Never send masked (1), translucent (2) or custom
            // shader material to the indexed opaque pipeline.
            auto [eligibility,firstCheck]=
                rigid_opaque_materials.try_emplace(material,false);
            if(firstCheck) {
                const bool opaque=pbr.blend_mode==0 &&
                    pbr.base_color[3]>=.999f &&
                    pbr.opacity>=.999f;
                bool require_opaque_texels=false;
                if(auto const* flag=std::getenv(
                    "NORTHSTARCPP_RIGID_REQUIRE_OPAQUE_TEXELS"))
                    require_opaque_texels=flag[0]=='1';
                bool accepted=opaque;
                const auto& albedo=pbr.textures[0];
                if(accepted && require_opaque_texels &&
                   !albedo.rgba8.empty()) {
                    accepted=albedo.rgba8.size()%4==0;
                    for(std::size_t pixel=3;accepted &&
                        pixel<albedo.rgba8.size();pixel+=4)
                        accepted=albedo.rgba8[pixel]==255;
                } else if(accepted && require_opaque_texels &&
                          (albedo.width||albedo.height))
                    accepted=false;
                eligibility->second=accepted;
            }
            if(eligibility->second && pbr.blend_mode==0 &&
               pbr.base_color[3]>=.999f && pbr.opacity>=.999f &&
               pbr.graph_shader_defines.empty() &&
               pbr.vertex_shader_asset.empty() &&
               pbr.fragment_shader_asset.empty() &&
               pbr.gbuffer_shader_asset.empty() &&
               pbr.vertex_hlsl_asset.empty() &&
               pbr.fragment_hlsl_asset.empty() &&
               pbr.gbuffer_hlsl_asset.empty()) {
                auto const mesh_key=std::uint64_t(
                    std::hash<std::string>{}(resource_path))|1ull;
                bool uploaded=uploaded_rigid_meshes.count(resource_path)>0;
                if(!uploaded) {
                    try {
                        auto& src=rigid_upload_vertices;
                        src.clear();
                        src.reserve(mesh.vertices.size());
                        for(auto const& vertex:mesh.vertices)
                            src.push_back({vertex.position.x,
                                vertex.position.y,vertex.position.z,
                                vertex.normal.x,vertex.normal.y,
                                vertex.normal.z,vertex.u,vertex.v});
                        NorthStarRigidMesh gpu{
                            mesh_key,src.data(),
                            static_cast<std::uint32_t>(src.size()),
                            mesh.indices.data(),
                            static_cast<std::uint32_t>(mesh.indices.size())};
                        uploaded=rigid_api->upload_mesh(
                            renderer,&gpu)!=0;
                        if(uploaded)uploaded_rigid_meshes.insert(resource_path);
                    }catch(std::exception const& e) {
                        warn_asset("GPU rigid mesh",resource_path,e);
                    }
                    if(!uploaded) {
                        rejected_rigid_meshes.insert(resource_path);
                        northstarcpp::diagnostics::console::logf(
                            "[WARN] [engine.render] Rigid GPU upload rejected %s;"
                            " retaining full-detail CPU renderer\n",
                            resource_path.c_str());
                    }
                }
                if(uploaded) {
                    NorthStarRigidInstance instance{};
                    instance.mesh_key=mesh_key;
                    instance.entity_id=entity_id;
                    instance.first_index=static_cast<std::uint32_t>(begin);
                    instance.index_count=static_cast<std::uint32_t>(count);
                    instance.world[15]=1.f;
                    for(unsigned row=0;row<3;++row)
                        for(unsigned col=0;col<3;++col)
                            instance.world[col*4+row]=
                                cube.rotation[row*3+col]*size;
                    instance.world[12]=position.x;
                    instance.world[13]=position.y;
                    instance.world[14]=position.z;
                    instance.material=viewport_detail::material_batch(pbr);
                    rigid_draw_scratch.push_back(instance);
                    rigid_material_sources.push_back(&pbr);
                    // Source UVs/normals and indices are read by
                    // shader directly from the resident mesh.
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace northstarcpp
