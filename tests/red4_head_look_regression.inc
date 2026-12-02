void check_red4_head_look_direction() {
    Skeleton rig;
    rig.joints={{"root",-1,{}},{"neck",0,{}},{"head",1,{}},
                {"LeftEye",2,{}},{"RightEye",2,{}}};
    for(auto& j:rig.joints)j.bind.rotation.identity();
    rig.joints[3].bind.position={-.03f,.05f,-.09f};
    rig.joints[4].bind.position={ .03f,.05f,-.09f};
    math::float4x4 id;id.identity();
    rig.inverse_bind.assign(5,id);
    rig.humanoid.neck=1;rig.humanoid.head=2;
    auto const world=math::create_rotation_y(3.14159265358979f);
    Scene scene;scene.objects.resize(1);scene.objects[0].node.id=17;
    SkeletalSceneFrame frame;
    std::unique_ptr<DistributedLookAt> look;
    std::vector<std::string> cache;
    auto aim=[&](char const* target) {
        scene.components={{17,"engine.model.look_direction",1,target}};
        frame.prepare(scene);
        SkeletonPose pose(rig);
        for(int step=0;step<90;++step) {
            pose=SkeletonPose(rig);
            apply_distributed_lookat(frame,17,rig,pose,world,1.f/60.f,look,cache);
        }
        auto const& mats=pose.joints_world();
        auto const h=mats[2].transform_position({0,0,0});
        auto const e=(mats[3].transform_position({0,0,0})+
                      mats[4].transform_position({0,0,0}))*.5f;
        return world.transform_direction(e-h);
    };
    auto forward=aim("0 0 1 1");
    auto right=aim(".8 0 1 1");
    auto left=aim("-.8 0 1 1");
    auto up=aim("0 .65 1 1");
    auto down=aim("0 -.65 1 1");
    REQUIRE(forward.z>0.f);
    REQUIRE(right.x>forward.x+.02f && left.x<forward.x-.02f);
    REQUIRE(up.y>forward.y+.02f && down.y<forward.y-.02f);
}

void check_cp77_female_head_look(std::filesystem::path const& root) {
    AssetStore store;
    store.mount_shared_assets(root);
    auto model=load_native_model_resource(store,
        "characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd");
    REQUIRE(model.skeleton.has_value());
    auto const& rig=*model.skeleton;
    auto const head=rig.joint_index("Head");
    auto const left=rig.joint_index("LeftEye");
    auto const right=rig.joint_index("RightEye");
    REQUIRE(head<rig.joints.size() && left<rig.joints.size() && right<rig.joints.size());
    math::float4x4 world=math::create_rotation_y(3.14159265358979f);
    Scene scene;
    scene.objects.resize(1);
    scene.objects[0].node.id=99;
    SkeletalSceneFrame frame;
    std::unique_ptr<DistributedLookAt> look;
    std::vector<std::string> cache;
    auto eyes=[&](SkeletonPose const& pose) {
        auto const& mats=pose.joints_world();
        auto const head_p=mats[head].transform_position({0,0,0});
        auto const eye_p=(mats[left].transform_position({0,0,0})+
                          mats[right].transform_position({0,0,0}))*.5f;
        return world.transform_direction(eye_p-head_p);
    };
    auto const neutral=eyes(SkeletonPose(rig));
    REQUIRE(neutral.z>.04f && "RED4 bind-pose forward must match -Z in rig");
    auto aim=[&](char const* target) {
        scene.components={{99,"engine.model.look_direction",1,target}};
        frame.prepare(scene);
        SkeletonPose pose(rig);
        for(int step=0;step<100;++step) {
            pose=SkeletonPose(rig);
            apply_distributed_lookat(frame,99,rig,pose,world,1.f/60.f,
                                    look,cache,{0,0,1});
        }
        return eyes(pose);
    };
    auto front=aim("0 0 1 1");
    auto r=aim(".8 0 1 1");
    auto l=aim("-.8 0 1 1");
    auto u=aim("0 .65 1 1");
    auto d=aim("0 -.65 1 1");
    REQUIRE(r.x>front.x+.015f && l.x<front.x-.015f);
    REQUIRE(u.y>front.y+.015f && d.y<front.y-.015f);
    std::printf("RED4 female head eyes PASS right=%.3f left=%.3f up=%.3f down=%.3f\n",
        r.x,l.x,u.y,d.y);
}
