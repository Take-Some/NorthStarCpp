#include "render_hiz_cull_fixture.hpp"

int main(int argc, char** argv)
{
    return northstarcpp::tests::run_hiz_gpu_fixture(argc, argv, {
        "D3D12", "d3d12", L"NorthStarD3D12HiZGPU",
        "NORTHSTARCPP_ENABLE_D3D12_HIZ_CULL",
        "NORTHSTARCPP_D3D12_HIZ_CULL_VERIFY",
        "NORTHSTARCPP_D3D12_HIZ_EXPECT_CULLED",
        "NORTHSTARCPP_ENABLE_D3D12_HIZ",
        "NORTHSTARCPP_ENABLE_SHADOWS"
    });
}
