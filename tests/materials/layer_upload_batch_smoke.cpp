// Upload staging size is a rotating allocation window, never a total
// texture residency or scene-size limit. Reproduces the >256 MiB failure.
#include "../../engine/northstarcpp/modules/render/d3d12/systems/geometry/layer_upload_batch.hpp"
#include <cassert>
#include <cstdint>
namespace batch=northstarcpp::render::d3d12::detail::layer_upload;
int main() {
    constexpr auto MiB=1024ull*1024ull;
    static_assert(!batch::must_flush(0,80*MiB));
    static_assert(!batch::must_flush(32*MiB,32*MiB));
    static_assert(batch::must_flush(40*MiB,40*MiB));
    static_assert(batch::must_flush(80*MiB,1*MiB));
    std::uint64_t total=0,staging=0,flushes=0;
    // 48 independent 8 MiB texture arrays = 384 MiB of assets.
    for(unsigned n=0;n<48;++n) {
        const auto footprint=8*MiB;
        if(batch::must_flush(staging,footprint)) {
            assert(staging<=batch::max_transient_staging_bytes);
            ++flushes;
            staging=0;
        }
        staging+=footprint;
        total+=footprint;
    }
    assert(total==384*MiB && flushes==5 && staging==64*MiB);
    // A single image larger than the staging window is also supported.
    if(batch::must_flush(staging,128*MiB)) {
        ++flushes;staging=0;
    }
    assert(staging==0);
    assert(!batch::must_flush(0,128*MiB));
    assert(total>256*MiB);
    return 0;
}
