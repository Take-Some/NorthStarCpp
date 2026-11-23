// NorthStarCpp — canonical fixed-width scalar and identity vocabulary.
// Keep C++ layouts explicit. Legacy global typedefs remain import shims only.
#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace northstarcpp::core {
using i8 = std::int8_t;
using u8 = std::uint8_t;
using i16 = std::int16_t;
using u16 = std::uint16_t;
using i32 = std::int32_t;
using u32 = std::uint32_t;
using i64 = std::int64_t;
using u64 = std::uint64_t;
using f32 = float;
using f64 = double;
using Byte = std::byte;

static_assert(sizeof(i8) == 1 && sizeof(u8) == 1);
static_assert(sizeof(i16) == 2 && sizeof(u16) == 2);
static_assert(sizeof(i32) == 4 && sizeof(u32) == 4);
static_assert(sizeof(i64) == 8 && sizeof(u64) == 8);
static_assert(sizeof(f32) == 4 && sizeof(f64) == 8);

template <typename Domain>
struct Id64 final {
    u64 value = 0; // Zero is invalid. Nonzero IDs are issued by the owning service.
    constexpr Id64() noexcept = default;
    explicit constexpr Id64(u64 raw) noexcept : value(raw) {}
    explicit constexpr operator bool() const noexcept { return value != 0; }
    friend constexpr bool operator==(Id64 a, Id64 b) noexcept { return a.value == b.value; }
    friend constexpr bool operator!=(Id64 a, Id64 b) noexcept { return !(a == b); }
    friend constexpr bool operator<(Id64 a, Id64 b) noexcept { return a.value < b.value; }
};

struct EntityDomain;
struct AssetDomain;
struct SceneDomain;
struct PhysicsQueryDomain;
using EntityId = Id64<EntityDomain>;
using AssetId = Id64<AssetDomain>;
using SceneId = Id64<SceneDomain>;
using PhysicsQueryId = Id64<PhysicsQueryDomain>;

static_assert(sizeof(EntityId) == sizeof(u64));
static_assert(std::is_trivially_copyable_v<EntityId>);
static_assert(!std::is_convertible_v<AssetId, EntityId>);
} // namespace northstarcpp::core
