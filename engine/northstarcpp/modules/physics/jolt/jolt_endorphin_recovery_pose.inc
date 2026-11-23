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
