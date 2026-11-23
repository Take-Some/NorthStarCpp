// NorthStarCpp — one documented coordinate/numeric contract.
// Applies to the native math API. Backend clip-space conversion stays at render adapters.
#pragma once

namespace northstarcpp::math::conventions {
// Matrices store rows and transform points as row vectors: p' = p * M.
inline constexpr bool row_vectors = true;
inline constexpr bool translation_in_fourth_row = true;
// Game coordinates follow X right, Y up and positive Z in the tested forward view.
// Do not infer a handedness label without verifying all cross-product / camera adapters.
inline constexpr int right_axis = 0;
inline constexpr int up_axis = 1;
inline constexpr int forward_axis = 2;
inline constexpr int positive_forward = 1;
// Engine distances use meters; asset importers are responsible for source-unit scaling.
inline constexpr double meters_per_world_unit = 1.0;
// Internal trigonometry and camera FOV use radians; authored scene Euler angles use degrees.
inline constexpr double radians_per_degree = 0.017453292519943295769236907684886;
inline constexpr double degrees_per_radian = 57.295779513082320876798154814105;
constexpr double to_radians(double degrees) noexcept { return degrees * radians_per_degree; }
constexpr double to_degrees(double radians) noexcept { return radians * degrees_per_radian; }
} // namespace northstarcpp::math::conventions
