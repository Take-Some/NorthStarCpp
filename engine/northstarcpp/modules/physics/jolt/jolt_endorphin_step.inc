// Validate candidate sites with actual scene queries, excluding own bodies.
// Raycasts here authorize terrain geometry only, never support or touchdown.
int endorphin_step_site(void const* context,uint64_t actor,uint32_t terminal,
    float const* target,NorthStarRagdollStepSite* out) {
    return guarded([&]{
        if(!context||!target||!out)throw std::invalid_argument("Missing step site");
        *out={};
        auto const& w=*static_cast<World const*>(context);
        auto it=w.ragdolls.find(actor);
        if(it==w.ragdolls.end()||terminal>=it->second->GetBodyCount())return;
        for(unsigned d=0;d<3;++d)if(!std::isfinite(target[d]))return;
        struct Filter final:j::IgnoreMultipleBodiesFilter {
            bool ShouldCollideLocked(j::Body const& b) const override{return !b.IsSensor();}
        } ignore;
        for(auto id:it->second->GetBodyIDs())ignore.IgnoreBody(id);
        if(!w.player.IsInvalid())ignore.IgnoreBody(w.player);
        j::RVec3 origin;float offset=0,radius=0;
        {
            j::BodyLockRead lock(w.physics.GetBodyLockInterface(),it->second->GetBodyID(terminal));
            if(!lock.Succeeded())return;
            auto const& body=lock.GetBody();
            origin=body.GetPosition();
            auto box=body.GetWorldSpaceBounds();
            offset=float(origin.GetY()-box.mMin.GetY());
            radius=std::clamp(std::min(box.mMax.GetX()-box.mMin.GetX(),
                box.mMax.GetZ()-box.mMin.GetZ())*.45f,.025f,.15f);
        }
        if(offset<0||offset>.4f||std::hypot(float(origin.GetX())-target[0],
            float(origin.GetZ())-target[2])>.8f)return;
        j::RRayCast ray(j::RVec3(target[0],target[1]+.25f,target[2]),j::Vec3(0,-.6f,0));
        j::RayCastResult hit;
        if(!w.physics.GetNarrowPhaseQuery().CastRay(ray,hit,{}, {},ignore))return;
        auto ground=ray.GetPointOnRay(hit.mFraction);
        j::Vec3 normal;
        {
            j::BodyLockRead lock(w.physics.GetBodyLockInterface(),hit.mBodyID);
            // First implementation supports stationary ground only.
            if(!lock.Succeeded()||!lock.GetBody().IsStatic())return;
            normal=lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2,ground);
        }
        if(normal.GetY()<.8f||std::abs(float(ground.GetY())-target[1])>.18f)return;
        const float lift=.12f;
        // Conservative elevated sweep of a terminal bounding sphere.
        j::SphereShape shape(radius);
        const float high=std::max(float(origin.GetY()),float(ground.GetY())+offset)+lift;
        j::RVec3 start(origin.GetX(),high,origin.GetZ());
        j::Vec3 displacement(float(ground.GetX()-start.GetX()),0,float(ground.GetZ()-start.GetZ()));
        j::RShapeCast cast(&shape,j::Vec3::sReplicate(1.f),j::RMat44::sTranslation(start),displacement);
        j::ShapeCastSettings settings;
        j::ClosestHitCollisionCollector<j::CastShapeCollector> collector;
        w.physics.GetNarrowPhaseQuery().CastShape(cast,settings,start,collector,{}, {},ignore);
        if(collector.HadHit())return;
        out->origin[0]=float(ground.GetX());out->origin[1]=float(ground.GetY())+offset;
        out->origin[2]=float(ground.GetZ());
        out->normal[0]=normal.GetX();out->normal[1]=normal.GetY();out->normal[2]=normal.GetZ();
        out->clearance=lift;out->support_body=hit.mBodyID.GetIndexAndSequenceNumber();
    });
}
// Frequency-mode stiffness is scaled by the local effective inertia,
// which can be much smaller than the inertia of the loaded chain.
// Explicit torque stiffness does not raise the authored torque limit.
int endorphin_step_servo(void* context,uint64_t actor,uint32_t enabled) {
    return guarded([&]{
        if(!context||enabled>1)throw std::invalid_argument("Invalid step servo mode");
        auto& w=*static_cast<World*>(context);
        auto it=w.ragdolls.find(actor);
        auto m=w.ragdoll_muscles.find(actor);
        if(it==w.ragdolls.end()||m==w.ragdoll_muscles.end()||
           m->second.size()!=it->second->GetBodyCount()||w.recovering_ragdolls.count(actor))
            throw std::invalid_argument("Unconfigured step servo");
        auto& rag=*it->second;
        for(uint32_t i=1;i<m->second.size();++i){
            auto const& muscle=m->second[i];
            auto& c=*static_cast<j::SwingTwistConstraint*>(rag.GetConstraint(i-1));
            auto spring=j::SpringSettings(j::ESpringMode::FrequencyAndDamping,
                muscle.frequency_hz,muscle.damping_ratio);
            if(enabled){
                const float k=std::clamp(muscle.torque_nm*.57735027f/.10f,1.f,6000.f);
                const float damping=2.f*muscle.damping_ratio*k/
                    (6.2831853f*std::max(muscle.frequency_hz,1.f));
                spring=j::SpringSettings(j::ESpringMode::StiffnessAndDamping,k,damping);
            }
            c.SetSwingMotorState(j::EMotorState::Off);
            c.SetTwistMotorState(j::EMotorState::Off);
            c.GetSwingMotorSettings().mSpringSettings=spring;
            c.GetTwistMotorSettings().mSpringSettings=spring;
        }
        rag.Activate();
    });
}
int set_fixed_callback(void* context,NorthStarPhysicsFixedCallback fn,void* user) {
    return guarded([&]{
        if(!context||(fn&&!user))throw std::invalid_argument("Invalid fixed callback");
        auto& w=*static_cast<World*>(context);
        w.fixed_callback=fn;w.fixed_callback_context=fn?user:nullptr;
    });
}
const NorthStarPhysicsFixedCallbackApi fixed_callback_api{
    NORTHSTARCPP_PHYSICS_FIXED_CALLBACK_ABI,sizeof(NorthStarPhysicsFixedCallbackApi),set_fixed_callback};
// Read the same constraint-space limits that Jolt actually solves.
int read_joint_audit(void const* context,uint64_t actor,NorthStarRagdollJointAudit* out,uint32_t count) {
    return guarded([&]{
        if(!context||!out)throw std::invalid_argument("Missing audit output");
        auto const& w=*static_cast<World const*>(context);
        auto it=w.ragdolls.find(actor);
        if(it==w.ragdolls.end()||it->second->GetConstraintCount()!=count)
            throw std::invalid_argument("Invalid joint audit size");
        auto& rag=*it->second;
        for(uint32_t i=0;i<count;++i){
            auto* raw=rag.GetConstraint(i);
            if(raw->GetSubType()!=j::EConstraintSubType::SwingTwist)
                throw std::runtime_error("Unexpected joint type");
            auto& c=*static_cast<j::SwingTwistConstraint*>(raw);
            auto p1=c.GetBody1()->GetCenterOfMassTransform()*c.GetLocalSpacePosition1();
            auto p2=c.GetBody2()->GetCenterOfMassTransform()*c.GetLocalSpacePosition2();
            j::SwingTwistConstraintPart limits;
            limits.SetLimits(c.GetTwistMinAngle(),c.GetTwistMaxAngle(),
                -c.GetPlaneHalfConeAngle(),c.GetPlaneHalfConeAngle(),
                -c.GetNormalHalfConeAngle(),c.GetNormalHalfConeAngle());
            auto excess=[&](j::Quat rotation){
                j::Quat swing,twist;
                rotation.GetSwingTwist(swing,twist);
                j::uint clamped=0;
                limits.ClampSwingTwist(swing,twist,clamped);
                if(!clamped)return 0.f;
                auto q=(swing*twist).Normalized();
                return 2.f*std::acos(std::clamp(std::abs(q.Dot(rotation)),0.f,1.f));
            };
            out[i]={i+1,float((p1-p2).Length()),excess(c.GetRotationInConstraintSpace()),
                excess(c.GetTargetOrientationCS())};
        }
    });
}
const NorthStarPhysicsRagdollAuditApi ragdoll_audit_api{
    NORTHSTARCPP_PHYSICS_RAGDOLL_AUDIT_ABI,sizeof(NorthStarPhysicsRagdollAuditApi),read_joint_audit};
const NorthStarPhysicsRagdollStepApi endorphin_step_api{
    NORTHSTARCPP_PHYSICS_RAGDOLL_STEP_ABI,sizeof(NorthStarPhysicsRagdollStepApi),endorphin_step_site,endorphin_step_servo};
