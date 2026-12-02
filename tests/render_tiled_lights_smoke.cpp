#include "../engine/northstarcpp/modules/render/shared/lighting/tiled_lights.hpp"
#include "../engine/northstarcpp/modules/render/shared/lighting/tiled_light_cache.hpp"
#include "../engine/northstarcpp/modules/render/shared/lighting/render_light_components.hpp"
// This executable also runs under the Release preset.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <random>
#include <stdexcept>
namespace {
using namespace northstarcpp::render;

// Deliberately exhaustive oracle: test every light against every tile, with no
// row bounds or other broad phase. Compare the complete packed shader input,
// including ordering, overflow markers and unused entries.
TileLightGrid exhaustive_tile_lights(std::uint32_t width, std::uint32_t height,
                                    std::array<float,16> const& inverse,
                                    std::array<float,3> const& camera,
                                    std::vector<NorthStarRenderLight> const& lights) {
    TileLightGrid grid;
    grid.columns=(width+light_tile_width-1)/light_tile_width;
    grid.rows=(height+light_tile_width-1)/light_tile_width;
    grid.indices.resize(std::size_t(grid.columns)*grid.rows*light_tile_stride,0u);
    TileVec3 const eye{camera[0],camera[1],camera[2]};
    for(std::uint32_t y=0;y<grid.rows;++y) {
        auto const top=1.-2.*(y*light_tile_width)/double(height);
        auto const bottom=1.-2.*std::min((y+1)*light_tile_width,height)/double(height);
        for(std::uint32_t x=0;x<grid.columns;++x) {
            auto const left=2.*(x*light_tile_width)/double(width)-1.;
            auto const right=2.*std::min((x+1)*light_tile_width,width)/double(width)-1.;
            auto const frustum=tile_light_frustum(
                unproject_ray(inverse,eye,left,top),unproject_ray(inverse,eye,right,top),
                unproject_ray(inverse,eye,right,bottom),unproject_ray(inverse,eye,left,bottom));
            auto* tile=grid.indices.data()+(std::size_t(y)*grid.columns+x)*light_tile_stride;
            for(std::uint32_t i=0;i<lights.size();++i) {
                auto const& light=lights[i];
                TileVec3 const offset{double(light.position_range[0])-eye.x,
                                      double(light.position_range[1])-eye.y,
                                      double(light.position_range[2])-eye.z};
                if(!tile_light_is_global(light) &&
                   !frustum.intersects(offset,light.position_range[3]))continue;
                if(*tile==max_lights_per_tile) {
                    *tile=overflow_light_tile;
                    ++grid.fallback_tiles;
                    break;
                }
                tile[1+(*tile)++]=i;
            }
        }
    }
    return grid;
}

void check_tile_broadphase() {
    std::mt19937 rng(0xc1571e5u);
    auto random=[&](float lo,float hi) {
        return lo+(hi-lo)*float(rng()%1000001u)/1000000.f;
    };
    constexpr std::uint32_t sizes[]{1,31,32,33,65,97,257,641};
    for(unsigned trial=0;trial<96;++trial) {
        auto const width=sizes[trial%8],height=sizes[(trial/8)%8];
        std::array<float,3> const eye{random(-1000,1000),random(-1000,1000),random(-1000,1000)};
        double const yaw=random(-3.14f,3.14f),pitch=random(-1.4f,1.4f),roll=random(-3.14f,3.14f);
        double const sy=std::sin(yaw),cy=std::cos(yaw),sp=std::sin(pitch),cp=std::cos(pitch);
        TileVec3 const forward{sy*cp,sp,cy*cp},right{cy,0,-sy},up{-sy*sp,cp,-cy*sp};
        double const sr=std::sin(roll),cr=std::cos(roll);
        TileVec3 const rolled_right{right.x*cr+up.x*sr,right.y*cr+up.y*sr,right.z*cr+up.z*sr};
        TileVec3 const rolled_up{up.x*cr-right.x*sr,up.y*cr-right.y*sr,up.z*cr-right.z*sr};
        double const half_height=std::tan(random(.3f,2.9f)*.5),half_width=half_height*random(.4f,4.f);
        std::array<float,16> const inverse{
            float(rolled_right.x*half_width),float(rolled_right.y*half_width),float(rolled_right.z*half_width),0,
            float(rolled_up.x*half_height),float(rolled_up.y*half_height),float(rolled_up.z*half_height),0,
            eye[0],eye[1],eye[2],1,
            float(forward.x),float(forward.y),float(forward.z),0};
        std::vector<NorthStarRenderLight> lights(96);
        for(auto& light:lights) {
            light.position_range[0]=eye[0]+random(-150.f,150.f);
            light.position_range[1]=eye[1]+random(-150.f,150.f);
            light.position_range[2]=eye[2]+random(-150.f,150.f);
            light.position_range[3]=trial%12==0?1000.f:random(0.f,30.f);
            light.direction_cone[3]=NORTHSTARCPP_LIGHT_POINT_TAG;
        }
        lights[0].direction_cone[3]=NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG;
        lights[31].direction_cone[3]=NORTHSTARCPP_LIGHT_SKY_TAG;
        auto const expected=exhaustive_tile_lights(width,height,inverse,eye,lights);
        auto const actual=build_tile_lights(width,height,inverse,eye,lights.data(),std::uint32_t(lights.size()));
        assert(actual.columns==expected.columns && actual.rows==expected.rows);
        assert(actual.fallback_tiles==expected.fallback_tiles && actual.indices==expected.indices);
    }

    // Touch and straddle both outer screen planes. The small final row/column
    // must participate in the bounds just like full-size tiles.
    std::array<float,16> const inverse{1,0,0,0,0,1,0,0,0,0,0,1,0,0,1,0};
    std::vector<NorthStarRenderLight> edge_lights;
    for(float side:{-1.f,1.f})for(float offset:{-.0001f,0.f,.0001f}) {
        NorthStarRenderLight light{};
        light.position_range[0]=side*(5.f+std::sqrt(2.f)+offset);
        light.position_range[2]=5.f;
        light.position_range[3]=1.f;
        light.direction_cone[3]=NORTHSTARCPP_LIGHT_POINT_TAG;
        edge_lights.push_back(light);
    }
    auto const expected=exhaustive_tile_lights(97,65,inverse,{0,0,0},edge_lights);
    auto const actual=build_tile_lights(97,65,inverse,{0,0,0},edge_lights.data(),std::uint32_t(edge_lights.size()));
    assert(actual.indices==expected.indices && actual.fallback_tiles==expected.fallback_tiles);
}
} // namespace

int main() {
    using namespace northstarcpp::render;
    check_tile_broadphase();
    // Synthetic 90-degree perspective matrix inverse (row-vector).
    std::array<float,16> inv{
       1,0,0,0,
       0,1,0,0,
       0,0,0,1,
       0,0,1,0};
    NorthStarRenderLight lights[2]{};
    lights[0].position_range[2]=5.f;lights[0].position_range[3]=1.f;
    lights[1].position_range[0]=100.f;lights[1].position_range[2]=5.f;
    lights[1].position_range[3]=1.f;
    auto grid=build_tile_lights(128,128,inv,{0,0,0},lights,2);
    assert(grid.columns==4 && grid.rows==4);
    assert(grid.fallback_tiles==0);
    for(unsigned ty=0;ty<4;++ty)
        for(unsigned tx=0;tx<4;++tx) {
            const auto offset=(ty*4+tx)*light_tile_stride;
            const auto n=grid.indices[offset];
            assert(n<=1);
            if(n)assert(grid.indices[offset+1]==0);
        }
    auto empty=build_tile_lights(43,65,inv,{0,0,0},nullptr,0);
    assert(empty.columns==2 && empty.rows==3);
    assert(empty.indices.size()==6*light_tile_stride);
    // Saturation does not silently drop lights: tile evaluates all lights.
    NorthStarRenderLight many[80]{};
    for(auto& light:many) {
        light.position_range[2]=5.f;
        light.position_range[3]=10.f;
    }
    auto overflow=build_tile_lights(32,32,inv,{0,0,0},many,80);
    assert(overflow.fallback_tiles==1);
    assert(overflow.indices[0]==overflow_light_tile);
    // Regression: there is no source-count cap at the former ABI value 256.
    // All 1500 intersecting lights must remain represented: overflow tiles
    // intentionally evaluate the full dynamic GPU light list.
    std::vector<NorthStarRenderLight> thousands(1500);
    for(auto& light:thousands) {
        light.position_range[2]=5.f;
        light.position_range[3]=10.f;
        light.color_intensity[0]=1.f;
        light.color_intensity[3]=1.f;
        light.direction_cone[3]=NORTHSTARCPP_LIGHT_POINT_TAG;
    }
    auto crowded=build_tile_lights(96,96,inv,{0,0,0},
                                  thousands.data(),static_cast<std::uint32_t>(thousands.size()));
    assert(crowded.columns==3 && crowded.rows==3);
    assert(crowded.fallback_tiles==9);
    for(std::size_t tile=0;tile<crowded.indices.size();tile+=light_tile_stride)
        assert(crowded.indices[tile]==overflow_light_tile);
    auto exact=build_tile_lights(32,32,inv,{0,0,0},many,max_lights_per_tile);
    assert(exact.indices[0]==max_lights_per_tile && exact.fallback_tiles==0);
    for(unsigned i=0;i<max_lights_per_tile;++i)
        assert(exact.indices[1+i]==i);

    // Place a small sphere on each side of a row boundary and exactly on it.
    // The last row and column are both partial. Global lights keep their slot.
    NorthStarRenderLight strip[4]{};
    for(auto& light:strip) {
        light.position_range[0]=-.5f;
        light.position_range[2]=1.f;
        light.position_range[3]=.01f;
    }
    float const boundary=1.f-64.f/65.f;
    strip[0].position_range[1]=boundary+.1f;
    strip[1].position_range[1]=boundary;
    strip[2].position_range[1]=boundary-.1f;
    strip[3].direction_cone[3]=NORTHSTARCPP_LIGHT_SKY_TAG;
    auto partial=build_tile_lights(97,65,inv,{0,0,0},strip,4);
    assert(partial.columns==4 && partial.rows==3);
    for(unsigned y=0;y<partial.rows;++y) {
        for(unsigned x=0;x<partial.columns;++x) {
            const auto* tile=&partial.indices[(y*partial.columns+x)*light_tile_stride];
            if(!x && y<2) {
                assert(tile[0]==3 && tile[1]==y && tile[2]==y+1 && tile[3]==3);
            } else {
                assert(tile[0]==1 && tile[1]==3);
            }
        }
    }

    bool invalid=false;
    try {(void)build_tile_lights(32,32,inv,{0,0,0},nullptr,2);}
    catch(std::invalid_argument const&) {invalid=true;}
    assert(invalid);
    TileLightCache cache;
    auto uploads=cache.update(128,128,inv,{0,0,0},lights,2);
    assert(uploads.indices && uploads.light_records);
    assert(cache.misses()==1 && cache.hits()==0 && cache.grid().indices==grid.indices);
    uploads=cache.update(128,128,inv,{0,0,0},lights,2);
    assert(!uploads.indices && !uploads.light_records);
    assert(cache.misses()==1 && cache.hits()==1);

    lights[0].color_intensity[3]=2.f;
    lights[0].direction_cone[0]=1.f;
    lights[0].direction_cone[3]=.8f;
    uploads=cache.update(128,128,inv,{0,0,0},lights,2);
    assert(!uploads.indices && uploads.light_records && cache.grid().indices==grid.indices);
    lights[0].position_range[0]+=.5f;
    uploads=cache.update(128,128,inv,{0,0,0},lights,2);
    assert(uploads.indices && uploads.light_records);
    assert(cache.grid().indices==build_tile_lights(128,128,inv,{0,0,0},lights,2).indices);
    lights[0].direction_cone[3]=NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG;
    uploads=cache.update(128,128,inv,{0,0,0},lights,2);
    assert(uploads.indices && uploads.light_records);
    lights[0].direction_cone[3]=NORTHSTARCPP_LIGHT_SKY_TAG;
    lights[0].position_range[3]*=2.f;
    uploads=cache.update(128,128,inv,{0,0,0},lights,2);
    assert(!uploads.indices && uploads.light_records);
    uploads=cache.update(128,128,inv,{0.1f,0,0},lights,2);
    assert(uploads.indices && !uploads.light_records);
    uploads=cache.update(160,128,inv,{0.1f,0,0},lights,2);
    assert(uploads.indices && !uploads.light_records);
    auto modified=inv;modified[0]*=1.05f;
    uploads=cache.update(160,128,modified,{0.1f,0,0},lights,2);
    assert(uploads.indices && !uploads.light_records);
    cache.invalidate();
    uploads=cache.update(160,128,modified,{0.1f,0,0},lights,2);
    assert(uploads.indices && uploads.light_records);
    invalid=false;
    try {(void)cache.update(128,128,inv,{0,0,0},nullptr,2);}
    catch(std::invalid_argument const&) {invalid=true;}
    assert(invalid);
    uploads=cache.update(160,128,modified,{0.1f,0,0},lights,2);
    assert(!uploads.indices && !uploads.light_records);
    uploads=cache.update(160,128,modified,{0,0,0},nullptr,0);
    assert(uploads.indices && uploads.light_records);
    uploads=cache.update(160,128,inv,{1,0,0},nullptr,0);
    assert(!uploads.indices && !uploads.light_records);
    northstarcpp::Scene scene;
    northstarcpp::SceneObject actor;
    actor.node.id=77;actor.position={2.f,3.f,4.f};
    scene.objects.push_back(actor);
    scene.components.push_back({77,"engine.render.light",1,
        "0 1 0 8 1 0.5 0.25 2 0 -1 0 0.8"});
    auto scene_lights=scene_render_lights(scene);
    assert(scene_lights.size()==1);
    assert(scene_lights[0].position_range[0]==2.f);
    assert(scene_lights[0].position_range[1]==4.f);
    assert(scene_lights[0].position_range[2]==4.f);
    assert(scene_lights[0].direction_cone[3]==0.8f);
    for(int i=0;i<512;++i)
        scene.components.push_back({77,"engine.render.light",1,
            "0 0 0 8 1 0.5 0.25 2 0 -1 0 0.8"});
    assert(scene_render_lights(scene).size()==513);
    scene.components.resize(1);
    scene.components[0].payload="0 0 0 -1 1 1 1 1 0 0 0 -1";
    invalid=false;
    try{(void)scene_render_lights(scene);}
    catch(std::invalid_argument const&){invalid=true;}
    assert(invalid);
}
