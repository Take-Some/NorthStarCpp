#pragma once

#include <northstarcpp/render_plugin.h>
#include "../shared/occlusion/hiz_candidates.hpp"

#include <array>
#include <cmath>
#include <cstdint>

namespace northstarcpp::render::vulkan {

struct FrameProjection {
    FrameProjection(const NorthStarRenderFrame& frame,
                    std::uint32_t width, std::uint32_t height) noexcept
        : eye{frame.camera_x, frame.camera_y, frame.camera_z},
          near_clip(frame.camera_near_clip > 0.f ? frame.camera_near_clip : .1f),
          far_clip(frame.camera_far_clip > near_clip ? frame.camera_far_clip : 250.f),
          factor(1.f / std::tan((frame.camera_fov_y_degrees > 1.f
                                 ? frame.camera_fov_y_degrees : 70.f) *
                                3.14159265f / 360.f)),
          aspect(static_cast<float>(width) / height),
          cy(std::cos(frame.camera_yaw)), sy(std::sin(frame.camera_yaw)),
          cp(std::cos(frame.camera_pitch)), sp(std::sin(frame.camera_pitch)) {}

    HiZClipPosition project(float x, float y, float z, bool sky = false) const noexcept
    {
        const float dx = x - (sky ? 0.f : eye[0]);
        const float dy = y - (sky ? 0.f : eye[1]);
        const float dz = z - (sky ? 0.f : eye[2]);
        const float horizontal = dx * cy - dz * sy;
        const float forward = dx * sy + dz * cy;
        const float vertical = dy * cp - forward * sp;
        const float distance = dy * sp + forward * cp;
        const float depth = sky ? distance * .9999f :
            (far_clip * distance - far_clip * near_clip) / (far_clip - near_clip);
        // Positive-height Vulkan viewports use a downward framebuffer Y axis.
        return {horizontal * factor / aspect, -vertical * factor, depth, distance};
    }

    void append_fingerprint(HiZFingerprint& fingerprint) const noexcept
    {
        fingerprint.append(eye);
        fingerprint.append(near_clip);
        fingerprint.append(far_clip);
        fingerprint.append(factor);
        fingerprint.append(aspect);
        fingerprint.append(cy);
        fingerprint.append(sy);
        fingerprint.append(cp);
        fingerprint.append(sp);
    }

    std::array<float, 3> eye;
    float near_clip, far_clip, factor, aspect;
    float cy, sy, cp, sp;
};

} // namespace northstarcpp::render::vulkan
