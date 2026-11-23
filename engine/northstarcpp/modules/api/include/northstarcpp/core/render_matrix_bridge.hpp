// NorthStarCpp — one row-vector matrix transport contract for both GPU APIs.
// HLSL consumes row_major + mul(row, M). GLSL consumes default column-major
// bytes as transpose(M) + (M_glsl * column), producing identical clip values.
#pragma once
#include <northstarcpp/core/math.hpp>
#include <array>
#include <cstddef>
#include <type_traits>

namespace northstarcpp::math {
using MatrixBytes = std::array<core::f32,16>;
static_assert(sizeof(float4x4)==sizeof(MatrixBytes));
static_assert(sizeof(float4)==4*sizeof(core::f32));

inline MatrixBytes row_major_bytes(float4x4 const& matrix) noexcept {
    MatrixBytes result{};
    for (std::size_t row=0;row<4;++row)
        for (std::size_t col=0;col<4;++col)
            result[row*4+col]=matrix.elements[row][col];
    return result;
}
// A row-major matrix element, indexed by [row,column].
inline core::f32& row_major_cell(core::f32* storage,std::size_t row,std::size_t column) noexcept {
    return storage[row*4+column];
}
inline core::f32 const& row_major_cell(core::f32 const* storage,std::size_t row,std::size_t column) noexcept {
    return storage[row*4+column];
}
inline std::array<core::f32,4> clip_from_row_major(
    MatrixBytes const& matrix,std::array<core::f32,4> const& point) noexcept {
    std::array<core::f32,4> clip{};
    for(std::size_t col=0;col<4;++col)
        for(std::size_t row=0;row<4;++row)
            clip[col]+=point[row]*matrix[row*4+col];
    return clip;
}
inline std::array<core::f32,4> clip_from_glsl_column_major_bytes(
    MatrixBytes const& bytes,std::array<core::f32,4> const& point) noexcept {
    // GLSL column-major shader indexing: m[col][row] = bytes[col*4+row].
    std::array<core::f32,4> clip{};
    for(std::size_t row=0;row<4;++row)
        for(std::size_t col=0;col<4;++col)
            clip[row]+=bytes[col*4+row]*point[col];
    return clip;
}
} // namespace northstarcpp::math
