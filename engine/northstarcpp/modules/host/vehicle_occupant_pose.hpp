#pragma once
// One authoritative chassis pose -> all passenger/camera sockets. SI units.
// Never integrates independent passenger movement or a second vehicle pose.
#include <northstarcpp/physics_vehicle_plugin.h>
#include <cmath>
#include <stdexcept>
namespace northstarcpp::vehicle_access {
struct SeatFrame {
    float position[3]{},velocity[3]{},yaw_rad=0.f;
};
inline SeatFrame resolve(NorthStarPhysicsVehiclePose const& body,
                         NorthStarVehicleSeatConfig const& seat,
                         float vehicle_half_height_m) {
    if(body.size<sizeof(body)||seat.size<sizeof(seat)||
       !std::isfinite(vehicle_half_height_m))
        throw std::invalid_argument("Invalid vehicle-seat pose input");
    SeatFrame output;
    // body.y denotes the authored bottom, not the COM. Seat coordinates
    // are authored from the visual root. The offset is *rotated once*.
    float const local[3]={seat.position[0],
        seat.position[1]-vehicle_half_height_m,seat.position[2]};
    float const* r=body.rotation;
    float const rotated[3]={
        local[0]*r[0]+local[1]*r[3]+local[2]*r[6],
        local[0]*r[1]+local[1]*r[4]+local[2]*r[7],
        local[0]*r[2]+local[1]*r[5]+local[2]*r[8]
    };
    output.position[0]=body.x+rotated[0];
    output.position[1]=body.y+vehicle_half_height_m+rotated[1];
    output.position[2]=body.z+rotated[2];
    // True point velocity v + omega cross r, inherited on detach.
    output.velocity[0]=body.linear_velocity[0]+
        body.angular_velocity[1]*rotated[2]-body.angular_velocity[2]*rotated[1];
    output.velocity[1]=body.linear_velocity[1]+
        body.angular_velocity[2]*rotated[0]-body.angular_velocity[0]*rotated[2];
    output.velocity[2]=body.linear_velocity[2]+
        body.angular_velocity[0]*rotated[1]-body.angular_velocity[1]*rotated[0];
    output.yaw_rad=std::atan2(r[6],r[8])+seat.yaw;
    for(float x:output.position)
        if(!std::isfinite(x))throw std::invalid_argument("Non-finite vehicle seat");
    for(float x:output.velocity)
        if(!std::isfinite(x))throw std::invalid_argument("Non-finite inherited velocity");
    return output;
}
} // namespace northstarcpp::vehicle_access
