#include <northstarcpp/sky_surface_accumulation.hpp>
#include <northstarcpp/vfx_domain_systems.hpp>
#include <cmath>
#include <cstdio>
#include <stdexcept>
using namespace northstarcpp;
static void check(bool pass,char const* message) {
    if(!pass)throw std::runtime_error(message);
}
int main() {
    try {
        vfx::WeatherSurfaceAccumulation grid;
        WeatherSurfaceContact street{{4.f,0.f,6.f},{0.f,1.f,0.f},true};
        WeatherSurfaceContact balcony{{4.f,5.f,6.f},{0.f,1.f,0.f},true};
        WeatherSurfaceContact wall{{4.f,0.f,7.f},{1.f,0.f,0.f},true};
        vfx::WeatherDeposition rain{};
        rain.rain=1.f;rain.exposure=1.f;
        for(int i=0;i<80;++i) {
            grid.advance(.25f);
            grid.deposit(street,rain,.25f);
            grid.deposit(wall,rain,.25f);
        }
        auto wet=grid.sample(street.position);
        check(wet.wetness>.8f && wet.puddle_depth_mm>1.f &&
              wet.roughness_scale<1.f && wet.albedo_scale<1.f,
              "Persistent rain did not change surface material parameters");
        check(grid.size()==1 && grid.sample(balcony.position).wetness==0.f,
              "Surface accumulation leaked across stacked floors/walls");
        for(int i=0;i<120;++i)grid.advance(.25f);
        check(grid.sample(street.position).wetness>0.f,
              "Water disappeared when rain stopped");
        check(grid.sample(street.position).puddle_depth_mm<wet.puddle_depth_mm,
              "Standing water did not evaporate");

        vfx::WeatherDeposition snow{};
        snow.snow=1.f;snow.ambient_celsius=-5.f;
        for(int i=0;i<120;++i) {
            grid.advance(.25f);
            grid.deposit(balcony,snow,.25f);
        }
        auto cold=grid.sample(balcony.position);
        check(cold.snow_depth_cm>2.f && cold.snow_coverage>.5f,
              "Below-freezing snowfall did not accumulate");
        check(grid.sample(street.position).snow_coverage==0.f,
              "Snow leaked vertically across world floors");
        auto heated=snow;heated.snow=0.f;
        heated.ambient_celsius=25.f;heated.sunlight=1.f;
        for(int i=0;i<500;++i) {
            grid.advance(.25f);
            grid.deposit(balcony,heated,.25f);
        }
        check(grid.sample(balcony.position).snow_depth_cm<cold.snow_depth_cm,
              "Positive temperature did not melt snow");

        // Same deposited film, different winds: advective drying is faster.
        vfx::WeatherSurfaceAccumulation calm_surface,windy_surface;
        auto conditions=vfx::WeatherDeposition{};
        conditions.rain=1.f;conditions.sunlight=.7f;
        calm_surface.deposit(street,conditions,.25f);
        windy_surface.deposit(street,conditions,.25f);
        windy_surface.set_wind_speed(22.f);
        for(int i=0;i<3;++i) {
            calm_surface.advance(.25f);
            windy_surface.advance(.25f);
        }
        check(windy_surface.sample(street.position).puddle_depth_mm<
              calm_surface.sample(street.position).puddle_depth_mm,
              "Wind-driven wet-surface drying not applied");
        // Humidity slows evaporation; climate changes reach cells even
        // when no new precipitation/geometry contacts are available.
        vfx::WeatherSurfaceAccumulation dry_air,humid_air,remote_snow;
        auto dry=conditions,humid=conditions;
        dry.relative_humidity=.15f; humid.relative_humidity=.95f;
        dry_air.deposit(street,dry,.25f);humid_air.deposit(street,humid,.25f);
        for(int i=0;i<3;++i){dry_air.advance(.25f);humid_air.advance(.25f);}
        check(dry_air.sample(street.position).puddle_depth_mm<
              humid_air.sample(street.position).puddle_depth_mm,"Humidity must slow drying");
        for(int i=0;i<120;++i)remote_snow.deposit(balcony,snow,.25f);
        const auto frozen=remote_snow.sample(balcony.position).snow_depth_cm;
        for(int i=0;i<500;++i)remote_snow.advance(.25f,&heated,5.f);
        check(remote_snow.sample(balcony.position).snow_depth_cm<frozen,
              "Snow in a resident cell must melt without a new contact");
        bool invalid_surface_wind=false;
        try{windy_surface.set_wind_speed(-2.f);}
        catch(std::invalid_argument const&){invalid_surface_wind=true;}
        check(invalid_surface_wind,"Invalid surface wind was accepted");

        vfx::EngineVfxSystem world;
        std::array<WeatherSurfaceContact,5> contacts{};
        contacts[0]=street;
        world.weather_contacts(contacts);
        world.precipitation(vfx::WeatherSystem::Type::rain,1.f);
        world.weather_surface_conditions(rain);
        for(int i=0;i<70;++i)world.advance(.25f,{4.f,1.7f,6.f});
        auto const film=world.surface_accumulation().sample(street.position);
        check(film.wetness>.5f,"Engine VFX weather is not feeding surface state");
        bool overlay=false;
        for(auto const& visual:world.visuals())
            overlay|=visual.kind==std::uint8_t(vfx::ParticleKind::wet_patch);
        check(overlay,"Weather surface film not submitted to renderer");
        world.precipitation(vfx::WeatherSystem::Type::clear,0.f);
        for(int i=0;i<30;++i)world.advance(.25f,{4.f,1.7f,6.f});
        check(world.surface_accumulation().sample(street.position).wetness>0.f,
              "Surface lost its world-space wetness on clear weather");
        world.reset();
        check(world.surface_accumulation().size()==0,
              "World disposal retained previous scene weather state");

        // Streaming thousands of cells must remain within a fixed memory
        // budget. Recently visited terrain retains its weather state.
        vfx::WeatherSurfaceAccumulation traversal;
        vfx::WeatherDeposition shower{};
        shower.rain=1.f;
        for(std::size_t i=0;i<vfx::WeatherSurfaceAccumulation::max_cells+25;++i) {
            WeatherSurfaceContact sample{
                {float(i)*2.1f,0.f,0.f},{0.f,1.f,0.f},true};
            traversal.deposit(sample,shower,.1f);
        }
        check(traversal.size()==vfx::WeatherSurfaceAccumulation::max_cells,
              "Weather world grew beyond maximum resident cells");
        check(traversal.sample({
            float(vfx::WeatherSurfaceAccumulation::max_cells+24)*2.1f,
            0.f,0.f}).wetness>0.f,
            "Current weather cell was incorrectly evicted");
        bool rejected=false;
        try {rain.exposure=2.f;grid.deposit(street,rain,.1f);}
        catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"Out of range precipitation was accepted");
        std::puts("PASS WeatherSurface: rain/snow/melt/floors/retention/PBR inputs/VFX");
        return 0;
    }catch(std::exception const& e) {
        std::fprintf(stderr,"FAIL WeatherSurface: %s\n",e.what());return 1;
    }
}
