// CPU regression for HLOD fallback coverage, ordering and shading eligibility.
// From engine root:
//   g++ -std=c++20 -Wall -Wextra -pedantic -I. tests/viewport_hlod_fallback_smoke.cpp -o out/qa/viewport_hlod_fallback_smoke
#include "engine/northstarcpp/modules/viewport/viewport_hlod_fallback.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using northstarcpp::viewport_detail::HlodOriginalFallback;
using northstarcpp::viewport_detail::hlod_needs_original_shading;

namespace {
void require(bool value,char const* message) {
    if(!value)throw std::runtime_error(message);
}

std::vector<std::size_t> draw_pass(HlodOriginalFallback const& routing,
                                 std::vector<std::size_t> const& order,
                                 std::vector<bool> const& ordinary,bool fallback) {
    std::vector<std::size_t> draws;
    for(auto const index:order)
        if(routing.draw_in_pass(index,ordinary.at(index),fallback))
            draws.push_back(index);
    return draws;
}

void unavailable_proxy_restores_geometry() {
    // The host suppressed members 1/2 for HLOD, but no derived mesh arrived.
    HlodOriginalFallback routing(4);
    std::vector<std::size_t> const order{0,1,2,3};
    std::vector<bool> const ordinary{true,false,false,true};
    auto visible=draw_pass(routing,order,ordinary,false);
    require(visible==std::vector<std::size_t>({0,3}),"ordinary visibility changed");
    routing.restore(std::vector<std::size_t>{1,2});
    auto restored=draw_pass(routing,order,ordinary,true);
    require(restored==std::vector<std::size_t>({1,2}),"missing proxy left an empty hole");
    visible.insert(visible.end(),restored.begin(),restored.end());
    std::sort(visible.begin(),visible.end());
    require(visible==order,"original geometry was lost or duplicated");
}

void budget_failure_and_ready_proxy_are_distinct() {
    HlodOriginalFallback routing(6);
    std::vector<std::size_t> const order{0,1,2,3,4,5};
    std::vector<bool> const ordinary{true,false,false,false,false,true};
    // Members 1/2 had a valid bake that exceeded the current frame budget.
    routing.restore(std::vector<std::size_t>{1,2});
    // Members 3/4 are represented by a successfully submitted baked mesh.
    auto first=draw_pass(routing,order,ordinary,false);
    auto second=draw_pass(routing,order,ordinary,true);
    std::array<unsigned,6> representations{};
    for(auto i:first)++representations[i];
    for(auto i:second)++representations[i];
    ++representations[3];++representations[4];
    require(std::all_of(representations.begin(),representations.end(),
                        [](unsigned n){return n==1;}),
            "budget fallback or ready proxy has incorrect coverage");
}

void selected_and_attached_members_are_not_duplicated() {
    HlodOriginalFallback routing(5);
    // The canonical actor order may differ from NSCN storage order.
    std::vector<std::size_t> const order{4,2,1,0,3};
    // 2 and 0 have selection/first-person/attachment visibility overrides.
    std::vector<bool> const ordinary{true,false,true,false,false};
    routing.restore(std::vector<std::size_t>{0,1,2,3,4,2});
    routing.restore(std::vector<std::size_t>{1,4});
    require(routing.size()==5,"duplicate restore requests inflated the mask");
    require(draw_pass(routing,order,ordinary,false)==std::vector<std::size_t>({2,0}),
            "ordinary visibility override changed");
    require(draw_pass(routing,order,ordinary,true)==std::vector<std::size_t>({4,1,3}),
            "fallback duplicated an override or lost canonical order");
}

void invalid_proxy_does_not_partially_mutate_routing() {
    HlodOriginalFallback routing(3);
    routing.restore(std::vector<std::size_t>{1});
    bool rejected=false;
    try {routing.restore(std::vector<std::size_t>{0,3});}
    catch(std::out_of_range const&) {rejected=true;}
    require(rejected,"out-of-scene HLOD member accepted");
    require(routing.size()==1 && !routing.contains(0) && routing.contains(1),
            "invalid restore partially changed the frame");
    require(!routing.contains(999),"out-of-range mask lookup succeeded");
}

void foliage_keeps_its_original_material_path() {
    require(!hlod_needs_original_shading(0,false),"opaque static HLOD was disabled");
    require(hlod_needs_original_shading(1,false),"masked leaves entered static HLOD");
    require(hlod_needs_original_shading(2,false),"translucency entered static HLOD");
    require(hlod_needs_original_shading(0,true),"per-instance wind entered static HLOD");
    require(hlod_needs_original_shading(1,true),"masked wind foliage entered HLOD");
}

void large_scene_remains_bounded_and_deduplicated() {
    constexpr std::size_t count=65536;
    HlodOriginalFallback routing(count);
    std::vector<std::size_t> members;
    for(std::size_t i=0;i<count;i+=7)members.push_back(i);
    members.push_back(count-1);
    routing.restore(members);routing.restore(members);
    std::sort(members.begin(),members.end());
    members.erase(std::unique(members.begin(),members.end()),members.end());
    require(routing.size()==members.size(),"large scene lost bounded membership");
    require(routing.contains(count-1),"last valid actor was lost");
}
}

int main() {
    try {
        unavailable_proxy_restores_geometry();
        budget_failure_and_ready_proxy_are_distinct();
        selected_and_attached_members_are_not_duplicated();
        invalid_proxy_does_not_partially_mutate_routing();
        foliage_keeps_its_original_material_path();
        large_scene_remains_bounded_and_deduplicated();
        std::cout << "HLOD original fallback: 6 groups PASS\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr << "HLOD original fallback FAIL: " << error.what() << '\n';
        return 1;
    }
}
