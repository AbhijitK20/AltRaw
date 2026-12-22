//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

// clang-format off
#include <volk.h>
// clang-format on

namespace altraw::vulkan {

/**
 * @brief The pipeline side of one writable frame target of the editor viewport (phase VK18).
 *
 * `FrameWriteMapping::image_array` of a `FrameWriteTargetType::VulkanImage` mapping points to it.
 * @ref image is the RGBA32F frame image of the pipeline device (`VulkanSharedFrameImage`). The
 * producer overwrites it completely: it moves it from `VK_IMAGE_LAYOUT_UNDEFINED` to a transfer
 * layout, copies the frame, and releases it to `VK_QUEUE_FAMILY_EXTERNAL` in
 * @ref kPresentTargetReleaseLayout, then waits for the submission (plan section 4.2).
 * The viewport owns the target; it stays valid while the producer has it mapped.
 */
struct VulkanPresentTarget {
  VkImage       image  = VK_NULL_HANDLE;
  std::uint32_t width  = 0;
  std::uint32_t height = 0;
};

/// The layout of a complete frame image: Direct3D 11 (Windows, #1653) has no layouts and shares an
/// image in the general one; elsewhere the layout that Qt Quick samples.
#if defined(_WIN32)
inline constexpr VkImageLayout kPresentTargetReleaseLayout = VK_IMAGE_LAYOUT_GENERAL;
#else
inline constexpr VkImageLayout kPresentTargetReleaseLayout =
    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
#endif

}  // namespace altraw::vulkan
