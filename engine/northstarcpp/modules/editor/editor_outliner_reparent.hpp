#pragma once
#include <northstarcpp/editor_commands_api.hpp>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace northstarcpp::editor {

// Indices are retained only for old scenes with no stable node IDs. Every
// request also carries the revision observed when the drag began.
struct OutlinerActorReference {
    std::uint64_t id=0;
    int legacy_index=-1;
};
struct OutlinerReparentRequest {
    std::vector<OutlinerActorReference> actors;
    OutlinerActorReference target;
    bool actor_target=false;
    std::string target_layer;
    std::uint64_t expected_revision=0;
};
struct OutlinerReparentChange {
    std::size_t index=0;
    std::uint64_t parent=0;
    std::string layer;
};
struct OutlinerReparentPlan {
    EditorCommandBatch batch;
    std::vector<OutlinerReparentChange> changes;
};

// Prepare every change before mutating the scene. Selected descendants follow
// their selected ancestor, keeping the existing subtree and its layer metadata.
// V3 callers submit batch exactly once; legacy callers apply changes in one
// editScene transaction.
inline OutlinerReparentPlan planOutlinerReparent(
    Scene const& scene,OutlinerReparentRequest const& request,
    std::uint64_t currentRevision) {
    if(request.expected_revision!=currentRevision)
        throw std::runtime_error("The scene changed during the drag. Drag the actors again.");
    OutlinerReparentPlan plan;
    plan.batch.expected_revision=request.expected_revision;
    if(request.actors.empty())return plan;

    std::unordered_map<std::uint64_t,std::size_t> byId;
    byId.reserve(scene.objects.size());
    for(std::size_t i=0;i<scene.objects.size();++i) {
        auto const id=scene.objects[i].node.id;
        if(id && !byId.emplace(id,i).second)
            throw std::runtime_error("The scene contains duplicate actor IDs.");
    }
    auto resolve=[&](OutlinerActorReference const& ref)->std::size_t {
        if(ref.id) {
            auto const it=byId.find(ref.id);
            if(it==byId.end())
                throw std::runtime_error("A dragged actor or drop target is no longer in the scene.");
            return it->second;
        }
        if(scene.version>=3 || ref.legacy_index<0 ||
           std::size_t(ref.legacy_index)>=scene.objects.size() ||
           scene.objects[std::size_t(ref.legacy_index)].node.id)
            throw std::runtime_error("The actor has no valid scene identity.");
        return std::size_t(ref.legacy_index);
    };

    std::uint64_t targetId=0;
    std::string targetLayer=request.target_layer;
    if(request.actor_target) {
        auto const index=resolve(request.target);
        targetId=scene.objects[index].node.id;
        if(!targetId)
            throw std::runtime_error("This legacy actor cannot be used as an attachment parent.");
        targetLayer=scene.objects[index].node.layer;
    }

    std::vector<std::size_t> selected;
    std::unordered_set<std::size_t> seenIndices;
    std::unordered_set<std::uint64_t> selectedIds;
    for(auto const& ref:request.actors) {
        auto const index=resolve(ref);
        if(!seenIndices.insert(index).second)continue;
        selected.push_back(index);
        if(auto const id=scene.objects[index].node.id)selectedIds.insert(id);
    }
    // Check the whole target chain before producing any operation, including
    // when the target is itself a selected descendant.
    std::unordered_set<std::uint64_t> visited;
    for(auto id=targetId;id;) {
        if(selectedIds.count(id))
            throw std::runtime_error("Cannot attach actors beneath themselves or their descendants.");
        if(!visited.insert(id).second)
            throw std::runtime_error("The attachment target has a cyclic hierarchy.");
        auto const it=byId.find(id);
        if(it==byId.end())break;
        id=scene.objects[it->second].node.parent;
    }

    for(auto const index:selected) {
        auto const& node=scene.objects[index].node;
        bool followsAncestor=false;
        visited.clear();
        if(node.id)visited.insert(node.id);
        for(auto parent=node.parent;parent;) {
            if(!visited.insert(parent).second)
                throw std::runtime_error("A dragged actor has a cyclic hierarchy.");
            if(selectedIds.count(parent))followsAncestor=true;
            auto const it=byId.find(parent);
            if(it==byId.end())break;
            parent=scene.objects[it->second].node.parent;
        }
        if(followsAncestor)continue;
        auto const layer=request.actor_target || !targetLayer.empty()?targetLayer:node.layer;
        if(node.parent==targetId && node.layer==layer)continue;
        plan.changes.push_back({index,targetId,layer});
        if(scene.version<3)continue;
        if(node.parent!=targetId) {
            EditorCommand command;
            command.kind=EditorCommandKind::set_parent;
            command.entity_id=node.id;
            command.related_entity_id=targetId;
            plan.batch.operations.push_back(std::move(command));
        }
        if(node.layer!=layer) {
            EditorCommand command;
            command.kind=EditorCommandKind::set_layer;
            command.entity_id=node.id;
            command.text=layer;
            plan.batch.operations.push_back(std::move(command));
        }
    }
    return plan;
}
} // namespace northstarcpp::editor
