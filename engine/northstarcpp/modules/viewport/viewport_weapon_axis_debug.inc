// Debug-only 3D basis markers. This file is included inside viewport_draw()
// after world meshes are prepared, never in gameplay or physics.
// Opt in with NORTHSTARCPP_DEBUG_WEAPON_AXES=1; disabled costs one env lookup.
// Red=X, green=Y, blue=Z; pale wrist axes, bright weapon axes;
// white=muzzle origin, gold=camera sight ray, cyan=barrel axis.
//
// Dots use the existing provider-neutral cube stream rather than allocating
// debug ECS entities, introducing a physics collider, or choosing D3D12-only API.
if(auto const* debug_axes=std::getenv("NORTHSTARCPP_DEBUG_WEAPON_AXES");
   debug_axes && debug_axes[0]=='1' && camera_pose) {
    auto marker=[&](math::float3 const& p,std::uint32_t color,
                    float radius=.012f) {
        if(cubes.size()>=max_scene_objects)return;
        NorthStarRenderCube dot{};
        dot.x=p.x;dot.y=p.y-radius*.5f;dot.z=p.z;
        dot.size=radius;dot.rgb=color;
        dot.rotation[0]=dot.rotation[4]=dot.rotation[8]=1.f;
        cubes.push_back(dot);
    };
    auto draw_basis=[&](math::float4x4 const& basis,bool wrist) {
        static constexpr std::uint32_t vibrant[3]{
            0xff4b4b,0x42d86a,0x458cff};
        static constexpr std::uint32_t soft[3]{
            0x8c3939,0x287644,0x315c8f};
        auto const length=wrist?.10f:.24f;
        for(int axis=0;axis<3;++axis)
            for(int step=0;step<=8;++step) {
                math::float3 pos{};
                if(axis==0)pos.x=length*step/8.f;
                if(axis==1)pos.y=length*step/8.f;
                if(axis==2)pos.z=length*step/8.f;
                marker(basis.transform_position(pos),
                       wrist?soft[axis]:vibrant[axis],
                       wrist?.009f:.013f);
            }
    };
    unsigned displayed=0;
    for(auto const& [child,attachment]:skeletal_frame.attachments) {
        if(displayed>=2)break;
        auto const* weapon=skeletal_frame.scene_object(scene,child);
        if(!weapon || !weapon->node.visible || weapon->node.asset.find("weapon/")==std::string::npos)
            continue;
        auto const transform=skeletal_frame.attachment_transform(
            attachment,camera_pose);
        if(!transform)continue;
        ++displayed;
        viewport_detail::BoneAttachment bare_socket=attachment;
        bare_socket.rotation={0.f,0.f,0.f};
        bare_socket.offset={0.f,0.f,0.f};
        bare_socket.camera_forward=false;
        if(auto source=skeletal_frame.attachment_transform(
               bare_socket,camera_pose))
            draw_basis(*source,true);
        draw_basis(*transform,false);
        // The currently authored pistol has +Z barrel, which must agree with
        // the asset's sockets.muzzle.forwardAxis and the ballistic resolver.
        // These two source-measured positions are not camera approximations.
        if(weapon->node.asset.find("weapon/pistol/")!=std::string::npos) {
            math::float3 const muzzle_local{0.f,.0738f,.238f};
            auto const muzzle=transform->transform_position(muzzle_local);
            marker(muzzle,0xffffff,.032f);
            for(int k=1;k<=16;++k)
                marker(transform->transform_position({
                    muzzle_local.x,muzzle_local.y,
                    muzzle_local.z+.035f*k}),
                    0x3fd9f2,.014f);
        }
    }
    // Last EXACT authoritative shot ray, from real muzzle to physics hit.
    // Pink dots represent shotRay rather than a camera-origin approximation.
    // WeaponEffects retains this for 0.30 s only when a tracer is emitted.
    if(weapon_fx)
        if(auto const ray=weapon_fx->debug_last_ray()) {
            auto const& [from,to]=*ray;
            for(int i=0;i<=64;++i) {
                const float t=float(i)/64.f;
                marker({from.x+(to.x-from.x)*t,
                        from.y+(to.y-from.y)*t,
                        from.z+(to.z-from.z)*t},
                       0xe94fd5,.014f);
            }
        }
    // Fixed camera sight axis, independent of weapon/world socket.
    if(displayed>0) {
        auto const sy=std::sin(camera_pose->yaw),cy=std::cos(camera_pose->yaw);
        auto const sp=std::sin(camera_pose->pitch),cp=std::cos(camera_pose->pitch);
        for(int i=2;i<=24;++i) {
            float const d=.04f*i;
            marker({camera_pose->position.x+sy*cp*d,
                    camera_pose->position.y+sp*d,
                    camera_pose->position.z+cy*cp*d},
                   0xffd85a,.010f);
        }
    }
}
