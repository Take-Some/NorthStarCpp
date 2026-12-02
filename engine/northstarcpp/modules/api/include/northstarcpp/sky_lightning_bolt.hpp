#pragma once
// Provider-neutral world-space lightning ribbon geometry for NorthStar.
#include <northstarcpp/sky_environment.hpp>
#include <northstarcpp/render_triangles_api.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
namespace northstarcpp {
struct SkyBoltVertex {float x,y,z;std::uint32_t rgb;};
struct SkyBoltGeometry {
 std::vector<SkyBoltVertex> triangles;
 bool visible=false;
};
inline SkyBoltGeometry build_sky_lightning_bolt(
 SkyLightningStrike const& s,SkyWorldPoint eye,double now) {
 SkyBoltGeometry out;
 if(!s.id || !s.resolved || !std::isfinite(now) ||
    now<s.time_seconds || now-s.time_seconds>.46 ||
    !std::isfinite(eye.x)||!std::isfinite(eye.y)||!std::isfinite(eye.z))return out;
 const double dx=s.position.x-s.origin.x,dy=s.position.y-s.origin.y,
              dz=s.position.z-s.origin.z;
 const double length=std::hypot(std::hypot(dx,dy),dz);
 if(!std::isfinite(length)||length<.2||length>10000.)return out;
 const unsigned steps=unsigned(std::clamp(length/19.,24.,128.));
 out.triangles.reserve(std::size_t(steps)*18u);
 auto noise=[](std::uint64_t v) {
  v^=v>>30;v*=0xbf58476d1ce4e5b9ULL;
  v^=v>>27;v*=0x94d049bb133111ebULL;
  return double((v^(v>>31))&0xffffffULL)/double(0xffffff);
 };
 using P=SkyWorldPoint;
 auto point=[&](unsigned i) {
  double t=double(i)/steps;
  double spread=std::min(65.,length*.042)*std::sin(3.141592653589793*t);
  auto seed=s.id*7919ULL+i*1559ULL;
  return P{s.origin.x+dx*t+spread*(.64*std::sin(t*21.+double(s.id%23))+.36*(noise(seed)-.5)),
           s.origin.y+dy*t,
           s.origin.z+dz*t+spread*(.58*std::sin(t*31.+double(s.id%17))+.42*(noise(seed+13)-.5))};
 };
 const double age=now-s.time_seconds;
 const bool bright=age<.11||(age>.16&&age<.25)||(age>.30&&age<.37);
 auto ribbon=[&](P a,P b,double width,std::uint32_t color,bool halo=false,unsigned radiance=1){
  color=northstarcpp_triangle_emissive_rgb(color,radiance);
  if(halo){
   const double vx=eye.x-(a.x+b.x)*.5,vy=eye.y-(a.y+b.y)*.5,
                vz=eye.z-(a.z+b.z)*.5;
   const double toward=std::hypot(std::hypot(vx,vy),vz);
   if(toward>1e-5){
    const double behind=std::clamp(length*.0015,.15,4.)*(radiance>1u?.5:1.)/toward;
    a.x-=vx*behind;a.y-=vy*behind;a.z-=vz*behind;
    b.x-=vx*behind;b.y-=vy*behind;b.z-=vz*behind;
   }
  }
  double sx=b.x-a.x,sy=b.y-a.y,sz=b.z-a.z;
  double ex=(a.x+b.x)*.5-eye.x,ey=(a.y+b.y)*.5-eye.y,ez=(a.z+b.z)*.5-eye.z;
  double nx=sy*ez-sz*ey,ny=sz*ex-sx*ez,nz=sx*ey-sy*ex;
  double len=std::hypot(std::hypot(nx,ny),nz);
  if(len<1.e-5){nx=-sz;ny=0;nz=sx;len=std::hypot(nx,nz);}
  if(len<1.e-5)return;
  double k=width*.5/len;nx*=k;ny*=k;nz*=k;
  auto emit=[&](P p){out.triangles.push_back({float(p.x),float(p.y),float(p.z),color});};
  P a0{a.x+nx,a.y+ny,a.z+nz},a1{a.x-nx,a.y-ny,a.z-nz};
  P b0{b.x+nx,b.y+ny,b.z+nz},b1{b.x-nx,b.y-ny,b.z-nz};
  emit(a0);emit(a1);emit(b0);emit(b0);emit(a1);emit(b1);
 };
 for(unsigned i=0;i<steps;++i){
  auto a=point(i),b=point(i+1);
  const double t=(double(i)+.5)/steps;
  const double w=std::max(.32,length*.00048)*(.65+.75*noise(s.id*9137ULL+i/3)+.22*std::sin(t*27.))*(1.-.38*t);
  // Near-to-far ordering prevents quantized equal-depth halos from
  // occupying the core's sample before the luminous leader is drawn.
  ribbon(a,b,w,bright?0xffffffu:0xb0d6ffu,false,bright?12u:3u);
  ribbon(a,b,w*2.25,0x8acaffu,true,bright?3u:1u);
  ribbon(a,b,w*5.,0x456dadu,true);
  if(i>steps/9&&i<steps*5/6&&i%11==6){
   const auto seed=s.id*4817ULL+i*173ULL;
   const double angle=6.283185307179586*noise(seed);
   const unsigned count=6u+unsigned(noise(seed+1)*7.);
   const double span=std::min(length*.18,240.)*(.65+.70*noise(seed+2));
   P branch=a;
   for(unsigned j=0;j<count;++j){
    const double f=double(j+1)/count;
    const double bend=span*.10*(noise(seed+j*17+31)-.5);
    P next{a.x+std::cos(angle)*span*f+std::sin(angle)*bend,
           std::max(a.y-span*f,std::min(s.origin.y,s.position.y)+.1),
           a.z+std::sin(angle)*span*f-std::cos(angle)*bend};
    const double bw=std::max(.13,w*.72*(1.-.88*f));
    ribbon(branch,next,bw,bright?0xcceaffu:0x83a9d8u,false,bright?6u:2u);
    ribbon(branch,next,bw*2.6,0x4c78b8u,true);
    if(j==count/2){
     P tip{next.x+std::cos(angle+1.1)*span*.18,
       std::max(next.y-span*.11,std::min(s.origin.y,s.position.y)+.1),
       next.z+std::sin(angle+1.1)*span*.18};
     ribbon(next,tip,std::max(.10,bw*.46),0x92c4f5u,false,bright?3u:1u);
    }
    branch=next;
   }
  }
 }
 out.visible=!out.triangles.empty();
 return out;
}
}
