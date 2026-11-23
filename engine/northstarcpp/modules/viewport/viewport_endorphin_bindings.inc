// Asset-independent required humanoid bone selection.
static std::vector<endorphin::BodyBinding> endorphin_humanoid(
    Skeleton const& skeleton) {
    using B=endorphin::BodyBinding;
    std::vector<B> rig{
        {"root",UINT32_MAX,.12f,.10f,5.f},
        {"spinea",0,.15f,.13f,9.f},
        {"spinec",1,.16f,.13f,9.f},
        {"spined",2,.16f,.12f,8.f},
        {"heada",3,.105f,.09f,4.f},
        {"l_shoulder",3,.085f,.14f,2.6f},
        {"l_elbow",5,.07f,.13f,1.6f},
        {"r_shoulder",3,.085f,.14f,2.6f},
        {"r_elbow",7,.07f,.13f,1.6f},
        {"pelvis",0,.16f,.14f,11.f},
        {"l_upper_leg",9,.11f,.21f,6.f},
        {"l_knee",10,.09f,.19f,3.3f},
        {"l_ankle",11,.065f,.08f,1.f},
        {"r_upper_leg",9,.11f,.21f,6.f},
        {"r_knee",13,.09f,.19f,3.3f},
        {"r_ankle",14,.065f,.08f,1.f}
    };
    for(std::size_t i=0;i<rig.size();++i) {
        auto node=skeleton.joint_index(rig[i].joint);
        if(node>=skeleton.joints.size())return {};
        if(i) {
            auto const parent=skeleton.joint_index(rig[rig[i].parent].joint);
            bool valid=false;
            for(std::size_t depth=0;depth<skeleton.joints.size();++depth) {
                if(node==parent){valid=true;break;}
                auto const up=skeleton.joints[node].parent;
                if(up<0)break;
                node=static_cast<std::size_t>(up);
            }
            if(!valid)return {};
        }
    }
    return rig;
}
