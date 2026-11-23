// Native texture-array and per-instance layer parameter ABI acceptance.
// The six independent arrays are never flattened into one PBR color map.
#include "../../engine/northstarcpp/modules/material/material_layer_gpu.hpp"
#include <cassert>
#include <cmath>
#include <stdexcept>
#include <type_traits>
int main() {
    using namespace northstarcpp;
    static_assert(sizeof(NorthStarMaterialLayerParams)==64u);
    static_assert(std::is_standard_layout<NorthStarMaterialLayerParams>::value);
    MaterialDefinition material;
    MaterialLayerDefinition base{};
    base.id="base";base.base_color={0.f,1.f,0.f,1.f};
    base.roughness=.6f;
    MaterialLayerDefinition coating{};
    coating.id="top";coating.base_color={1.f,0.f,0.f,1.f};
    coating.roughness=.1f;coating.opacity=.8f;
    coating.mask_channel="b";
    coating.mask.width=2;coating.mask.height=1;
    coating.mask.rgba8={1,2,255,255, 10,20,0,255};
    coating.textures[0].width=2;coating.textures[0].height=1;
    coating.textures[0].rgba8={255,0,0,255,0,0,255,255};
    material.layers={base,coating};
    material_layers::compile_gpu_arrays(material);
    assert(material.gpu_layers.params.size()==2);
    assert(material.gpu_layers.params[1].flags[0]==2); // blue mask channel
    assert(material.gpu_layers.params[1].factors[2]==.8f);
    assert(material.gpu_layers.textures[0].slices==2);
    assert(material.gpu_layers.textures[0].width==2);
    assert(material.gpu_layers.textures[5].width==2);
    auto const& masks=material.gpu_layers.textures[5].rgba8;
    assert(masks.size()==16);
    assert(masks[2]==255 && masks[3]==255); // missing base mask = neutral
    assert(masks[8+2]==255 && masks[12+2]==0); // distinct top layer
    auto const& albedo=material.gpu_layers.textures[0].rgba8;
    assert(albedo[0]==255 && albedo[1]==255); // neutral base image
    assert(albedo[8]==255 && albedo[8+4+2]==255); // authored top slice
    // Instance override changes only dynamic factors, never image bytes.
    auto override=material.gpu_layers.params;
    override[1].base_color[0]=.25f;
    override[1].factors[2]=.5f;
    assert(material.gpu_layers.params[1].base_color[0]==1.f);
    assert(material.gpu_layers.params[1].factors[2]==.8f);
    assert(material.gpu_layers.textures[0].rgba8==albedo);
    material.layers[1].mask_channel="x";
    bool rejected=false;
    try{material_layers::compile_gpu_arrays(material);}
    catch(std::invalid_argument const&){rejected=true;}
    assert(rejected);
    return 0;
}
