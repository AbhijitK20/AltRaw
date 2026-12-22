//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

#include "vulkan/vulkan_shared_frame_image.hpp"

namespace altraw::vulkan {

/**
 * @brief Imports a Direct3D 11 texture as a frame image of the pipeline device (#1653, zero copy).
 *
 * @param texture_handle The NT handle of `IDXGIResource1::CreateSharedHandle` of a texture of
 *        @p width x @p height, one mip level, and `DXGI_FORMAT_R16G16B16A16_FLOAT`. The caller
 *        closes the handle after the call.
 * @return A frame image with @ref VulkanSharedFrameImage::pipeline_image only. The usage and the
 *         start layout are those of `CreateVulkanSharedFrameImage`. Destroy it with
 *         `DestroyVulkanSharedFrameImage`.
 * @pre The context has `VulkanInitializationOptions::share_frames_with_direct3d`, and the texture
 *      is on the adapter with the LUID of `VulkanContext::Capabilities()`.
 * @throws std::runtime_error Outside Windows, for an empty size, or without the extension of the
 *         option. @throws VulkanError When a Vulkan call fails; every object that the call created
 *         is destroyed.
 */
[[nodiscard]] auto ImportDirect3DFrameImage(VulkanContext& context, void* texture_handle,
                                            std::uint32_t width, std::uint32_t height)
    -> VulkanSharedFrameImage;

/**
 * @brief Imports a shared Direct3D fence as a timeline semaphore of the pipeline device (#1653).
 *
 * @param fence_handle The NT handle of `ID3D11Fence::CreateSharedHandle`. The caller closes the
 *        handle after the call.
 * @return The semaphore; its value is the value of the fence. The caller destroys it.
 * @pre The context has `VulkanInitializationOptions::share_frames_with_direct3d`.
 * @throws std::runtime_error Outside Windows or without the extension of the option.
 * @throws VulkanError When a Vulkan call fails.
 */
[[nodiscard]] auto ImportDirect3DFence(VulkanContext& context, void* fence_handle) -> VkSemaphore;

}  // namespace altraw::vulkan
