#include "../engine/northstarcpp/modules/render/shared/materials/translucent_triangle_order.hpp"

#include <array>
#include <limits>
#include <stdexcept>

int main()
{
    using northstarcpp::render::TranslucentTriangle;
    using northstarcpp::render::sort_translucent_triangles;

    std::vector<TranslucentTriangle> triangles, scratch;
    sort_translucent_triangles(triangles, scratch);
    triangles = {
        {3.f, 0, 0}, {8.f, 0, 3}, {8.f, 0, 6},
        {-4.f, 1, 0}, {8.f, 1, 3}, {3.f, 1, 6},
        {std::numeric_limits<float>::quiet_NaN(), 2, 0}
    };
    using Key = std::array<std::uint32_t, 2>;
    constexpr std::array<Key, 7> expected{{
        {0, 3}, {0, 6}, {1, 3}, {0, 0}, {1, 6}, {1, 0}, {2, 0}
    }};

    for (int pass = 0; pass < 2; ++pass) {
        sort_translucent_triangles(triangles, scratch);
        for (std::size_t i = 0; i < triangles.size(); ++i)
            if (Key{triangles[i].draw_id, triangles[i].first} != expected[i])
                throw std::runtime_error("Translucent triangle depth/order regression");
    }

    // Cover the radix path, negative depths and signed zero across draws.
    struct Input { float distance; std::uint32_t id; };
    std::vector<Input> input;
    triangles.clear();
    for (std::uint32_t i = 0; i < 144; ++i) {
        auto const depth = (i % 11 == 0) ? -0.f : float(int((i * 31) % 37) - 18);
        input.push_back({depth, i});
        triangles.emplace_back(depth, i % 4, i);
    }
    std::stable_sort(input.begin(), input.end(),
        [](Input const& a, Input const& b) { return a.distance > b.distance; });
    sort_translucent_triangles(triangles, scratch);
    for (std::size_t i = 0; i < triangles.size(); ++i)
        if (triangles[i].first != input[i].id)
            throw std::runtime_error("Translucent radix depth/order regression");

    // Coplanar submissions from different draws keep their submission order.
    // A third depth at the end must still take the general ordering path.
    for (bool third_layer : {false, true}) {
        triangles.clear();
        for (std::uint32_t i = 0; i < 257; ++i) {
            float depth = i % 3 ? 14.f : -2.f;
            if (third_layer && i == 256) depth = 4.f;
            triangles.emplace_back(depth, i % 5, i);
        }
        auto reference = triangles;
        std::stable_sort(reference.begin(), reference.end(), [](auto a, auto b) {
            return a.depth_key < b.depth_key;
        });
        sort_translucent_triangles(triangles, scratch);
        for (std::size_t i = 0; i < triangles.size(); ++i)
            if (triangles[i].first != reference[i].first)
                throw std::runtime_error("Layered transparency ordering regression");
    }
}
