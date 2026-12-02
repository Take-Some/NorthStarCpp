#include "../engine/northstarcpp/modules/render/shared/deferred/gbuffer_semantics.hpp"
#include "../engine/northstarcpp/modules/render/shared/fog/height_fog.hpp"
#include "../engine/northstarcpp/modules/render/shared/occlusion/visibility_pass.hpp"
#include "../engine/northstarcpp/modules/render/d3d12/renderer_pass_graph.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <cstdio>
#define REQUIRE(x) do {if(!(x))throw std::runtime_error(#x);}while(0)

namespace {
struct TestVector {
  double x,y,z;
  TestVector operator+(TestVector b) const {return {x+b.x,y+b.y,z+b.z};}
  TestVector operator-(TestVector b) const {return {x-b.x,y-b.y,z-b.z};}
  TestVector operator*(double s) const {return {x*s,y*s,z*s};}
};
double dot(TestVector a,TestVector b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
TestVector cross(TestVector a,TestVector b) {
  return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
TestVector rotate(TestVector v,TestVector axis,double angle) {
  // Rodrigues rotation keeps the oracle independent of the culler's basis.
  return v*std::cos(angle)+cross(axis,v)*std::sin(angle)+
      axis*(dot(axis,v)*(1.0-std::cos(angle)));
}
TestVector world_point(northstarcpp::render::VisibilityView const& view,
                       TestVector local) {
  return rotate(rotate(local,{1,0,0},-double(view.pitch)),{0,1,0},view.yaw)+
      TestVector{view.x,view.y,view.z};
}
struct TestPlane {TestVector normal,point,face_center;};
std::array<TestPlane,6> geometric_frustum(
    northstarcpp::render::VisibilityView const& view) {
  // Construct actual frustum faces, then normalize their cross products.
  // No side-plane slope or sphere allowance from VisibilityPass is reused.
  std::array<TestVector,8> corners{};
  const double height=std::tan(double(view.vertical_fov_radians)*.5);
  for(unsigned end=0;end<2;++end) {
    const double z=end?view.far_clip:view.near_clip;
    const double y=z*height,x=y*view.aspect;
    corners[end*4+0]=world_point(view,{-x,-y,z});
    corners[end*4+1]=world_point(view,{x,-y,z});
    corners[end*4+2]=world_point(view,{x,y,z});
    corners[end*4+3]=world_point(view,{-x,y,z});
  }
  const unsigned faces[6][4]={{0,1,2,3},{4,5,6,7},{0,3,7,4},
                              {1,2,6,5},{0,1,5,4},{3,2,6,7}};
  const auto inside=world_point(view,{0,0,(double(view.near_clip)+view.far_clip)*.5});
  std::array<TestPlane,6> planes{};
  for(unsigned i=0;i<planes.size();++i) {
    const auto a=corners[faces[i][0]],b=corners[faces[i][1]],c=corners[faces[i][2]];
    auto normal=cross(b-a,c-a);
    normal=normal*(1.0/std::sqrt(dot(normal,normal)));
    if(dot(normal,inside-a)<0.0)normal=normal*-1.0;
    planes[i]={normal,a,(a+b+c+corners[faces[i][3]])*.25};
  }
  return planes;
}
double minimum_plane_distance(std::array<TestPlane,6> const& planes,
                              northstarcpp::render::VisibilitySphere sphere) {
  double minimum=std::numeric_limits<double>::infinity();
  for(auto const& plane:planes)
    minimum=std::min(minimum,dot(plane.normal,
        TestVector{sphere.x,sphere.y,sphere.z}-plane.point));
  return minimum;
}
northstarcpp::render::VisibilitySphere test_sphere(TestVector point,float radius) {
  return {float(point.x),float(point.y),float(point.z),radius};
}
void verify_visibility() {
  using namespace northstarcpp::render;
  VisibilityView standard;
  standard.aspect=16.f/9.f;
  standard.near_clip=.5f;standard.far_clip=100.f;
  std::array<VisibilityView,6> views{};
  views.fill(standard);
  views[1].aspect=32.f/9.f;
  views[2].aspect=21.f/9.f;views[2].vertical_fov_radians=2.8f;
  views[3].aspect=.5f;views[3].vertical_fov_radians=.4f;
  views[4].x=123.f;views[4].y=-45.f;views[4].z=80.f;
  views[4].yaw=.87f;views[4].pitch=-.43f;
  views[5].aspect=32.f/9.f;views[5].vertical_fov_radians=3.f;
  std::mt19937 random(0x435349u);
  std::uniform_real_distribution<float> unit(0.f,1.f);
  for(auto const& view:views) {
    const auto planes=geometric_frustum(view);
    VisibilityPass boundaries(view);
    for(auto const& plane:planes) {
      // Touch each face from outside. Round radius upward by one float ULP
      // after converting the world center to float so the actual test sphere
      // intersects the face. Wide side planes exposed the old radius*2 bug.
      auto tangent=test_sphere(plane.face_center-plane.normal*.25,.25f);
      tangent.radius=std::nextafter(float(-minimum_plane_distance(planes,tangent)),
                                    std::numeric_limits<float>::infinity());
      REQUIRE(minimum_plane_distance(planes,tangent)>=-double(tangent.radius));
      REQUIRE(boundaries.visible(tangent));
      const auto outside=test_sphere(plane.face_center-plane.normal*.35,.25f);
      REQUIRE(minimum_plane_distance(planes,outside)<-double(outside.radius));
      REQUIRE(!boundaries.visible(outside));
    }
    const auto boundary_stats=boundaries.counters();
    REQUIRE(boundary_stats.tested==12 && boundary_stats.accepted==6 &&
            boundary_stats.culled==6 && boundary_stats.invalid==0);

    VisibilityPass sampled(view);
    unsigned accepted=0;
    const double height=view.far_clip*std::tan(double(view.vertical_fov_radians)*.5);
    for(unsigned i=0;i<4096;++i) {
      const auto sphere=test_sphere(world_point(view,{
          (unit(random)*4.0-2.0)*height*view.aspect,
          (unit(random)*4.0-2.0)*height,
          (unit(random)*1.3-.1)*view.far_clip}),unit(random)*view.far_clip*.05f);
      const bool expected=minimum_plane_distance(planes,sphere)>=-double(sphere.radius);
      REQUIRE(sampled.visible(sphere)==expected);
      accepted+=expected?1u:0u;
    }
    const auto sampled_stats=sampled.counters();
    REQUIRE(sampled_stats.tested==4096 && sampled_stats.accepted==accepted &&
            sampled_stats.culled==4096-accepted && sampled_stats.invalid==0);
  }

  VisibilityPass clip(standard);
  REQUIRE(clip.visible({0,0,.25f,.25f})); // exact near-plane tangency
  REQUIRE(!clip.visible({0,0,.249f,.25f}));
  REQUIRE(clip.visible({0,0,100.25f,.25f})); // exact far-plane tangency
  REQUIRE(!clip.visible({0,0,100.251f,.25f}));
  REQUIRE(clip.visible({0,0,.5f,0}));
  REQUIRE(clip.visible({0,0,100.f,0}));
  REQUIRE(clip.visible({0,0,-.25f,1.f})); // sphere crosses the near plane

  const float nan=std::numeric_limits<float>::quiet_NaN();
  const float infinity=std::numeric_limits<float>::infinity();
  const auto invalid_view=[](VisibilityView view) {
    VisibilityPass pass(view);
    REQUIRE(pass.visible({100000.f,0,-1000.f,0}));
    REQUIRE(pass.visible({0,0,0,-1}));
    const auto stats=pass.counters();
    REQUIRE(stats.tested==2 && stats.accepted==2 && stats.invalid==2 && stats.culled==0);
  };
  const std::array<float VisibilityView::*,9> fields={
      &VisibilityView::x,&VisibilityView::y,&VisibilityView::z,
      &VisibilityView::yaw,&VisibilityView::pitch,&VisibilityView::vertical_fov_radians,
      &VisibilityView::aspect,&VisibilityView::near_clip,&VisibilityView::far_clip};
  for(auto field:fields)for(float value:{nan,infinity,-infinity}) {
    auto view=standard;view.*field=value;invalid_view(view);
  }
  for(float value:{0.f,-1.f}) {
    auto view=standard;view.aspect=value;invalid_view(view);
    view=standard;view.near_clip=value;invalid_view(view);
  }
  for(float value:{.01f,3.14f}) {
    auto view=standard;view.vertical_fov_radians=value;invalid_view(view);
  }
  for(float value:{0.f,standard.near_clip}) {
    auto view=standard;view.far_clip=value;invalid_view(view);
  }
  VisibilityPass invalid_spheres(standard);
  const VisibilitySphere invalid[]={
      {nan,0,0,1},{0,infinity,0,1},{0,0,-infinity,1},
      {0,0,0,nan},{0,0,0,infinity},{0,0,0,-1}};
  for(auto sphere:invalid)REQUIRE(invalid_spheres.visible(sphere));
  REQUIRE(!invalid_spheres.visible({0,0,200,0}));
  const auto stats=invalid_spheres.counters();
  REQUIRE(stats.tested==7 && stats.invalid==6 && stats.accepted==6 && stats.culled==1);

  // Finite float extremes remain valid; subtraction and aspect products must
  // not overflow into NaNs and accidentally change the culling decision.
  auto extreme=standard;
  extreme.x=-std::numeric_limits<float>::max();
  extreme.z=-std::numeric_limits<float>::max();
  VisibilityPass distant(extreme);
  REQUIRE(!distant.visible({std::numeric_limits<float>::max(),0,
                            std::numeric_limits<float>::max(),0}));
  REQUIRE(distant.counters().invalid==0);
  extreme=standard;extreme.aspect=std::numeric_limits<float>::max();
  VisibilityPass wide(extreme);
  REQUIRE(wide.visible({std::numeric_limits<float>::max(),0,10,0}));
  REQUIRE(wide.counters().invalid==0);
}
} // namespace

int main(){
  using namespace northstarcpp::render;
  verify_visibility();
  REQUIRE(gbuffer_color_count(GbufferVersion::Legacy)==3);
  REQUIRE(gbuffer_color_count(GbufferVersion::Extended)==4);
  REQUIRE(gbuffer_bytes_per_pixel(GbufferVersion::Extended)==24);
  REQUIRE(gbuffer_bytes_per_pixel(GbufferVersion::Extended,true)==20);
  REQUIRE(gbuffer_bytes_per_pixel(GbufferVersion::Legacy,true)==16);
  REQUIRE(parse_gbuffer_debug("material_ao")==GbufferDebug::MaterialAo);
  REQUIRE(parse_gbuffer_debug("clearcoat")==GbufferDebug::Clearcoat);
  REQUIRE(parse_gbuffer_debug("sheen")==GbufferDebug::Sheen);
  REQUIRE(parse_gbuffer_debug("tile_lights")==GbufferDebug::TileLightDensity);
  REQUIRE(parse_gbuffer_debug("tile_light_density")==GbufferDebug::TileLightDensity);
  REQUIRE(parse_gbuffer_debug("csm_cascades")==GbufferDebug::CascadeIndex);
  REQUIRE(parse_gbuffer_debug("cascade_index")==GbufferDebug::CascadeIndex);
  REQUIRE(parse_gbuffer_debug("bad_name")==GbufferDebug::Off);
  namespace D=northstarcpp::render::d3d12::detail;
  auto graph=D::build_frame_graph(true,true,true,true,true);
  auto const& passes=graph.passes();
  auto const& resources=graph.resources();
  auto const& geometry=passes.at(1);
  REQUIRE(resources.at(static_cast<unsigned>(D::FrameResource::GBufferAuxiliary)).name==
      "G-buffer v2 auxiliary");
  auto aux=static_cast<ResourceId>(D::FrameResource::GBufferAuxiliary);
  auto depth=static_cast<ResourceId>(D::FrameResource::Depth);
  REQUIRE(std::find(geometry.writes.begin(),geometry.writes.end(),aux)!=geometry.writes.end());
  REQUIRE(std::find(passes.at(2).reads.begin(),passes.at(2).reads.end(),aux)!=
      passes.at(2).reads.end());
  auto const& alpha=passes.at(3);
  REQUIRE(alpha.name=="forward translucency");
  REQUIRE(std::find(alpha.reads.begin(),alpha.reads.end(),depth)!=alpha.reads.end());
  REQUIRE(std::find(alpha.writes.begin(),alpha.writes.end(),depth)==alpha.writes.end());
  REQUIRE(std::any_of(alpha.usages.begin(),alpha.usages.end(),
      [=](auto const& usage){return usage.resource==depth &&
          usage.access==ResourceAccess::DepthRead;}));
  REQUIRE(passes.size()==10); // shadow/gbuffer/lighting/alpha/motion/fx4/present
  auto compiled=graph.compile();
  REQUIRE(compiled.passes.size()==passes.size());
  REQUIRE(compiled.lifetimes[aux].second>=2);
  // Inactive effects create no uninitialized reads or hidden material draws.
  auto minimal=D::build_frame_graph(false,false,false,false,false);
  REQUIRE(minimal.compile().passes.size()==9);
  auto resident=D::build_frame_graph(true,true,true,true,true,true);
  auto rp=resident.compile();auto v=static_cast<ResourceId>(D::FrameResource::CharacterVertices);
  REQUIRE(resident.passes().front().name=="character deformation");
  REQUIRE(resident.resources().at(v).kind==ResourceKind::Buffer);
  REQUIRE(rp.passes.size()==11);
  REQUIRE(rp.lifetimes[v].first==0 && rp.lifetimes[v].second==2);
  REQUIRE(rp.passes[0].transitions.size()==1);
  REQUIRE(rp.passes[0].transitions[0].before==ResourceAccess::VertexRead && rp.passes[0].transitions[0].after==ResourceAccess::StorageWrite);
  REQUIRE(std::any_of(rp.passes[1].transitions.begin(),rp.passes[1].transitions.end(),[v](auto const& t){return t.resource==v && t.before==ResourceAccess::StorageWrite && t.after==ResourceAccess::VertexRead;}));
  REQUIRE(std::find(resident.passes()[2].reads.begin(),resident.passes()[2].reads.end(),v)!=resident.passes()[2].reads.end());
  REQUIRE(std::none_of(rp.passes[2].transitions.begin(),rp.passes[2].transitions.end(),[v](auto const& t){return t.resource==v;}));

  REQUIRE(height_fog_extinction(0,0,0,.05f)==0);
  REQUIRE(height_fog_extinction(20,0,0,0)==0);
  auto f1=height_fog_extinction(10,0,0,.025f);
  auto f2=height_fog_extinction(80,0,0,.025f);
  auto upper=height_fog_extinction(80,25,25,.025f);
  REQUIRE(f1>0 && f2>f1 && f2<=.96f && upper<f2);
  REQUIRE(std::isfinite(height_fog_extinction(100000,0,0,.25f)));
#ifdef _WIN32
  _putenv_s("NORTHSTARCPP_HEIGHT_FOG_DENSITY","0.017");
  REQUIRE(std::abs(height_fog_density_from_environment()-.017f)<1.e-5f);
  _putenv_s("NORTHSTARCPP_HEIGHT_FOG_DENSITY","nan");
  REQUIRE(height_fog_density_from_environment()==0.f);
  _putenv_s("NORTHSTARCPP_HEIGHT_FOG_DENSITY","4.5");
  REQUIRE(height_fog_density_from_environment()==0.f);
  _putenv_s("NORTHSTARCPP_HEIGHT_FOG_DENSITY","");
#endif
  std::puts("NorthStar GBuffer v2, RenderGraph/alpha-depth, fog and visibility: PASS");
  return 0;
}
