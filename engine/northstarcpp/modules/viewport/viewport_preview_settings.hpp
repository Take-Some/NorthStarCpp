// Runtime-only visibility switches for a single Viewport. Never serialized
// into Scene, SkyEnvironment, materials, or project config.
#pragma once
namespace northstarcpp {
struct ViewportPreviewSettings {
    bool skylight=true;
    bool directional_light=true;
    bool shadows=true;
    bool fog=true;
    bool post_process=true;
    bool exposure=true;
    // PBR specular response (not SSR or ray-traced mirror reflections).
    bool reflections=true;
};
} // namespace northstarcpp
