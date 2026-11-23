// Shared-memory protocol for the isolated NorthStar project/scene loader.
// The editor never sends QWidget objects across threads or processes.
#pragma once
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <QString>
#include <QByteArray>
namespace northstarcpp::editor::loadingipc {
inline constexpr std::uint32_t magic=0x4E534C44U; // NSLD
inline constexpr std::uint32_t version=1;
struct State {
    std::uint32_t signature=magic;
    std::uint32_t protocol=version;
    std::uint32_t revision=0;
    std::uint32_t acknowledged_revision=0;
    std::uint32_t completed=0;
    std::uint32_t total=8;
    std::uint32_t scene_offset=0;
    std::uint32_t stop=0;
    std::uint32_t producer_pid=0;
    std::uint32_t animation_ticks=0; // Owned by the helper GUI process
    char project[192]{};
    char phase[256]{};
    char detail[640]{};
};
static_assert(sizeof(State)<4096,"Loading IPC must remain a small record");
template<std::size_t N>
inline void copyUtf8(char (&dest)[N],QString const& value) {
    auto const encoded=value.toUtf8();
    auto const count=std::min(std::size_t(encoded.size()),N-1);
    std::memcpy(dest,encoded.constData(),count);
    dest[count]='\0';
}
} // namespace northstarcpp::editor::loadingipc
