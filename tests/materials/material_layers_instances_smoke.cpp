// Host-side per-entity GPU multilayer override mapping with shared
// texture arrays and immutable rigid geometry. No GPU required.
#include "../../engine/northstarcpp/modules/viewport/viewport_material_batches.hpp"
#include "../../engine/northstarcpp/modules/material/material_layer_gpu.hpp"
#include <cassert>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
using namespace northstarcpp;
namespace detail = northstarcpp::viewport_detail;
namespace {
int accept(void*,const NorthStarRigidLayerInstance* values,
           std::uint32_t count) {
    assert(count==2);
    assert(values && values[0].rigid.mesh_key==values[1].rigid.mesh_key);
    assert(values[0].stack && values[1].stack);
    assert(values[0].stack->textures[0].rgba8==
           values[1].stack->textures[0].rgba8);
    assert(values[0].overrides==nullptr && values[0].override_count==0);
    assert(values[1].overrides && values[1].override_count==2);
    assert(values[1].overrides[1].factors[2]==.3f);
    assert(values[0].stack->params[1].factors[2]==1.f);
    return 1;
}
}
int main() {
    MaterialDefinition material;
    MaterialLayerDefinition base{};base.id="base";
    MaterialLayerDefinition coat{};coat.id="coat";
    material.layers={base,coat};
    material_layers::compile_gpu_arrays(material);
    NorthStarRigidInstance rigid[2]{};
    rigid[0].mesh_key=rigid[1].mesh_key=777;
    rigid[0].entity_id=11;rigid[1].entity_id=12;
    std::vector<NorthStarRigidInstance> draws{rigid[0],rigid[1]};
    std::vector<MaterialDefinition const*> materials{&material,&material};
    std::unordered_map<std::uint64_t,
       std::unordered_map<std::string,NorthStarMaterialLayerParams>> overrides;
    auto changed=material.gpu_layers.params[1];
    changed.factors[2]=.3f;
    overrides[12]["coat"]=changed;
    NorthStarRenderRigidLayersApi api{NORTHSTARCPP_RENDER_RIGID_LAYERS_ABI,
        sizeof(NorthStarRenderRigidLayersApi),accept};
    std::vector<NorthStarMaterialLayerStack> stacks;
    std::vector<NorthStarRigidLayerInstance> instances;
    std::vector<std::vector<NorthStarMaterialLayerParams>> temporary;
    assert(detail::submit_gpu_material_layers(nullptr,&api,draws,materials,
                                               stacks,instances,overrides,temporary));
    assert(material.gpu_layers.params[1].factors[2]==1.f);
    assert(material.gpu_layers.textures[0].slices==2);
    return 0;
}
