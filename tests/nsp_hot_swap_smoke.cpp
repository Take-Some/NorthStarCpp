// Regression: publish a new immutable NSP and switch an active pointer while
// existing VFS contexts continue reading the old version safely.
#include <northstarcpp/assets.hpp>
#include <boost/crc.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs=std::filesystem;
using northstarcpp::AssetStore;

static void append(std::vector<std::uint8_t>& target,std::uint64_t value,
                   unsigned count) {
    for(unsigned i=0;i<count;++i)
        target.push_back(static_cast<std::uint8_t>((value>>(8*i))&255));
}
static void make_pack(fs::path const& path,std::string const& payload) {
    constexpr char name[]="regression/probe.txt";
    std::string key{name};
    boost::crc_32_type crc;
    crc.process_bytes(payload.data(),payload.size());
    auto const directory_bytes=28u+key.size();
    auto const payload_start=40u+directory_bytes;
    std::vector<std::uint8_t> blob{
        'N','S','P','K','\r','\n',0x1a,'\n'};
    append(blob,1,4);   // Version
    append(blob,0,4);   // Flags
    append(blob,directory_bytes,8);
    append(blob,payload_start,8);
    append(blob,1,4);   // One asset
    append(blob,0,4);   // Reserved
    append(blob,key.size(),2);
    append(blob,0,2);   // Flags
    append(blob,payload_start,8);
    append(blob,payload.size(),8);
    append(blob,crc.checksum(),4);
    append(blob,0,4);   // Reserved
    blob.insert(blob.end(),key.begin(),key.end());
    blob.insert(blob.end(),payload.begin(),payload.end());
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    if(!out)throw std::runtime_error("Cannot write NSP fixture");
    out.write(reinterpret_cast<char const*>(blob.data()),
              static_cast<std::streamsize>(blob.size()));
    if(!out)throw std::runtime_error("Cannot complete NSP fixture");
}
static std::string bytes(AssetStore const& store) {
    auto const read=store.read("regression/probe.txt");
    return {read.begin(),read.end()};
}
int main() {
    try {
#ifdef _WIN32
        auto const unique=std::to_string(GetCurrentProcessId());
#else
        auto const unique=std::to_string(std::hash<std::thread::id>{}(
            std::this_thread::get_id()));
#endif
        auto const folder=fs::temp_directory_path()/("northstar_nsp_hot_swap_"+unique);
        fs::create_directories(folder);
        struct Cleanup {
            fs::path folder;
            ~Cleanup(){std::error_code ec;fs::remove_all(folder,ec);}
        } cleanup{folder};
        auto const live=folder/"northstar_shared.aaaaaaaaaaaaaaaaaaaa.nsp";
        auto const published=folder/"northstar_shared.bbbbbbbbbbbbbbbbbbbb.nsp";
        auto const pointer=folder/"northstar_shared.active";
        auto const pointer_tmp=folder/"northstar_shared.active.tmp";
        make_pack(live,"ALPHA");
        {std::ofstream out(pointer,std::ios::binary);
         out<<live.filename().string()<<"\n";}
        auto old=std::make_unique<AssetStore>();
        old->mount_runtime_archives(folder);
        if(bytes(*old)!="ALPHA")return 1;
        // The newly published payload uses a unique, previously unopened name.
        make_pack(published,"BETA!");
        {std::ofstream out(pointer_tmp,std::ios::binary);
         out<<published.filename().string()<<"\n";}
#ifdef _WIN32
        if(!MoveFileExW(pointer_tmp.c_str(),pointer.c_str(),
                        MOVEFILE_REPLACE_EXISTING)) {
            std::cerr<<"Active pointer replace failed Win32="<<GetLastError()<<"\n";
            return 2;
        }
#else
        fs::rename(pointer_tmp,pointer);
#endif
        if(bytes(*old)!="ALPHA")return 3;
        auto next=std::make_unique<AssetStore>();
        next->mount_runtime_archives(folder);
        if(bytes(*next)!="BETA!")return 4;
        auto range_old=old->read_range("regression/probe.txt",1,3);
        auto range_new=next->read_range("regression/probe.txt",1,3);
        if(std::string(range_old.begin(),range_old.end())!="LPH" ||
           std::string(range_new.begin(),range_new.end())!="ETA")return 5;
        next.reset();
        old.reset();
        return 0;
    } catch(std::exception const& e) {
        std::cerr<<"NSP hot-swap test failed: "<<e.what()<<"\n";
        return 9;
    }
}
