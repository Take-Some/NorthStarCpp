#pragma once
#include <northstarcpp/material.hpp>
#include <northstarcpp/world_foundation.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <stdexcept>
namespace northstarcpp::viewport_detail {
inline constexpr const char* terrain_splat_key="__northstar_internal_terrain_splat__";
using TerrainChunks=std::map<world::ChunkKey,world::TerrainChunk>;
struct TerrainSplatLayout {
 int x0=0,z0=0,x1=0,z1=0;unsigned q=0;
 float u=0,v=0,su=1,sv=1;std::uint64_t hash=0;
};
inline TerrainSplatLayout terrain_splat_layout(TerrainChunks const& cs) {
 TerrainSplatLayout a{};if(cs.empty())return a;
 auto const& f=cs.begin()->second;auto const k0=cs.begin()->first;
 if(!f.splat_quads)return a;
 a.q=f.splat_quads;a.x0=a.x1=k0.x;a.z0=a.z1=k0.z;
 a.hash=1469598103934665603ull;
 auto mix=[&](std::uint64_t v){a.hash=(a.hash^v)*1099511628211ull;};
 for(auto const& [k,c]:cs) {
  if(c.splat_quads!=a.q||c.splat_uv_span!=f.splat_uv_span||c.splat_grid.size()!=std::size_t(a.q+1)*(a.q+1))return {};
  a.x0=std::min(a.x0,int(k.x));a.x1=std::max(a.x1,int(k.x));a.z0=std::min(a.z0,int(k.z));a.z1=std::max(a.z1,int(k.z));
  mix(std::uint32_t(k.x));mix(std::uint32_t(k.z));mix(c.splat_hash);mix(std::hash<float>{}(c.splat_u));mix(std::hash<float>{}(c.splat_v));mix(std::hash<float>{}(c.splat_uv_span));
 }
 a.u=f.splat_u-(k0.x-a.x0)*f.splat_uv_span;a.v=f.splat_v-(k0.z-a.z0)*f.splat_uv_span;
 a.su=(a.x1-a.x0+1)*f.splat_uv_span;a.sv=(a.z1-a.z0+1)*f.splat_uv_span;
 if(!(a.su>0&&a.sv>0))return {};return a;
}
inline MaterialImage terrain_splat_mask(TerrainChunks const& cs,TerrainSplatLayout const& a) {
 MaterialImage im;im.width=(a.x1-a.x0+1)*a.q+1;im.height=(a.z1-a.z0+1)*a.q+1;
 if(!a.q||im.width>4096||im.height>4096)throw std::runtime_error("Terrain mask extent");
 im.rgba8.resize(std::size_t(im.width)*im.height*4,0);
 for(std::size_t i=0;i<im.rgba8.size();i+=4)im.rgba8[i]=255;
 for(auto const& [k,c]:cs)for(unsigned z=0;z<=a.q;++z)
  std::memcpy(im.rgba8.data()+4*(std::size_t((k.z-a.z0)*a.q+z)*im.width+(k.x-a.x0)*a.q),c.splat_grid.data()+std::size_t(z)*(a.q+1),4*std::size_t(a.q+1));
 return im;
}
inline float ts_decode(float x){return x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);}
inline float ts_encode(float x){x=std::clamp(x,0.f,1.f);return x<=.0031308f?12.92f*x:1.055f*std::pow(x,1.f/2.4f)-.055f;}
inline std::array<float,4> ts_sample(MaterialImage const& im,float u,float v,std::array<float,4> fallback,bool srgb=false) {
 if(!im.width||!im.height||im.rgba8.size()!=std::size_t(im.width)*im.height*4)return fallback;
 float x=u*im.width-.5f,y=v*im.height-.5f;int ix=int(std::floor(x)),iy=int(std::floor(y));float fx=x-ix,fy=y-iy;
 auto wrap=[](int p,unsigned n){int k=int(n);return unsigned((p%k+k)%k);};
 auto at=[&](int i,int j,unsigned c){float a=im.rgba8[4*(std::size_t(wrap(j,im.height))*im.width+wrap(i,im.width))+c]/255.f;return srgb&&c<3?ts_decode(a):a;};
 std::array<float,4> a{};for(unsigned c=0;c<4;++c)a[c]=(at(ix,iy,c)*(1-fx)+at(ix+1,iy,c)*fx)*(1-fy)+(at(ix,iy+1,c)*(1-fx)+at(ix+1,iy+1,c)*fx)*fy;return a;
}
// 2x2 periodic padded atlas, with separate linear roughness/metallic and mask.
inline MaterialImage terrain_splat_atlas(std::array<MaterialDefinition const*,4> const& ls,unsigned slot) {
 unsigned n=4;for(auto m:ls){auto const& i=m->textures[slot];n=std::max({n,i.width,i.height});if(slot==2)n=std::max({n,m->textures[3].width,m->textures[3].height});}
 n=std::min(n,1024u);unsigned cell=n+16;MaterialImage out;out.width=out.height=2*cell;out.rgba8.resize(std::size_t(out.width)*out.height*4);
 for(unsigned l=0;l<4;++l){auto const& m=*ls[l];for(unsigned y=0;y<cell;++y)for(unsigned x=0;x<cell;++x){
  float u=(float(x)-7.5f)/n,v=(float(y)-7.5f)/n;std::array<float,4> c{};
  if(slot==0){c=ts_sample(m.textures[0],u,v,{1,1,1,1},true);for(unsigned j=0;j<3;++j)c[j]=ts_encode(c[j]*m.base_color[j]);c[3]=1;}
  else if(slot==1)c=ts_sample(m.textures[1],u,v,{.5f,.5f,1,1});
  else if(slot==2){auto r=ts_sample(m.textures[2],u,v,{1,1,1,1});auto k=ts_sample(m.textures[3],u,v,{1,1,1,1});c={r[0]*m.roughness,k[0]*m.metallic,0,1};}
  else{c=ts_sample(m.textures[4],u,v,{0,0,0,1},true);for(unsigned j=0;j<3;++j)c[j]=ts_encode(c[j]);}
  auto base=4*(std::size_t((l/2)*cell+y)*out.width+(l%2)*cell+x);for(unsigned j=0;j<4;++j)out.rgba8[base+j]=std::uint8_t(std::lround(std::clamp(c[j],0.f,1.f)*255.f));
 }}return out;
}
inline MaterialDefinition make_terrain_splat(std::array<MaterialDefinition const*,4> const& ls) {
 MaterialDefinition m;m.base_color={1,1,1,1};m.roughness=m.metallic=1.f;m.graph_shader_defines="#define NS_TERRAIN_SPLAT 1\n";
 for(unsigned slot:{0u,1u,2u,4u})m.textures[slot]=terrain_splat_atlas(ls,slot);return m;
}
}
