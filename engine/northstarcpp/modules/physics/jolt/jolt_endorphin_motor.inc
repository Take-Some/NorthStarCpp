// Exclusive Jolt control handoff for one possessed Pawn.
int suspend_endorphin_motor(void* context,uint64_t actor,uint32_t index) {
 return guarded([&] {
  if(!context ||!actor)throw std::invalid_argument("Invalid Endorphin world");
  auto& w=*static_cast<World*>(context);
  if(w.endorphin_suspended ||w.player.IsInvalid() ||
     w.controlled_index!=index ||index>=w.bodies.size() ||
     !w.bodies[index].alive ||!w.bodies[index].resident ||
     !w.ragdolls.count(actor) ||w.occupant_attached(index))
   throw std::invalid_argument("Pawn cannot enter ragdoll");
  auto& iface=w.physics.GetBodyInterface();
  if(iface.GetMotionType(w.player)!=j::EMotionType::Dynamic)
   throw std::invalid_argument("Only a dynamic possessed Pawn can transfer");
  float const gravity=iface.GetGravityFactor(w.player);
  const auto center=iface.GetCenterOfMassPosition(w.player);
  j::Vec3 linear,angular;
  iface.GetLinearAndAngularVelocity(w.player,linear,angular);
  const auto& parts=w.ragdolls.at(actor)->GetBodyIDs();
  // Inherit rigid-motion field at each segment's COM, before freezing Pawn.
  // No additional impact is injected: the solver already applied it.
  for(auto id:parts) {
   const j::Vec3 offset(iface.GetCenterOfMassPosition(id)-center);
   iface.SetLinearAndAngularVelocity(id,linear+angular.Cross(offset),angular);
  }
  // A sensor-only dynamic body may still drift due to cached contacts
  // or another physics step. Kinematic is the authoritative freeze.
  iface.SetIsSensor(w.player,true);
  iface.SetMotionType(w.player,j::EMotionType::Kinematic,
                      j::EActivation::DontActivate);
  iface.SetGravityFactor(w.player,0.f);
  iface.SetLinearAndAngularVelocity(w.player,j::Vec3::sZero(),j::Vec3::sZero());
  w.endorphin_suspended=World::SuspendedPawn{actor,index,gravity};
  w.root_motion_x=w.root_motion_z=w.root_motion_duration=0.f;
  w.root_motion_motor_active=false;
  w.player_city_base.reset();w.player_city_grace_seconds=0.f;
  w.sprinting=false;
 });
}
int restore_endorphin_motor(void* context,uint64_t actor,uint32_t index,
    float x,float y,float z) {
 return guarded([&] {
  if(!context ||!actor)throw std::invalid_argument("Invalid restore world");
  auto& w=*static_cast<World*>(context);
  if(!w.endorphin_suspended ||w.endorphin_suspended->actor!=actor ||
     w.endorphin_suspended->index!=index ||w.player.IsInvalid() ||
     w.controlled_index!=index ||!w.ragdolls.count(actor) ||
     !std::isfinite(x) ||!std::isfinite(y)||!std::isfinite(z))
   throw std::invalid_argument("No suspended Pawn for recovery");
  auto& iface=w.physics.GetBodyInterface();
  auto shape=iface.GetShape(w.player);
  if(!shape)throw std::runtime_error("Missing Pawn shape");
  auto target=j::RVec3(x,y+w.bodies[index].half+.035f,z);
  j::IgnoreMultipleBodiesFilter ignore;
  ignore.IgnoreBody(w.player);
  for(auto id:w.ragdolls.at(actor)->GetBodyIDs())ignore.IgnoreBody(id);
  j::CollideShapeSettings settings;
  j::AllHitCollisionCollector<j::CollideShapeCollector> collisions;
  w.physics.GetNarrowPhaseQuery().CollideShape(
      shape.GetPtr(),j::Vec3::sReplicate(1.f),
      j::RMat44::sTranslation(target),settings,target,collisions,{}, {},ignore);
  for(auto const& hit:collisions.mHits)
   if(hit.mPenetrationDepth>.02f)
    throw std::runtime_error("Ragdoll get-up blocked by geometry");
  j::RRayCast ground(j::RVec3(x,y+.32f,z),j::Vec3(0.f,-.70f,0.f));
  j::RayCastResult support;
  if(!w.physics.GetNarrowPhaseQuery().CastRay(
       ground,support,{}, {},ignore))
    throw std::runtime_error("Ragdoll get-up has no support");
  j::BodyLockRead locked(w.physics.GetBodyLockInterface(),support.mBodyID);
  if(!locked.Succeeded() ||locked.GetBody().GetWorldSpaceSurfaceNormal(
       support.mSubShapeID2,ground.GetPointOnRay(support.mFraction)).GetY()<.58f)
    throw std::runtime_error("Ragdoll get-up support is too steep");
  iface.SetPositionAndRotation(w.player,target,j::Quat::sIdentity(),
      j::EActivation::DontActivate);
  iface.SetLinearAndAngularVelocity(w.player,j::Vec3::sZero(),j::Vec3::sZero());
  iface.SetIsSensor(w.player,false);
  iface.SetMotionType(w.player,j::EMotionType::Dynamic,
                      j::EActivation::Activate);
  iface.SetGravityFactor(w.player,w.endorphin_suspended->gravity);
  w.endorphin_suspended.reset();
 });
}
// Plan get-up without changing physics: supports moving/static terrain,
// ignores both the old Pawn and all ragdoll limbs, checks actual Pawn volume.
int plan_endorphin_getup(void const* context,uint64_t actor,uint32_t index,
    float pelvis_x,float pelvis_y,float pelvis_z,float* feet_xyz) {
 const int result=guarded([&] {
  if(!context ||!actor ||!feet_xyz ||
     !std::isfinite(pelvis_x)||!std::isfinite(pelvis_y)||
     !std::isfinite(pelvis_z))
   throw std::invalid_argument("Invalid get-up planner inputs");
  auto const& w=*static_cast<World const*>(context);
  if(!w.endorphin_suspended ||w.endorphin_suspended->actor!=actor ||
     w.endorphin_suspended->index!=index ||w.player.IsInvalid()||
     index>=w.bodies.size()||!w.ragdolls.count(actor))
   throw std::invalid_argument("Planner requires active suspended Pawn");
  auto const& iface=w.physics.GetBodyInterface();
  auto const shape=iface.GetShape(w.player);
  if(!shape)throw std::runtime_error("Recovery Pawn shape missing");
  j::IgnoreMultipleBodiesFilter ignore;
  ignore.IgnoreBody(w.player);
  for(auto const id:w.ragdolls.at(actor)->GetBodyIDs())ignore.IgnoreBody(id);
  // A physically fallen pelvis can lie against a wall, prop or obstacle.
  // Search bounded nearby support points; never teleport across a room.
  // Cardinal directions are evaluated before diagonal candidates.
  constexpr std::array<std::array<float,2>,21> offsets{{
   {0.f,0.f},
   {-.25f,0.f},{.25f,0.f},{0.f,-.25f},{0.f,.25f},
   {-.5f,0.f},{.5f,0.f},{0.f,-.5f},{0.f,.5f},
   {-.7f,0.f},{.7f,0.f},{0.f,-.7f},{0.f,.7f},
   {-.4f,-.4f},{-.4f,.4f},{.4f,-.4f},{.4f,.4f},
   {-.65f,-.4f},{-.65f,.4f},{.65f,-.4f},{.65f,.4f}
  }};
  auto const& query=w.physics.GetNarrowPhaseQuery();
  for(auto const& offset:offsets) {
   const float x=pelvis_x+offset[0],z=pelvis_z+offset[1];
   j::RRayCast ray(j::RVec3(x,pelvis_y+.70f,z),
                   j::Vec3(0.f,-2.2f,0.f));
   j::RayCastResult hit;
   if(!query.CastRay(ray,hit,{}, {},ignore))continue;
   j::BodyLockRead lock(w.physics.GetBodyLockInterface(),hit.mBodyID);
   if(!lock.Succeeded() ||
      lock.GetBody().GetWorldSpaceSurfaceNormal(
          hit.mSubShapeID2,ray.GetPointOnRay(hit.mFraction)).GetY()<.65f)
    continue;
   auto const surface=ray.GetPointOnRay(hit.mFraction);
   const float y=static_cast<float>(surface.GetY());
   // Reject abrupt vertical displacement across ledges.
   if(y>pelvis_y+.25f ||y<pelvis_y-1.20f)continue;
   // The real Jolt shape extends to +/-0.90m whereas legacy
   // scene pose stores center minus body.half (=0.75m). Query using
   // the actual shape AABB so the capsule does not penetrate floor.
   const float shape_bottom=-shape->GetLocalBounds().mMin.GetY();
   auto const target=j::RVec3(x,y+shape_bottom+.035f,z);
   j::CollideShapeSettings settings;
   j::AllHitCollisionCollector<j::CollideShapeCollector> collisions;
   query.CollideShape(shape.GetPtr(),j::Vec3::sReplicate(1.f),
       j::RMat44::sTranslation(target),settings,target,
       collisions,{}, {},ignore);
   bool blocked=false;
   for(auto const& overlap:collisions.mHits)
    if(overlap.mPenetrationDepth>.02f){blocked=true;break;}
   if(blocked) {
    static thread_local unsigned qa_rejects=0;
    if(qa_rejects<8u &&(++qa_rejects%2u)==0u)
     std::fprintf(stderr,
       "[QA] [engine.endorphin.candidate] x=%.3f z=%.3f floor=%.3f feet_center=%.3f"
       " pelvis=%.3f hits=%zu depth=%.4f body=%u\\n",
       x,z,y,float(target.GetY()),pelvis_y,collisions.mHits.size(),
       collisions.mHits.empty()?0.f:collisions.mHits[0].mPenetrationDepth,
       collisions.mHits.empty()?0u:collisions.mHits[0].mBodyID2.GetIndex());
    if(qa_rejects==2u &&!collisions.mHits.empty()) {
     auto const id=collisions.mHits[0].mBodyID2;
     auto const pt=iface.GetPosition(id);
     auto const local=shape->GetLocalBounds();
     std::fprintf(stderr,
       "[QA] [engine.endorphin.geometry] pawn_shape=(%.3f,%.3f)"
       " collider=(%.3f,%.3f,%.3f) layer=%u sensor=%d\n",
       local.mMin.GetY(),local.mMax.GetY(),
       float(pt.GetX()),float(pt.GetY()),float(pt.GetZ()),
       unsigned(iface.GetObjectLayer(id)),int(iface.IsSensor(id)));
    }
    continue;
   }
   feet_xyz[0]=x;
   // Restore ABI expects legacy scene-foot coordinates: center-half-.035.
   feet_xyz[1]=y+shape_bottom-w.bodies[index].half;
   feet_xyz[2]=z;
   return;
  }
  throw std::runtime_error("No unobstructed grounded get-up within 0.77m");
 });
 if(!result) {
  static thread_local unsigned rejects=0;
  if(++rejects%75u==0u)
   std::fprintf(stderr,
    "[QA] [engine.endorphin.plan] pelvis=(%.3f %.3f %.3f) reject=%s\n",
       pelvis_x,pelvis_y,pelvis_z,last_error());
 }
 return result;
}

int set_endorphin_recovery(void* context,uint64_t actor,int enabled) {
 return guarded([&] {
  if(!context ||!actor ||(enabled!=0 &&enabled!=1))
   throw std::invalid_argument("Invalid Endorphin recovery");
  auto& w=*static_cast<World*>(context);
  if(!w.endorphin_suspended ||
     w.endorphin_suspended->actor!=actor ||!w.ragdolls.count(actor))
   throw std::invalid_argument("Recovery requires suspended Pawn");
  if(bool(w.recovering_ragdolls.count(actor))==bool(enabled))return;
  if(enabled){disable_endorphin_muscles_internal(*w.ragdolls.at(actor));w.ragdoll_motor_ttl.erase(actor);}
  auto& iface=w.physics.GetBodyInterface();
  for(auto const id:w.ragdolls.at(actor)->GetBodyIDs()) {
   iface.SetIsSensor(id,enabled!=0);
   iface.SetMotionType(id,enabled?j::EMotionType::Kinematic:
       j::EMotionType::Dynamic,enabled?j::EActivation::DontActivate:
       j::EActivation::Activate);
   iface.SetLinearAndAngularVelocity(id,j::Vec3::sZero(),j::Vec3::sZero());
  }
  if(enabled)w.recovering_ragdolls.insert(actor);
  else w.recovering_ragdolls.erase(actor);
 });
}
#include "jolt_endorphin_recovery_pose.inc"
uint32_t is_endorphin_motor_suspended(void const* context,uint64_t actor) {
 if(!context ||!actor)return 0;
 auto const& w=*static_cast<World const*>(context);
 return w.endorphin_suspended &&w.endorphin_suspended->actor==actor?1u:0u;
}
const NorthStarPhysicsRagdollMotorApi endorphin_motor_api{
 NORTHSTARCPP_PHYSICS_RAGDOLL_MOTOR_ABI,sizeof(NorthStarPhysicsRagdollMotorApi),
 suspend_endorphin_motor,restore_endorphin_motor,is_endorphin_motor_suspended,
 plan_endorphin_getup,set_endorphin_recovery,
 submit_endorphin_recovery_pose};
