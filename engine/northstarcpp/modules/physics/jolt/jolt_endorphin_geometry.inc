// Read actual rigid-body centers of mass and load-weighted solver supports.
int observe_endorphin_mass(void const* context,uint64_t actor,
    NorthStarRagdollMassState* out,uint32_t count) {
    return guarded([&]{
        if(!context||!out)throw std::invalid_argument("Missing mass state output");
        auto const& w=*static_cast<World const*>(context);
        auto it=w.ragdolls.find(actor);
        if(it==w.ragdolls.end()||count!=it->second->GetBodyCount()||
           w.recovering_ragdolls.count(actor))
            throw std::invalid_argument("Invalid dynamic mass state");
        std::array<NorthStarRagdollContact,NORTHSTARCPP_RAGDOLL_CONTACT_LIMIT> contacts{};
        uint32_t written=0;
        if(!w.contact_events.read_solved(actor,contacts.data(),uint32_t(contacts.size()),written))
            throw std::runtime_error("Contact observation overflow");
        auto copy=[](float* dst,auto const& v){
            dst[0]=float(v.GetX());dst[1]=float(v.GetY());dst[2]=float(v.GetZ());
        };
        for(uint32_t i=0;i<count;++i){
            auto& sample=out[i];sample={};
            {
                j::BodyLockRead lock(w.physics.GetBodyLockInterface(),it->second->GetBodyID(i));
                if(!lock.Succeeded()||!lock.GetBody().IsDynamic())
                    throw std::runtime_error("Missing dynamic segment");
                auto const& body=lock.GetBody();
                copy(sample.center,body.GetCenterOfMassPosition());
                copy(sample.velocity,body.GetLinearVelocity());
                sample.mass=1.f/body.GetMotionProperties()->GetInverseMass();
            }
            if(!std::isfinite(sample.mass)||sample.mass<=0.f)
                throw std::runtime_error("Invalid segment mass");
            float load=0.f;
            for(uint32_t k=0;k<written;++k){
                auto const& c=contacts[k];
                if(c.part!=i||c.normal[1]<.58f)continue;
                const float weight=c.normal_impulse_ns*c.normal[1];
                load+=weight;
                for(unsigned d=0;d<3;++d){
                    sample.support[d]+=c.point[d]*weight;
                    sample.support_velocity[d]+=c.support_velocity[d]*weight;
                }
            }
            if(load>1.e-5f){
                sample.supported=1;
                for(unsigned d=0;d<3;++d){sample.support[d]/=load;sample.support_velocity[d]/=load;}
            }
        }
    });
}
int read_endorphin_contacts(void const* context,uint64_t actor,
    NorthStarRagdollContact* out,uint32_t capacity,uint32_t* written) {
    return guarded([&]{
        if(!context||!out||!written||!capacity||capacity>NORTHSTARCPP_RAGDOLL_CONTACT_LIMIT)
            throw std::invalid_argument("Invalid solved-contact buffer");
        auto const& w=*static_cast<World const*>(context);
        if(!w.ragdolls.count(actor)||w.recovering_ragdolls.count(actor))
            throw std::invalid_argument("Unknown dynamic ragdoll");
        if(!w.contact_events.read_solved(actor,out,capacity,*written))
            throw std::runtime_error("Solved contact telemetry overflow");
    });
}
#include "jolt_endorphin_step.inc"
const NorthStarPhysicsRagdollContactApi endorphin_contact_api{
    NORTHSTARCPP_PHYSICS_RAGDOLL_CONTACT_ABI,sizeof(NorthStarPhysicsRagdollContactApi),
    read_endorphin_contacts
};
const NorthStarPhysicsRagdollGeometryApi endorphin_geometry_api{
    NORTHSTARCPP_PHYSICS_RAGDOLL_GEOMETRY_ABI,sizeof(NorthStarPhysicsRagdollGeometryApi),
    create_endorphin_fitted,observe_endorphin_mass
};
