// Query actual shape positions without modifying the solver or sensors.
int probe_endorphin_recovery(void const* context,uint64_t actor,
    NorthStarRagdollPartPose const* poses,uint32_t count,NorthStarRagdollRecoveryProbe* out) {
 return guarded([&]{
  if(!context||!poses||!out)throw std::invalid_argument("Invalid recovery probe");
  auto const& w=*static_cast<World const*>(context);
  auto it=w.ragdolls.find(actor);
  if(it==w.ragdolls.end()||!w.recovering_ragdolls.count(actor)||count!=it->second->GetBodyCount())
   throw std::invalid_argument("Invalid recovery probe state");
  *out={};
  j::IgnoreMultipleBodiesFilter ignore;
  if(!w.player.IsInvalid())ignore.IgnoreBody(w.player);
  for(auto id:it->second->GetBodyIDs())ignore.IgnoreBody(id);
  auto const& iface=w.physics.GetBodyInterface();
  for(uint32_t i=0;i<count;++i){
   auto const& p=poses[i];
   for(float v:{p.position[0],p.position[1],p.position[2],p.rotation[0],p.rotation[1],p.rotation[2],p.rotation[3]})
    if(!std::isfinite(v))throw std::invalid_argument("Nonfinite recovery probe pose");
   auto shape=iface.GetShape(it->second->GetBodyID(int(i)));
   if(!shape)throw std::runtime_error("Missing recovery shape");
   auto rotation=j::Quat(p.rotation[0],p.rotation[1],p.rotation[2],p.rotation[3]);
   if(rotation.LengthSq()<.8f||rotation.LengthSq()>1.2f)
    throw std::invalid_argument("Invalid recovery probe quaternion");
   rotation=rotation.Normalized();
   auto com=j::RVec3(p.position[0],p.position[1],p.position[2])+rotation*shape->GetCenterOfMass();
   j::CollideShapeSettings settings;
   j::AllHitCollisionCollector<j::CollideShapeCollector> collector;
   w.physics.GetNarrowPhaseQuery().CollideShape(shape.GetPtr(),j::Vec3::sReplicate(1.f),
    j::RMat44::sRotationTranslation(rotation,com),settings,com,collector,{},{},ignore);
   for(auto const& hit:collector.mHits){
    j::BodyLockRead lock(w.physics.GetBodyLockInterface(),hit.mBodyID2);
    if(!lock.Succeeded()||lock.GetBody().IsSensor())continue;
    if(hit.mPenetrationDepth>out->depth_m){out->depth_m=hit.mPenetrationDepth;out->part=i;}
    if(hit.mPenetrationDepth<=.005f)continue;
    auto normal=-hit.mPenetrationAxis.NormalizedOr(j::Vec3::sZero());
    if(normal.GetY()<.65f){out->blocked=1;continue;}
    out->upward_correction_m=std::max(out->upward_correction_m,(hit.mPenetrationDepth+.002f)/normal.GetY());
   }
  }
 });
}
const NorthStarPhysicsRecoveryProbeApi recovery_probe_api{
    NORTHSTARCPP_PHYSICS_RECOVERY_PROBE_ABI,sizeof(NorthStarPhysicsRecoveryProbeApi),probe_endorphin_recovery};
// Kinematic ragdoll skeleton follows the actual authored get-up YCD.
int submit_endorphin_recovery_pose(void* context,uint64_t actor,
    NorthStarRagdollPartPose const* poses,uint32_t count) {
 return guarded([&] {
  if(!context ||!actor ||!poses)
   throw std::invalid_argument("Invalid recovery pose data");
  auto& w=*static_cast<World*>(context);
  auto it=w.ragdolls.find(actor);
  if(it==w.ragdolls.end() ||!w.recovering_ragdolls.count(actor) ||
     it->second->GetBodyCount()!=count ||count>NORTHSTARCPP_RAGDOLL_MAX_PARTS)
   throw std::invalid_argument("Recovery body count/state mismatch");
  // Validate the complete payload before touching Jolt.
  for(uint32_t i=0;i<count;++i) {
   auto const& p=poses[i];
   for(float value:{p.position[0],p.position[1],p.position[2],
     p.rotation[0],p.rotation[1],p.rotation[2],p.rotation[3]})
    if(!std::isfinite(value)||std::abs(value)>1.e7f)
     throw std::invalid_argument("Invalid recovery body transform");
   float const length=p.rotation[0]*p.rotation[0]+
      p.rotation[1]*p.rotation[1]+p.rotation[2]*p.rotation[2]+
      p.rotation[3]*p.rotation[3];
   if(length<.8f||length>1.2f)
    throw std::invalid_argument("Unnormalized recovery quaternion");
  }
  auto& iface=w.physics.GetBodyInterface();
  NorthStarRagdollRecoveryProbe clearance{};
  if(!probe_endorphin_recovery(context,actor,poses,count,&clearance)||
      clearance.blocked||clearance.depth_m>.006f)
   throw std::runtime_error("Recovery pose intersects world geometry");
  if(std::getenv("NORTHSTARCPP_QA_RECOVERY_COLLISION"))
   std::fprintf(stderr,"[QA] [engine.endorphin.recovery_collision] actor=%llu depth_m=%.6f part=%u overlaps=%u\n",
    static_cast<unsigned long long>(actor),clearance.depth_m,clearance.part,unsigned(clearance.depth_m>.005f));
  for(uint32_t i=0;i<count;++i) {
   auto const& p=poses[i];
   auto const id=it->second->GetBodyID(static_cast<int>(i));
   iface.SetPositionAndRotation(id,j::RVec3(
      p.position[0],p.position[1],p.position[2]),
      j::Quat(p.rotation[0],p.rotation[1],p.rotation[2],
       p.rotation[3]).Normalized(),j::EActivation::DontActivate);
  }
 });
}
