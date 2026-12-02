#pragma once
// Independent discrete geometric oracle for real GPU-rendered cloth vertices.
// Diagnostic only: no simulation, no admission and no claim of continuous contact.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>
namespace cloth_geometry_qa {
struct V {double x,y,z;double operator[](int k)const{return k==0?x:k==1?y:z;}};
inline V operator+(V a,V b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline V operator-(V a,V b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline V operator*(V a,double s){return {a.x*s,a.y*s,a.z*s};}
inline double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline double segment_distance2(V p,V a,V b){
 auto d=b-a;double q=dot(d,d);auto v=p-(a+d*(q>1.e-24?std::clamp(dot(p-a,d)/q,0.,1.):0.));return dot(v,v);
}
inline double triangle_distance2(V p,V a,V b,V c){
 auto u=b-a,v=c-a,n=cross(u,v);double nn=dot(n,n);
 if(nn>1.e-24){
  auto q=p-n*(dot(p-a,n)/nn);
  if(dot(cross(b-a,q-a),n)>=0&&dot(cross(c-b,q-b),n)>=0&&dot(cross(a-c,q-c),n)>=0){
   double d=dot(p-a,n);return d*d/nn;
  }
 }
 return std::min({segment_distance2(p,a,b),segment_distance2(p,b,c),segment_distance2(p,c,a)});
}
inline bool strict_crossing(V a,V b,V x,V y,V z){
 auto d=b-a,u=y-x,v=z-x,p=cross(d,v);double det=dot(u,p);
 if(std::abs(det)<1.e-15)return false;
 auto t=a-x,q=cross(t,u);double i=dot(t,p)/det,j=dot(d,q)/det,k=dot(v,q)/det;
 constexpr double eps=1.e-7;
 return i>eps&&j>eps&&i+j<1-eps&&k>eps&&k<1-eps;
}
struct Cell {int x,y,z;bool operator==(Cell const& b)const{return x==b.x&&y==b.y&&z==b.z;}};
struct Hash {size_t operator()(Cell c)const{return size_t(uint32_t(c.x)*73856093u^uint32_t(c.y)*19349663u^uint32_t(c.z)*83492791u);}};
struct Box {V lo,hi;};
inline Box box(V a,V b,V c,double margin=0){
 return {{std::min({a.x,b.x,c.x})-margin,std::min({a.y,b.y,c.y})-margin,std::min({a.z,b.z,c.z})-margin},
 {std::max({a.x,b.x,c.x})+margin,std::max({a.y,b.y,c.y})+margin,std::max({a.z,b.z,c.z})+margin}};
}
inline Cell cell(V v){return {int(std::floor(v.x/.024)),int(std::floor(v.y/.024)),int(std::floor(v.z/.024))};}
template<class F> void cells(Box b,F fn){
 auto l=cell(b.lo),h=cell(b.hi);
 if(int64_t(h.x)-l.x>256||int64_t(h.y)-l.y>256||int64_t(h.z)-l.z>256)throw std::runtime_error("Geometry QA excessive cell range");
 for(int z=l.z;z<=h.z;++z)for(int y=l.y;y<=h.y;++y)for(int x=l.x;x<=h.x;++x)fn(Cell{x,y,z});
}
struct Stats{
 uint64_t frames=0,vertex_triangle_tests=0,near_pairs=0,new_near_violations=0,edge_triangle_tests=0,strict_crossings=0,new_crossings=0;
 double max_distance_loss_m=0;
};
struct Audit {
 using Tri=std::array<uint32_t,3>;
 std::vector<Tri> tris;
 std::vector<std::array<uint32_t,2>> edges;
 std::vector<std::vector<uint32_t>> neighbors;
 std::vector<uint32_t> verts;
 explicit Audit(std::vector<NorthStarDeformTriangle> const& source,std::vector<uint32_t> const& groups):neighbors(groups.size()){
  std::unordered_set<uint64_t> seen;
  for(auto t:source){
   if(t.a==t.b||t.b==t.c||t.c==t.a)continue;
   tris.push_back({t.a,t.b,t.c});
   for(auto e:{std::array<uint32_t,2>{t.a,t.b},{t.b,t.c},{t.c,t.a}}){
    if(e[0]>e[1])std::swap(e[0],e[1]);
    if(seen.insert((uint64_t(e[0])<<32)|e[1]).second){
     neighbors.at(e[0]).push_back(e[1]);neighbors.at(e[1]).push_back(e[0]);
     if(groups.at(e[0])!=UINT32_MAX||groups.at(e[1])!=UINT32_MAX)edges.push_back(e);
    }
   }
  }
  for(uint32_t i=0;i<groups.size();++i){
   std::sort(neighbors[i].begin(),neighbors[i].end());
   if(groups[i]!=UINT32_MAX)verts.push_back(i);
  }
 }
 template<class Mesh> void sample(Mesh const& baseline,Mesh const& output,Stats& stats)const{
  if(baseline.size()!=neighbors.size()||output.size()!=baseline.size())throw std::runtime_error("Geometry QA topology mismatch");
  auto positions=[](auto const& mesh){
   std::vector<V> v;v.reserve(mesh.size());
   for(auto const& p:mesh){
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||std::abs(p.x)>10000||std::abs(p.y)>10000||std::abs(p.z)>10000)throw std::runtime_error("Geometry QA invalid vertex");
    v.push_back({p.x,p.y,p.z});
   }
   return v;
  };
  auto a=positions(baseline),b=positions(output);
  constexpr double radius=.004,tolerance=.00008;
  std::unordered_map<Cell,std::vector<uint32_t>,Hash> grid;
  for(uint32_t j=0;j<tris.size();++j){auto t=tris[j];cells(box(b[t[0]],b[t[1]],b[t[2]],radius),[&](Cell k){grid[k].push_back(j);});}
  for(auto i:verts){
   auto it=grid.find(cell(b[i]));if(it==grid.end())continue;
   for(auto j:it->second){
    auto t=tris[j];bool adjacent=false;
    for(auto v:t)if(v==i||std::binary_search(neighbors[i].begin(),neighbors[i].end(),v)){adjacent=true;break;}
    if(adjacent)continue;
    ++stats.vertex_triangle_tests;
    double d2=triangle_distance2(b[i],b[t[0]],b[t[1]],b[t[2]]);
    if(d2>=radius*radius)continue;
    ++stats.near_pairs;
    double base=std::sqrt(triangle_distance2(a[i],a[t[0]],a[t[1]],a[t[2]]));
    double loss=std::min(radius,base)-std::sqrt(d2);
    stats.max_distance_loss_m=std::max(stats.max_distance_loss_m,loss);
    if(loss>tolerance)++stats.new_near_violations;
   }
  }
  std::vector<uint32_t> stamps(tris.size(),0);uint32_t serial=0;
  for(auto e:edges){
   ++serial;cells(box(b[e[0]],b[e[1]],b[e[1]]),[&](Cell k){
    auto it=grid.find(k);if(it==grid.end())return;
    for(auto j:it->second){
     if(stamps[j]==serial)continue;stamps[j]=serial;
     auto t=tris[j];if(std::find(t.begin(),t.end(),e[0])!=t.end()||std::find(t.begin(),t.end(),e[1])!=t.end())continue;
     ++stats.edge_triangle_tests;
     if(strict_crossing(b[e[0]],b[e[1]],b[t[0]],b[t[1]],b[t[2]])){
      ++stats.strict_crossings;
      if(!strict_crossing(a[e[0]],a[e[1]],a[t[0]],a[t[1]],a[t[2]]))++stats.new_crossings;
     }
    }
   });
  }
  ++stats.frames;
 }
};
inline void selftest(){
 V a{0,0,0},b{1,0,0},c{0,1,0};
 if(std::abs(triangle_distance2({.2,.2,.1},a,b,c)-.01)>1.e-12||
    std::abs(triangle_distance2({1,1,0},a,b,c)-.5)>1.e-12||
    !strict_crossing({.2,.2,-1},{.2,.2,1},a,b,c)||
    strict_crossing({.2,.2,0},{.3,.3,0},a,b,c)||
    strict_crossing({1,1,-1},{1,1,1},a,b,c))
    throw std::runtime_error("Geometric oracle selftest");
}
}
