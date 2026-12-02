#include <northstarcpp/player_blueprint.hpp>
#include <northstarcpp/player_controller.hpp>
#include <northstarcpp/player_camera_runtime.hpp>
#include <northstarcpp/player_animation_controller.hpp>
#include <northstarcpp/physics.hpp>
#include <northstarcpp/npc_visual_facing.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace {
void verify_npc_visual_facing() {
    using namespace northstarcpp;
    Scene source;source.version=3;
    SceneObject pawn; pawn.node.id=101;pawn.mass=72.f;
    pawn.position={3.f,0.f,7.f};pawn.node.rotation.y=90.f;
    SceneObject mesh;mesh.node.id=201;mesh.node.parent=101;mesh.mass=0.f;
    mesh.position=pawn.position;mesh.node.rotation={12.f,90.f,-7.f};
    mesh.node.scale={.8f,1.1f,.95f};mesh.node.asset="models/npc.ydd";
    source.objects={pawn,mesh};
    auto visual=source;
    gameplay::apply_npc_visual_yaw(source,visual,101,201,0.f);
    const auto& prepared=visual.objects[1];
    if(std::abs(prepared.node.rotation.y)>.0001f ||
       prepared.node.rotation.x!=12.f || prepared.node.rotation.z!=-7.f ||
       prepared.node.scale.x!=.8f || prepared.node.scale.y!=1.1f ||
       prepared.node.scale.z!=.95f || prepared.node.asset!=mesh.node.asset ||
       prepared.position.x!=pawn.position.x || prepared.position.z!=pawn.position.z ||
       visual.objects[0].node.rotation.y!=90.f ||
       source.objects[1].node.rotation.y!=90.f)
        throw std::runtime_error("NPC static mesh facing lost authored basis or changed physics source");
    // Child90/Pawn90 means no model correction, not an extra90-degree turn.
    gameplay::apply_npc_visual_yaw(source,visual,101,201,1.57079632679f);
    if(std::abs(visual.objects[1].node.rotation.y-90.f)>.0001f)
        throw std::runtime_error("NPC child facing accumulated or doubled its spawn yaw");
    source.objects[1].node.rotation.y=120.f;
    visual=source;
    gameplay::apply_npc_visual_yaw(source,visual,101,201,0.f);
    if(std::abs(visual.objects[1].node.rotation.y-30.f)>.0001f)
        throw std::runtime_error("NPC facing discarded its authored model yaw correction");
    // Primitive Pawns retain their renderer override without rotating Jolt.
    visual=source;
    gameplay::apply_npc_visual_yaw(source,visual,101,0,-1.57079632679f);
    float heading=0.f;
    if(visual.components.size()!=1 || visual.components[0].entity_id!=101 ||
       visual.components[0].type!="engine.model.visual_yaw")
        throw std::runtime_error("NPC primitive facing override was lost");
    std::memcpy(&heading,visual.components[0].payload.data(),sizeof(heading));
    if(std::abs(heading+1.57079632679f)>.0001f ||
       visual.objects[0].node.rotation.y!=90.f)
        throw std::runtime_error("NPC visual yaw changed the physical Pawn rotation");
}
}
int main() {
    using namespace northstarcpp;
    verify_npc_visual_facing();
    Scene authored;authored.version=3;authored.name="Player Runtime Attachments";
    auto ids=player_blueprint::create(authored,"Player",{9.f,0.f,9.f},"models/player.ydd");
    player_blueprint::Animation graph;
    graph.idle="animations/idle.ycd";
    graph.walk="animations/walk.ycd";
    graph.run="animations/run.ycd";
    graph.jump="animations/jump.ycd";
    graph.fall="animations/fall.ycd";
    player_blueprint::set_animation(authored,ids.mesh,graph);
    // Authored Camera Entity owns its attachment offset, not a hardcoded
    // Pawn+eye-height position. Motor is a separate following Scene Entity.
    auto authoredCamera=gameplay::entity_index(authored,ids.camera).value();
    authored.objects[authoredCamera].position.x+=.35f;
    authored.objects[authoredCamera].position.z+=.20f;
    player_blueprint::Camera thirdPerson;
    thirdPerson.mode=player_blueprint::ViewMode::ThirdPerson;
    thirdPerson.spring_arm_length=5.f;
    thirdPerson.shoulder=.75f;
    player_blueprint::set_camera(authored,ids.camera,thirdPerson);
    PhysicsScene world(authored);
    auto startupEvent=world.poll_controller_event();
    if(!startupEvent ||
       startupEvent->kind!=gameplay::PossessionEventKind::OnPossess ||
       startupEvent->pawn!=ids.pawn || startupEvent->revision!=1 ||
       world.poll_controller_event())
        throw std::runtime_error("Auto possession must emit one OnPossess");
    if(world.controlled_entity()!=ids.pawn)
        throw std::runtime_error("PlayerController did not possess the Pawn");
    if(world.view_target()!=ids.pawn)
        throw std::runtime_error("Camera did not default to possessed Pawn");
    world.set_view_target(ids.camera);
    if(world.view_target()!=ids.camera ||
       world.view_target_index()!=gameplay::entity_index(authored,ids.camera) ||
       world.controlled_entity()!=ids.pawn)
        throw std::runtime_error("PhysicsScene View Target changed Pawn possession");
    world.reset_view_target();
    if(world.view_target()!=ids.pawn)
        throw std::runtime_error("PhysicsScene failed to restore Pawn camera");
    auto const pawn=gameplay::entity_index(world.scene(),ids.pawn).value();
    auto const motor=gameplay::entity_index(world.scene(),ids.motor).value();
    auto const camera=gameplay::entity_index(world.scene(),ids.camera).value();
    auto const mesh=gameplay::entity_index(world.scene(),ids.mesh).value();
    for(int i=0;i<35;++i)
        world.step(1.f/60.f,1.f,0.f);
    auto const& bodies=world.scene().objects;
    auto const& position=bodies[pawn].position;
    auto const& motorPosition=bodies[motor].position;
    auto const& cameraPosition=bodies[camera].position;
    auto const& meshPosition=bodies[mesh].position;
    auto cameraEye=gameplay::camera_anchor(world.scene(),ids.pawn,1.45f);
    if(std::abs(cameraEye.x-cameraPosition.x)>.001f ||
       std::abs(cameraEye.y-cameraPosition.y)>.001f)
        throw std::runtime_error("Camera anchor ignored Camera Entity transform");
    CameraDirector director;
    if(!gameplay::configure_player_camera(director,world.scene(),world.controlled_entity()) ||
       director.mode()!=CameraMode::third_person ||
       director.settings().third_person_distance!=5.f ||
       director.settings().shoulder_offset!=.75f)
        throw std::runtime_error("Possessed Pawn camera could not configure CameraDirector");
    world.set_view_target(ids.camera);
    if(!gameplay::configure_view_target_camera(director,world.scene(),world.view_target()) ||
       director.settings().third_person_distance!=5.f ||
       world.controlled_entity()!=ids.pawn)
        throw std::runtime_error("Camera target changed Pawn possession");
    world.reset_view_target();
    if(!gameplay::configure_view_target_camera(director,world.scene(),world.view_target()) ||
       world.view_target()!=ids.pawn)
        throw std::runtime_error("View target did not restore Pawn camera");
    auto offset=player_blueprint::mesh(world.scene(),ids.mesh).offset;
    if(std::abs(motorPosition.x-position.x)>.001f||
       std::abs(motorPosition.y-position.y)>.001f||
       std::abs(motorPosition.z-position.z)>.001f||
       std::abs(cameraPosition.x-position.x-.35f)>.001f||
       std::abs(cameraPosition.z-position.z-.20f)>.001f||
       std::abs(cameraPosition.y-position.y-1.65f)>.001f||
       std::abs(meshPosition.x-position.x-offset.x)>.001f||
       std::abs(meshPosition.y-position.y-offset.y)>.001f||
       std::abs(meshPosition.z-position.z-offset.z)>.001f)
        throw std::runtime_error("SkeletalMesh/Camera did not follow physics Pawn");
    auto sample=world.player_animation();
    if(!sample || sample->mesh_id!=ids.mesh ||sample->pawn_id!=ids.pawn||
       sample->state.empty())
        throw std::runtime_error("Player Animation runtime did not update");
    // Runtime camera Entity deletion must not leave View Target attached to
    // a tombstoned physics index or accidentally unpossess the live Pawn.
    SceneObject spectator;
    spectator.name="RuntimeSpectator";
    spectator.node.id=45001;
    spectator.position={50.f,2.f,40.f};
    spectator.size=.25f;
    spectator.mass=0.f;
    spectator.node.collision=false;
    auto const runtime_camera=world.spawn_runtime(spectator);
    world.set_view_target(spectator.node.id);
    world.destroy_runtime(runtime_camera);
    if(world.view_target()!=ids.pawn || world.controlled_entity()!=ids.pawn)
        throw std::runtime_error("Deleting runtime View Target lost Pawn ownership");
    bool deadCameraRejected=false;
    try {world.set_view_target(spectator.node.id);}
    catch(std::invalid_argument const&) {deadCameraRejected=true;}
    if(!deadCameraRejected)
        throw std::runtime_error("Destroyed runtime Camera Entity was accepted");
    world.unpossess();
    auto removedEvent=world.poll_controller_event();
    if(!removedEvent ||
       removedEvent->kind!=gameplay::PossessionEventKind::OnUnPossess ||
       removedEvent->pawn!=ids.pawn || removedEvent->revision!=2)
        throw std::runtime_error("Jolt UnPossess event missing");
    if(world.player_animation())
        throw std::runtime_error("Animation still bound after Unpossess");
    world.possess(ids.pawn);
    auto rebound=world.poll_controller_event();
    if(!rebound ||
       rebound->kind!=gameplay::PossessionEventKind::OnPossess ||
       rebound->pawn!=ids.pawn || rebound->revision!=3)
        throw std::runtime_error("Jolt OnPossess missing after rebind");
    world.possess(ids.pawn);
    if(world.poll_controller_event())
        throw std::runtime_error("Duplicate Jolt Possess generated event");
    if(!world.player_animation())
        throw std::runtime_error("Animation not rebound after Possess");
    // Clip-driven movement enters the selected Jolt CharacterMotor as
    // collision-resolved velocity, not an unvalidated Scene teleport.
    Scene constrained;constrained.version=3;
    constrained.name="Root Motion Collision QA";
    auto subject=player_blueprint::create(constrained,
        "RootMotionPawn",{0.f,0.f,0.f},"models/player.ydd");
    SceneObject wall;
    wall.node.id=987654;
    wall.position={0.f,0.f,2.4f};
    wall.size=1.4f;
    wall.mass=0.f;
    constrained.objects.push_back(wall);
    PhysicsScene blocking(constrained);
    if(!blocking.supports_root_motion())
        throw std::runtime_error("Jolt provider lacks Root Motion extension");
    if(blocking.enqueue_root_motion(987654,{0.f,0.f,.1f},1.f/60.f)||
       blocking.enqueue_root_motion(subject.mesh,{0.f,.06f,0.f},1.f/60.f))
        throw std::runtime_error("Root Motion accepted wrong entity/vertical teleport");
    auto const avatar=gameplay::entity_index(blocking.scene(),subject.pawn).value();
    auto const initial_z=blocking.scene().objects[avatar].position.z;
    for(int tick=0;tick<80;++tick) {
        if(!blocking.enqueue_root_motion(subject.mesh,
            {0.f,0.f,.05f},1.f/60.f))
            throw std::runtime_error("Valid Root Motion rejected tick="+std::to_string(tick));
        blocking.step(1.f/60.f);
    }
    auto const resolved_z=blocking.scene().objects[avatar].position.z;
    std::cout<<"Jolt Root Motion world z="<<resolved_z
             <<" start="<<initial_z<<" collisionWallZ=2.4\\n";
    if(resolved_z-initial_z<.20f||resolved_z>1.9f)
        throw std::runtime_error(
            "Root Motion did not advance or penetrated collision wall");
    blocking.unpossess();
    if(blocking.enqueue_root_motion(subject.mesh,{.03f,0,0},1.f/60.f))
        throw std::runtime_error("Unpossessed motor accepted Root Motion");
    // One animation delta must not be multiplied by the number of Jolt
    // fixed substeps when a frame stalls and the host steps 3 ticks.
    Scene frame_batch;frame_batch.version=3;
    frame_batch.name="Root Motion Fixed Step Conservation";
    auto batch_ids=player_blueprint::create(frame_batch,
        "SubstepPawn",{0.f,0.f,0.f},"models/player.ydd");
    PhysicsScene one_step(frame_batch),three_steps(frame_batch);
    auto const batch_pawn=gameplay::entity_index(
        frame_batch,batch_ids.pawn).value();
    if(!one_step.enqueue_root_motion(batch_ids.mesh,{0.f,0.f,.05f},
            1.f/60.f)||
       !three_steps.enqueue_root_motion(batch_ids.mesh,{0.f,0.f,.05f},
            1.f/60.f))
        throw std::runtime_error("Substep Root Motion request refused");
    one_step.step(1.f/60.f);
    three_steps.step(3.f/60.f);
    auto const delta_once=one_step.scene().objects[batch_pawn].position.z;
    auto const delta_three=three_steps.scene().objects[batch_pawn].position.z;
    if(!(delta_once>0.f &&delta_three>=delta_once &&
         delta_three<delta_once*2.5f))
        throw std::runtime_error(
            "A stalled physics frame replayed one Root Motion delta multiple times");
    // Multiple physical Pawns: AI velocity is integrated by Jolt at the
    // fixed step without possessing the player's controller or teleporting.
    Scene ai_scene; ai_scene.version=3; ai_scene.name="Jolt Multi-Agent QA";
    auto local=player_blueprint::create(ai_scene,"Human",{0.f,0.f,-4.f},"models/player.ydd");
    auto npc=player_blueprint::create(ai_scene,"Autonomous",{2.f,0.f,0.f},"models/player.ydd",false);
    auto waiting=player_blueprint::create(ai_scene,"WaitingForRoute",{-2.f,0.f,3.f},
                                         "models/player.ydd",false);
    SceneObject obstacle;
    obstacle.node.id=999001;
    obstacle.name="AI Collision Wall";
    obstacle.position={4.2f,0.f,0.f};
    obstacle.size=1.4f;
    obstacle.mass=0.f;
    ai_scene.objects.push_back(obstacle);
    // Sharing a Pawn collision channel must not turn an ordinary rigid body
    // into a CharacterMotor or remove its legitimate angular response.
    SceneObject rotating_prop;
    rotating_prop.node.id=999002;
    rotating_prop.name="Free Pawn-Channel Capsule";
    rotating_prop.position={-8.f,0.f,-5.f};
    rotating_prop.size=1.8f;
    rotating_prop.mass=72.f;
    ai_scene.objects.push_back(rotating_prop);
    auto prop_collider=collision_authoring::defaults(1.8f);
    prop_collider.shape=collision_authoring::Shape::Capsule;
    prop_collider.dimensions={.65f,1.8f,.65f};
    prop_collider.object_type=collision_authoring::ObjectType::Pawn;
    collision_authoring::assign(ai_scene,rotating_prop.node.id,prop_collider);
    // A falling rigid body contacts the waiting Pawn above its centre. The
    // public impulse API deliberately excludes gameplay Pawns, so generate
    // this angular disturbance through a real collision instead.
    SceneObject striker;
    striker.node.id=999003;
    striker.name="Waiting Pawn Contact Striker";
    striker.position={-2.45f,1.9f,3.f};
    striker.size=.6f;
    striker.mass=30.f;
    ai_scene.objects.push_back(striker);
    PhysicsScene agent_world(ai_scene);
    if(!agent_world.supports_ai_motor())
        throw std::runtime_error("Jolt provider lacks multi-agent AI motor");
    const auto npc_index=gameplay::entity_index(ai_scene,npc.pawn).value();
    const auto waiting_index=gameplay::entity_index(ai_scene,waiting.pawn).value();
    const auto prop_index=gameplay::entity_index(ai_scene,rotating_prop.node.id).value();
    const auto initial=agent_world.scene().objects[npc_index].position;
    const auto waiting_initial=agent_world.scene().objects[waiting_index].position;
    auto verify_upright=[&](std::size_t index) {
        auto const& position=agent_world.scene().objects[index].position;
        auto const rotation=agent_world.orientation(index);
        if(!std::isfinite(position.y) || position.y<-.08f || position.y>.08f ||
           rotation.elements[1][1]<.999f ||
           std::abs(rotation.elements[1][0])>.001f ||
           std::abs(rotation.elements[1][2])>.001f)
            throw std::runtime_error("CharacterMotor tipped or lost its feet anchor: "+
                agent_world.scene().objects[index].name+" y="+
                std::to_string(position.y)+" upY="+
                std::to_string(rotation.elements[1][1]));
    };
    if(agent_world.controlled_entity()!=local.pawn)
        throw std::runtime_error("AI scene took possession from human");
    bool invalid=false;
    try {agent_world.set_ai_move_intent(local.pawn,1.f,0.f,3.f);}
    catch(std::invalid_argument const&) {invalid=true;}
    if(!invalid)throw std::runtime_error("AI motor accepted currently controlled player");
    // Floor friction generates angular impulses during contact resolution.
    // The waiting Pawn has no AI intent for the first half second, so this
    // also checks host initialization rather than only active-motor setup.
    agent_world.apply_impulse(prop_index,{100.f,0.f,0.f});
    bool ordinary_body_rotated=false;
    for(int tick=0;tick<240;++tick) {
        agent_world.set_ai_move_intent(npc.pawn,1.f,0.f,2.f);
        if(tick>=60)agent_world.set_ai_move_intent(waiting.pawn,1.f,0.f,2.f);
        agent_world.step(1.f/120.f);
        verify_upright(npc_index);
        verify_upright(waiting_index);
        ordinary_body_rotated=ordinary_body_rotated ||
            agent_world.orientation(prop_index).elements[1][1]<.98f;
    }
    const auto moved=agent_world.scene().objects[npc_index].position;
    if(moved.x<=initial.x+.35f || moved.x>=3.4f ||
       agent_world.controlled_entity()!=local.pawn)
        throw std::runtime_error("Jolt AI failed to move or penetrated wall");
    if(agent_world.scene().objects[waiting_index].position.x<waiting_initial.x+.5f)
        throw std::runtime_error("Waiting Pawn did not start its independent motor");
    if(!ordinary_body_rotated)
        throw std::runtime_error("CharacterMotor constraint leaked onto a generic rigid body");
    agent_world.clear_ai_move_intent(npc.pawn);
    agent_world.clear_ai_move_intent(waiting.pawn);
    auto const stopped=agent_world.scene().objects[npc_index].position;
    auto const waiting_stopped=agent_world.scene().objects[waiting_index].position;
    for(int tick=0;tick<40;++tick) {
        agent_world.step(1.f/120.f);
        verify_upright(npc_index);
        verify_upright(waiting_index);
    }
    if(std::abs(agent_world.scene().objects[npc_index].position.x-stopped.x)>.25f)
        throw std::runtime_error("AI stop left unbounded horizontal velocity");
    if(std::abs(agent_world.scene().objects[waiting_index].position.x-waiting_stopped.x)>.25f)
        throw std::runtime_error("Waiting Pawn retained velocity after AI stop");
    // Repeated ownership transfer keeps prepared bodies at their current
    // physical location; it must not snap them back to an authored spawn.
    for(int transfer=0;transfer<2;++transfer) {
        auto const before=agent_world.scene().objects[waiting_index].position;
        agent_world.possess(waiting.pawn);
        agent_world.unpossess();
        agent_world.possess(local.pawn);
        auto const after=agent_world.scene().objects[waiting_index].position;
        if(std::abs(after.x-before.x)>.0001f ||
           std::abs(after.y-before.y)>.0001f ||
           std::abs(after.z-before.z)>.0001f)
            throw std::runtime_error("Pawn ownership transfer changed its position");
        verify_upright(waiting_index);
    }
    std::cout<<"Jolt AI multi-agent collision: PASS (x="<<moved.x<<")\\n";
    std::cout<<"Jolt CharacterMotor upright waiting/moving/stopped Pawns: PASS\\n";
    std::cout<<"Jolt Player Blueprint: Possess/Unpossess + "
             <<"Camera/SkeletalMesh following + Animator PASS\n";
    return 0;
}
