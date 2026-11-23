#include <northstarcpp/player_blueprint.hpp>
#include <northstarcpp/player_character_motor.hpp>
#include <northstarcpp/scene_pawn.hpp>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace northstarcpp;
namespace {
void require(bool ok,char const* reason) {
    if(!ok)throw std::runtime_error(reason);
}
SceneComponentBlob const* find_motor(Scene const& scene,std::uint64_t id) {
    for(auto const& item:scene.components)
        if(item.entity_id==id && item.type==player_character::motor_type)
            return &item;
    return nullptr;
}
}
int main() {
    try {
        Scene imported;
        imported.version=3;
        SceneObject old;
        old.node.id=100;
        old.name="Imported pawn";
        old.mass=80.f;
        old.size=1.8f;
        imported.objects.push_back(old);
        scene_pawn::migrate_imported_local(imported,100);
        auto const* original=find_motor(imported,100);
        require(original && original->version==player_character::motor_version_legacy,
                "Imported V3 pawn must retain motor schema v1");
        auto old_bytes=original->payload;
        auto legacy=player_blueprint::motor(imported,100);
        require(legacy.walk_speed==5.f && legacy.run_speed==8.f &&
                legacy.jump_speed==5.f,"Imported motor must keep historical defaults");
        require(player_character::detail::motor_valid(nullptr,1,
                old_bytes.data(),old_bytes.size()),"v1 must remain accepted");

        // Loading/modifying unrelated scene data cannot rewrite v1 motor.
        auto unrelated=imported;
        unrelated.name="Edited title";
        require(find_motor(unrelated,100)->version==1 &&
                find_motor(unrelated,100)->payload==old_bytes,
                "Normal scene edit silently migrated motor");

        auto result=player_blueprint::migrate_motor_schema(imported,100);
        require(result==player_blueprint::MotorMigrationResult::Migrated,
                "Explicit v1->v2 motor schema migration failed");
        auto const* migrated=find_motor(imported,100);
        require(migrated && migrated->version==player_character::motor_version_current &&
                migrated->payload==old_bytes,
                "Migration changed authored float32 values");
        auto preserved=player_blueprint::motor(imported,100);
        require(preserved.walk_speed==5.f && preserved.run_speed==8.f,
                "v1->v2 changed old gameplay speed");
        require(player_blueprint::migrate_motor_schema(imported,100)==
                player_blueprint::MotorMigrationResult::AlreadyCurrent &&
                find_motor(imported,100)->payload==old_bytes,
                "Repeated explicit migration must be idempotent");

        Scene modern;
        modern.version=3;
        auto created=player_blueprint::create(
            modern,"Modern",{1.f,0.f,2.f},"models/hero.ydd");
        auto const* modern_record=find_motor(modern,created.motor);
        require(modern_record &&
                modern_record->version==player_character::motor_version_current,
                "New Player Blueprint must author Motor v2");
        auto const tune=gameplay::motor_settings(modern,created.pawn);
        require(tune.walk_speed==2.95f && tune.run_speed==4.44f &&
                tune.jump_speed==5.35f,
                "New Player Blueprint must use declared v2 baseline");
        require(player_blueprint::layout(modern,created.pawn)->motor==
                created.motor,"Blueprint hierarchy lost Motor v2");
        auto tuned=tune;
        tuned.walk_speed=3.25f;
        player_blueprint::set_motor(modern,created.motor,tuned);
        require(find_motor(modern,created.motor)->version==
                player_character::motor_version_current &&
                gameplay::motor_settings(modern,created.pawn).walk_speed==3.25f,
                "Player motor editor must persist v2 rather than downgrade to v1");

        // A malformed child component must NOT be silently interpreted as an
        // absent Motor and replaced with the current defaults.
        Scene malformed_child=modern;
        for(auto& component:malformed_child.components)
            if(component.entity_id==created.motor &&
               component.type==player_character::motor_type)
                component.payload.clear();
        bool child_rejected=false;
        try { (void)player_blueprint::motor(malformed_child,created.pawn); }
        catch(std::invalid_argument const&) {child_rejected=true;}
        require(child_rejected,"Invalid child Motor must not silently fall back");

        // Malformed data must be rejected without changing schema.
        Scene bad=imported;
        for(auto& record:bad.components)
            if(record.type==player_character::motor_type) {
                record.version=1;
                record.payload[0]=char(0xff);
                record.payload[1]=char(0xff);
                record.payload[2]=char(0xff);
                record.payload[3]=char(0x7f); // NaN
            }
        const auto corrupted=find_motor(bad,100)->payload;
        bool rejected=false;
        try { (void)player_blueprint::migrate_motor_schema(bad,100); }
        catch(std::invalid_argument const&) { rejected=true; }
        require(rejected && find_motor(bad,100)->version==1 &&
                find_motor(bad,100)->payload==corrupted,
                "Invalid motor must fail without mutation");

        std::cout<<"PASS: CharacterMotor v1/v2 schema, explicit lossless "
                 <<"migration, imported behavior, new Blueprint defaults\n";
    } catch(std::exception const& ex) {
        std::cerr<<"FAIL: "<<ex.what()<<'\n';
        return 1;
    }
    return 0;
}
