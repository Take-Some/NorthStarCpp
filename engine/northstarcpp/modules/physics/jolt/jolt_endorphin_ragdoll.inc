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
static int create_endorphin_ragdoll_impl(void* context,std::uint64_t actor,
    NorthStarRagdollPart const* parts,NorthStarRagdollGeometry const* geometry,std::uint32_t count) {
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
            j::RefConst<j::Shape> capsule=new j::CapsuleShape(data.half_length,data.radius);
            if(geometry){
                auto const& g=geometry[index];
                for(auto v:{g.center[0],g.center[1],g.center[2],g.axis[0],g.axis[1],g.axis[2],
                            g.twist[0],g.twist[1],g.twist[2],g.plane[0],g.plane[1],g.plane[2]})
                    if(!std::isfinite(v))throw std::invalid_argument("Invalid fitted geometry");
                j::Vec3 center(g.center[0],g.center[1],g.center[2]);
                j::Vec3 axis(g.axis[0],g.axis[1],g.axis[2]);
                j::Vec3 twist(g.twist[0],g.twist[1],g.twist[2]),plane(g.plane[0],g.plane[1],g.plane[2]);
                if(center.Length()>2.f||std::abs(axis.LengthSq()-1.f)>.01f||
                   std::abs(twist.LengthSq()-1.f)>.01f||std::abs(plane.LengthSq()-1.f)>.01f||
                   std::abs(twist.Dot(plane))>.01f)throw std::invalid_argument("Invalid fitted frame");
                part.SetShape(new j::RotatedTranslatedShape(center,
                    j::Quat::sFromTo(j::Vec3::sAxisY(),axis.Normalized()),capsule.GetPtr()));
            }else part.SetShape(capsule.GetPtr());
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
                // Full articulated rigs require tighter anchor convergence, including passive falls.
                if(geometry&&count>=10){
                    joint->mNumVelocityStepsOverride=32;
                    joint->mNumPositionStepsOverride=32;
                }
                auto const anchor=geometry?body_world(data):(body_world(parent)+body_world(data))*.5f;
                if(geometry){
                    auto const& g=geometry[index];
                    joint->mTwistAxis1=joint->mTwistAxis2=j::Vec3(g.twist[0],g.twist[1],g.twist[2]);
                    joint->mPlaneAxis1=joint->mPlaneAxis2=j::Vec3(g.plane[0],g.plane[1],g.plane[2]);
                }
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
        if(geometry&&count>=10){
            std::vector<j::Mat44> initial;initial.reserve(count);
            const auto origin=body_world(parts[0]);
            for(uint32_t i=0;i<count;++i)
                initial.push_back(j::Mat44::sRotationTranslation(body_rotation(parts[i]),
                    j::Vec3(body_world(parts[i])-origin)));
            settings->DisableParentChildCollisions(initial.data(),0.f);
        }else settings->DisableParentChildCollisions();
        settings->CalculateConstraintPriorities();
        j::Ref<j::Ragdoll> ragdoll=
            settings->CreateRagdoll(world.next_ragdoll_group++,actor,&world.physics);
        if(!ragdoll)
            throw std::runtime_error("Jolt ragdoll body budget exhausted");
        ragdoll->AddToPhysicsSystem(j::EActivation::Activate);
        world.contact_events.track_ragdoll(actor,*ragdoll);
        world.ragdolls.emplace(actor,std::move(ragdoll));
    });
}
int create_endorphin_ragdoll(void* context,std::uint64_t actor,
    NorthStarRagdollPart const* parts,std::uint32_t count) {
    return create_endorphin_ragdoll_impl(context,actor,parts,nullptr,count);
}
int create_endorphin_fitted(void* context,std::uint64_t actor,
    NorthStarRagdollPart const* parts,NorthStarRagdollGeometry const* geometry,uint32_t count) {
    if(!geometry)return 0;
    return create_endorphin_ragdoll_impl(context,actor,parts,geometry,count);
}
int destroy_endorphin_ragdoll(void* context,std::uint64_t actor) {
    return guarded([&] {
        if(!context)throw std::invalid_argument("Null ragdoll world");
        auto& world=*static_cast<World*>(context);
        auto it=world.ragdolls.find(actor);
        if(it==world.ragdolls.end())
            throw std::invalid_argument("Unknown ragdoll");
        world.contact_events.untrack_ragdoll(actor);
        it->second->RemoveFromPhysicsSystem();
        world.recovering_ragdolls.erase(actor);
        world.ragdoll_muscles.erase(actor);
        world.ragdoll_motor_ttl.erase(actor);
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
        if(world.recovering_ragdolls.count(actor))
            throw std::invalid_argument("Cannot impulse a kinematic recovery");
        auto const& ids=it->second->GetBodyIDs();
        std::vector<float> masses; masses.reserve(ids.size());
        float total=0.f;
        for(auto id:ids) {
            j::BodyLockRead lock(world.physics.GetBodyLockInterface(),id);
            if(!lock.Succeeded()||!lock.GetBody().IsDynamic())
                throw std::runtime_error("Invalid dynamic ragdoll part");
            const auto inv=lock.GetBody().GetMotionProperties()->GetInverseMass();
            if(!std::isfinite(inv)||inv<=0.f)
                throw std::runtime_error("Invalid ragdoll part mass");
            masses.push_back(1.f/inv); total+=masses.back();
        }
        const j::Vec3 value(impulse[0],impulse[1],impulse[2]);
        auto& iface=world.physics.GetBodyInterface();
        for(std::size_t i=0;i<ids.size();++i)
            iface.AddImpulse(ids[i],value*(masses[i]/total));
    });
}
int impulse_endorphin_part(void* context,std::uint64_t actor,
    std::uint32_t part,float const* impulse,float const* point) {
    return guarded([&] {
        if(!context||!impulse||!point)
            throw std::invalid_argument("Missing local impulse data");
        auto& w=*static_cast<World*>(context);
        auto it=w.ragdolls.find(actor);
        if(it==w.ragdolls.end()||part>=it->second->GetBodyCount()||
           w.recovering_ragdolls.count(actor))
            throw std::invalid_argument("Invalid dynamic ragdoll part");
        for(unsigned i=0;i<3;++i)
            if(!std::isfinite(impulse[i])||std::abs(impulse[i])>10000.f||
               !std::isfinite(point[i]))
                throw std::invalid_argument("Nonfinite or out-of-range impulse");
        auto const id=it->second->GetBodyID(static_cast<int>(part));
        auto& iface=w.physics.GetBodyInterface();
        const j::RVec3 hit(point[0],point[1],point[2]);
        if((hit-iface.GetCenterOfMassPosition(id)).Length()>2.f)
            throw std::invalid_argument("Hit point outside ragdoll part");
        iface.AddImpulse(id,j::Vec3(impulse[0],impulse[1],impulse[2]),hit);
    });
}
#include "jolt_endorphin_geometry.inc"
#include "jolt_endorphin_active.inc"
const NorthStarPhysicsRagdollDynamicsApi endorphin_dynamics_api{
    NORTHSTARCPP_PHYSICS_RAGDOLL_DYNAMICS_ABI,
    sizeof(NorthStarPhysicsRagdollDynamicsApi),impulse_endorphin_part
};
const NorthStarPhysicsRagdollApi endorphin_ragdoll_api{
    NORTHSTARCPP_PHYSICS_RAGDOLL_ABI,
    sizeof(NorthStarPhysicsRagdollApi),
    create_endorphin_ragdoll,destroy_endorphin_ragdoll,
    read_endorphin_ragdoll,impulse_endorphin_ragdoll
};
