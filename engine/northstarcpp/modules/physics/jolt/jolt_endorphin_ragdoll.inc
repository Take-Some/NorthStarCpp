// Optional Jolt native constrained ragdolls. Included inside the Jolt
// provider's private namespace; all calls occur at the simulation-thread
// barrier, never from animation evaluation or V8 render callbacks.
static j::RVec3 body_world(NorthStarRagdollPart const& p) {
    return {p.position[0],p.position[1],p.position[2]};
}
static j::Quat body_rotation(NorthStarRagdollPart const& p) {
    return j::Quat(p.rotation[0],p.rotation[1],
                   p.rotation[2],p.rotation[3]).Normalized();
}
int create_endorphin_ragdoll(void* context,std::uint64_t actor,
    NorthStarRagdollPart const* parts,std::uint32_t count) {
    return guarded([&] {
        if(!context ||!actor||!parts ||count<2 ||
           count>NORTHSTARCPP_RAGDOLL_MAX_PARTS)
            throw std::invalid_argument("Invalid ragdoll create request");
        auto& world=*static_cast<World*>(context);
        if(world.ragdolls.count(actor))
            throw std::invalid_argument("Ragdoll actor already active");
        auto settings=j::Ref<j::RagdollSettings>(new j::RagdollSettings());
        settings->mSkeleton=new j::Skeleton();
        settings->mParts.reserve(count);
        for(std::uint32_t index=0;index<count;++index) {
            auto const& data=parts[index];
            for(float n:{data.position[0],data.position[1],data.position[2],
                data.rotation[0],data.rotation[1],data.rotation[2],data.rotation[3],
                data.radius,data.half_length,data.mass})
                if(!std::isfinite(n))
                    throw std::invalid_argument("Nonfinite ragdoll body");
            const float quaternion_length=
                data.rotation[0]*data.rotation[0]+
                data.rotation[1]*data.rotation[1]+
                data.rotation[2]*data.rotation[2]+
                data.rotation[3]*data.rotation[3];
            if(quaternion_length<.75f ||quaternion_length>1.25f ||
               data.radius<.035f || data.radius>.50f ||
               data.half_length<.005f ||data.half_length>.9f ||
               data.mass<.1f ||data.mass>80.f ||
               (index==0?data.parent_index!=UINT32_MAX:
                data.parent_index>=index))
                throw std::invalid_argument("Invalid ragdoll skeleton topology");
            auto const name="joint_"+std::to_string(index);
            settings->mSkeleton->AddJoint(name,
                index==0?-1:static_cast<int>(data.parent_index));
            j::RagdollSettings::Part part;
            part.mPosition=body_world(data);
            part.mRotation=body_rotation(data);
            part.mMotionType=j::EMotionType::Dynamic;
            part.mObjectLayer=layers::dynamic_body;
            part.SetShape(new j::CapsuleShape(data.half_length,data.radius));
            part.mFriction=.85f;
            part.mLinearDamping=.08f;
            part.mAngularDamping=.14f;
            part.mOverrideMassProperties=j::EOverrideMassProperties::CalculateInertia;
            part.mMassPropertiesOverride.mMass=data.mass;
            if(index) {
                auto const& parent=parts[data.parent_index];
                j::Ref<j::SwingTwistConstraintSettings> joint=
                    new j::SwingTwistConstraintSettings();
                joint->mSpace=j::EConstraintSpace::WorldSpace;
                auto const anchor=(body_world(parent)+body_world(data))*.5f;
                joint->mPosition1=anchor;
                joint->mPosition2=anchor;
                joint->mNormalHalfConeAngle=.6f;
                joint->mPlaneHalfConeAngle=.6f;
                joint->mTwistMinAngle=-.45f;
                joint->mTwistMaxAngle=.45f;
                part.mToParent=joint;
            }
            settings->mParts.push_back(std::move(part));
        }
        settings->DisableParentChildCollisions();
        settings->CalculateConstraintPriorities();
        j::Ref<j::Ragdoll> ragdoll=
            settings->CreateRagdoll(world.next_ragdoll_group++,actor,&world.physics);
        if(!ragdoll)
            throw std::runtime_error("Jolt ragdoll body budget exhausted");
        ragdoll->AddToPhysicsSystem(j::EActivation::Activate);
        world.ragdolls.emplace(actor,std::move(ragdoll));
    });
}
int destroy_endorphin_ragdoll(void* context,std::uint64_t actor) {
    return guarded([&] {
        if(!context)throw std::invalid_argument("Null ragdoll world");
        auto& world=*static_cast<World*>(context);
        auto it=world.ragdolls.find(actor);
        if(it==world.ragdolls.end())
            throw std::invalid_argument("Unknown ragdoll");
        it->second->RemoveFromPhysicsSystem();
        world.recovering_ragdolls.erase(actor);
        world.ragdolls.erase(it);
    });
}
int read_endorphin_ragdoll(void const* context,std::uint64_t actor,
    NorthStarRagdollPartPose* output,std::uint32_t capacity) {
    return guarded([&] {
        if(!context ||!output)
            throw std::invalid_argument("Invalid ragdoll output");
        auto const& world=*static_cast<World const*>(context);
        auto it=world.ragdolls.find(actor);
        if(it==world.ragdolls.end() ||capacity<it->second->GetBodyCount())
            throw std::invalid_argument("Missing ragdoll or short output");
        auto const& iface=world.physics.GetBodyInterface();
        for(std::size_t i=0;i<it->second->GetBodyCount();++i) {
            auto const id=it->second->GetBodyID(static_cast<int>(i));
            auto const position=iface.GetPosition(id);
            auto const rotation=iface.GetRotation(id);
            auto const velocity=iface.GetLinearVelocity(id);
            auto& pose=output[i];
            pose={{static_cast<float>(position.GetX()),
                static_cast<float>(position.GetY()),
                static_cast<float>(position.GetZ())},
                {rotation.GetX(),rotation.GetY(),rotation.GetZ(),rotation.GetW()},
                {velocity.GetX(),velocity.GetY(),velocity.GetZ()}};
        }
    });
}
int impulse_endorphin_ragdoll(void* context,std::uint64_t actor,
    float const* impulse) {
    return guarded([&] {
        if(!context ||!impulse)
            throw std::invalid_argument("Invalid ragdoll impulse");
        auto& world=*static_cast<World*>(context);
        auto it=world.ragdolls.find(actor);
        if(it==world.ragdolls.end())
            throw std::invalid_argument("Unknown ragdoll actor");
        for(int n=0;n<3;++n)
            if(!std::isfinite(impulse[n]) ||std::abs(impulse[n])>10000.f)
                throw std::invalid_argument("Invalid ragdoll impulse vector");
        it->second->AddImpulse(j::Vec3(impulse[0],impulse[1],impulse[2]));
    });
}
const NorthStarPhysicsRagdollApi endorphin_ragdoll_api{
    NORTHSTARCPP_PHYSICS_RAGDOLL_ABI,
    sizeof(NorthStarPhysicsRagdollApi),
    create_endorphin_ragdoll,destroy_endorphin_ragdoll,
    read_endorphin_ragdoll,impulse_endorphin_ragdoll
};
