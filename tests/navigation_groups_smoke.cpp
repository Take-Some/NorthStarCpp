#include <northstarcpp/navigation_groups.hpp>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace northstarcpp::navigation;
namespace {
void require(bool okay,char const* message) {
    if(!okay)throw std::runtime_error(message);
}
template<class Operation>
void rejected(Operation operation,char const* message) {
    bool threw=false;
    try {operation();}
    catch(std::invalid_argument const&) {threw=true;}
    catch(std::length_error const&) {threw=true;}
    require(threw,message);
}

void check_roster_and_slots() {
    NpcGroups groups;
    require(groups.set_group(10,{30,20,40},Formation::Pairs,2.f),
        "New roster was not created");
    require(!groups.set_group(10,{30,20,40},Formation::Pairs,2.f),
        "Identical group command should preserve routes");
    require(groups.find(10)==groups.find(20) && groups.find(30)==groups.find(40),
        "Membership lookup disagrees for members of the same group");
    require(!groups.find(0) && !groups.find(99) && !groups.slot(10) && !groups.slot(99),
        "Unknown entities or leaders were assigned follower slots");
    const auto slot=groups.slot(20);
    require(slot && slot->leader==10 && slot->index==1 &&
        slot->leader_index==std::numeric_limits<std::size_t>::max() &&
        slot->shape==Formation::Pairs && slot->spacing==2.f,
        "Formation slot lost roster ordering or shape");
    const auto first=groups.slot(30)->destination({0.f,0.f,0.f},0.f);
    const auto second=slot->destination({0.f,0.f,0.f},0.f);
    require(first.x<0.f && second.x>0.f && first.z==second.z,
        "Pairs formation should have distinct left/right destinations");
    require(groups.set_group(10,{40,20},Formation::Wedge,3.f),
        "Replacing or reordering a roster had no effect");
    require(!groups.find(30) && groups.slot(40)->index==0 &&
        groups.slot(20)->index==1 && groups.find(10)->shape==Formation::Wedge,
        "Replacing roster retained removed membership or stale slots");
    require(groups.set_group(10,groups.find(10)->followers,Formation::Column,2.f),
        "Aliased roster input was not safe to update");
    require(!groups.set_group(20,{}),
        "Empty roster through a follower must not disband its leader");
    require(groups.find(10) && groups.find(20),"Follower empty roster mutated the group");
    require(groups.set_group(10,{}) && !groups.find(10) && !groups.find(20),
        "Empty leader roster did not clear all membership");
    require(!groups.set_group(10,{}),"Repeated empty roster was not a no-op");
}

void check_atomic_membership() {
    NpcGroups groups;
    groups.set_group(10,{11,12});
    groups.set_group(20,{21,22},Formation::Wedge,2.f);
    rejected([&]{groups.set_group(10,{13,21});},"Cross-group follower was accepted");
    rejected([&]{groups.set_group(10,{20});},"Another group's leader became a follower");
    rejected([&]{groups.set_group(11,{10});},"Group membership cycle was accepted");
    rejected([&]{groups.set_group(11,{30});},"Existing follower became another leader");
    rejected([&]{groups.set_group(10,{11,11});},"Duplicate membership was accepted");
    rejected([&]{groups.set_group(10,{10});},"Leader was also added as a follower");
    rejected([&]{groups.set_group(10,{0});},"Zero follower ID was accepted");
    rejected([&]{groups.set_group(0,{});},"Zero leader ID was accepted");
    rejected([&]{groups.set_group(10,{11},static_cast<Formation>(99));},
        "Invalid formation enum was accepted");
    for(auto spacing:{0.f,9.f,std::numeric_limits<float>::infinity(),
                     std::numeric_limits<float>::quiet_NaN()})
        rejected([&]{groups.set_group(10,{11},Formation::Column,spacing);},
            "Invalid formation spacing was accepted");
    rejected([&]{groups.set_group(10,{11,12,13,14,15,16,17,18,19});},
        "Follower capacity was exceeded");
    require(groups.groups().size()==2 && groups.find(10)->followers==
        std::vector<std::uint64_t>{11,12} && groups.find(20)->followers==
        std::vector<std::uint64_t>{21,22} && !groups.find(13),
        "Rejected replacement partially changed membership");
    require(groups.remove_member(21),"Explicit member removal failed");
    require(groups.set_group(10,{11,12,21}) && groups.find(21)->leader==10,
        "Explicit remove then transfer failed");
    require(groups.find(20)->followers==std::vector<std::uint64_t>{22},
        "Transferring one member damaged another group");
}

void check_leader_and_lifecycle() {
    NpcGroups groups;
    groups.set_group(10,{30,20,40},Formation::Pairs,2.f);
    require(groups.remove_member(10),"Leader removal failed");
    require(!groups.find(10) && groups.find(30)->leader==30 &&
        groups.find(30)->followers==std::vector<std::uint64_t>{20,40} &&
        groups.find(30)->shape==Formation::Pairs && groups.slot(40)->index==1,
        "Leader promotion did not preserve surviving order and formation");
    require(!groups.remove_member(10),"Repeated removal changed the group");
    require(groups.remove_member(20) && groups.slot(40)->index==0,
        "Removed follower left a stale slot");
    require(groups.remove_member(30) && groups.groups().empty() && !groups.find(40),
        "Last surviving member retained a singleton group");
    groups.set_group(1,{2});
    require(groups.remove_member(2) && !groups.find(1),
        "Removing the final follower retained leader membership");
    groups.set_group(1,{2,3});
    groups.set_group(4,{5});
    require(groups.disband(2) && !groups.find(1) && !groups.find(3) && groups.find(5),
        "Disband through member failed or damaged another group");
    require(!groups.disband(2) && !groups.disband(0),"Disband was not idempotent");
    groups.clear();
    require(groups.groups().empty() && !groups.find(4) && !groups.find(5),
        "Scene teardown retained group membership");
}

void check_reconcile() {
    NpcGroups groups;
    groups.set_group(10,{11,12,13,14},Formation::Wedge,3.f);
    groups.set_group(20,{21,22});
    require(!groups.reconcile([](std::uint64_t){return true;}),
        "Unchanged scene rebuilt group membership");
    require(groups.reconcile([](std::uint64_t id) {
        return id!=10 && id!=11 && id!=13 && id!=21 && id!=22;
    }),"Destroyed entities did not change membership");
    require(groups.groups().size()==1 && !groups.find(10) && !groups.find(11) &&
        !groups.find(13) && !groups.find(20) && groups.find(12)->leader==12 &&
        groups.find(12)->followers==std::vector<std::uint64_t>{14} &&
        groups.slot(14)->index==0 && groups.find(12)->spacing==3.f,
        "Reconcile retained stale IDs or chose the wrong surviving leader");
    groups.set_group(30,{31,32});
    bool threw=false;
    try {
        groups.reconcile([](std::uint64_t id) {
            if(id==32)throw std::runtime_error("scene lookup failed");
            return id!=12;
        });
    } catch(std::runtime_error const&) {threw=true;}
    require(threw && groups.groups().size()==2 && groups.find(12) && groups.find(14),
        "Throwing eligibility predicate partially pruned groups");
    require(groups.reconcile([](std::uint64_t){return false;}) && groups.groups().empty(),
        "Scene removal did not clear all groups");
    require(!groups.reconcile([](std::uint64_t){return false;}),
        "Reconcile on an empty scene was not a no-op");
}

void check_capacity() {
    NpcGroups groups;
    for(std::size_t i=0;i<NpcGroups::max_groups;++i)
        groups.set_group(2*i+1,{2*i+2});
    rejected([&]{groups.set_group(10000,{10001});},"Group capacity was exceeded");
    require(groups.groups().size()==NpcGroups::max_groups && !groups.find(10000),
        "Capacity failure partially published a group");
    require(groups.set_group(1,{2},Formation::Pairs,2.f),
        "At capacity, existing group could not be updated");
    require(groups.disband(1) && groups.set_group(10000,{10001}),
        "Disband did not release group capacity");
}
}

int main() {
    check_roster_and_slots();
    check_atomic_membership();
    check_leader_and_lifecycle();
    check_reconcile();
    check_capacity();
    std::cout<<"NPC group roster, ownership, formations, leader replacement and lifecycle: PASS\n";
}
