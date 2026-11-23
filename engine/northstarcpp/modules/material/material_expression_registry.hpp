// NorthStar Material Expression ABI: shared by Qt, typed SSA and Vulkan GLSL.
// Keep editor-only and lowering-internal operations in the same catalog to
// reject unknown serialized operations before GPU compilation.
#pragma once
#include <string_view>

namespace northstarcpp::material_expressions {
enum class ValueKind : unsigned char {
    Dynamic,Scalar,Vector2,Vector3,Vector4,Attributes
};
enum class Pins : unsigned char {None,Unary,Binary,Ternary,Custom};
struct Definition {
    std::string_view operation;
    ValueKind output;
    Pins inputs;
    bool palette;
    std::string_view glslAlias; // Empty if HLSL and GLSL call names coincide.
};
inline constexpr Definition definitions[]{
    {"parameter",ValueKind::Dynamic,Pins::None,true,{}},
    {"texture",ValueKind::Vector4,Pins::None,true,{}},
    {"scalar",ValueKind::Scalar,Pins::None,true,{}},
    {"vector2",ValueKind::Vector2,Pins::None,true,{}},
    {"vector3",ValueKind::Vector3,Pins::None,true,{}},
    {"color",ValueKind::Vector4,Pins::None,true,{}},
    {"add",ValueKind::Dynamic,Pins::Binary,true,{}},
    {"subtract",ValueKind::Dynamic,Pins::Binary,true,{}},
    {"multiply",ValueKind::Dynamic,Pins::Binary,true,{}},
    {"divide",ValueKind::Dynamic,Pins::Binary,true,{}},
    {"min",ValueKind::Dynamic,Pins::Binary,true,{}},
    {"max",ValueKind::Dynamic,Pins::Binary,true,{}},
    {"power",ValueKind::Dynamic,Pins::Binary,true,{}},
    {"lerp",ValueKind::Dynamic,Pins::Ternary,true,"mix"},
    {"clamp",ValueKind::Dynamic,Pins::Ternary,true,{}},
    {"dot",ValueKind::Scalar,Pins::Binary,true,{}},
    {"one_minus",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"saturate",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"normalize",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"abs",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"floor",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"ceil",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"frac",ValueKind::Dynamic,Pins::Unary,true,"fract"},
    {"sine",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"cosine",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"sqrt",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"component",ValueKind::Scalar,Pins::Unary,true,{}},
    {"cast",ValueKind::Dynamic,Pins::Unary,true,{}},
    {"length",ValueKind::Scalar,Pins::Unary,true,{}},
    {"distance",ValueKind::Scalar,Pins::Binary,true,{}},
    {"cross",ValueKind::Vector3,Pins::Binary,true,{}},
    {"step",ValueKind::Dynamic,Pins::Binary,true,{}},
    {"smoothstep",ValueKind::Dynamic,Pins::Ternary,true,{}},
    {"function",ValueKind::Dynamic,Pins::Custom,true,{}},
    {"function_input",ValueKind::Dynamic,Pins::None,false,{}},
    {"static_switch",ValueKind::Dynamic,Pins::Binary,true,{}},
    {"make_attributes",ValueKind::Attributes,Pins::Custom,true,{}},
    {"get_attribute",ValueKind::Dynamic,Pins::Custom,true,{}},
    {"set_attributes",ValueKind::Attributes,Pins::Custom,true,{}},
    {"blend_attributes",ValueKind::Attributes,Pins::Ternary,true,{}},
    {"layer_stack",ValueKind::Attributes,Pins::Custom,true,{}},
    {"reroute",ValueKind::Dynamic,Pins::Unary,false,{}},
    {"type_assert",ValueKind::Dynamic,Pins::Unary,false,{}}
};
constexpr Definition const* find(std::string_view operation) noexcept {
    for(auto const& entry:definitions)
        if(entry.operation==operation)return &entry;
    return nullptr;
}
constexpr unsigned width(ValueKind kind) noexcept {
    switch(kind) {
    case ValueKind::Scalar:return 1;
    case ValueKind::Vector2:return 2;
    case ValueKind::Vector3:return 3;
    case ValueKind::Vector4:return 4;
    default:return 0;
    }
}
static_assert(find("texture")!=nullptr && width(find("texture")->output)==4);
static_assert(find("frac")!=nullptr && find("frac")->glslAlias=="fract");
static_assert(find("lerp")!=nullptr && find("lerp")->glslAlias=="mix");
} // namespace northstarcpp::material_expressions
