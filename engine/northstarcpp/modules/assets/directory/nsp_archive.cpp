// NorthStar Pack reader. The layout is documented in docs/NORTHSTAR_PAK.md.
// Little-endian index; NSP v2 members use raw RFC1951 DEFLATE.
#include "nsp_archive.hpp"
#include "asset_paths.hpp"
#include <boost/crc.hpp>
#include <zlib.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace northstarcpp::vfs {
namespace {
constexpr std::array<std::uint8_t,8> magic{{'N','S','P','K','\r','\n',0x1a,'\n'}};
constexpr std::uint64_t header_bytes=40;
constexpr std::uint64_t max_index_bytes=64ull*1024*1024;
constexpr std::uint32_t max_entries=1'000'000;
constexpr std::uint64_t record_v1_bytes=28;
constexpr std::uint64_t record_v2_bytes=36;

[[noreturn]] void invalid(char const* message) {
    throw std::runtime_error(std::string("Invalid NSP archive: ")+message);
}
bool fits(std::uint64_t total,std::uint64_t start,std::uint64_t length) {
    return start<=total && length<=total-start;
}
std::uint64_t number(std::uint8_t const* bytes,std::size_t count) {
    std::uint64_t value=0;
    for(std::size_t i=count;i>0;--i) value=(value<<8)|bytes[i-1];
    return value;
}

} // namespace

#ifdef _WIN32
void NspArchive::NativeHandleCloser::operator()(void* value) const noexcept {
    if(value)CloseHandle(static_cast<HANDLE>(value));
}
#endif

NspArchive::~NspArchive()=default;

void NspArchive::read_at(std::uint64_t offset,
                         std::uint8_t* output,std::size_t size) const {
    if(!size)return;
    if(offset>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        invalid("offset out of range");
#ifdef _WIN32
    if(size>static_cast<std::size_t>(std::numeric_limits<DWORD>::max()))
        invalid("read exceeds Windows DWORD range");
    LARGE_INTEGER position{};
    position.QuadPart=static_cast<LONGLONG>(offset);
    auto const handle=static_cast<HANDLE>(input.get());
    if(!SetFilePointerEx(handle,position,nullptr,FILE_BEGIN))
        invalid("cannot seek archive");
    DWORD received=0;
    if(!ReadFile(handle,output,static_cast<DWORD>(size),&received,nullptr)
       || received!=size)invalid("truncated asset");
#else
    input.clear();
    input.seekg(static_cast<std::streamoff>(offset));
    if(!input || !input.read(reinterpret_cast<char*>(output),
                            static_cast<std::streamsize>(size)))
        invalid("truncated asset");
#endif
}

NspArchive::NspArchive(std::filesystem::path const& path)
#ifdef _WIN32
{
    // All NSP readers consent to rename/delete, retaining an immutable handle
    // to the old file version while an atomic replacement publishes the next.
    auto const handle=CreateFileW(path.c_str(),GENERIC_READ,
        FILE_SHARE_READ|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE)invalid("cannot open file");
    input.reset(handle);
    LARGE_INTEGER end{};
    if(!GetFileSizeEx(handle,&end) || end.QuadPart<0)
        invalid("cannot measure archive");
    auto const total=static_cast<std::uint64_t>(end.QuadPart);
#else
    : input(path,std::ios::binary) {
    if(!input) invalid("cannot open file");
    input.seekg(0,std::ios::end);
    auto const end=input.tellg();
    if(end<0)invalid("cannot measure archive");
    auto const total=static_cast<std::uint64_t>(end);
#endif
    if(total<header_bytes)invalid("truncated header");
    std::array<std::uint8_t,header_bytes> h{};
    read_at(0,h.data(),h.size());
    if(!std::equal(magic.begin(),magic.end(),h.begin()))
        invalid("bad magic");
    auto const version=number(h.data()+8,4);
    if((version!=1 && version!=2) || number(h.data()+12,4)!=0 ||
       number(h.data()+36,4)!=0)
        invalid("unsupported version or flags");
    auto const record_bytes=version==1?record_v1_bytes:record_v2_bytes;
    auto const index_bytes=number(h.data()+16,8);
    auto const payload=number(h.data()+24,8);
    auto const count=number(h.data()+32,4);
    if(count>max_entries || index_bytes>max_index_bytes ||
       !fits(total,header_bytes,index_bytes) ||
       payload<header_bytes+index_bytes || payload>total ||
       index_bytes<count*record_bytes)
        invalid("invalid directory bounds");
    std::vector<std::uint8_t> table(static_cast<std::size_t>(index_bytes));
    read_at(header_bytes,table.data(),table.size());
    std::uint64_t cursor=0;
    std::string previous;
    std::uint64_t previous_end=payload;
    for(std::uint32_t i=0;i<count;++i) {
        if(!fits(index_bytes,cursor,record_bytes))invalid("truncated entry");
        auto const* entry=table.data()+cursor;
        auto const name_length=number(entry,2);
        auto const method=number(entry+2,2);
        auto const offset=number(entry+4,8);
        auto const size=number(entry+12,8);
        auto const packed=version==2?number(entry+20,8):size;
        auto const checksum=number(entry+(version==2?28:20),4);
        auto const reserved=number(entry+(version==2?32:24),4);
        cursor+=record_bytes;
        if(!name_length || method>1 || (version==1 && method) || reserved ||
           !fits(index_bytes,cursor,name_length))
            invalid("invalid index entry");
        std::string name(reinterpret_cast<char const*>(table.data()+cursor),
                         static_cast<std::size_t>(name_length));
        cursor+=name_length;
        try {validate_path(name,false);}
        catch(std::exception const&) {invalid("unsafe virtual asset path");}
        if(i && !(previous<name))invalid("unordered or duplicate asset path");
        if(offset<previous_end || !fits(total,offset,packed) ||
           size>max_asset_bytes || packed>max_asset_bytes ||
           (method==0 && packed!=size))
            invalid("file outside payload, invalid size or overlap");
        previous_end=offset+packed;
        previous=name;
        files.emplace(std::move(name),Entry{offset,size,packed,static_cast<std::uint32_t>(checksum),static_cast<std::uint16_t>(method)});
    }
    if(cursor!=index_bytes)invalid("unexpected trailing index bytes");
}

NspArchive::Entry const* NspArchive::find(std::string_view name) const {
    auto const it=files.find(name);
    return it==files.end()?nullptr:&it->second;
}
void NspArchive::read_range(Entry const& entry,std::uint64_t offset,
                            std::uint8_t* output,std::size_t length) const {
    if(offset>entry.size || length>entry.size-offset ||
       (length && !output))invalid("range outside file");
    std::lock_guard<std::mutex> guard(mutex);
    if(entry.method==0) {
        read_at(entry.offset+offset,output,length);
        return;
    }
    if(entry.method!=1)invalid("unsupported member codec");
    // A v2 DEFLATE member is one bounded raw RFC1951 stream. Ranges refer
    // to uncompressed offsets. Walk it with fixed-size scratch buffers and
    // verify the *entire* member CRC, never inflate untrusted size to RAM.
    z_stream stream{};
    if(::inflateInit2(&stream,-MAX_WBITS)!=Z_OK)
        invalid("cannot initialize DEFLATE decoder");
    struct EndInflater {
        z_stream* stream;
        ~EndInflater() {::inflateEnd(stream);}
    } ending{&stream};
    std::array<std::uint8_t,64*1024> compressed{},decoded{};
    std::uint64_t remaining=entry.packed_size;
    std::uint64_t input_offset=entry.offset;
    std::uint64_t generated=0;
    auto checksum=::crc32(0,Z_NULL,0);
    const auto requested_end=offset+length;
    for(;;) {
        if(!stream.avail_in && remaining) {
            auto const take=static_cast<std::size_t>(
                std::min<std::uint64_t>(remaining,compressed.size()));
            read_at(input_offset,compressed.data(),take);
            input_offset+=take;
            remaining-=take;
            stream.next_in=compressed.data();
            stream.avail_in=static_cast<uInt>(take);
        }
        stream.next_out=decoded.data();
        stream.avail_out=static_cast<uInt>(decoded.size());
        auto const old_available=stream.avail_in;
        auto const status=::inflate(&stream,Z_NO_FLUSH);
        auto const produced=decoded.size()-stream.avail_out;
        if(status!=Z_OK && status!=Z_STREAM_END)
            invalid("malformed or truncated DEFLATE member");
        if(produced>entry.size-generated)
            invalid("DEFLATE output exceeds declared asset size");
        if(produced) {
            checksum=::crc32(checksum,decoded.data(),
                             static_cast<uInt>(produced));
            auto const end=generated+produced;
            auto const first=std::max(generated,offset);
            auto const last=std::min(end,requested_end);
            if(first<last)
                std::memcpy(output+(first-offset),
                            decoded.data()+(first-generated),
                            static_cast<std::size_t>(last-first));
            generated=end;
        }
        if(status==Z_STREAM_END)break;
        if(!produced && old_available==stream.avail_in &&
           (!remaining || stream.avail_in))
            invalid("DEFLATE decoder made no progress");
        if(!produced && !stream.avail_in && !remaining)
            invalid("truncated DEFLATE member");
    }
    if(remaining || stream.avail_in || generated!=entry.size ||
       checksum!=entry.crc32)
        invalid("DEFLATE size, trailing data or CRC32 mismatch");
}
void NspArchive::read(Entry const& entry,std::uint8_t* output) const {
    if(entry.size>max_asset_bytes)invalid("file too large");
    if(entry.method==1) {
        // Avoid recursive locking: read_range owns the archive cursor mutex.
        read_range(entry,0,output,static_cast<std::size_t>(entry.size));
        return;
    }
    std::lock_guard<std::mutex> guard(mutex);
    read_at(entry.offset,output,static_cast<std::size_t>(entry.size));
    boost::crc_32_type crc;
    if(entry.size)crc.process_bytes(output,static_cast<std::size_t>(entry.size));
    if(crc.checksum()!=entry.crc32)invalid("CRC32 mismatch");
}
} // namespace northstarcpp::vfs
