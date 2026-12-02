// Executes the shipping GLSL helper through a small scalar/vector adapter.
// Test-only API stubs supplied by test_foliage_motion.py isolate the existing
// CPU factory from unrelated engine dependencies; neither algorithm is copied.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>

struct vec3 {
    float x,y,z;
    explicit vec3(float a=0):x(a),y(a),z(a){}
    vec3(float a,float b,float c):x(a),y(b),z(c){}
    vec3& operator+=(vec3 b){x+=b.x;y+=b.y;z+=b.z;return *this;}
    vec3& operator*=(float s){x*=s;y*=s;z*=s;return *this;}
};
struct vec4 {
    float x,y,z,w;
    explicit vec4(float a=0):x(a),y(a),z(a),w(a){}
    vec4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}
};
vec3 operator+(vec3 a,vec3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
vec3 operator-(vec3 a,vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
vec3 operator*(vec3 a,float s){return {a.x*s,a.y*s,a.z*s};}
vec3 operator/(vec3 a,float s){return {a.x/s,a.y/s,a.z/s};}
float dot(vec3 a,vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
vec3 cross(vec3 a,vec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float length(vec3 a){return std::sqrt(dot(a,a));}
float clamp(float x,float a,float b){return std::clamp(x,a,b);}
float min(float a,float b){return std::min(a,b);}
int min(int a,int b){return std::min(a,b);}
float max(float a,float b){return std::max(a,b);}
int max(int a,int b){return std::max(a,b);}
float mix(float a,float b,float t){return a+(b-a)*t;}
float smoothstep(float a,float b,float x){const float t=clamp((x-a)/(b-a),0,1);return t*t*(3-2*t);}
using std::abs;using std::isinf;using std::isnan;using std::sin;using std::sqrt;

std::array<vec4,16> trail;
unsigned trail_reads=0;
vec4 read_trail(int i){if(i<0 || i>=16)throw std::runtime_error("trail index outside 0..15");++trail_reads;return trail[i];}
#define NS_FOLIAGE_TRAIL(i) read_trail(i)
#include "../engine/northstarcpp/builtInShaders/vulkan/materials/foliage_deform.glsl"
#include "../engine/northstarcpp/modules/render/shared/weather/foliage_wind.hpp"

unsigned assertions=0;
void check(bool value,char const* message){++assertions;if(!value)throw std::runtime_error(message);}
bool finite(vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
bool near(vec3 a,vec3 b,float epsilon=2.e-5f){return length(a-b)<=epsilon;}
vec3 unit(vec3 v){return v/length(v);}

NsFoliageResult evaluate(float h,vec3 root,vec3 up,float height,vec3 bend,
                        float maximum,float stiffness,bool interactive,float time,
                        int count=0,vec3 normal=vec3(1,0,0),float local_x=.1f){
    return ns_foliage_deform(vec3(local_x,h,0),root+up*(height*h),normal,root,
        vec4(bend.x,bend.y,bend.z,0),vec4(up.x/height,up.y/height,up.z/height,1),
        vec4(maximum,interactive?1.f:0.f,stiffness,.55f),vec4(time,.72f,2.4f,float(count)));
}

void roots_and_calm(){
    trail.fill(vec4(0,0,0,0));
    for(float h:{-1.f,0.f}){
        trail_reads=0;
        auto r=evaluate(h,vec3(0),vec3(0,1,0),.7f,vec3(.2f,.03f,.1f),.3f,.2f,true,1,16);
        check(near(r.position,vec3(0,.7f*h,0),0),"anchored root moved");
        check(trail_reads==0,"root fetched contact samples");
    }
    for(float h:{.1f,.5f,1.f}){
        trail_reads=0;
        auto r=evaluate(h,vec3(2,0,3),vec3(0,1,0),.7f,vec3(0),.2f,.2f,false,9,16);
        check(near(r.position,vec3(2,.7f*h,3),0),"zero wind generated motion");
        check(trail_reads==0,"wind-only vertex fetched contact samples");
    }
    auto a=evaluate(1,vec3(0),vec3(0,1,0),1,vec3(.1f,0,.03f),.2f,.1f,false,0);
    auto b=evaluate(1,vec3(0),vec3(0,1,0),1,vec3(.1f,0,.03f),.2f,.1f,false,2);
    auto c=evaluate(1,vec3(7,0,11),vec3(0,1,0),1,vec3(.1f,0,.03f),.2f,.1f,false,0);
    auto d=evaluate(1,vec3(0),vec3(0,1,0),1,vec3(.1f,0,.03f),.2f,.1f,false,0,0,vec3(1,0,0),.5f);
    check(length(a.position-vec3(0,1,0))>.01f,"wind failed to move geometry");
    check(!near(a.position,b.position,1.e-4f),"wind is not time varying");
    check(!near(a.position,c.position-vec3(7,0,11),1.e-4f),"instance phases are synchronized");
    check(!near(a.position,d.position,1.e-4f),"tips within one patch have identical motion");
}

void wind_and_contact_bounds(){
    std::mt19937 random(0x9ea71u);
    std::uniform_real_distribution<float> d(-1,1),positive(0,1);
    for(unsigned i=0;i<12000;++i){
        const float h=positive(random),height=std::array<float,4>{.2f,.7f,6.f,20.f}[i%4];
        const vec3 up=unit(vec3(d(random)*.6f,1,d(random)*.6f));
        const vec3 root(d(random)*20,d(random),d(random)*20);
        const vec3 bend(d(random)*3,d(random)*.2f,d(random)*3);
        const float maximum=positive(random)*2,stiffness=positive(random),time=positive(random)*1000;
        trail[0]=vec4(root.x-.24f,root.y,root.z,positive(random)*2.4f);
        trail[1]=vec4(root.x+.12f,root.y,root.z+.18f,positive(random)*2.4f);
        const float weight=h*h*(3-2*h),wind_limit=std::min(maximum,height*.65f);
        for(bool interactive:{false,true}){
            trail_reads=0;
            auto r=evaluate(h,root,up,height,bend,maximum,stiffness,interactive,time,2);
            const float contact_limit=interactive?std::min(.35f,height*.55f):0;
            check(finite(r.position)&&finite(r.normal),"nonfinite deformation result");
            check(std::abs(length(r.normal)-1)<2.e-5f,"deformed normal is not unit length");
            check(length(r.position-(root+up*(height*h)))<=(wind_limit+contact_limit)*weight+1.e-5f,
                  "wind/flutter/contact exceeded authored conservative bound");
            check(trail_reads<=(interactive?2u:0u),"contact branch read budget exceeded");
        }
    }
}

void contacts_and_recovery(){
    const vec3 up(0,1,0),zero(0),root(.3f,0,0);
    trail.fill(vec4(0,0,0,0));
    auto active=evaluate(1,root,up,.6f,zero,.1f,.2f,true,0,1);
    check(length(active.position-(root+up*.6f))>.15f,"calm grass ignored player contact");
    auto outside=evaluate(1,vec3(.73f,0,0),up,.6f,zero,.1f,.2f,true,0,1);
    check(near(outside.position,vec3(.73f,.6f,0),0),"contact leaked outside radius");
    auto terrace=evaluate(1,vec3(.3f,2,0),up,.6f,zero,.1f,.2f,true,0,1);
    check(near(terrace.position,vec3(.3f,2.6f,0),1.e-6f),"contact leaked between separated terraces");
    trail[0]=vec4(-1,0,0,0);trail[1]=vec4(1,0,0,.3f);
    auto middle=evaluate(1,vec3(0,0,.1f),up,.6f,zero,.1f,.2f,true,0,2);
    check(length(middle.position-vec3(0,.6f,.1f))>.2f,"swept path left gaps between samples");
    float last=1;
    for(float age:{0.f,.6f,1.2f,1.8f,2.4f,3.f}){
        trail[0]=vec4(0,0,0,age);
        auto r=evaluate(1,root,up,.6f,zero,.1f,.2f,true,0,1);
        float distance=length(r.position-(root+up*.6f));
        check(distance<=last+1.e-6f,"recovery is not monotonic");last=distance;
        if(age>=2.4f)check(distance==0,"expired contact did not fully recover");
    }
    for(int i=0;i<16;++i)trail[i]=vec4(.02f*i,0,0,.1f*i);
    trail_reads=0;
    auto color=evaluate(.7f,root,up,.6f,vec3(.1f,0,.05f),.2f,.2f,true,3,16,vec3(1,0,0));
    check(trail_reads==30,"16-point trail must read exactly 15 capsule endpoints pairs");
    auto shadow=evaluate(.7f,root,up,.6f,vec3(.1f,0,.05f),.2f,.2f,true,3,16,vec3(0,1,0));
    check(near(color.position,shadow.position,0),"color/shadow normals altered geometric deformation");
}

void normal_and_invalid_data(){
    const vec3 root(.2f,0,.2f),up(0,1,0),bend(.12f,.03f,.07f);
    const float h=.42f,epsilon=.0003f;
    auto r=evaluate(h,root,up,.8f,bend,.2f,.1f,false,2);
    auto a=evaluate(h-epsilon,root,up,.8f,bend,.2f,.1f,false,2);
    auto b=evaluate(h+epsilon,root,up,.8f,bend,.2f,.1f,false,2);
    check(std::abs(dot(r.normal,unit(b.position-a.position)))<.0002f,
          "height-shear normal disagrees with actual vertex displacement");
    const float nan=std::numeric_limits<float>::quiet_NaN(),inf=std::numeric_limits<float>::infinity();
    const vec3 input(1,2,3);
    for(vec4 gradient:{vec4(0),vec4(0,1,0,0),vec4(nan,1,0,1),vec4(0,inf,0,1)}){
        trail_reads=0;
        auto q=ns_foliage_deform(vec3(0,1,0),input,vec3(1,0,0),vec3(0),
            vec4(.1f,0,0,0),gradient,vec4(.2f,1,.2f,.55f),vec4(1,.72f,2.4f,16));
        check(near(q.position,input,0)&&finite(q.normal),"invalid height metadata escaped finite fallback");
        check(trail_reads==0,"invalid geometry accessed contact trail");
    }
    for(vec4 bend_value:{vec4(nan,0,0,0),vec4(0,inf,0,0),vec4(.1f,0,0,nan)}){
        auto q=ns_foliage_deform(vec3(0,1,0),input,vec3(1,0,0),vec3(0),
            bend_value,vec4(0,1,0,1),vec4(.2f,1,.2f,.55f),vec4(1,.72f,2.4f,16));
        check(near(q.position,input,0)&&finite(q.normal),"invalid wind metadata escaped finite fallback");
    }
    trail[0]=vec4(nan,0,0,0);
    auto invalid_sample=evaluate(1,root,up,.8f,vec3(0),.1f,.2f,true,0,1);
    check(near(invalid_sample.position,root+up*.8f,0),"nonfinite trail sample moved foliage");
}

void cpu_factory_geometry(){
    using namespace northstarcpp;
    using render::weather::make_foliage_wind_deformer;
    render::weather::FoliageWindDeformer idle{};
    check(idle.bend.x==0&&idle.bend.y==0&&idle.bend.z==0,
          "default deformer depends on vector constructor values");
    check(idle.height_gradient.x==0&&idle.height_gradient.y==0&&idle.height_gradient.z==0,
          "default gradient depends on vector constructor values");
    FoliageWindResponse profile{.9f,.25f,.24f,.1f};
    MeshAsset mesh;mesh.minimum={-.4f,-.2f,-.4f};mesh.maximum={.4f,1.4f,.4f};
    NorthStarRenderCube world{};world.size=.5f;world.rotation[0]=world.rotation[4]=world.rotation[8]=1;
    SkyWindSample calm{};
    auto c=make_foliage_wind_deformer(profile,calm,0,mesh,world,{});
    check(std::abs(c.anchor_y+.04f)<1.e-6f,"calm factory lost mesh-derived root anchor");
    check(std::abs(c.inverse_height-1.f/1.44f)<1.e-6f,"calm factory lost local inverse height");
    check(std::abs(c.height_gradient.y-1.f/.72f)<1.e-6f,"calm factory lost world-height gradient");
    check(c.bend.x==0&&c.bend.y==0&&c.bend.z==0,"calm factory generated wind");
    Vector3 p{1,2,3},n{1,0,0};c.apply(1,p,n);
    check(p.x==1&&p.y==2&&p.z==3,"calm CPU fallback moved geometry");
    SkyWindSample strong{};strong.x_mps=120;strong.z_mps=-80;strong.y_mps=40;strong.speed_mps=150;
    for(unsigned i=0;i<500;++i){
        auto w=make_foliage_wind_deformer(profile,strong,i*.1,mesh,world,{3,0,7});
        check(std::hypot(w.bend.x,w.bend.y,w.bend.z)<=profile.max_bend_m+1.e-6f,
              "CPU factory exceeded authored maximum bend");
        Vector3 q{1,2,3},normal{1,0,0};w.apply(w.anchor_y,q,normal);
        check(q.x==1&&q.y==2&&q.z==3,"CPU factory root moved");
    }
    // Rotation about Z plus distinct axis scales; world +Y is the sloped stem.
    const float co=std::cos(.4f),si=std::sin(.4f);
    world.rotation[0]=co*1.3f;world.rotation[1]=-si*.8f;
    world.rotation[3]=si*1.3f;world.rotation[4]=co*.8f;world.rotation[8]=1.7f;
    auto slope=make_foliage_wind_deformer(profile,calm,0,mesh,world,{});
    check(slope.inverse_height>0&&std::isfinite(slope.height_gradient.y),"sloped calm plant lost geometry");
    const float mapped=slope.height_gradient.x*world.rotation[1]*world.size*1.44f+
        slope.height_gradient.y*world.rotation[4]*world.size*1.44f+
        slope.height_gradient.z*world.rotation[7]*world.size*1.44f;
    check(std::abs(mapped-1)<2.e-6f,"gradient is inconsistent with sloped/scaled plant height");
    world.size=0;
    check(make_foliage_wind_deformer(profile,calm,0,mesh,world,{}).inverse_height==0,
          "degenerate transform produced usable height metadata");
}

int main(){
    try{
        const auto start=std::chrono::steady_clock::now();
        roots_and_calm();wind_and_contact_bounds();contacts_and_recovery();
        normal_and_invalid_data();cpu_factory_geometry();
        const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::cout<<"{\"status\":\"pass\",\"assertions\":"<<assertions
                 <<",\"randomized_vertices\":24000,\"trail_points_max\":16,\"trail_fetches_max\":30"
                 <<",\"cpu_reference_seconds\":"<<seconds<<"}\n";
        return 0;
    }catch(std::exception const& error){std::cerr<<"FAIL: "<<error.what()<<'\n';return 1;}
}
