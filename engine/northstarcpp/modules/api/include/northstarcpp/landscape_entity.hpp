// NorthStar LandscapeEntity scene component contract. No editor or renderer dependency.
#pragma once
#include <northstarcpp/scene.hpp>
#include <northstarcpp/world_foundation.hpp>
#include <cstdint>
#include <string>

namespace northstarcpp::world {
inline constexpr char landscape_component_type[]="engine.world.landscape";
struct LandscapeDefinition {
    std::string asset="assets/streaming/landscape.nterrain.xml";
    std::string material="materials/rustsea.ymat@ground_dry";
    std::uint32_t components_x=8,components_z=8;
    TerrainConfig terrain{};
};
// Landscape component owns the authored finite bounds, not a second world.
// Its world transform lives on SceneObject (position + rotation.y).
void validate_landscape(LandscapeDefinition const& definition);
SceneComponentBlob encode_landscape_component(std::uint64_t entity,
                                              LandscapeDefinition const& definition);
LandscapeDefinition decode_landscape_component(SceneComponentBlob const& component);
} // namespace northstarcpp::world
