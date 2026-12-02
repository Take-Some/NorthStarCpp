#include "editor_outliner_reparent.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace northstarcpp;
using namespace northstarcpp::editor;

static void check(bool condition,char const* message) {
    if(!condition)throw std::runtime_error(message);
}
template<class F> static void rejected(F&& run,char const* message) {
    bool caught=false;
    try {run();}catch(std::runtime_error const&) {caught=true;}
    check(caught,message);
}
static Scene fixture() {
    Scene scene;
    scene.version=3;
    scene.layers={{"First",true},{"Second",true}};
    for(std::uint64_t id=1;id<=5;++id) {
        SceneObject actor;
        actor.node.id=id;
        actor.node.layer=id<4?"First":"Second";
        actor.node.parent=id==2?1:id==5?4:0;
        scene.objects.push_back(actor);
    }
    return scene;
}
int main() {
    try {
        auto scene=fixture();
        OutlinerReparentRequest request;
        request.expected_revision=41;
        // Indices intentionally wrong: stable IDs own V3 identity.
        request.actors={{1,99},{2,99},{3,99},{1,99}};
        request.actor_target=true;
        request.target={4,99};
        auto const plan=planOutlinerReparent(scene,request,41);
        check(plan.changes.size()==2 && plan.batch.operations.size()==4,
              "Multi-selection must move each selected root once");
        check(plan.batch.expected_revision==41,"Batch lost the captured scene revision");
        for(auto const& change:plan.changes) {
            auto const id=scene.objects[change.index].node.id;
            check((id==1 || id==3) && change.parent==4 && change.layer=="Second",
                  "Selected descendant was detached, or target layer was lost");
        }
        for(auto const& command:plan.batch.operations)
            check(command.entity_id==1 || command.entity_id==3,
                  "Descendants and duplicate selection entries must not become extra operations");

        // A vector reorder must never retarget a captured actor index.
        std::reverse(scene.objects.begin(),scene.objects.end());
        auto const reordered=planOutlinerReparent(scene,request,41);
        check(reordered.changes.size()==2,"Actor reorder lost selection roots");
        for(auto const& change:reordered.changes) {
            auto const id=scene.objects[change.index].node.id;
            check(id==1 || id==3,"Captured scene index moved the wrong actor");
        }
        scene=fixture();
        request.target={2,-1};
        rejected([&] {planOutlinerReparent(scene,request,41);},
                 "Dropping beneath any selected subtree must reject the entire batch");
        check(scene.objects[0].node.parent==0 && scene.objects[2].node.parent==0,
              "Rejected planning mutated the scene");
        request.target={1,-1};
        rejected([&] {planOutlinerReparent(scene,request,41);},
                 "Self-parenting must be rejected");
        request.target={4,-1};
        rejected([&] {planOutlinerReparent(scene,request,42);},
                 "A scene edit while dragging must invalidate the request");
        request.actors.push_back({999,-1});
        rejected([&] {planOutlinerReparent(scene,request,41);},
                 "A removed source actor must reject the complete selection");
        request.actors.pop_back();
        request.target={999,-1};
        rejected([&] {planOutlinerReparent(scene,request,41);},
                 "A removed target must not silently detach actors");
        request.target={4,-1};
        auto invalid=scene;
        invalid.objects[3].node.parent=5;
        rejected([&] {planOutlinerReparent(invalid,request,41);},
                 "A pre-existing target cycle must not hang or be accepted");
        invalid=scene;
        invalid.objects[0].node.parent=2;
        rejected([&] {planOutlinerReparent(invalid,request,41);},
                 "A pre-existing selected-actor cycle must be rejected");

        OutlinerReparentRequest detach;
        detach.expected_revision=41;
        detach.actors={{2,-1}};
        auto detached=planOutlinerReparent(scene,detach,41);
        check(detached.changes.size()==1 && detached.changes[0].parent==0 &&
              detached.changes[0].layer=="First" && detached.batch.operations.size()==1,
              "Drop on empty space must detach while preserving the actor layer");
        detach.actors={{1,-1},{3,-1}};
        check(planOutlinerReparent(scene,detach,41).changes.empty(),
              "An unchanged hierarchy must not create an undo checkpoint");
        detach.target_layer="Second";
        auto layered=planOutlinerReparent(scene,detach,41);
        check(layered.changes.size()==2 && layered.batch.operations.size()==2,
              "Moving multiple roots to a layer must form one batch");
        for(auto const& command:layered.batch.operations)
            check(command.kind==EditorCommandKind::set_layer && command.text=="Second",
                  "Layer move generated an unnecessary attachment operation");

        Scene legacy;
        legacy.objects.resize(2);
        OutlinerReparentRequest oldRequest;
        oldRequest.actors={{0,0},{0,1}};
        oldRequest.expected_revision=9;
        oldRequest.target_layer="LegacyLayer";
        auto oldPlan=planOutlinerReparent(legacy,oldRequest,9);
        check(oldPlan.changes.size()==2 && oldPlan.batch.operations.empty(),
              "Legacy scenes must use one native edit without invalid ID-based commands");
        rejected([&] {planOutlinerReparent(legacy,oldRequest,10);},
                 "Legacy index fallback must reject a changed scene revision");
        legacy.version=3;
        rejected([&] {planOutlinerReparent(legacy,oldRequest,9);},
                 "V3 scenes must never fall back to mutable object indices");
        std::cout<<"editor_outliner_reparent_smoke: PASS\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<"editor_outliner_reparent_smoke: FAIL "<<error.what()<<"\n";
        return 1;
    }
}
