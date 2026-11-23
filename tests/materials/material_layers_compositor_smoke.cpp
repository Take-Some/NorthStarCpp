// Regression for CPU-baked multilayer PBR masks used by all render providers.
#include "../../engine/northstarcpp/modules/material/material_layer_compositor.hpp"
#include <cassert>
#include <stdexcept>
#include <string>

using northstarcpp::MaterialDefinition;
using northstarcpp::MaterialLayerDefinition;
namespace layer = northstarcpp::material_layers;

int main() {
    MaterialDefinition material;
    MaterialLayerDefinition base;
    base.id="base";
    base.base_color={0.f,0.f,1.f,1.f}; // blue
    base.roughness=.8f;
    base.metallic=0.f;
    material.layers.push_back(base);

    MaterialLayerDefinition finish;
    finish.id="finish";
    finish.base_color={1.f,0.f,0.f,1.f}; // red
    finish.roughness=.2f;
    finish.metallic=1.f;
    finish.mask_channel="g";
    finish.mask.width=2;
    finish.mask.height=1;
    finish.mask.rgba8={0,255,0,255, 255,0,0,255};
    material.layers.push_back(finish);
    layer::compile(material);

    assert(material.textures[0].width==2);
    assert(material.textures[0].height==1);
    const auto& albedo=material.textures[0].rgba8;
    // First mask pixel has G=255 so red wins, second G=0 so base blue wins.
    assert(albedo[0]==255 && albedo[1]==0 && albedo[2]==0);
    assert(albedo[4]==0 && albedo[5]==0 && albedo[6]==255);
    const auto& metallic=material.textures[3].rgba8;
    assert(metallic[0]==255 && metallic[4]==0);
    const auto& roughness=material.textures[2].rgba8;
    assert(roughness[0]<roughness[4]);
    assert(material.base_color[0]==1.f && material.metallic==1.f);
    assert(material.layers.size()==2);

    // The loader releases decoded staging images after the first bake.
    // Rebuilding requires rehydrating source references through VFS; do
    // not incorrectly assert that recompiling cleared staging is valid.
    if(material.textures[0].rgba8.size()!=8)
        return 8;

    material.layers[1].mask_channel="wrong";
    bool caught=false;
    try {layer::compile(material);} catch(std::invalid_argument const&) {
        caught=true;
    }
    assert(caught);
    // RED4 first-layer masks frequently contain zeros. Those gaps must
    // expose the physical base layer, not white.
    MaterialDefinition masked_base;
    MaterialLayerDefinition undercoat;
    undercoat.id="undercoat";undercoat.blend="mix";
    undercoat.base_color={0.f,0.f,1.f,1.f};
    undercoat.mask.width=2;undercoat.mask.height=1;
    undercoat.mask.rgba8={0,0,0,255,0,0,0,255};
    MaterialLayerDefinition overcoat;
    overcoat.id="paint";overcoat.blend="mix";
    overcoat.base_color={1.f,0.f,0.f,1.f};
    overcoat.mask.width=2;overcoat.mask.height=1;
    overcoat.mask.rgba8={255,0,0,255,0,0,0,255};
    masked_base.layers={undercoat,overcoat};
    layer::compile(masked_base);
    auto const& pixels=masked_base.textures[0].rgba8;
    if(masked_base.textures[0].width!=2 || pixels.size()!=8 ||
       pixels[0]!=255 || pixels[1]!=0 || pixels[2]!=0 ||
       pixels[4]!=0 || pixels[5]!=0 || pixels[6]!=255)
        return 9; // never compile this QA assertion away under NDEBUG
    return 0;
}
