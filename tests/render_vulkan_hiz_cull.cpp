#include "render_hiz_cull_fixture.hpp"

int main(int argc, char** argv)
{
    return northstarcpp::tests::run_hiz_gpu_fixture(argc, argv, {
        "Vulkan", "vulkan", L"NorthStarVulkanHiZGPU",
        "NORTHSTARCPP_ENABLE_HIZ_CULL",
        "NORTHSTARCPP_HIZ_CULL_VERIFY",
        "NORTHSTARCPP_HIZ_EXPECT_CULLED",
        "NORTHSTARCPP_ENABLE_VULKAN_DEFERRED",
        "NORTHSTARCPP_ENABLE_VULKAN_CSM"
    });
}
