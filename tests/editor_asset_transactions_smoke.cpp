#include "qt_editor_asset_transactions.hpp"
#include "qt_material_library_edit.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QJsonObject>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <stdexcept>
namespace fs=std::filesystem;
using namespace northstarcpp::editor;
static void expect(bool ok,char const* message) {
    if(!ok)throw std::runtime_error(message);
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if(argc!=2)return 2;
    try {
        fs::path repo=fs::u8path(argv[1]);
        QTemporaryDir temp("northstar-asset-transactions-XXXXXX");
        expect(temp.isValid(),"Unable to make QA directory");
        fs::path root=fs::u8path(temp.path().toUtf8().toStdString());
        fs::create_directories(root/"materials");
        fs::create_directories(root/"vehicles");
        fs::copy_file(repo/"tests/fixtures/materials/MultiMaterialDemo.ymat",
                      root/"materials/test.ymat");
        fs::copy_file(repo/"tests/fixtures/mahir_mt28_handling_v4.nvehicle",
                      root/"vehicles/test.nvehicle");
        EditorAssetTransactions service(root);

        auto first=service.read("materials/test.ymat");
        expect(first.revision.size()==64 &&
               first.xml.find("Copper Panel")!=std::string::npos,
               "Material XML snapshot unavailable");
        auto descriptor=material_library_edit::load(
            root,"materials/test.ymat@Blue Ceramic");
        descriptor["roughness"]=0.41;
        auto edited=material_library_edit::patch_descriptor_xml(
            first.xml,"Blue Ceramic",descriptor);
        auto committed=service.replaceYmatXml(
            "materials/test.ymat",edited,first.revision);
        expect(committed.changed && first.revision!=committed.after_revision,
               "YMAT transaction did not advance resource revision");
        bool conflict=false;
        try {service.replaceYmatXml("materials/test.ymat",edited,first.revision);}
        catch(std::runtime_error const&) {conflict=true;}
        expect(conflict,"Stale YMAT revision was not rejected");
        auto undone=service.undo("materials/test.ymat",committed.after_revision);
        expect(undone.after_revision==first.revision,
               "YMAT Undo did not restore original bytes");
        auto redone=service.redo("materials/test.ymat",first.revision);
        expect(redone.after_revision==committed.after_revision,
               "YMAT Redo did not restore edited bytes");

        auto vehicle=service.read("vehicles/test.nvehicle");
        expect(vehicle.revision.size()==64 &&
               vehicle.xml.find("Wheel")!=std::string::npos,
               "Vehicle XML snapshot unavailable");
        auto modified=service.setVehicleScalar(
            "vehicles/test.nvehicle","wheel",0,"radius",0.79f,vehicle.revision);
        expect(modified.changed && modified.after_revision!=vehicle.revision,
               "Typed vehicle authoring did not update XML");
        auto vUndo=service.undo("vehicles/test.nvehicle",modified.after_revision);
        expect(vUndo.after_revision==vehicle.revision,
               "Vehicle Undo lost the original revision");
        auto vRedo=service.redo("vehicles/test.nvehicle",vehicle.revision);
        expect(vRedo.after_revision==modified.after_revision,
               "Vehicle Redo did not restore edited XML");
        conflict=false;
        try {
            service.setVehicleScalar("vehicles/test.nvehicle",
                "wheel",0,"radius",-1.f,modified.after_revision);
        }catch(std::exception const&) {conflict=true;}
        expect(conflict,"Invalid vehicle wheel radius was committed");
        // Two independent Editor instances address exactly the same file.
        // B cannot overwrite A with a stale revision; A cannot undo past B.
        EditorAssetTransactions secondEditor(root);
        auto const shared=service.read("vehicles/test.nvehicle");
        auto const stale=secondEditor.read("vehicles/test.nvehicle");
        auto const firstEditorWrite=service.setVehicleScalar(
            "vehicles/test.nvehicle","wheel",0,"radius",0.81f,shared.revision);
        conflict=false;
        try {
            secondEditor.setVehicleScalar(
                "vehicles/test.nvehicle","wheel",0,"radius",0.82f,stale.revision);
        }catch(std::runtime_error const&) {conflict=true;}
        expect(conflict,"Second Editor overwrote the first Editor's change");
        auto const secondEditorWrite=secondEditor.setVehicleScalar(
            "vehicles/test.nvehicle","wheel",0,"radius",0.82f,
            firstEditorWrite.after_revision);
        conflict=false;
        try {
            service.undo("vehicles/test.nvehicle",secondEditorWrite.after_revision);
        }catch(std::runtime_error const&) {conflict=true;}
        expect(conflict,"First Editor undid a newer external asset revision");
        auto secondUndo=secondEditor.undo(
            "vehicles/test.nvehicle",secondEditorWrite.after_revision);
        expect(secondUndo.after_revision==firstEditorWrite.after_revision,
               "Second Editor undo failed to restore A's revision");
        auto firstUndo=service.undo(
            "vehicles/test.nvehicle",secondUndo.after_revision);
        expect(firstUndo.after_revision==shared.revision,
               "First Editor undo failed after external undo");
        auto firstRedo=service.redo(
            "vehicles/test.nvehicle",firstUndo.after_revision);
        expect(firstRedo.after_revision==firstEditorWrite.after_revision,
               "First Editor redo failed after interleaved transactions");
        // Simulate an out-of-band filesystem edit. Even when caller passes
        // the new current revision, Undo must match its own checkpoint hash.
        {
            std::ofstream external(root/"vehicles/test.nvehicle",
                                   std::ios::binary|std::ios::app);
            external<<"\n";
            expect(bool(external),"External edit injection failed");
        }
        auto externalRevision=service.read("vehicles/test.nvehicle");
        expect(externalRevision.revision!=firstRedo.after_revision,
               "Out-of-band edit did not change resource hash");
        conflict=false;
        try {
            service.undo("vehicles/test.nvehicle",externalRevision.revision);
        }catch(std::runtime_error const&) {conflict=true;}
        expect(conflict,"Out-of-band edit was overwritten by Undo");
        conflict=false;
        try {service.read("../materials/test.ymat");}
        catch(std::exception const&) {conflict=true;}
        expect(conflict,"Asset transactions permitted path traversal");
        std::cout<<"editor_asset_transactions_smoke: PASS\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"editor_asset_transactions_smoke: FAIL "<<e.what()<<"\n";
        return 1;
    }
}
