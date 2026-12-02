// Standalone CPU checks for Vulkan's private terrain repeat settings.
#include "engine/northstarcpp/modules/render/vulkan/terrain_sampling.hpp"
#include <iostream>
#include <stdexcept>

namespace {
namespace terrain = northstarcpp::render::vulkan::terrain_sampling;
void require(bool condition,const char* message) {
    if(!condition)throw std::runtime_error(message);
}
void parser_and_defaults() {
    auto values=terrain::default_repeat_m;
    require(values==std::array<float,4>{16.f,16.f,16.f,16.f},
            "An unset override must retain the existing sixteen-metre repeat");
    require(terrain::parse_repeat_meters("4,1,4,2",values),"Alpine override must parse");
    require(values==std::array<float,4>{4.f,1.f,4.f,2.f},"Layer order must be preserved");
    require(terrain::parse_repeat_meters(" 0.125 , 1.024e3 , 4 , 2 \t",values),
            "Finite inclusive limits, whitespace and exponent notation must parse");
    require(values==std::array<float,4>{.125f,1024.f,4.f,2.f},"Parsed lengths must remain exact");
}
void invalid_override_is_atomic() {
    std::array<float,4> const retained{3.f,5.f,7.f,9.f};
    const char* invalid[]{nullptr,""," ","4,1,4","4,1,4,2,8","4,1,4,2,",
        "4,1,,2","4,1,4,2m","4 1 4 2","4,1,0,2","4,-1,4,2","4,1,nan,2",
        "4,1,inf,2","4,1,1e999,2","4,1,0.124,2","4,1,1024.01,2"};
    for(auto text:invalid) {
        auto values=retained;
        require(!terrain::parse_repeat_meters(text,values),"Malformed/out-of-range repeat must be rejected");
        require(values==retained,"A rejected list must not partially overwrite defaults");
    }
}
}

int main() {
    static_assert(terrain::water_tail_floats==28,"Existing water tail must keep its offsets");
    static_assert(terrain::repeat_floats==4,"Terrain setting must occupy one std140 vec4");
    static_assert(terrain::sky_private_tail_bytes==128,"Appended private tail must be 32 floats");
    try {
        parser_and_defaults();invalid_override_is_atomic();
        std::cout << "PASS terrain sampling: defaults, layer order, finite bounds, atomic rejection, 28+4 float tail\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr << "FAIL terrain sampling: " << error.what() << '\n';return 1;
    }
}
