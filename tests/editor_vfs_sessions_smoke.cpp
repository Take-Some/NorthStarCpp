#include "../engine/northstarcpp/modules/editor/editor_vfs_session_manager.hpp"
#include <atomic>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs=std::filesystem;
using northstarcpp::editor::EditorVfsSessionManager;

static void write(fs::path const& file,std::string const& value) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file,std::ios::binary);
    if(!out)throw std::runtime_error("Cannot create VFS session test fixture");
    out<<value;
}
static std::string read(northstarcpp::AssetStore const& store,char const* name) {
    auto bytes=store.read(name);
    return {bytes.begin(),bytes.end()};
}
int main() {
    auto& manager=EditorVfsSessionManager::instance();
#ifdef _WIN32
    auto const id=std::to_string(GetCurrentProcessId());
#else
    auto const id=std::to_string(
        std::hash<std::thread::id>{}(std::this_thread::get_id()));
#endif
    auto const fixture=fs::temp_directory_path()/("northstar_editor_vfs_"+id);
    fs::remove_all(fixture);
    struct Cleanup {
        fs::path path;
        ~Cleanup() {std::error_code ec;fs::remove_all(path,ec);}
    } cleanup{fixture};

    auto const content=fixture/"content";
    auto const project=fixture/"project";
    write(content/"marker.txt","CONTENT");
    write(project/"marker.txt","PROJECT");
    write(project/"assets"/"marker.txt","OVERRIDE");

    auto before=manager.stats();
    auto first=manager.acquire_content(content);
    auto duplicate=manager.acquire_content(content/".");
    if(first!=duplicate || read(*first,"marker.txt")!="CONTENT")return 1;
    auto count=manager.stats();
    if(count.created!=before.created+1 || count.reused!=before.reused+1 ||
       count.archive_mounts!=before.archive_mounts+
           first->mount_stats().archive_mounts ||
       count.nsp_mounts!=before.nsp_mounts+
           first->mount_stats().nsp_mounts ||
       count.process_nsp_mounts!=
           northstarcpp::AssetStore::process_mount_stats().nsp_mounts ||
       count.directory_mounts!=before.directory_mounts+
           first->mount_stats().directory_mounts)return 2;

    std::atomic<bool> same{true};
    std::vector<std::thread> threads;
    for(int n=0;n<8;++n)threads.emplace_back([&] {
        try {
            auto session=manager.acquire_content(content);
            if(session!=first || read(*session,"marker.txt")!="CONTENT")
                same=false;
        } catch(...) {same=false;}
    });
    for(auto& thread:threads)thread.join();
    if(!same || manager.stats().created!=before.created+1 ||
       manager.stats().reused!=before.reused+9)return 3;

    auto project_session=manager.acquire_project(project);
    if(read(*project_session,"marker.txt")!="OVERRIDE")return 4;
    if(project_session==first)return 5;

    if(manager.invalidate(EditorVfsSessionManager::Scope::content,content)!=1)
        return 6;
    auto replacement=manager.acquire_content(content);
    if(first==replacement || read(*first,"marker.txt")!="CONTENT" ||
       read(*replacement,"marker.txt")!="CONTENT")return 7;

    // All contexts remain available to old leases after invalidation.
    duplicate.reset();
    first.reset();
    replacement.reset();
    project_session.reset();
    if(manager.clear_idle()<2)return 8;

    // Count only successfully completed provider mounts/unmounts.
    northstarcpp::AssetStore independent;
    independent.mount_directory("",content,0);
    if(independent.mount_stats().directory_mounts!=1)return 9;
    independent.unmount_directory("",content);
    if(independent.mount_stats().directory_unmounts!=1)return 10;
    if(manager.stats().process_directory_mounts!=
        northstarcpp::AssetStore::process_mount_stats().directory_mounts)return 11;
    return 0;
}
