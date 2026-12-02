#pragma once
// Experimental CPU reference. No change to YDD/YMT, renderer ABI or legacy poses.
#include <northstarcpp/native_model.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <map>
#include <array>
#include <set>
namespace northstarcpp::deformation {
using math::float3; using math::float4; using math::float4x4; using math::quaternion;
inline quaternion scale(quaternion q,float s){return quaternion(float4{q.x*s,q.y*s,q.z*s,q.w*s});}
inline float dot(quaternion a,quaternion b){return a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w;}
// Hamilton product explicitly, independent of engine operator conventions.
inline quaternion mul(quaternion a,quaternion b){
 return quaternion(float4{a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z});
}
inline quaternion conj(quaternion q){return quaternion(float4{-q.x,-q.y,-q.z,q.w});}
inline float3 translation(float4x4 const& m){return {m.elements[3][0],m.elements[3][1],m.elements[3][2]};}
inline bool rigid(float4x4 const& m){
 for(int i=0;i<4;++i)for(int j=0;j<4;++j)if(!std::isfinite(m.elements[i][j]))return false;
 for(int i=0;i<3;++i){
  if(std::abs(m.elements[i][3])>1.e-4f)return false;
  for(int j=0;j<3;++j){float d=0;for(int k=0;k<3;++k)d+=m.elements[i][k]*m.elements[j][k];if(std::abs(d-(i==j?1.f:0.f))>2.e-3f)return false;}
 }
 float3 a{m.elements[0][0],m.elements[0][1],m.elements[0][2]},b{m.elements[1][0],m.elements[1][1],m.elements[1][2]},c{m.elements[2][0],m.elements[2][1],m.elements[2][2]};
 return std::abs(math::dot_product(math::cross_product(a,b),c)-1.f)<.003f&&std::abs(m.elements[3][3]-1.f)<.0001f;
}
// Standard Hamilton quaternion from a row-vector transform (transpose of
// the column-vector rotation). Explicit round-trip tested against engine.
inline quaternion rotation(float4x4 const& m){
 float a=m.elements[0][0],b=m.elements[1][1],c=m.elements[2][2],x,y,z,w;
 if(a+b+c>0){float s=2*std::sqrt(1+a+b+c);w=.25f*s;x=(m.elements[1][2]-m.elements[2][1])/s;y=(m.elements[2][0]-m.elements[0][2])/s;z=(m.elements[0][1]-m.elements[1][0])/s;}
 else if(a>b&&a>c){float s=2*std::sqrt(1+a-b-c);w=(m.elements[1][2]-m.elements[2][1])/s;x=.25f*s;y=(m.elements[0][1]+m.elements[1][0])/s;z=(m.elements[0][2]+m.elements[2][0])/s;}
 else if(b>c){float s=2*std::sqrt(1+b-a-c);w=(m.elements[2][0]-m.elements[0][2])/s;x=(m.elements[0][1]+m.elements[1][0])/s;y=.25f*s;z=(m.elements[1][2]+m.elements[2][1])/s;}
 else{float s=2*std::sqrt(1+c-a-b);w=(m.elements[0][1]-m.elements[1][0])/s;x=(m.elements[0][2]+m.elements[2][0])/s;y=(m.elements[1][2]+m.elements[2][1])/s;z=.25f*s;}
 return quaternion(float4{x,y,z,w}).normalize();
}
inline float3 rotate(quaternion q,float3 v){
 auto p=mul(mul(q,quaternion(float4{v.x,v.y,v.z,0})),conj(q));return {p.x,p.y,p.z};
}
inline float4x4 matrix(quaternion q,float3 t){
 float4x4 m;m.identity();
 for(int i=0;i<3;++i){float3 axis{0,0,0};axis[i]=1;auto v=rotate(q,axis);for(int j=0;j<3;++j)m.elements[i][j]=v[j];}
 for(int j=0;j<3;++j)m.elements[3][j]=t[j];return m;
}
struct SwingTwist {quaternion swing,twist;};
inline SwingTwist swing_twist(quaternion q,float3 axis){
 if(!q.valid()||q.magnitude()<1.e-6f||!axis.valid()||axis.magnitude()<1.e-6f)throw std::invalid_argument("Invalid swing/twist input");
 q.normalize();axis.normalize();float p=q.x*axis.x+q.y*axis.y+q.z*axis.z;
 quaternion twist(float4{axis.x*p,axis.y*p,axis.z*p,q.w});
 if(twist.magnitude()<1.e-6f)twist.identity();else twist.normalize();
 return {mul(q,conj(twist)).normalize(),twist};
}
inline quaternion blend_rotation(quaternion a,quaternion b,float w){
 if(dot(a,b)<0)b=scale(b,-1);
 float d=std::clamp(dot(a,b),-1.f,1.f);
 if(d>.9995f)return (scale(a,1-w)+scale(b,w)).normalize();
 float angle=std::acos(d),s=std::sin(angle);
 return (scale(a,std::sin((1-w)*angle)/s)+scale(b,std::sin(w*angle)/s)).normalize();
}
struct SolverStats {size_t rigid_drivers=0,affine_fallbacks=0;};
// Re-evaluate only authored helper palettes from immutable primary matrices.
// Preserves bind pivot trajectory and orthonormal rotation, not a RED4 solver.
inline SolverStats solve_rigid_helpers(Skeleton const& rig,std::vector<float4x4>& palette,size_t primary=71,bool anatomical=false){
 if(palette.size()!=rig.joints.size()||rig.inverse_bind.size()!=palette.size())throw std::invalid_argument("Invalid deformation palette");
 SolverStats stats;
 for(auto const& rule:rig.secondary_palette_constraints){
  if(rule.bone<primary||rule.bone>=palette.size()||rule.source_a>=primary||rule.source_b>=primary)continue;
  float4x4 bind;if(!bind.try_invert(rig.inverse_bind[rule.bone]))throw std::runtime_error("Invalid helper bind");
  auto p=translation(bind);float w=rule.source_b_weight;
  auto ia=size_t(rule.source_a),ib=size_t(rule.source_b);
  float3 axis{0,0,0};bool separate=false;
  auto origin=[&](size_t i){float4x4 m;if(i>=primary||!m.try_invert(rig.inverse_bind[i]))throw std::runtime_error("Invalid anatomical source");return translation(m);};
  auto smooth=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3.f-2.f*x);};
  if(anatomical){
   auto const& name=rig.joints[rule.bone].name;
   std::string side=name.rfind("l_",0)==0?"Left":name.rfind("r_",0)==0?"Right":"";
   if(!side.empty()&&(name.find("_thigh_")!=std::string::npos||name.find("_leg_back_")!=std::string::npos)){
    auto hip=rig.joint_index("Hips"),thigh=rig.joint_index(side+"UpLeg"),knee=rig.joint_index(side+"Leg");
    if(hip<primary&&thigh<primary&&knee<primary){
     axis=origin(knee)-origin(thigh);float len2=math::dot_product(axis,axis);
     if(len2>1.e-6f){
      float fraction=math::dot_product(p-origin(thigh),axis)/len2;
      ia=hip;ib=thigh;w=.15f+.85f*smooth(fraction);separate=true;
     }
    }
   }else if(!side.empty()&&(name.find("_groin_")!=std::string::npos||name.find("_buttock_")!=std::string::npos)){
    auto thigh=rig.joint_index(side+"UpLeg"),knee=rig.joint_index(side+"Leg");
    if(thigh<primary&&knee<primary){axis=origin(knee)-origin(thigh);w=.2f;separate=true;}
   }else if(name.find("_Wrist_")!=std::string::npos||name.find("_SHL_")!=std::string::npos||name.find("_calf_")!=std::string::npos){
    axis=origin(ib)-origin(ia);separate=true;
   }
  }
  auto const& a=palette[ia];auto const& b=palette[ib];
  if(!rigid(a)||!rigid(b)){++stats.affine_fallbacks;continue;}
  auto qa=rotation(a),qb=rotation(b);
  auto q=blend_rotation(qa,qb,w);
  if(separate&&axis.magnitude()>1.e-4f){
   if(dot(qa,qb)<0)qb=scale(qb,-1);
   auto st=swing_twist(mul(conj(qa),qb),axis);
   quaternion identity;identity.identity();
   q=mul(qa,mul(blend_rotation(identity,st.swing,w),blend_rotation(identity,st.twist,smooth(w)))).normalize();
  }
  auto target=a.transform_position(p)*(1-w)+b.transform_position(p)*w;
  palette[rule.bone]=matrix(q,target-rotate(q,p));++stats.rigid_drivers;
 }
 return stats;
}
struct Dual {quaternion real,dual;bool valid=false;};
inline Dual dual_quat(float4x4 const& m){
 if(!rigid(m))return {};
 auto q=rotation(m);auto t=translation(m);
 return {q,scale(mul(quaternion(float4{t.x,t.y,t.z,0}),q),.5f),true};
}
struct SkinStats {size_t dual_vertices=0,linear_fallbacks=0;};
// Preserve legacy LBS for nonrigid matrices (scale, reflection, shear).
// Uses mesh-local remapped palettes and never changes weights, UVs or topology.
inline MeshAsset skin_dual_cpu(NativeModelResource const& model,std::vector<float4x4> const& palette,SkinStats& stats){
 if(!model.has_skin()||palette.size()!=model.skeleton->joints.size())throw std::invalid_argument("Invalid DQ skin input");
 std::vector<float4x4> local;remap_skin_palette_to_mesh(local,palette,model.mesh_to_skeleton);
 std::vector<Dual> dq;dq.reserve(local.size());for(auto const& m:local)dq.push_back(dual_quat(m));
 auto out=skin_native_model_cpu(model,palette);
 for(size_t i=0;i<model.mesh.vertices.size();++i){
  auto const& skin=model.vertex_skin[i];quaternion real(float4{0,0,0,0}),dual(float4{0,0,0,0}),ref;bool have=false,ok=true;
  for(int k=0;k<8;++k){
   float w=skin.weights[k];if(w<=0)continue;
   auto id=skin.joints[k];if(id>=dq.size()||!dq[id].valid){ok=false;break;}
   auto const& d=dq[id];if(!have){ref=d.real;have=true;}if(dot(ref,d.real)<0)w=-w;
   real+=scale(d.real,w);dual+=scale(d.dual,w);
  }
  float len=real.magnitude();
  if(!ok||!have||len<1.e-6f){++stats.linear_fallbacks;continue;}
  real=scale(real,1/len);dual=scale(dual,1/len);dual=dual-scale(real,dot(real,dual));
  auto t=scale(mul(dual,conj(real)),2);
  auto const& src=model.mesh.vertices[i];auto p=rotate(real,src.position)+float3{t.x,t.y,t.z};
  auto n=rotate(real,src.normal);
  if(!p.valid()||!n.valid()){++stats.linear_fallbacks;continue;}
  out.vertices[i].position=p;out.vertices[i].normal=n;++stats.dual_vertices;
 }
 if(!out.vertices.empty()){
  out.minimum=out.maximum=out.vertices.front().position;
  for(auto const& v:out.vertices)for(int j=0;j<3;++j){out.minimum[j]=std::min(out.minimum[j],v.position[j]);out.maximum[j]=std::max(out.maximum[j],v.position[j]);}
 }
 return out;
}

struct CorrectiveStats {size_t moved_vertices=0;float max_displacement=0;};
// CPU-only bounded pose-space surface correction. A conservative post-skin
// strain projection for authored garment sections, not a cloth simulation.
// Bind-space edge lengths, UV seams and source topology are immutable.
class GarmentCorrective {
 struct Edge {size_t a,b;float rest;};
 std::vector<std::vector<size_t>> groups_;
 std::vector<Edge> edges_;
 std::vector<std::array<size_t,3>> triangles_;
 std::vector<size_t> group_of_;
 size_t count_=0;
public:
 explicit GarmentCorrective(MeshAsset const& bind):group_of_(bind.vertices.size(),size_t(-1)),count_(bind.vertices.size()){
  for(auto const& sec:bind.sections){
   if(sec.name.find("shirt_")!=0&&sec.name.find("pants_")!=0)continue;
   if(sec.first_index>bind.indices.size()||sec.index_count>bind.indices.size()-sec.first_index||sec.index_count%3)throw std::invalid_argument("Invalid corrective section");
   std::map<std::array<long long,3>,size_t> welded;std::set<std::pair<size_t,size_t>> unique;
   auto group=[&](size_t i){
    if(i>=count_)throw std::invalid_argument("Invalid corrective index");
    if(group_of_[i]!=size_t(-1))return group_of_[i];
    auto p=bind.vertices[i].position;
    std::array<long long,3> key{std::llround(p.x*100000),std::llround(p.y*100000),std::llround(p.z*100000)};
    auto found=welded.find(key);size_t g;
    if(found==welded.end()){g=groups_.size();welded.emplace(key,g);groups_.push_back({});}else g=found->second;
    group_of_[i]=g;groups_[g].push_back(i);return g;
   };
   for(size_t k=sec.first_index;k<sec.first_index+sec.index_count;k+=3){
    std::array<size_t,3> ids{bind.indices[k],bind.indices[k+1],bind.indices[k+2]};
    triangles_.push_back(ids);
    for(int e=0;e<3;++e){
     auto i=ids[e],j=ids[(e+1)%3];auto a=group(i),b=group(j);
     if(a==b)continue;if(a>b)std::swap(a,b);if(!unique.emplace(a,b).second)continue;
     float l=(bind.vertices[i].position-bind.vertices[j].position).magnitude();
     if(l>=.0005f)edges_.push_back({a,b,l});
    }
   }
  }
 }
 // Immutable GPU topology. Color batches have no shared endpoints;
 // within each dispatch all edges are independent.
 struct GpuRange {std::uint32_t start,count;};
 struct GpuEdge {std::uint32_t a,b;float rest;std::uint32_t pad;};
 struct GpuTopology {
  std::vector<GpuRange> groups,colors,adjacency;
  std::vector<std::uint32_t> members,vertex_group,faces;
  std::vector<GpuEdge> edges;
  std::vector<std::array<std::uint32_t,4>> triangles;
 };
 GpuTopology gpu_topology()const{
  GpuTopology t;
  for(auto const& g:groups_){
   t.groups.push_back({std::uint32_t(t.members.size()),std::uint32_t(g.size())});
   for(auto i:g)t.members.push_back(std::uint32_t(i));
  }
  for(auto g:group_of_)t.vertex_group.push_back(g==size_t(-1)?UINT32_MAX:std::uint32_t(g));
  std::vector<std::set<unsigned>> used(groups_.size());
  std::vector<std::vector<GpuEdge>> colors;
  for(auto e:edges_){
   unsigned c=0;while(used[e.a].count(c)||used[e.b].count(c))++c;
   used[e.a].insert(c);used[e.b].insert(c);
   if(c>=colors.size())colors.resize(c+1);
   colors[c].push_back({std::uint32_t(e.a),std::uint32_t(e.b),e.rest,0});
  }
  for(auto const& c:colors){t.colors.push_back({std::uint32_t(t.edges.size()),std::uint32_t(c.size())});t.edges.insert(t.edges.end(),c.begin(),c.end());}
  std::vector<std::vector<std::uint32_t>> adj(count_);
  for(auto a:triangles_){
   auto id=std::uint32_t(t.triangles.size());
   t.triangles.push_back({std::uint32_t(a[0]),std::uint32_t(a[1]),std::uint32_t(a[2]),0});
   for(auto i:a)adj[i].push_back(id);
  }
  for(auto const& a:adj){t.adjacency.push_back({std::uint32_t(t.faces.size()),std::uint32_t(a.size())});t.faces.insert(t.faces.end(),a.begin(),a.end());}
  return t;
 }
 CorrectiveStats apply(MeshAsset& posed,float max_offset=.025f,float max_stretch=1.5f,unsigned iterations=16, bool colored=false, GpuTopology const* cached_topology=nullptr)const{
  if(posed.vertices.size()!=count_||!std::isfinite(max_offset)||max_offset<0||max_offset>.05f||!std::isfinite(max_stretch)||max_stretch<1.f||max_stretch>3.f||iterations>32)throw std::invalid_argument("Invalid corrective settings");
  std::vector<float3> anchor(groups_.size(),{0,0,0}),x,delta;
  for(size_t g=0;g<groups_.size();++g){for(auto i:groups_[g])anchor[g]+=posed.vertices[i].position;anchor[g]/=float(groups_[g].size());}
  x=anchor;
  auto bound=[&](size_t g){auto d=x[g]-anchor[g];float l=d.magnitude();if(l>max_offset)x[g]=anchor[g]+d*(max_offset/l);};
  auto topology=colored&&!cached_topology?gpu_topology():GpuTopology{};
  std::vector<Edge> sorted;
  if(colored)for(auto e:(cached_topology?cached_topology->edges:topology.edges))sorted.push_back({e.a,e.b,e.rest});
  auto const& order=colored?sorted:edges_;
  for(unsigned it=0;it<iterations;++it){
   // Alternating deterministic sweeps reduce directional ordering bias.
   for(size_t k=0;k<order.size();++k){
    auto const& e=order[it%2?order.size()-1-k:k];auto d=x[e.b]-x[e.a];float l=d.magnitude(),limit=e.rest*max_stretch;
    if(l<=limit||l<1.e-7f)continue;
    auto step=d*((l-limit)*.42f/l);x[e.a]+=step;x[e.b]-=step;bound(e.a);bound(e.b);
   }
  }
  CorrectiveStats stats;std::vector<float3> old(count_,{0,0,0}),norm_delta(count_,{0,0,0});
  for(size_t g=0;g<groups_.size();++g)for(auto i:groups_[g]){
   auto& v=posed.vertices[i];old[i]=v.position;
   auto d=x[g]-v.position;float l=d.magnitude();
   if(l>max_offset)d*=max_offset/l;
   l=d.magnitude();if(l>1.e-6f){v.position+=d;++stats.moved_vertices;stats.max_displacement=std::max(stats.max_displacement,l);}
  }
  // Preserve authored normals on untouched vertices; apply local face-normal
  // change rather than replacing original hard edges with smoothed normals.
  for(auto t:triangles_){
   auto before=math::cross_product(old[t[1]]-old[t[0]],old[t[2]]-old[t[0]]);
   auto after=math::cross_product(posed.vertices[t[1]].position-posed.vertices[t[0]].position,posed.vertices[t[2]].position-posed.vertices[t[0]].position);
   auto a=before.magnitude(),b=after.magnitude();if(a<1.e-10f||b<1.e-10f)continue;
   auto diff=(after*(1.f/b)-before*(1.f/a))*a;for(auto i:t)norm_delta[i]+=diff;
  }
  // Use a conservative normal update weighted by the local displacement;
  // normals remain original for all untouched geometry.
  std::vector<float> area(count_,0);
  for(auto t:triangles_){float a=math::cross_product(old[t[1]]-old[t[0]],old[t[2]]-old[t[0]]).magnitude();for(auto i:t)area[i]+=a;}
  for(auto const& g:groups_)for(auto i:g)if(area[i]>1.e-10f&&(posed.vertices[i].position-old[i]).magnitude()>1.e-6f){
   auto n=posed.vertices[i].normal+norm_delta[i]*(1.f/area[i]);if(n.magnitude()>1.e-6f)posed.vertices[i].normal=n*(1.f/n.magnitude());
  }
  if(!posed.vertices.empty()){posed.minimum=posed.maximum=posed.vertices.front().position;for(auto const& v:posed.vertices)for(int j=0;j<3;++j){posed.minimum[j]=std::min(posed.minimum[j],v.position[j]);posed.maximum[j]=std::max(posed.maximum[j],v.position[j]);}}
  return stats;
 }
};
} // namespace northstarcpp::deformation
