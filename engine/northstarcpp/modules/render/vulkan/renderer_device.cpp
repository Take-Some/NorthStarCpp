#include "renderer_private.hpp"
#include "../shared/fog/height_fog.hpp"
#include "shader_spirv.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <stdexcept>
#include <string>

namespace northstarcpp::render::vulkan {
namespace {
void check(VkResult result,const char* operation) {
    if(result!=VK_SUCCESS)
        throw std::runtime_error(std::string(operation)+" failed: VkResult="+
                                 std::to_string(static_cast<int>(result)));
}
VKAPI_ATTR VkBool32 VKAPI_CALL validation_callback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT* info,void* context) {
    if(severity&VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
        static_cast<std::atomic<std::uint32_t>*>(context)->fetch_add(1);
    if(severity&(VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT|
                 VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT))
        std::fprintf(stderr,"[NorthStar Vulkan Validation][%s] %s\n",
            (severity&VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)?
            "ERROR":"WARN",info&&info->pMessage?info->pMessage:"unknown");
    return VK_FALSE;
}
bool layer_supported(const char* wanted) {
    std::uint32_t count=0;
    vkEnumerateInstanceLayerProperties(&count,nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count,layers.data());
    return std::any_of(layers.begin(),layers.end(),[&](auto const& layer){
        return std::strcmp(layer.layerName,wanted)==0;
    });
}
bool extension_supported(VkPhysicalDevice gpu,const char* wanted) {
    std::uint32_t count=0;
    vkEnumerateDeviceExtensionProperties(gpu,nullptr,&count,nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateDeviceExtensionProperties(gpu,nullptr,&count,extensions.data());
    return std::any_of(extensions.begin(),extensions.end(),[&](auto const& e) {
        return std::strcmp(e.extensionName,wanted)==0;
    });
}
bool instance_extension_supported(const char* wanted) {
    std::uint32_t count=0;
    if(vkEnumerateInstanceExtensionProperties(nullptr,&count,nullptr)!=VK_SUCCESS)
        return false;
    std::vector<VkExtensionProperties> extensions(count);
    if(vkEnumerateInstanceExtensionProperties(nullptr,&count,extensions.data())!=VK_SUCCESS)
        return false;
    return std::any_of(extensions.begin(),extensions.end(),[&](auto const& e) {
        return std::strcmp(e.extensionName,wanted)==0;
    });
}
}
std::uint32_t Renderer::find_memory_type(std::uint32_t bits,
    VkMemoryPropertyFlags properties) const {
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physical_,&memory);
    for(std::uint32_t i=0;i<memory.memoryTypeCount;++i)
        if((bits&(1u<<i)) &&
            (memory.memoryTypes[i].propertyFlags&properties)==properties)return i;
    throw std::runtime_error("Vulkan GPU has no compatible memory type");
}
Renderer::Renderer(HWND window,bool software):hwnd_(window) {
    height_fog_density_=
        northstarcpp::render::height_fog_density_from_environment();
    if(!hwnd_||!IsWindow(hwnd_))throw std::invalid_argument("Vulkan provider requires an HWND");
    try {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName="NorthStarCpp";app.applicationVersion=VK_MAKE_VERSION(1,0,0);
        app.pEngineName="NorthStarCpp";app.engineVersion=VK_MAKE_VERSION(1,0,0);
        app.apiVersion=VK_API_VERSION_1_3;
        const auto* validation_env=std::getenv("NORTHSTARCPP_VULKAN_VALIDATION");
        const bool validation=validation_env&&validation_env[0]=='1';
        if(validation&&!layer_supported("VK_LAYER_KHRONOS_validation"))
            throw std::runtime_error("Vulkan validation layer not installed");
        const char* layers[]{"VK_LAYER_KHRONOS_validation"};
        std::vector<const char*> instance_extensions{
            VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
        hdr_colorspace_extension_enabled_=
            instance_extension_supported("VK_EXT_swapchain_colorspace");
        if(hdr_colorspace_extension_enabled_)
            instance_extensions.push_back("VK_EXT_swapchain_colorspace");
        if(validation)instance_extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        const char* hdr_output=std::getenv("NORTHSTARCPP_HDR_OUTPUT");
        hdr10_output_requested_=hdr_output && hdr_output[0]=='1' && hdr_output[1]=='\0';
        VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ici.pApplicationInfo=&app;
        ici.enabledExtensionCount=static_cast<std::uint32_t>(instance_extensions.size());
        ici.ppEnabledExtensionNames=instance_extensions.data();
        ici.enabledLayerCount=validation?1u:0u;
        ici.ppEnabledLayerNames=validation?layers:nullptr;
        check(vkCreateInstance(&ici,nullptr,&instance_),"vkCreateInstance");
        if(validation) {
            auto create_debug=reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance_,"vkCreateDebugUtilsMessengerEXT"));
            if(!create_debug)throw std::runtime_error("Missing Vulkan debug utils entry point");
            VkDebugUtilsMessengerCreateInfoEXT debug{
                VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
            debug.messageSeverity=VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT |
                                  VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
            debug.messageType=VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                              VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            debug.pfnUserCallback=validation_callback;
            debug.pUserData=&validation_errors_;
            check(create_debug(instance_,&debug,nullptr,&messenger_),
                  "vkCreateDebugUtilsMessengerEXT");
            std::fprintf(stderr,
                "[INFO] [render.vulkan] validation_enabled=1 layer=VK_LAYER_KHRONOS_validation\n");
        }
        VkWin32SurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        sci.hinstance=GetModuleHandleW(nullptr);
        sci.hwnd=hwnd_;
        check(vkCreateWin32SurfaceKHR(instance_,&sci,nullptr,&surface_),
              "vkCreateWin32SurfaceKHR");
        std::uint32_t count=0;
        check(vkEnumeratePhysicalDevices(instance_,&count,nullptr),
              "vkEnumeratePhysicalDevices");
        if(count==0)throw std::runtime_error("No Vulkan physical devices");
        std::vector<VkPhysicalDevice> gpus(count);
        check(vkEnumeratePhysicalDevices(instance_,&count,gpus.data()),
              "vkEnumeratePhysicalDevices(list)");
        // Software flag requests a Vulkan CPU adapter only. Do not silently
        // switch to a hardware adapter when the user asked for software.
        for(auto candidate:gpus) {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(candidate,&props);
            if(props.apiVersion<VK_API_VERSION_1_3 ||
               (software && props.deviceType!=VK_PHYSICAL_DEVICE_TYPE_CPU) ||
               !extension_supported(candidate,VK_KHR_SWAPCHAIN_EXTENSION_NAME))
                continue;
            VkPhysicalDeviceVulkan13Features f13{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
            VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            f2.pNext=&f13;
            vkGetPhysicalDeviceFeatures2(candidate,&f2);
            if(!f13.dynamicRendering||!f13.synchronization2)continue;
            std::uint32_t families=0;
            vkGetPhysicalDeviceQueueFamilyProperties(candidate,&families,nullptr);
            std::vector<VkQueueFamilyProperties> queues(families);
            vkGetPhysicalDeviceQueueFamilyProperties(candidate,&families,queues.data());
            for(std::uint32_t q=0;q<families;++q) {
                VkBool32 present=VK_FALSE;
                check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate,q,surface_,&present),
                      "vkGetPhysicalDeviceSurfaceSupportKHR");
                if((queues[q].queueFlags&VK_QUEUE_GRAPHICS_BIT) && present) {
                    physical_=candidate;family_=q;break;
                }
            }
            if(physical_)break;
        }
        if(!physical_)
            throw std::runtime_error("Vulkan 1.3 graphics+present device with dynamic rendering/sync2 unavailable");
        const float priority=1.f;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex=family_;
        qi.queueCount=1;qi.pQueuePriorities=&priority;
        VkPhysicalDeviceVulkan13Features required{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        required.dynamicRendering=VK_TRUE;
        required.synchronization2=VK_TRUE;
        // Shaderc's optimized masked Material Graph emits SPIR-V 1.6
        // DemoteToHelperInvocation. Enable the Vulkan 1.3 core feature
        // only when supported; previously validation rejected those modules.
        VkPhysicalDeviceVulkan13Features supported{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 feature_query{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        feature_query.pNext=&supported;
        vkGetPhysicalDeviceFeatures2(physical_,&feature_query);
        required.shaderDemoteToHelperInvocation=
            supported.shaderDemoteToHelperInvocation;
        std::vector<const char*> device_extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        hdr_metadata_extension_enabled_=
            extension_supported(physical_,"VK_EXT_hdr_metadata");
        if(hdr_metadata_extension_enabled_)
            device_extensions.push_back("VK_EXT_hdr_metadata");
        VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dci.pNext=&required;
        dci.queueCreateInfoCount=1;dci.pQueueCreateInfos=&qi;
        dci.enabledExtensionCount=static_cast<std::uint32_t>(device_extensions.size());
        dci.ppEnabledExtensionNames=device_extensions.data();
        check(vkCreateDevice(physical_,&dci,nullptr,&device_),"vkCreateDevice");
        if(hdr_metadata_extension_enabled_)
            set_hdr_metadata_=reinterpret_cast<PFN_vkSetHdrMetadataEXT>(
                vkGetDeviceProcAddr(device_,"vkSetHdrMetadataEXT"));
        vkGetDeviceQueue(device_,family_,0,&queue_);
        create_pipeline_cache();
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.queueFamilyIndex=family_;
        pci.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        check(vkCreateCommandPool(device_,&pci,nullptr,&command_pool_),
              "vkCreateCommandPool");
        check(vkCreateCommandPool(device_,&pci,nullptr,&material_transfer_pool_),
              "vkCreateCommandPool(material transfer)");
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool=command_pool_;ai.commandBufferCount=1;
        ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        check(vkAllocateCommandBuffers(device_,&ai,&command_),"vkAllocateCommandBuffers");
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        check(vkCreateSemaphore(device_,&si,nullptr,&available_),"vkCreateSemaphore available");
        // Per-swapchain-image render-finished semaphores are created by
        // create_swapchain() after the actual image count is known.
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fi.flags=VK_FENCE_CREATE_SIGNALED_BIT;
        check(vkCreateFence(device_,&fi,nullptr,&completed_),"vkCreateFence");
        VkPhysicalDeviceProperties gpu_properties{};
        vkGetPhysicalDeviceProperties(physical_,&gpu_properties);
        std::uint32_t family_count=0;
        vkGetPhysicalDeviceQueueFamilyProperties(physical_,&family_count,nullptr);
        std::vector<VkQueueFamilyProperties> family_properties(family_count);
        vkGetPhysicalDeviceQueueFamilyProperties(physical_,&family_count,
                                                 family_properties.data());
        if(family_<family_count &&
           family_properties[family_].timestampValidBits>0 &&
           gpu_properties.limits.timestampPeriod>0.f) {
            VkQueryPoolCreateInfo pool{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            pool.queryType=VK_QUERY_TYPE_TIMESTAMP;pool.queryCount=9;
            check(vkCreateQueryPool(device_,&pool,nullptr,&timing_queries_),
                  "vkCreateQueryPool(timing)");
            timestamp_period_ns_=gpu_properties.limits.timestampPeriod;
            timestamp_valid_bits_=family_properties[family_].timestampValidBits;
            if(auto const* enabled=std::getenv("NORTHSTARCPP_MATERIAL_TIMING");
               enabled && enabled[0]=='1' && enabled[1]=='\0') {
                pool.queryCount=2u*NORTHSTARCPP_MATERIAL_TIMING_MAX_SCOPES;
                if(vkCreateQueryPool(device_,&pool,nullptr,
                                     &material_timing_queries_)!=VK_SUCCESS)
                    material_timing_queries_=VK_NULL_HANDLE;
            }
        }
        char deferred_setting[8]{};
        // Deferred is required for the Vulkan directional CSM resolve.
        // Explicit =0 retains the earlier forward-only QA mode.
        const DWORD deferred_setting_size=GetEnvironmentVariableA(
            "NORTHSTARCPP_ENABLE_VULKAN_DEFERRED",
            deferred_setting,sizeof(deferred_setting));
        deferred_enabled_=deferred_setting_size==0 ||
            (deferred_setting_size==1 && deferred_setting[0]=='1');
        char ssao_setting[8]{};
        ssao_enabled_=deferred_enabled_ && GetEnvironmentVariableA(
            "NORTHSTARCPP_ENABLE_VULKAN_SSAO",
            ssao_setting,sizeof(ssao_setting))>0 && ssao_setting[0]=='1';
        char contact_shadows_setting[8]{};
        contact_shadows_enabled_=deferred_enabled_ && GetEnvironmentVariableA(
            "NORTHSTARCPP_ENABLE_VULKAN_CONTACT_SHADOWS",
            contact_shadows_setting,sizeof(contact_shadows_setting))>0 &&
            contact_shadows_setting[0]=='1' &&
            contact_shadows_setting[1]=='\0';
        char csm_setting[8]{};
        const DWORD csm_setting_size=GetEnvironmentVariableA(
            "NORTHSTARCPP_ENABLE_VULKAN_CSM",csm_setting,
            sizeof(csm_setting));
        csm_enabled_=deferred_enabled_ &&
            (csm_setting_size==0 || (csm_setting_size==1 && csm_setting[0]=='1'));
        pcss_settings_=northstarcpp::render::load_pcss_settings();
        std::fprintf(stderr,
            "[INFO] [render.vulkan.shadow] CSM=%s deferred=%s forward_world=%s "
            "cascades=3 resolution=1024 PCSS=%s quality=%d "
            "sun_radius=%.2fdeg max_filter=%.1fpx\n",
            csm_enabled_?"enabled":"disabled",
            deferred_enabled_?"enabled":"disabled",
            csm_enabled_?"enabled":"disabled",
            csm_enabled_ && pcss_settings_.enabled?"on":"off",
            pcss_settings_.quality,
            double(pcss_settings_.angular_radius_degrees),
            double(pcss_settings_.max_filter_radius_texels));
        char gbuffer_setting[8]{};
        gbuffer_v2_=deferred_enabled_ && GetEnvironmentVariableA(
            "NORTHSTARCPP_GBUFFER_VERSION",gbuffer_setting,
            sizeof(gbuffer_setting))>0 &&
            gbuffer_setting[0]=='2' && gbuffer_setting[1]=='\0';
        char packed_normal_setting[8]{};
        gbuffer_normal_snorm8_=deferred_enabled_ &&
            GetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_NORMAL_SNORM8",
                packed_normal_setting,sizeof(packed_normal_setting))==1 &&
            packed_normal_setting[0]=='1';
        if(gbuffer_normal_snorm8_)
            gbuffer_formats_[1]=VK_FORMAT_R8G8B8A8_SNORM;
        std::fprintf(stderr,"[INFO] [render.vulkan.gbuffer] v2=%d "
            "normal=%s bytes_per_pixel=%u\n",int(gbuffer_v2_),
            gbuffer_normal_snorm8_?"RGBA8_SNORM":"RGBA16_SFLOAT",
            northstarcpp::render::gbuffer_bytes_per_pixel(
                gbuffer_v2_?northstarcpp::render::GbufferVersion::Extended:
                            northstarcpp::render::GbufferVersion::Legacy,
                gbuffer_normal_snorm8_));
        char hdr_setting[8]{};
        hdr_enabled_=deferred_enabled_ && GetEnvironmentVariableA(
            "NORTHSTARCPP_ENABLE_VULKAN_HDR",
            hdr_setting,sizeof(hdr_setting))>0 &&
            hdr_setting[0]=='1' && hdr_setting[1]==0;
        if(const auto* common_hdr=std::getenv("NORTHSTARCPP_ENABLE_HDR");
           common_hdr && (common_hdr[0]=='0'||common_hdr[0]=='1') && common_hdr[1]==0)
            hdr_enabled_=deferred_enabled_ && common_hdr[0]=='1';
        if(hdr_enabled_) {
            char velocity_setting[8]{};
            velocity_enabled_=GetEnvironmentVariableA(
                "NORTHSTARCPP_ENABLE_VULKAN_VELOCITY",
                velocity_setting,sizeof(velocity_setting))>0 &&
                velocity_setting[0]=='1'&&velocity_setting[1]==0;
            char velocity_debug_setting[8]{};
            velocity_debug_=velocity_enabled_ && GetEnvironmentVariableA(
                "NORTHSTARCPP_VULKAN_VELOCITY_DEBUG",velocity_debug_setting,
                sizeof(velocity_debug_setting))>0 &&
                velocity_debug_setting[0]=='1' && velocity_debug_setting[1]==0;
            char auto_setting[8]{};
            auto_exposure_enabled_=
                GetEnvironmentVariableA("NORTHSTARCPP_VULKAN_AUTO_EXPOSURE",
                    auto_setting,sizeof(auto_setting))>0 &&
                auto_setting[0]=='1'&&auto_setting[1]==0;
            if(const auto* common_auto=std::getenv("NORTHSTARCPP_HDR_AUTO_EXPOSURE");
               common_auto && (common_auto[0]=='0'||common_auto[0]=='1') && common_auto[1]==0)
                auto_exposure_enabled_=common_auto[0]=='1';
            char quality[8]{};
            if(GetEnvironmentVariableA("NORTHSTARCPP_VULKAN_BLOOM_QUALITY",
                                      quality,sizeof(quality))>0 &&
               quality[0]>='0'&&quality[0]<='3'&&quality[1]==0)
                bloom_quality_=unsigned(quality[0]-'0');
            if(const auto* common_bloom=std::getenv("NORTHSTARCPP_ENABLE_BLOOM");
               common_bloom && common_bloom[0]=='0' && common_bloom[1]==0)bloom_quality_=0;
            active_bloom_levels_=bloom_quality_==0?0:bloom_quality_+1;
            auto option=[&](const char* name,float& target,float lo,float hi){
                char buffer[32]{};
                if(!GetEnvironmentVariableA(name,buffer,sizeof(buffer)))return;
                char* end=nullptr;
                auto value=std::strtof(buffer,&end);
                if(end!=buffer&&end&&*end==0&&std::isfinite(value))
                    target=std::clamp(value,lo,hi);
            };
            option("NORTHSTARCPP_VULKAN_BLOOM_STRENGTH",
                   bloom_strength_,0.f,2.f);
            option("NORTHSTARCPP_VULKAN_BLOOM_THRESHOLD",
                   bloom_threshold_,.05f,16.f);
            option("NORTHSTARCPP_VULKAN_BLOOM_KNEE",
                   bloom_soft_knee_,.01f,4.f);
            option("NORTHSTARCPP_VULKAN_EXPOSURE_SPEED_UP",
                   exposure_speed_up_,.05f,15.f);
            option("NORTHSTARCPP_VULKAN_EXPOSURE_SPEED_DOWN",
                   exposure_speed_down_,.05f,15.f);
        }
        create_vertex_buffer();
        create_material_resources();
        create_world_resources();
        create_swapchain();
        northstarcpp::render::RenderGraph graph;
        auto image=graph.add_resource("swapchain",true,
            northstarcpp::render::ResourceAccess::Present);
        auto depth=graph.add_resource("depth",false);
        auto p0=graph.add_pass({"geometry",{}, {image,depth},{},
            {{image,northstarcpp::render::ResourceAccess::ColorAttachment},
             {depth,northstarcpp::render::ResourceAccess::DepthWrite}}});
        auto pUI=graph.add_pass({"engine.ui overlay",{image},{image},{p0},
            {{image,northstarcpp::render::ResourceAccess::ColorAttachment}}});
        auto p1=graph.add_pass({"GPU readback",{image},{image},{pUI},
            {{image,northstarcpp::render::ResourceAccess::CopySource}}});
        graph.add_pass({"present",{image},{},{p1},
            {{image,northstarcpp::render::ResourceAccess::Present}}});
        graph_plan_=graph.compile();
        if(hdr_enabled_)create_hdr_forward_graph();
        if(deferred_enabled_) {
            using namespace northstarcpp::render;
            RenderGraph deferred;
            auto swap=deferred.add_resource("swapchain",true,ResourceAccess::Present);
            auto depth=deferred.add_resource("gbuffer depth");
            auto albedo=deferred.add_resource("gbuffer albedo");
            auto normal=deferred.add_resource("gbuffer normal/roughness");
            auto surface=deferred.add_resource("gbuffer surface");
            auto auxiliary=deferred.add_resource("gbuffer v2 auxiliary");
            ResourceId half_ao{};
            if(ssao_enabled_)half_ao=deferred.add_resource("half-res SSAO");
            ResourceId shadow{};
            if(csm_enabled_)shadow=deferred.add_resource("CSM depth array");
            ResourceId hdr_scene{};
            std::array<ResourceId,bloom_levels_> bloom{};
            ResourceId exposure_meter{};
            ResourceId velocity_target{};
            if(hdr_enabled_) {
                hdr_scene=deferred.add_resource("FP16 HDR scene");
                if(auto_exposure_enabled_)
                    exposure_meter=deferred.add_resource("8x8 HDR log luminance");
                for(unsigned i=0;i<bloom_levels_;++i)
                    bloom[i]=deferred.add_resource(
                        "FP16 bloom pyramid "+std::to_string(i));
                if(velocity_enabled_)
                    velocity_target=deferred.add_resource("RG16F motion vectors");
            }
            std::vector<ResourceId> attachments{depth,albedo,normal,surface};
            std::vector<ResourceUsage> attachment_usage{
                {depth,ResourceAccess::DepthWrite},
                {albedo,ResourceAccess::ColorAttachment},
                {normal,ResourceAccess::ColorAttachment},
                {surface,ResourceAccess::ColorAttachment}};
            std::vector<ResourceId> sampled{depth,albedo,normal,surface};
            std::vector<ResourceUsage> sampled_usage{
                {depth,ResourceAccess::DepthRead},
                {albedo,ResourceAccess::ShaderRead},
                {normal,ResourceAccess::ShaderRead},
                {surface,ResourceAccess::ShaderRead},
                {hdr_enabled_?hdr_scene:swap,
                 ResourceAccess::ColorAttachment}};
            if(gbuffer_v2_) {
                attachments.push_back(auxiliary);
                attachment_usage.push_back({auxiliary,ResourceAccess::ColorAttachment});
                sampled.push_back(auxiliary);
                sampled_usage.push_back({auxiliary,ResourceAccess::ShaderRead});
            }
            if(ssao_enabled_) {
                sampled.push_back(half_ao);
                sampled_usage.push_back({half_ao,ResourceAccess::ShaderRead});
            }
            if(csm_enabled_) {
                sampled.push_back(shadow);
                sampled_usage.push_back({shadow,ResourceAccess::DepthRead});
            }
            auto g=deferred.add_pass({"gbuffer",{},std::move(attachments),{},
                std::move(attachment_usage)});
            auto last_geometry_pass=g;
            if(ssao_enabled_) {
                last_geometry_pass=deferred.add_pass({
                    "half-resolution SSAO",
                    {normal,depth},{half_ao},{g},
                    {{normal,ResourceAccess::ShaderRead},
                     {depth,ResourceAccess::DepthRead},
                     {half_ao,ResourceAccess::ColorAttachment}}});
            }
            if(csm_enabled_) {
                last_geometry_pass=deferred.add_pass({
                    "directional CSM",{}, {shadow},{last_geometry_pass},
                    {{shadow,ResourceAccess::DepthWrite}}});
            }
            auto l=deferred.add_pass({"deferred resolve",
                std::move(sampled),{hdr_enabled_?hdr_scene:swap},
                {last_geometry_pass},std::move(sampled_usage)});
            const auto scene_target=hdr_enabled_?hdr_scene:swap;
            auto f=deferred.add_pass({"authored forward",{},
                {scene_target,depth},{l},
                {{scene_target,ResourceAccess::ColorAttachment},
                 {depth,ResourceAccess::DepthWrite}}});
            auto post=f;
            if(velocity_enabled_)
                post=deferred.add_pass({"GPU motion vectors",{depth},
                    {velocity_target},{post},
                    {{depth,ResourceAccess::DepthRead},
                     {velocity_target,ResourceAccess::ColorAttachment}}});
            if(hdr_enabled_) {
                if(auto_exposure_enabled_) {
                    auto meter=deferred.add_pass({"HDR luminance sampling",
                        {hdr_scene},{exposure_meter},{post},
                        {{hdr_scene,ResourceAccess::ShaderRead},
                         {exposure_meter,ResourceAccess::ColorAttachment}}});
                    post=deferred.add_pass({"HDR luminance readback",
                        {exposure_meter},{},{meter},
                        {{exposure_meter,ResourceAccess::CopySource}}});
                }
                for(unsigned i=0;i<active_bloom_levels_;++i) {
                    const auto input=i?bloom[i-1]:hdr_scene;
                    post=deferred.add_pass({"bloom downsample "+std::to_string(i),
                        {input},{bloom[i]},{post},
                        {{input,ResourceAccess::ShaderRead},
                         {bloom[i],ResourceAccess::ColorAttachment}}});
                }
                std::vector<ResourceId> inputs{hdr_scene};
                std::vector<ResourceUsage> post_access{
                    {hdr_scene,ResourceAccess::ShaderRead}};
                if(velocity_enabled_) {
                    inputs.push_back(velocity_target);
                    post_access.push_back(
                        {velocity_target,ResourceAccess::ShaderRead});
                }
                if(auto_exposure_enabled_) {
                    inputs.push_back(exposure_meter);
                    post_access.push_back({
                        exposure_meter,ResourceAccess::ShaderRead});
                }
                for(unsigned i=0;i<active_bloom_levels_;++i) {
                    inputs.push_back(bloom[i]);
                    post_access.push_back({bloom[i],ResourceAccess::ShaderRead});
                }
                post_access.push_back({swap,ResourceAccess::ColorAttachment});
                post=deferred.add_pass({"HDR Filmic scene compositor",
                    std::move(inputs),{swap},{post},std::move(post_access)});
            }
            auto ui=deferred.add_pass({"engine.ui overlay",{swap},{swap},{post},
                {{swap,ResourceAccess::ColorAttachment}}});
            auto capture=deferred.add_pass({"GPU readback",{swap},{swap},{ui},
                {{swap,ResourceAccess::CopySource}}});
            deferred.add_pass({"present",{swap},{},{capture},
                {{swap,ResourceAccess::Present}}});
            deferred_graph_plan_=deferred.compile();
        }
    }catch(...) {shutdown();throw;}
}
Renderer::~Renderer() noexcept {shutdown();}
void Renderer::destroy_pipeline() noexcept {
    stop_shader_reload();
    if(!device_)return;
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    if(pipeline_hdr_)vkDestroyPipeline(device_,pipeline_hdr_,nullptr);
    if(pick_pipeline_)vkDestroyPipeline(device_,pick_pipeline_,nullptr);
    if(world_pipeline_)vkDestroyPipeline(device_,world_pipeline_,nullptr);
    if(world_pipeline_hdr_)vkDestroyPipeline(device_,world_pipeline_hdr_,nullptr);
    if(world_pipeline_layout_)
        vkDestroyPipelineLayout(device_,world_pipeline_layout_,nullptr);
    if(world_vs_)vkDestroyShaderModule(device_,world_vs_,nullptr);
    if(world_fs_)vkDestroyShaderModule(device_,world_fs_,nullptr);
    world_pipeline_=world_pipeline_hdr_=VK_NULL_HANDLE;
    world_pipeline_layout_=VK_NULL_HANDLE;
    world_vs_=world_fs_=VK_NULL_HANDLE;
    if(material_pipeline_)
        vkDestroyPipeline(device_,material_pipeline_,nullptr);
    if(material_gbuffer_pipeline_)
        vkDestroyPipeline(device_,material_gbuffer_pipeline_,nullptr);
    if(rigid_material_pipeline_)vkDestroyPipeline(device_,rigid_material_pipeline_,nullptr);
    if(rigid_gbuffer_pipeline_)vkDestroyPipeline(device_,rigid_gbuffer_pipeline_,nullptr);
    rigid_material_pipeline_=rigid_gbuffer_pipeline_=VK_NULL_HANDLE;
    for(auto& entry:material_variant_pipelines_)
        if(entry.second)vkDestroyPipeline(device_,entry.second,nullptr);
    material_variant_pipelines_.clear();
    if(material_pipeline_layout_)
        vkDestroyPipelineLayout(device_,material_pipeline_layout_,nullptr);
    if(material_vertex_shader_)
        vkDestroyShaderModule(device_,material_vertex_shader_,nullptr);
    if(material_fragment_shader_)
        vkDestroyShaderModule(device_,material_fragment_shader_,nullptr);
    material_pipeline_=VK_NULL_HANDLE;
    material_pipeline_layout_=VK_NULL_HANDLE;
    material_vertex_shader_=material_fragment_shader_=VK_NULL_HANDLE;
    if(pipeline_layout_)vkDestroyPipelineLayout(device_,pipeline_layout_,nullptr);
    if(vertex_shader_)vkDestroyShaderModule(device_,vertex_shader_,nullptr);
    if(fragment_shader_)vkDestroyShaderModule(device_,fragment_shader_,nullptr);
    if(pick_id_fragment_shader_)
        vkDestroyShaderModule(device_,pick_id_fragment_shader_,nullptr);
    pick_id_fragment_shader_=VK_NULL_HANDLE;
    pipeline_=pipeline_hdr_=VK_NULL_HANDLE;
    pick_pipeline_=VK_NULL_HANDLE;
    pipeline_layout_=VK_NULL_HANDLE;
    vertex_shader_=fragment_shader_=VK_NULL_HANDLE;
}
void Renderer::destroy_readback() noexcept {
    if(!device_)return;
    if(readback_buffer_)vkDestroyBuffer(device_,readback_buffer_,nullptr);
    if(readback_memory_)vkFreeMemory(device_,readback_memory_,nullptr);
    readback_buffer_=VK_NULL_HANDLE;readback_memory_=VK_NULL_HANDLE;
    readback_capacity_=0;
}
void Renderer::destroy_depth() noexcept {
    if(!device_)return;
    if(depth_view_)vkDestroyImageView(device_,depth_view_,nullptr);
    if(depth_image_)vkDestroyImage(device_,depth_image_,nullptr);
    if(depth_memory_)vkFreeMemory(device_,depth_memory_,nullptr);
    depth_view_=VK_NULL_HANDLE;depth_image_=VK_NULL_HANDLE;
    depth_memory_=VK_NULL_HANDLE;depth_format_=VK_FORMAT_UNDEFINED;
}
void Renderer::create_depth() {
    destroy_depth();
    // Dynamic rendering requires a real depth attachment, not draw-order
    // emulation; choose a depth format on the actual physical GPU.
    for(auto candidate:{VK_FORMAT_D32_SFLOAT,VK_FORMAT_D24_UNORM_S8_UINT}) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physical_,candidate,&properties);
        VkFormatFeatureFlags needed=VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT|
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        if((properties.optimalTilingFeatures&needed)==needed) {
            depth_format_=candidate;break;
        }
    }
    if(depth_format_==VK_FORMAT_UNDEFINED)
        throw std::runtime_error("No Vulkan depth attachment format");
    VkImageCreateInfo desc{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    desc.imageType=VK_IMAGE_TYPE_2D;
    desc.format=depth_format_;
    desc.extent={extent_.width,extent_.height,1};
    desc.mipLevels=1;desc.arrayLayers=1;
    desc.samples=VK_SAMPLE_COUNT_1_BIT;
    desc.tiling=VK_IMAGE_TILING_OPTIMAL;
    desc.usage=VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
    desc.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    check(vkCreateImage(device_,&desc,nullptr,&depth_image_),
          "vkCreateImage(depth)");
    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_,depth_image_,&requirements);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize=requirements.size;
    allocation.memoryTypeIndex=find_memory_type(requirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    check(vkAllocateMemory(device_,&allocation,nullptr,&depth_memory_),
          "vkAllocateMemory(depth)");
    check(vkBindImageMemory(device_,depth_image_,depth_memory_,0),
          "vkBindImageMemory(depth)");
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image=depth_image_;
    view.viewType=VK_IMAGE_VIEW_TYPE_2D;view.format=depth_format_;
    view.subresourceRange.aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;
    view.subresourceRange.levelCount=1;view.subresourceRange.layerCount=1;
    check(vkCreateImageView(device_,&view,nullptr,&depth_view_),
          "vkCreateImageView(depth)");

}
void Renderer::destroy_water_history_resources() noexcept {
    // The caller has completed the frame fence (or device idle at teardown).
    // Keep an unsupported/allocation-failed result for this renderer lifetime
    // rather than attempting the same allocation on every subsequent frame.
    if(device_) {
        for(unsigned i=0;i<water_history_images_.size();++i) {
            if(water_history_views_[i])vkDestroyImageView(device_,water_history_views_[i],nullptr);
            if(water_history_hit_views_[i])vkDestroyImageView(device_,water_history_hit_views_[i],nullptr);
            if(water_history_images_[i])vkDestroyImage(device_,water_history_images_[i],nullptr);
            if(water_history_hit_images_[i])vkDestroyImage(device_,water_history_hit_images_[i],nullptr);
            if(water_history_memories_[i])vkFreeMemory(device_,water_history_memories_[i],nullptr);
            if(water_history_hit_memories_[i])vkFreeMemory(device_,water_history_hit_memories_[i],nullptr);
        }
    }
    water_history_images_={};water_history_hit_images_={};
    water_history_memories_={};water_history_hit_memories_={};
    water_history_views_={};water_history_hit_views_={};
    water_history_initialized_={};
    water_history_write_=0;
    water_history_valid_=false;
    water_history_recorded_=false;
    water_history_usable_=false;
    water_history_camera_={};
    water_history_last_frame_={};
    water_history_frames_=0;
    water_history_scene_revision_=0;
}
void Renderer::ensure_water_history_resources() {
    // Water is optional in most scenes. Allocate history only after an actual
    // water source is staged, and only for an enabled SSR quality tier.
    static const auto setting=[](const char* name,int fallback,int hi) {
        const char* value=std::getenv(name);
        if(!value||!*value)return fallback;
        char* end=nullptr;
        const long number=std::strtol(value,&end,10);
        return end!=value && end && !*end?
            static_cast<int>(std::clamp(number,0L,static_cast<long>(hi))):fallback;
    };
    static const bool requested=setting("NORTHSTARCPP_WATER_TEMPORAL",1,1)!=0;
    static const int quality=setting("NORTHSTARCPP_WATER_QUALITY",2,3);
    // The swapchain/forward path may already contain display-encoded colour.
    // Accumulate only the linear pre-tonemap HDR scene used by deferred water.
    if(!requested || quality==0 || !water_history_supported_ ||
       !hdr_enabled_ || !deferred_enabled_)return;
    const bool water=std::any_of(material_sources_.begin(),material_sources_.end(),
        [](const MaterialSource& source) {
            return source.shading_model==6u && source.blend_mode>=2u &&
                   !source.vertices.empty();
        });
    if(!water) {
        water_history_valid_=false;
        water_history_usable_=false;
        return;
    }
    if(water_history_images_[0] || !device_ || !physical_ ||
       !extent_.width || !extent_.height)return;

    VkPhysicalDeviceProperties device_properties{};
    vkGetPhysicalDeviceProperties(physical_,&device_properties);
    if(device_properties.limits.maxColorAttachments<3 ||
       device_properties.limits.maxFragmentOutputAttachments<3) {
        water_history_supported_=false;
        std::fprintf(stderr,
            "[WARN] [render.vulkan.water] temporal_history=disabled reason=three_color_attachments_unsupported\n");
        return;
    }
    constexpr VkImageUsageFlags usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|
        VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    constexpr std::array<VkFormat,2> formats{
        VK_FORMAT_R16G16B16A16_SFLOAT,VK_FORMAT_R32G32B32A32_SFLOAT};
    for(const auto format:formats) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physical_,format,&properties);
        constexpr VkFormatFeatureFlags required=VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        VkImageFormatProperties image_properties{};
        const auto result=vkGetPhysicalDeviceImageFormatProperties(physical_,format,
            VK_IMAGE_TYPE_2D,VK_IMAGE_TILING_OPTIMAL,usage,0,&image_properties);
        if((properties.optimalTilingFeatures&required)!=required ||
           result!=VK_SUCCESS ||
           extent_.width>image_properties.maxExtent.width ||
           extent_.height>image_properties.maxExtent.height ||
           !(image_properties.sampleCounts&VK_SAMPLE_COUNT_1_BIT)) {
            water_history_supported_=false;
            std::fprintf(stderr,
                "[WARN] [render.vulkan.water] temporal_history=disabled reason=history_format_unsupported format=%d target=%ux%u\n",
                int(format),extent_.width,extent_.height);
            return;
        }
    }
    VkDeviceSize allocated_bytes=0;
    try {
        const auto allocate=[&](VkFormat format,VkImage& image,
                               VkDeviceMemory& memory,VkImageView& view) {
            VkImageCreateInfo create{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            create.imageType=VK_IMAGE_TYPE_2D;
            create.format=format;
            create.extent={extent_.width,extent_.height,1};
            create.mipLevels=1;create.arrayLayers=1;
            create.samples=VK_SAMPLE_COUNT_1_BIT;
            create.tiling=VK_IMAGE_TILING_OPTIMAL;
            create.usage=usage;
            create.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
            check(vkCreateImage(device_,&create,nullptr,&image),
                  "vkCreateImage(water reflection history)");
            VkMemoryRequirements requirements{};
            vkGetImageMemoryRequirements(device_,image,&requirements);
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocation.allocationSize=requirements.size;
            allocation.memoryTypeIndex=find_memory_type(requirements.memoryTypeBits,
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            check(vkAllocateMemory(device_,&allocation,nullptr,&memory),
                  "vkAllocateMemory(water reflection history)");
            check(vkBindImageMemory(device_,image,memory,0),
                  "vkBindImageMemory(water reflection history)");
            allocated_bytes+=requirements.size;
            VkImageViewCreateInfo image_view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            image_view.image=image;
            image_view.viewType=VK_IMAGE_VIEW_TYPE_2D;
            image_view.format=format;
            image_view.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
            image_view.subresourceRange.levelCount=1;
            image_view.subresourceRange.layerCount=1;
            check(vkCreateImageView(device_,&image_view,nullptr,&view),
                  "vkCreateImageView(water reflection history)");
        };
        for(unsigned i=0;i<water_history_images_.size();++i) {
            allocate(formats[0],water_history_images_[i],water_history_memories_[i],
                     water_history_views_[i]);
            allocate(formats[1],water_history_hit_images_[i],water_history_hit_memories_[i],
                     water_history_hit_views_[i]);
        }
    } catch(const std::exception& error) {
        destroy_water_history_resources();
        water_history_supported_=false;
        std::fprintf(stderr,
            "[WARN] [render.vulkan.water] temporal_history=disabled reason=allocation_failed detail=%s\n",
            error.what());
        return;
    }
    // Images deliberately remain UNDEFINED. The water pass clears the first
    // read pair before transitioning it, so even rejected history is initialized.
    water_history_initialized_={};
    water_history_write_=0;
    water_history_valid_=false;
    water_history_recorded_=false;
    water_history_usable_=false;
    water_history_camera_={};
    water_history_last_frame_={};
    water_history_frames_=0;
    water_history_scene_revision_=0;
    ++material_pipeline_revision_;
    std::fprintf(stderr,
        "[INFO] [render.vulkan.water] temporal_history=allocated target=%ux%u pairs=2 allocation_mib=%.3f\n",
        extent_.width,extent_.height,double(allocated_bytes)/(1024.*1024.));
}
void Renderer::destroy_water_resources() noexcept {
    destroy_water_history_resources();
    if(!device_)return;
    if(water_scene_sampler_)vkDestroySampler(device_,water_scene_sampler_,nullptr);
    if(water_depth_sampler_)vkDestroySampler(device_,water_depth_sampler_,nullptr);
    if(water_scene_view_)vkDestroyImageView(device_,water_scene_view_,nullptr);
    if(water_scene_image_)vkDestroyImage(device_,water_scene_image_,nullptr);
    if(water_scene_memory_)vkFreeMemory(device_,water_scene_memory_,nullptr);
    water_scene_sampler_=VK_NULL_HANDLE;
    water_depth_sampler_=VK_NULL_HANDLE;
    water_scene_view_=VK_NULL_HANDLE;
    water_scene_image_=VK_NULL_HANDLE;
    water_scene_memory_=VK_NULL_HANDLE;
    water_scene_initialized_=false;
}
void Renderer::create_water_resources() {
    destroy_water_resources();
    if(format_==VK_FORMAT_UNDEFINED || !depth_view_)
        throw std::runtime_error("Vulkan water resources require a swapchain and depth image");
    const VkFormat scene_format=(hdr_enabled_&&deferred_enabled_)?hdr_format_:format_;
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(physical_,scene_format,&properties);
    if(!(properties.optimalTilingFeatures&VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT))
        throw std::runtime_error("Vulkan water scene format is not sampleable");
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType=VK_IMAGE_TYPE_2D;
    image.format=scene_format;
    image.extent={extent_.width,extent_.height,1};
    image.mipLevels=1;image.arrayLayers=1;
    image.samples=VK_SAMPLE_COUNT_1_BIT;
    image.tiling=VK_IMAGE_TILING_OPTIMAL;
    image.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
    image.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    try {
        check(vkCreateImage(device_,&image,nullptr,&water_scene_image_),
              "vkCreateImage(water scene)");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_,water_scene_image_,&requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize=requirements.size;
        allocation.memoryTypeIndex=find_memory_type(
            requirements.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(device_,&allocation,nullptr,&water_scene_memory_),
              "vkAllocateMemory(water scene)");
        check(vkBindImageMemory(device_,water_scene_image_,water_scene_memory_,0),
              "vkBindImageMemory(water scene)");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image=water_scene_image_;
        view.viewType=VK_IMAGE_VIEW_TYPE_2D;
        view.format=scene_format;
        view.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.levelCount=1;
        view.subresourceRange.layerCount=1;
        check(vkCreateImageView(device_,&view,nullptr,&water_scene_view_),
              "vkCreateImageView(water scene)");
        VkSamplerCreateInfo colorSampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        colorSampler.magFilter=VK_FILTER_LINEAR;
        colorSampler.minFilter=VK_FILTER_LINEAR;
        colorSampler.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;
        colorSampler.addressModeU=colorSampler.addressModeV=
            colorSampler.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        colorSampler.maxLod=0.f;
        check(vkCreateSampler(device_,&colorSampler,nullptr,&water_scene_sampler_),
              "vkCreateSampler(water scene)");
        auto depthSampler=colorSampler;
        depthSampler.magFilter=VK_FILTER_NEAREST;
        depthSampler.minFilter=VK_FILTER_NEAREST;
        check(vkCreateSampler(device_,&depthSampler,nullptr,&water_depth_sampler_),
              "vkCreateSampler(water depth)");
    } catch(...) {
        destroy_water_resources();
        throw;
    }
    material_textures_dirty_=true;
    std::fprintf(stderr,
        "[INFO] [render.vulkan.water] scene refraction target=%ux%u format=%d depth_sampled=1\n",
        extent_.width,extent_.height,int(scene_format));
}
void Renderer::destroy_vertex_buffer() noexcept {
    if(!device_)return;
    if(vertices_buffer_)vkDestroyBuffer(device_,vertices_buffer_,nullptr);
    if(vertices_memory_)vkFreeMemory(device_,vertices_memory_,nullptr);
    vertices_buffer_=VK_NULL_HANDLE;vertices_memory_=VK_NULL_HANDLE;
}
void Renderer::destroy_swapchain() noexcept {
    if(!device_)return;
    destroy_ui_resources();
    destroy_hdr_resources();
    destroy_water_resources();
    destroy_pipeline();
    destroy_deferred_resources();
    // Must be called after vkDeviceWaitIdle on resize/shutdown, including
    // after any vkQueuePresentKHR waiting on these binary semaphores.
    for(auto semaphore:present_ready_)
        if(semaphore)vkDestroySemaphore(device_,semaphore,nullptr);
    present_ready_.clear();
    destroy_readback();
    destroy_depth();
    for(auto view:image_views_)
        if(view)vkDestroyImageView(device_,view,nullptr);
    image_views_.clear();images_.clear();swapchain_seen_.clear();
    if(swapchain_)vkDestroySwapchainKHR(device_,swapchain_,nullptr);
    swapchain_=VK_NULL_HANDLE;extent_={};format_=VK_FORMAT_UNDEFINED;
}
void Renderer::shutdown() noexcept {
    if(device_)stop_shader_reload(); // join PSO workers before GPU teardown
    if(device_)vkDeviceWaitIdle(device_);
    destroy_async_pick();
    destroy_swapchain();
    destroy_rigid_meshes();
    destroy_resident();
    destroy_skin_resources();
    destroy_world_resources();
    destroy_material_resources();
    destroy_vertex_buffer();
    if(device_)save_pipeline_cache();
    if(device_) {
        if(completed_)vkDestroyFence(device_,completed_,nullptr);
        if(timing_queries_)vkDestroyQueryPool(device_,timing_queries_,nullptr);
        if(material_timing_queries_)
            vkDestroyQueryPool(device_,material_timing_queries_,nullptr);
        if(available_)vkDestroySemaphore(device_,available_,nullptr);
        if(material_transfer_pool_)
            vkDestroyCommandPool(device_,material_transfer_pool_,nullptr);
        if(command_pool_)vkDestroyCommandPool(device_,command_pool_,nullptr);
        vkDestroyDevice(device_,nullptr);
    }
    device_=VK_NULL_HANDLE;
    if(surface_&&instance_)vkDestroySurfaceKHR(instance_,surface_,nullptr);
    surface_=VK_NULL_HANDLE;
    if(messenger_&&instance_) {
        auto destroy_debug=reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_,"vkDestroyDebugUtilsMessengerEXT"));
        if(destroy_debug)destroy_debug(instance_,messenger_,nullptr);
    }
    messenger_=VK_NULL_HANDLE;
    if(instance_)vkDestroyInstance(instance_,nullptr);
    instance_=VK_NULL_HANDLE;
}
void Renderer::create_vertex_buffer() {
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size=max_vertex_bytes_;ci.usage=VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    check(vkCreateBuffer(device_,&ci,nullptr,&vertices_buffer_),"vkCreateBuffer(vertices)");
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device_,vertices_buffer_,&req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize=req.size;
    ai.memoryTypeIndex=find_memory_type(req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(vkAllocateMemory(device_,&ai,nullptr,&vertices_memory_),"vkAllocateMemory(vertices)");
    check(vkBindBufferMemory(device_,vertices_buffer_,vertices_memory_,0),"vkBindBufferMemory(vertices)");
}
void Renderer::create_readback() {
    destroy_readback();
    const VkDeviceSize pixel_count=static_cast<VkDeviceSize>(extent_.width)*extent_.height;
    const VkDeviceSize bytes=std::getenv("NORTHSTARCPP_QA_LIGHTNING_GPU_CAPTURE_BMP")?
        ((pixel_count*4u+7u)&~VkDeviceSize(7u))+pixel_count*8u:pixel_count*4u;
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size=bytes;ci.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    check(vkCreateBuffer(device_,&ci,nullptr,&readback_buffer_),"vkCreateBuffer(readback)");
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device_,readback_buffer_,&req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize=req.size;
    ai.memoryTypeIndex=find_memory_type(req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(vkAllocateMemory(device_,&ai,nullptr,&readback_memory_),"vkAllocateMemory(readback)");
    check(vkBindBufferMemory(device_,readback_buffer_,readback_memory_,0),
          "vkBindBufferMemory(readback)");
    readback_capacity_=bytes;
}
void Renderer::create_swapchain() {
    VkSurfaceCapabilitiesKHR caps{};
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_,surface_,&caps),
          "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    std::uint32_t count=0;
    check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_,surface_,&count,nullptr),
          "vkGetPhysicalDeviceSurfaceFormatsKHR");
    if(!count)throw std::runtime_error("Vulkan surface has no formats");
    std::vector<VkSurfaceFormatKHR> choices(count);
    check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_,surface_,&count,choices.data()),
          "vkGetPhysicalDeviceSurfaceFormatsKHR(list)");
    VkSurfaceFormatKHR chosen=choices.front();
    for(auto const& format:choices) {
        if(format.format==VK_FORMAT_B8G8R8A8_UNORM) {chosen=format;break;}
        if(format.format==VK_FORMAT_B8G8R8A8_SRGB)chosen=format;
    }
    hdr10_output_=false;
    if(hdr10_output_requested_ && hdr_colorspace_extension_enabled_) {
        const auto hdr=std::find_if(choices.begin(),choices.end(),[](auto const& value) {
            return value.format==VK_FORMAT_A2B10G10R10_UNORM_PACK32 &&
                   value.colorSpace==VK_COLOR_SPACE_HDR10_ST2084_EXT;
        });
        if(hdr!=choices.end()) {
            chosen=*hdr;
            hdr10_output_=true;
        }
    }
    if(hdr10_output_requested_ && !hdr10_output_)
        std::fprintf(stderr,
            "[WARN] [render.vulkan.hdr] HDR10 output requested but this surface "
            "does not expose A2B10G10R10 + HDR10_ST2084; using SDR\n");
    VkExtent2D dimensions=caps.currentExtent;
    if(dimensions.width==UINT32_MAX) {
        RECT client{};
        if(!GetClientRect(hwnd_,&client))throw std::runtime_error("Vulkan GetClientRect failed");
        const auto w=static_cast<std::uint32_t>(std::max<LONG>(1,client.right-client.left));
        const auto h=static_cast<std::uint32_t>(std::max<LONG>(1,client.bottom-client.top));
        dimensions.width=std::clamp(w,caps.minImageExtent.width,caps.maxImageExtent.width);
        dimensions.height=std::clamp(h,caps.minImageExtent.height,caps.maxImageExtent.height);
    }
    if(!dimensions.width||!dimensions.height)
        throw std::runtime_error("Zero-sized Vulkan drawable");
    if(!(caps.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
        throw std::runtime_error("Vulkan swapchain cannot support GPU pixel verification");
    VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sci.surface=surface_;
    sci.minImageCount=std::max(2u,caps.minImageCount);
    if(caps.maxImageCount&&sci.minImageCount>caps.maxImageCount)
        sci.minImageCount=caps.maxImageCount;
    sci.imageFormat=chosen.format;
    sci.imageColorSpace=chosen.colorSpace;
    sci.imageExtent=dimensions;
    sci.imageArrayLayers=1;
    sci.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    sci.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE;
    sci.preTransform=caps.currentTransform;
    sci.compositeAlpha=(caps.supportedCompositeAlpha&VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)?
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR:VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    if(!(caps.supportedCompositeAlpha&sci.compositeAlpha))
        throw std::runtime_error("Vulkan unsupported swapchain alpha");
    sci.presentMode=VK_PRESENT_MODE_FIFO_KHR;
    sci.clipped=VK_TRUE;
    check(vkCreateSwapchainKHR(device_,&sci,nullptr,&swapchain_),"vkCreateSwapchainKHR");
    count=0;
    check(vkGetSwapchainImagesKHR(device_,swapchain_,&count,nullptr),
          "vkGetSwapchainImagesKHR");
    images_.resize(count);
    check(vkGetSwapchainImagesKHR(device_,swapchain_,&count,images_.data()),
          "vkGetSwapchainImagesKHR(list)");
    image_views_.resize(count,VK_NULL_HANDLE);
    swapchain_seen_.resize(count,false);
    present_ready_.resize(count,VK_NULL_HANDLE);
    VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for(auto& signal:present_ready_)
        check(vkCreateSemaphore(device_,&semaphore,nullptr,&signal),
              "vkCreateSemaphore(per swapchain image)");
    extent_=dimensions;format_=chosen.format;color_space_=chosen.colorSpace;
    swapchain_transfer_src_=true;
    if(hdr10_output_) {
        if(set_hdr_metadata_) {
            VkHdrMetadataEXT metadata{VK_STRUCTURE_TYPE_HDR_METADATA_EXT};
            metadata.displayPrimaryRed={.708f,.292f};
            metadata.displayPrimaryGreen={.170f,.797f};
            metadata.displayPrimaryBlue={.131f,.046f};
            metadata.whitePoint={.3127f,.3290f};
            metadata.maxLuminance=1000.f;
            metadata.minLuminance=.05f;
            metadata.maxContentLightLevel=1000.f;
            metadata.maxFrameAverageLightLevel=400.f;
            set_hdr_metadata_(device_,1,&swapchain_,&metadata);
        } else {
            std::fprintf(stderr,
                "[WARN] [render.vulkan.hdr] HDR10 colorspace active without "
                "VK_EXT_hdr_metadata support\n");
        }
    }
    std::fprintf(stderr,
        "[INFO] [render.vulkan.hdr] output=%s format=%d colorspace=%d metadata=%s\n",
        hdr10_output_?"HDR10_PQ_10BIT":"SDR",
        int(format_),int(color_space_),
        set_hdr_metadata_?"enabled":"unavailable");
    for(std::uint32_t i=0;i<count;++i) {
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=images_[i];vi.viewType=VK_IMAGE_VIEW_TYPE_2D;
        vi.format=format_;
        vi.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        vi.subresourceRange.levelCount=1;vi.subresourceRange.layerCount=1;
        check(vkCreateImageView(device_,&vi,nullptr,&image_views_[i]),
              "vkCreateImageView(swapchain)");
    }
    create_readback();
    create_depth();
    create_pipeline();
    if(deferred_enabled_){create_deferred_resources();create_hiz_resources();}
    create_world_pipeline();
    create_material_pipeline();
    if(deferred_enabled_) {
        if(hdr_enabled_)create_hdr_resources();
        create_deferred_pipelines();
        if(hdr_enabled_)create_hdr_pipelines();
    }
    create_water_resources();
}
void Renderer::create_pipeline() {
    const auto shader=[&](const std::uint32_t* words,std::size_t n,
                          VkShaderModule& module) {
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize=n*4;ci.pCode=words;
        check(vkCreateShaderModule(device_,&ci,nullptr,&module),"vkCreateShaderModule");
    };
    shader(shaders::basic_vertex,std::size(shaders::basic_vertex),vertex_shader_);
    shader(shaders::basic_fragment,std::size(shaders::basic_fragment),fragment_shader_);
    shader(shaders::pick_id_fragment,std::size(shaders::pick_id_fragment),
           pick_id_fragment_shader_);
    VkPushConstantRange forward_fog_push{};
    forward_fog_push.stageFlags=VK_SHADER_STAGE_FRAGMENT_BIT;
    forward_fog_push.offset=0;
    forward_fog_push.size=8u*sizeof(float); // eye.xyz + density, haze rgb + reserve
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.pushConstantRangeCount=1;
    li.pPushConstantRanges=&forward_fog_push;
    check(vkCreatePipelineLayout(device_,&li,nullptr,&pipeline_layout_),
          "vkCreatePipelineLayout");
    VkPipelineShaderStageCreateInfo stages[2]{};
    for(int i=0;i<2;++i) {
        stages[i].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage=i==0?VK_SHADER_STAGE_VERTEX_BIT:VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[i].module=i==0?vertex_shader_:fragment_shader_;
        stages[i].pName="main";
    }
    VkVertexInputBindingDescription binding{0,sizeof(ColoredVertex),VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attributes[3]{};
    attributes[0]={0,0,VK_FORMAT_R32G32B32A32_SFLOAT,0};
    attributes[1]={1,0,VK_FORMAT_R32G32B32A32_SFLOAT,16};
    attributes[2]={2,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(ColoredVertex,world)};
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertex.vertexBindingDescriptionCount=1;vertex.pVertexBindingDescriptions=&binding;
    vertex.vertexAttributeDescriptionCount=3;vertex.pVertexAttributeDescriptions=attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount=1;viewport.scissorCount=1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode=VK_POLYGON_MODE_FILL;
    raster.cullMode=VK_CULL_MODE_NONE;
    raster.frontFace=VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth=1.f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable=VK_TRUE;depth.depthWriteEnable=VK_TRUE;
    depth.depthCompareOp=VK_COMPARE_OP_LESS;
    VkPipelineColorBlendAttachmentState attachment{};
    attachment.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|
                               VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount=1;blend.pAttachments=&attachment;
    VkDynamicState dynamics[]{VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount=2;dyn.pDynamicStates=dynamics;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount=1;rendering.pColorAttachmentFormats=&format_;
    rendering.depthAttachmentFormat=depth_format_;
    VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pi.pNext=&rendering;
    pi.stageCount=2;pi.pStages=stages;
    pi.pVertexInputState=&vertex;pi.pInputAssemblyState=&assembly;
    pi.pViewportState=&viewport;pi.pRasterizationState=&raster;
    pi.pMultisampleState=&ms;pi.pDepthStencilState=&depth;
    pi.pColorBlendState=&blend;pi.pDynamicState=&dyn;
    pi.layout=pipeline_layout_;
    check(create_cached_graphics_pipelines(1,&pi,&pipeline_),
          "vkCreateGraphicsPipelines");
    if(hdr_enabled_) {
        VkFormat const forward_hdr_format=hdr_format_;
        rendering.pColorAttachmentFormats=&forward_hdr_format;
        check(create_cached_graphics_pipelines(1,&pi,&pipeline_hdr_),
              "vkCreateGraphicsPipelines(HDR forward primitives)");
    }
    // The pick pass always uses exact linear RGBA8 UNORM regardless of
    // swapchain BGRA/sRGB format, preventing ID corruption by gamma encoding.
    VkFormat const pick_format=VK_FORMAT_R8G8B8A8_UNORM;
    rendering.pColorAttachmentFormats=&pick_format;
    // The previous ID pipeline reused basic.frag: height fog changed
    // RGB24 token bytes and destroyed object selection in textured worlds.
    stages[1].module=pick_id_fragment_shader_;
    check(create_cached_graphics_pipelines(1,&pi,&pick_pipeline_),
          "vkCreateGraphicsPipelines(ID picking)");
}
}
