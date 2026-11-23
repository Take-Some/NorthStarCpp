// NorthStar Pack v1/v2: raw and DEFLATE-compressed entries.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <memory>
#include <string>
#include <string_view>

namespace northstarcpp::vfs {
class NspArchive final {
public:
    struct Entry {
        std::uint64_t offset = 0;
        std::uint64_t size = 0;
        std::uint64_t packed_size = 0;
        std::uint32_t crc32 = 0;
        std::uint16_t method = 0;
    };
    explicit NspArchive(std::filesystem::path const& path);
    ~NspArchive();
    NspArchive(NspArchive const&)=delete;
    NspArchive& operator=(NspArchive const&)=delete;
    Entry const* find(std::string_view name) const;
    void read(Entry const& entry, std::uint8_t* output) const;
    void read_range(Entry const& entry, std::uint64_t offset,
                    std::uint8_t* output, std::size_t length) const;
private:
    void read_at(std::uint64_t offset, std::uint8_t* output, std::size_t size) const;
    mutable std::mutex mutex;
#ifdef _WIN32
    // Independent Windows handle with FILE_SHARE_DELETE permits atomic NSP publish.
    struct NativeHandleCloser { void operator()(void* value) const noexcept; };
    std::unique_ptr<void,NativeHandleCloser> input;
#else
    mutable std::ifstream input;
#endif
    std::map<std::string, Entry, std::less<>> files;
};
} // namespace northstarcpp::vfs
