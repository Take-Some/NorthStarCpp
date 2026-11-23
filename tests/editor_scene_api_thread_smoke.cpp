#include "qt_editor_scene_api.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>
#include <QElapsedTimer>
#include <atomic>
#include <chrono>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
using namespace northstarcpp::editor;
void check(bool b,char const* msg){if(!b)throw std::runtime_error(msg);}
int main(int argc,char** argv) {
 try {
  QCoreApplication app(argc,argv);
  QObject owner;
  auto alive=std::make_shared<std::atomic<bool>>(true);
  std::vector<EditorSceneObject> objects{{17,"Original",true}};
  int undo=0;
  auto service=make_qt_editor_scene_api(&owner,alive,
   [&] {
    check(QThread::currentThread()==app.thread(),"read off GUI thread");
    return objects;
   },[&](std::uint64_t id,std::string const& name) {
    check(QThread::currentThread()==app.thread(),"write off GUI thread");
    if(id!=17 || name.empty())throw std::invalid_argument("Invalid command");
    if(objects[0].name==name)
     return EditorSceneReceipt{false,id,static_cast<unsigned>(undo),"renameObject"};
    objects[0].name=name;
    return EditorSceneReceipt{true,id,static_cast<unsigned>(++undo),"renameObject"};
   });
  auto query=make_qt_editor_scene_query_api(&owner,alive,
    [&] {
     check(QThread::currentThread()==app.thread(),"summary off GUI thread");
     EditorSceneSummary summary;
     summary.name="SmokeScene";summary.version=3;
     summary.object_count=objects.size();
     summary.component_count=1;
     summary.selected_id=17;
     return summary;
    },[&](std::uint64_t id)->std::optional<EditorSceneObjectDetails> {
     check(QThread::currentThread()==app.thread(),"getObject off GUI thread");
     if(id!=17)return std::nullopt;
     EditorSceneObjectDetails value;
     value.id=17;value.name=objects[0].name;
     value.position={12.f,2.f,3.f};value.scale={1.f,1.f,1.f};
     value.layer="Main";value.asset="characters/actor.ydd";
     return value;
    },[&](std::uint64_t id) {
     check(QThread::currentThread()==app.thread(),"components off GUI thread");
     if(id!=17 && id!=0)throw std::out_of_range("Missing entity");
     return std::vector<EditorSceneComponentDetails>{
         {id,"northstarcpp.physics.rigidbody",2,64}};
    });
  auto data=make_qt_editor_scene_data_api(&owner,alive,
   [&](std::uint32_t page,std::uint64_t rev) {
    check(QThread::currentThread()==app.thread(),"page off GUI thread");
    if(rev!=7)throw std::runtime_error("stale page revision");
    EditorSceneObjectPage result;
    result.revision=7;result.total=objects.size();result.page_index=page;
    if(page==0)result.objects=objects;
    return result;
   },[&](std::uint64_t id,std::string const& type,std::uint64_t rev)
       ->std::optional<EditorComponentFields> {
    check(QThread::currentThread()==app.thread(),"fields off GUI thread");
    if(rev!=7)throw std::runtime_error("stale component revision");
    if(id!=17 || type!="sample.actor")return std::nullopt;
    EditorComponentFields result;
    result.entity_id=id;result.type=type;result.version=2;
    result.fields.push_back({"Count","uint32",std::uint32_t{42}});
    result.fields.push_back({"Scale","float32",2.5f});
    return result;
   });
  check(data->listObjectsPage(0,7).objects.size()==1,"first page");
  check(data->listObjectsPage(1,7).objects.empty(),"beyond end");
  auto fields=data->getComponentFields(17,"sample.actor",7);
  check(fields && fields->fields.size()==2 &&
        std::get<std::uint32_t>(fields->fields[0].value)==42 &&
        std::get<float>(fields->fields[1].value)==2.5f,
        "detached typed values");
  check(!data->getComponentFields(17,"unknown.opaque",7),
        "opaque component not hidden");
  bool stale=false;
  try{data->listObjectsPage(0,6);}
  catch(std::runtime_error const&){stale=true;}
  check(stale,"stale page not rejected");
  check(query->summary().object_count==1,"query summary");
  check(query->getObject(17)->position[0]==12.f,"query transform");
  check(!query->getObject(18).has_value(),"missing entity must be null");
  check(query->listComponents(0)[0].entity_id==0,"scene-level component");
  check(service->listObjects()[0].name=="Original","initial read");
  check(service->renameObject(17,"Qt").changed,"native edit");
  check(!service->renameObject(17,"Qt").changed && undo==1,"no-op undo checkpoint");
  std::atomic<bool> done{false};
  std::exception_ptr problem;
  std::thread worker([&] {
   try{
    check(service->renameObject(17,"V8").changed,"queued write");
    check(service->listObjects()[0].name=="V8","queued read");
    auto const paged=data->listObjectsPage(0,7);
    check(paged.total==1 && paged.objects[0].name=="V8","worker page stale");
    auto const fromWorker=data->getComponentFields(17,"sample.actor",7);
    check(fromWorker && fromWorker->fields.size()==2,
          "worker typed fields unavailable");
    auto const summary=query->summary();
    check(summary.name=="SmokeScene" && summary.selected_id==17,
          "queued summary mismatch");
    auto const actor=query->getObject(17);
    check(actor && actor->name=="V8" && actor->asset=="characters/actor.ydd",
          "queued object query mismatch");
    auto const metadata=query->listComponents(17);
    check(metadata.size()==1 && metadata[0].version==2 &&
          metadata[0].payload_bytes==64,"component metadata mismatch");
    bool rejected=false;
    try{service->renameObject(0,"No");}
    catch(std::invalid_argument const&){rejected=true;}
    check(rejected,"invalid actor accepted");
   }catch(...){problem=std::current_exception();}
   done=true;
  });
  QElapsedTimer clock;clock.start();
  while(!done && clock.elapsed()<6500) {
   QCoreApplication::processEvents(QEventLoop::AllEvents,20);
   QThread::msleep(1);
  }
  worker.join();
  if(problem)std::rethrow_exception(problem);
  check(done && undo==2,"worker dispatch failed");
  std::atomic<bool> cancelled{false};
  std::thread blocked([&] {
   try{service->renameObject(17,"Cancelled");}
   catch(std::runtime_error const&){cancelled=true;}
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(2200));
  blocked.join();
  QCoreApplication::processEvents();
  check(cancelled && objects[0].name=="V8" && undo==2,
        "pending command mutated scene after timeout");
  alive->store(false);
  bool refused=false;
  try{service->listObjects();}
  catch(std::runtime_error const&){refused=true;}
  check(refused,"host close not enforced");
  refused=false;
  try{query->getObject(17);}
  catch(std::runtime_error const&){refused=true;}
  check(refused,"closed query host remained accessible");
  refused=false;
  try{data->getComponentFields(17,"sample.actor",7);}
  catch(std::runtime_error const&){refused=true;}
  check(refused,"closed scene data host remained accessible");
  std::cout<<"editor_scene_api_thread_smoke: PASS\n";
  return 0;
 }catch(std::exception const& e) {
  std::cerr<<"editor_scene_api_thread_smoke: FAIL "<<e.what()<<"\n";
  return 1;
 }
}
