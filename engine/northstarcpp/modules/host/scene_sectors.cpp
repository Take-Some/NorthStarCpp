// WorldPartition manifest and authored sector storage. NEF8 v2 is unchanged.
#include <northstarcpp/scene_sectors.hpp>
#include <northstarcpp/scene_chunk_index.hpp>
#include <northstarcpp/assets.hpp>
#include <zlib.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace northstarcpp {
namespace {
constexpr std::size_t header_bytes=32, entry_bytes=52;
constexpr std::size_t max_manifest=std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t max_sectors=std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t max_scene_file=std::numeric_limits<std::uint32_t>::max();
void ensure(bool value,char const* error) {
    if(!value)throw std::runtime_error(error);
}
void add(std::string& s,std::uint64_t x,unsigned n) {
    for(unsigned i=0;i<n;++i)s.push_back(static_cast<char>((x>>(i*8))&255));
}
std::uint64_t get(std::string_view s,std::size_t pos,unsigned n) {
    ensure(n<=8 && pos<=s.size() && n<=s.size()-pos,
           "Truncated world sector index field");
    std::uint64_t out=0;
    for(unsigned i=0;i<n;++i)
        out|=std::uint64_t(static_cast<unsigned char>(s[pos+i]))<<(i*8);
    return out;
}
void encode_float(std::string& s,float f) {
    std::uint32_t bits=0;
    static_assert(sizeof(bits)==sizeof(f));
    std::memcpy(&bits,&f,sizeof(bits));
    add(s,bits,4);
}
float decode_float(std::string_view s,std::size_t p) {
    auto value=static_cast<std::uint32_t>(get(s,p,4));
    float f;
    std::memcpy(&f,&value,4);
    return f;
}
std::uint32_t crc(std::string_view s) {
    return static_cast<std::uint32_t>(crc32(0,
        reinterpret_cast<Bytef const*>(s.data()),static_cast<uInt>(s.size())));
}
bool valid_path(std::string const& s) {
    if(s.empty() || s.size()>240 || s[0]=='/' ||
       s.size()<5 || s.substr(s.size()-5)!=".nscn")return false;
    std::size_t start=0;
    for(std::size_t i=0;i<=s.size();++i) {
        if(i<s.size()) {
            unsigned char ch=static_cast<unsigned char>(s[i]);
            if(!(std::isalnum(ch)||ch=='_'||ch=='-'||ch=='.'||ch=='/'))
                return false;
        }
        if(i==s.size() || s[i]=='/') {
            auto part=std::string_view(s).substr(start,i-start);
            if(part.empty() || part=="." || part=="..")return false;
            start=i+1;
        }
    }
    return true;
}
bool finite_box(SceneSectorEntry const& e) {
    float const a[]={e.minimum.x,e.minimum.y,e.minimum.z,
                     e.maximum.x,e.maximum.y,e.maximum.z};
    for(float x:a)if(!std::isfinite(x)||std::abs(x)>1000000.f)return false;
    return e.minimum.x<=e.maximum.x &&
           e.minimum.y<=e.maximum.y && e.minimum.z<=e.maximum.z;
}
void validate_manifest(SceneSectorManifest const& index) {
    ensure(!index.entries.empty() && index.entries.size()<=max_sectors,
           "World index must contain a global shard and bounded sectors");
    std::unordered_set<std::string> names,paths;
    names.reserve(index.entries.size());
    paths.reserve(index.entries.size());
    for(std::size_t i=0;i<index.entries.size();++i) {
        auto const& e=index.entries[i];
        ensure((i==0 && e.cell.empty()) ||
               (i>0 && !e.cell.empty() && e.cell.size()<=96 &&
                e.cell.find('\0')==std::string::npos),
               "Invalid or duplicate persistent sector name");
        ensure(names.insert(e.cell).second &&
               valid_path(e.source) && paths.insert(e.source).second,
               "Duplicate world cell/file or unsafe shard path");
        ensure(finite_box(e),"Nonfinite or inverted world sector bounds");
        ensure(e.file_offset>=128 && e.compressed_bytes>0 &&
               e.expanded_bytes>=16 && e.expanded_bytes<=max_scene_file &&
               e.compressed_bytes<=max_scene_file && e.record_count>0 &&
               e.record_count<=std::numeric_limits<std::uint32_t>::max(),
               "Invalid world sector range or record count");
    }
}
std::string read_file(std::filesystem::path const& p) {
    std::ifstream in(p,std::ios::binary|std::ios::ate);
    ensure(bool(in),"Cannot open world index");
    auto const size=in.tellg();
    ensure(size>=static_cast<std::streamoff>(header_bytes) &&
           size<=static_cast<std::streamoff>(max_manifest),
           "World index exceeds bounded size");
    in.seekg(0);
    std::string bytes(static_cast<std::size_t>(size),'\0');
    in.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    ensure(in.gcount()==static_cast<std::streamsize>(bytes.size()),
           "World index truncated");
    return bytes;
}
std::filesystem::path checked_file(std::filesystem::path const& root,
                                   std::string const& relative) {
    ensure(valid_path(relative),"Unsafe sector file path");
    auto const path=root/std::filesystem::u8path(relative);
    auto const base=std::filesystem::weakly_canonical(root);
    auto const canonical=std::filesystem::weakly_canonical(path);
    auto it=base.begin(),got=canonical.begin();
    for(;it!=base.end();++it,++got)
        ensure(got!=canonical.end() && *it==*got,
               "World shard escapes its manifest directory");
    ensure(std::filesystem::is_regular_file(canonical),
           "World shard is missing or not a regular file");
    return canonical;
}
std::string generation_folder() {
    static std::atomic<unsigned> serial{0};
    auto const now=std::chrono::system_clock::now().time_since_epoch().count();
    std::ostringstream out;
    out<<"sectors/g"<<std::hex<<static_cast<std::uint64_t>(now)
       <<"-"<<++serial;
    return out.str();
}
SceneSectorEntry describe(SceneSectorEntry entry,
                          std::filesystem::path const& file) {
    auto const chunks=index_scene_chunks(file);
    ensure(!chunks.empty() && chunks.front().cell.empty(),
           "World sector is not an indexed NEF8 scene");
    // A sector file may contain its own mandatory metadata-global chunk.
    // Persistent root may contain only global entries, no named cell chunks.
    ensure((entry.cell.empty() && chunks.size()==1) ||
           (!entry.cell.empty() && chunks.size()==2 &&
            chunks[1].cell==entry.cell),
           "World shard contains the wrong streaming cell");
    auto const& chunk=entry.cell.empty()?chunks.front():chunks[1];
    entry.file_offset=chunk.file_offset;
    entry.compressed_bytes=chunk.compressed_bytes;
    entry.expanded_bytes=chunk.expanded_bytes;
    entry.record_count=chunk.record_count;
    return entry;
}
float distance2(Vector3 p,Vector3 low,Vector3 high) {
    auto sq=[](float x,float l,float h){
        float d=std::max(l-x,0.f)+std::max(x-h,0.f);
        return d*d;
    };
    return sq(p.x,low.x,high.x)+sq(p.y,low.y,high.y)+sq(p.z,low.z,high.z);
}
} // namespace

std::string serialize_scene_sector_manifest(SceneSectorManifest const& manifest) {
    validate_manifest(manifest);
    std::string result(header_bytes,'\0');
    std::memcpy(result.data(),"NSWM",4);
    result[4]=1;
    result[6]=static_cast<char>(header_bytes);
    auto const start=result.size();
    for(auto const& e:manifest.entries) {
        ensure(result.size()+entry_bytes+e.cell.size()+e.source.size()
               <=max_manifest,"World index exceeds 16 MiB");
        add(result,e.cell.size(),2);
        add(result,e.source.size(),2);
        add(result,e.always_loaded?1:0,4);
        add(result,e.file_offset,8);
        add(result,e.compressed_bytes,4);
        add(result,e.expanded_bytes,4);
        add(result,e.record_count,4);
        for(float f:{e.minimum.x,e.minimum.y,e.minimum.z,
                     e.maximum.x,e.maximum.y,e.maximum.z})encode_float(result,f);
        result+=e.cell;
        result+=e.source;
    }
    auto put=[&](std::size_t pos,std::uint32_t value) {
        for(unsigned i=0;i<4;++i)
            result[pos+i]=static_cast<char>((value>>(i*8))&255);
    };
    put(8,static_cast<std::uint32_t>(manifest.entries.size()));
    put(12,static_cast<std::uint32_t>(result.size()-start));
    put(16,crc(std::string_view(result).substr(start)));
    return result;
}
SceneSectorManifest parse_scene_sector_manifest(std::string_view data) {
    ensure(data.size()>=header_bytes && data.size()<=max_manifest &&
           data.substr(0,4)=="NSWM" && get(data,4,2)==1 &&
           get(data,6,2)==header_bytes,"Invalid world sector header");
    for(std::size_t i=20;i<header_bytes;++i)
        ensure(data[i]==0,"Unsupported world sector header flags");
    auto const count=get(data,8,4);
    auto const bytes=get(data,12,4);
    ensure(count>=1 && count<=max_sectors &&
           bytes==data.size()-header_bytes &&
           crc(data.substr(header_bytes))==get(data,16,4),
           "World sector index size or CRC mismatch");
    SceneSectorManifest manifest;
    manifest.entries.reserve(static_cast<std::size_t>(count));
    std::size_t offset=header_bytes;
    for(std::size_t i=0;i<count;++i) {
        ensure(offset<=data.size() && data.size()-offset>=entry_bytes,
               "Truncated world sector directory");
        std::uint64_t const cell_size=get(data,offset,2);
        std::uint64_t const path_size=get(data,offset+2,2);
        auto const flags=get(data,offset+4,4);
        ensure(flags<=1 && cell_size<=96 && path_size<=240 &&
               cell_size+path_size<=data.size()-offset-entry_bytes,
               "Invalid world sector directory entry");
        SceneSectorEntry e;
        e.always_loaded=(flags&1)!=0;
        e.file_offset=get(data,offset+8,8);
        e.compressed_bytes=static_cast<std::uint32_t>(get(data,offset+16,4));
        e.expanded_bytes=static_cast<std::uint32_t>(get(data,offset+20,4));
        e.record_count=static_cast<std::uint32_t>(get(data,offset+24,4));
        e.minimum={decode_float(data,offset+28),decode_float(data,offset+32),
                   decode_float(data,offset+36)};
        e.maximum={decode_float(data,offset+40),decode_float(data,offset+44),
                   decode_float(data,offset+48)};
        offset+=entry_bytes;
        e.cell=std::string(data.substr(offset,cell_size));
        offset+=cell_size;
        e.source=std::string(data.substr(offset,path_size));
        offset+=path_size;
        manifest.entries.push_back(std::move(e));
    }
    ensure(offset==data.size(),"World sector index contains trailing data");
    validate_manifest(manifest);
    return manifest;
}
SceneSectorManifest load_scene_sector_manifest(std::filesystem::path const& file) {
    return parse_scene_sector_manifest(read_file(file));
}
SceneSectorManifest load_scene_sector_manifest(AssetStore const& assets,
                                               std::string const& virtual_path) {
    auto const size=assets.size(virtual_path);
    ensure(size>=header_bytes && size<=max_manifest,
           "VFS world index length exceeds limits");
    auto data=assets.read_range(virtual_path,0,size);
    ensure(data.size()==size,"Truncated VFS world sector index");
    return parse_scene_sector_manifest(std::string_view(
        reinterpret_cast<char const*>(data.data()),data.size()));
}
namespace {
void validate_root_document(Scene& scene,
                            SceneSectorManifest const& manifest) {
    // The manifest owns the world-wide streaming topology. A compact
    // persistent NEF8 document need not duplicate thousands of cell records.
    // Also accept older shards that embedded an identical topology.
    if(scene.cells.empty()) {
        scene.cells.reserve(manifest.entries.size()-1);
        for(std::size_t i=1;i<manifest.entries.size();++i) {
            auto const& e=manifest.entries[i];
            scene.cells.push_back({e.cell,e.minimum,e.maximum,e.always_loaded});
        }
    }
    validate_scene(scene);
    ensure(scene.version==3 && scene.cells.size()+1==manifest.entries.size(),
           "Persistent world root cell count mismatches index");
    for(auto const& object:scene.objects)
        ensure(object.node.cell.empty(),
               "Persistent world root contains a streamed sector entity");
    for(std::size_t i=0;i<scene.cells.size();++i) {
        auto const& cell=scene.cells[i];
        auto const& entry=manifest.entries[i+1];
        ensure(cell.name==entry.cell &&
               cell.always_loaded==entry.always_loaded &&
               cell.minimum.x==entry.minimum.x &&
               cell.minimum.y==entry.minimum.y &&
               cell.minimum.z==entry.minimum.z &&
               cell.maximum.x==entry.maximum.x &&
               cell.maximum.y==entry.maximum.y &&
               cell.maximum.z==entry.maximum.z,
               "Persistent scene cell topology differs from world index");
    }
}
} // namespace
Scene load_partitioned_scene_root(std::filesystem::path const& world_index) {
    auto manifest=load_scene_sector_manifest(world_index);
    auto root=load_scene(checked_file(
        world_index.parent_path(),manifest.entries.front().source));
    validate_root_document(root,manifest);
    return root;
}
Scene load_partitioned_scene_root(AssetStore const& assets,
                                  std::string const& virtual_index) {
    auto manifest=load_scene_sector_manifest(assets,virtual_index);
    auto const slash=virtual_index.find_last_of('/');
    auto const parent=slash==std::string::npos?std::string{}:
        virtual_index.substr(0,slash+1);
    auto const key=parent+manifest.entries.front().source;
    auto const size=assets.size(key);
    ensure(size>=128 && size<=max_scene_file,
           "Persistent world root exceeds NEF8 shard limit");
    auto bytes=assets.read(key);
    ensure(bytes.size()==size,"Incomplete persistent VFS root scene");
    auto root=parse_scene_data(std::string(
        reinterpret_cast<char const*>(bytes.data()),bytes.size()));
    validate_root_document(root,manifest);
    return root;
}
void save_scene_sector_manifest(SceneSectorManifest const& manifest,
                                std::filesystem::path const& file) {
    auto const bytes=serialize_scene_sector_manifest(manifest);
    auto tmp=file;
    tmp+=L".staging";
    ensure(!std::filesystem::exists(tmp),"World index staging file already exists");
    try {
        {
            std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
            ensure(bool(out),"Cannot create world index staging file");
            out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
            out.flush();
            ensure(bool(out),"Cannot flush world index staging file");
        }
#ifdef _WIN32
        ensure(MoveFileExW(tmp.c_str(),file.c_str(),
               MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0,
               "Cannot atomically publish world sector manifest");
#else
        std::filesystem::rename(tmp,file);
#endif
    }catch(...) {
        std::error_code ignored;
        std::filesystem::remove(tmp,ignored);
        throw;
    }
}
SceneSectorManifest index_scene_sector_files(
    std::filesystem::path const& manifest_file,
    std::vector<SceneSectorEntry> entries) {
    SceneSectorManifest manifest{std::move(entries)};
    ensure(!manifest.entries.empty() && manifest.entries.size()<=max_sectors,
           "World sector count invalid");
    auto const root=manifest_file.parent_path();
    for(auto& e:manifest.entries) {
        auto const file=checked_file(root,e.source);
        e=describe(std::move(e),file);
    }
    validate_manifest(manifest);
    return manifest;
}
SceneSectorManifest save_partitioned_scene(
    Scene const& scene,std::filesystem::path const& manifest_file) {
    validate_scene(scene);
    ensure(scene.version>=3 && !scene.cells.empty() &&
           scene.cells.size()+1<=max_sectors,
           "Partitioned writer requires a V3 scene with authored cells");
    std::unordered_map<std::string,std::size_t> by_name;
    by_name.reserve(scene.cells.size());
    std::vector<Scene> documents(scene.cells.size()+1);
    auto& persistent=documents.front();
    persistent.version=3;
    persistent.name=scene.name;
    persistent.layers=scene.layers;
    persistent.volumes=scene.volumes;
    persistent.portals=scene.portals;
    persistent.streaming=scene.streaming;
    for(std::size_t i=0;i<scene.cells.size();++i) {
        auto& sector=documents[i+1];
        auto const& cell=scene.cells[i];
        ensure(by_name.emplace(cell.name,i+1).second,
               "Duplicate authored world cell");
        sector.version=3;
        sector.name=scene.name+" | "+cell.name;
        sector.layers=scene.layers;
        sector.streaming=scene.streaming;
        sector.cells.push_back(cell);
    }
    std::unordered_map<std::uint64_t,std::size_t> owner;
    owner.reserve(scene.objects.size());
    for(auto const& object:scene.objects) {
        std::size_t dst=0;
        if(!object.node.cell.empty()) {
            auto found=by_name.find(object.node.cell);
            ensure(found!=by_name.end(),"Authored object references unknown sector");
            dst=found->second;
        }
        ensure(owner.emplace(object.node.id,dst).second,
               "Duplicate authored object ID during partitioning");
        documents[dst].objects.push_back(object);
    }
    for(auto const& object:scene.objects)if(object.node.parent!=0) {
        auto child=owner.find(object.node.id),parent=owner.find(object.node.parent);
        ensure(parent!=owner.end() && child!=owner.end() &&
               child->second==parent->second,
               "Cross-sector parent relationship requires an explicit reference");
    }
    auto target=[&](std::uint64_t id)->std::size_t {
        if(!id)return 0;
        auto found=owner.find(id);
        ensure(found!=owner.end(),"Component references unknown authored entity");
        return found->second;
    };
    for(auto const& blob:scene.components)
        documents[target(blob.entity_id)].components.push_back(blob);
    for(auto const& blob:scene.opaque_records)
        documents[target(blob.entity_id)].opaque_records.push_back(blob);
    // Validate ALL sharded scenes before writing anything.
    for(auto const& doc:documents)validate_scene(doc);
    auto const folder=generation_folder();
    auto const root=manifest_file.parent_path();
    std::filesystem::create_directories(root/std::filesystem::u8path(folder));
    std::vector<SceneSectorEntry> entries;
    entries.reserve(documents.size());
    for(std::size_t i=0;i<documents.size();++i) {
        std::string source=folder+"/"+(i==0?"global.nscn":
            "sector-"+std::to_string(i)+".nscn");
        auto file=root/std::filesystem::u8path(source);
        save_scene(documents[i],file);
        SceneSectorEntry e;
        e.source=source;
        if(i!=0) {
            auto const& cell=scene.cells[i-1];
            e.cell=cell.name;
            e.minimum=cell.minimum;
            e.maximum=cell.maximum;
            e.always_loaded=cell.always_loaded;
        }else e.always_loaded=true;
        entries.push_back(std::move(e));
    }
    auto result=index_scene_sector_files(manifest_file,std::move(entries));
    save_scene_sector_manifest(result,manifest_file);
    return result;
}
std::size_t SceneSectorSpatialIndex::build(std::size_t begin,std::size_t end) {
    auto const index=nodes_.size();
    nodes_.emplace_back();
    Node node;
    node.begin=begin;
    node.count=end-begin;
    node.minimum={1000000,1000000,1000000};
    node.maximum={-1000000,-1000000,-1000000};
    for(std::size_t i=begin;i<end;++i) {
        auto const& e=entries_[indices_[i]];
        node.minimum.x=std::min(node.minimum.x,e.minimum.x);
        node.minimum.y=std::min(node.minimum.y,e.minimum.y);
        node.minimum.z=std::min(node.minimum.z,e.minimum.z);
        node.maximum.x=std::max(node.maximum.x,e.maximum.x);
        node.maximum.y=std::max(node.maximum.y,e.maximum.y);
        node.maximum.z=std::max(node.maximum.z,e.maximum.z);
    }
    if(end-begin>8) {
        float extents[]={node.maximum.x-node.minimum.x,
                         node.maximum.y-node.minimum.y,
                         node.maximum.z-node.minimum.z};
        unsigned axis=static_cast<unsigned>(std::max_element(
            extents,extents+3)-extents);
        auto coordinate=[axis](SceneSectorEntry const& e) {
            if(axis==0)return e.minimum.x+e.maximum.x;
            if(axis==1)return e.minimum.y+e.maximum.y;
            return e.minimum.z+e.maximum.z;
        };
        auto mid=begin+(end-begin)/2;
        std::nth_element(indices_.begin()+begin,indices_.begin()+mid,
                         indices_.begin()+end,[&](std::size_t a,std::size_t b){
            auto const ca=coordinate(entries_[a]),cb=coordinate(entries_[b]);
            return ca==cb?a<b:ca<cb;
        });
        node.left=build(begin,mid);
        node.right=build(mid,end);
        node.count=0; // interior
    }
    nodes_[index]=node;
    return index;
}
SceneSectorSpatialIndex::SceneSectorSpatialIndex(SceneSectorManifest const& manifest)
    : entries_(manifest.entries) {
    validate_manifest(manifest);
    indices_.reserve(entries_.size()-1);
    for(std::size_t i=1;i<entries_.size();++i)indices_.push_back(i);
    nodes_.reserve(indices_.size()*2);
    if(!indices_.empty())build(0,indices_.size());
}
SceneSectorSpatialIndex::SceneSectorSpatialIndex(
    std::vector<SceneCell> const& cells) {
    entries_.reserve(cells.size());
    indices_.reserve(cells.size());
    for(std::size_t i=0;i<cells.size();++i) {
        SceneSectorEntry entry;
        entry.minimum=cells[i].minimum;
        entry.maximum=cells[i].maximum;
        ensure(finite_box(entry),"Invalid SceneWorld cell bounds");
        entries_.push_back(entry);
        indices_.push_back(i);
    }
    nodes_.reserve(indices_.size()*2);
    if(!indices_.empty())build(0,indices_.size());
}
void SceneSectorSpatialIndex::query_sphere_into(
    Vector3 center,float radius,std::vector<std::size_t>& results) const {
    ensure(std::isfinite(center.x)&&std::isfinite(center.y)&&std::isfinite(center.z)&&
           std::isfinite(radius)&&radius>=0.f&&radius<=1000000.f,
           "Invalid world sector spatial query");
    if(nodes_.empty())return;
    // Balanced median-split BVH depth <= 18 for 131,072 sectors. A fixed
    // stack avoids a per-query heap allocation.
    std::array<std::size_t,64> stack{};
    std::size_t top=0;
    stack[top++]=0;
    auto const radius2=radius*radius;
    while(top) {
        auto const index=stack[--top];
        auto const& node=nodes_[index];
        if(distance2(center,node.minimum,node.maximum)>radius2)continue;
        if(!node.count) {
            ensure(top+2<=stack.size(),"Scene sector BVH depth exceeded");
            stack[top++]=node.left;
            stack[top++]=node.right;
        }else {
            for(auto i=node.begin;i<node.begin+node.count;++i) {
                auto const id=indices_[i];
                auto const& e=entries_[id];
                if(distance2(center,e.minimum,e.maximum)<=radius2)
                    results.push_back(id);
            }
        }
    }
}
std::vector<std::size_t> SceneSectorSpatialIndex::query_sphere(
    Vector3 center,float radius) const {
    std::vector<std::size_t> results;
    query_sphere_into(center,radius,results);
    std::sort(results.begin(),results.end());
    return results;
}
} // namespace northstarcpp
