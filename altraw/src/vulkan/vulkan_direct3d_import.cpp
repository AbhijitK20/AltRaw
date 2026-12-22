//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "vulkan/vulkan_direct3d_import.hpp"

#include <stdexcept>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// volk.h defines VK_NO_PROTOTYPES: the header gives the structures and the function types only.
#include <vulkan/vulkan_win32.h>
#endif

#include "vulkan/vulkan_result.hpp"

namespace altraw::vulkan {

#if defined(_WIN32)
namespace {

template <typename Function>
auto LoadPipelineFunction(const VulkanContext& context, const char* name) -> Function {
  const auto function =
      reinterpret_cast<Function>(vkGetDeviceProcAddr(context.PipelineQueue().device, name));
  if (function == nullptr) {
    throw std::runtime_error(std::string("Vulkan: ") + name + " is absent on " +
                             context.Capabilities().name +
                             "; the context was created without share_frames_with_direct3d.");
  }
  return function;
}

}  // namespace

auto ImportDirect3DFrameImage(VulkanContext& context, void* texture_handle, std::uint32_t width,
                              std::uint32_t height) -> VulkanSharedFrameImage {
  if (width == 0 || height == 0) {
    throw std::runtime_error("Vulkan frame image: the size is empty.");
  }
  constexpr auto kTextureHandle    = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
  const auto     handle_properties = LoadPipelineFunction<PFN_vkGetMemoryWin32HandlePropertiesKHR>(
      context, "vkGetMemoryWin32HandlePropertiesKHR");
  const auto&            pipeline = context.PipelineDeviceFunctions();
  const VkDevice         device   = context.PipelineQueue().device;
  VulkanSharedFrameImage image;
  image.width  = width;
  image.height = height;
  try {
    VkExternalMemoryImageCreateInfo external{};
    external.sType       = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
    external.handleTypes = kTextureHandle;
    VkImageCreateInfo create{};
    create.sType       = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    create.pNext       = &external;
    create.imageType   = VK_IMAGE_TYPE_2D;
    create.format      = kFrameImageFormat;
    create.extent      = {width, height, 1};
    create.mipLevels   = 1;
    create.arrayLayers = 1;
    create.samples     = VK_SAMPLE_COUNT_1_BIT;
    create.tiling      = VK_IMAGE_TILING_OPTIMAL;
    create.usage       = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                   VK_IMAGE_USAGE_SAMPLED_BIT;
    create.sharingMode   = VK_SHARING_MODE_EXCLUSIVE;
    create.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    ThrowIfVulkanError(pipeline.vkCreateImage(device, &create, nullptr, &image.pipeline_image),
                       "vkCreateImage (Direct3D frame image)");
    VkMemoryRequirements requirements{};
    pipeline.vkGetImageMemoryRequirements(device, image.pipeline_image, &requirements);
    image.bytes = requirements.size;
    VkMemoryWin32HandlePropertiesKHR handle_info{};
    handle_info.sType = VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR;
    ThrowIfVulkanError(handle_properties(device, kTextureHandle, texture_handle, &handle_info),
                       "vkGetMemoryWin32HandlePropertiesKHR (Direct3D frame image)");

    VkMemoryDedicatedAllocateInfo dedicated{};
    dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    dedicated.image = image.pipeline_image;
    VkImportMemoryWin32HandleInfoKHR import_info{};
    import_info.sType      = VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR;
    import_info.pNext      = &dedicated;
    import_info.handleType = kTextureHandle;
    import_info.handle     = texture_handle;
    VkMemoryAllocateInfo allocate{};
    allocate.sType          = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.pNext          = &import_info;
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex =
        context.FindMemoryType(requirements.memoryTypeBits & handle_info.memoryTypeBits,
                               VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    ThrowIfVulkanError(
        pipeline.vkAllocateMemory(device, &allocate, nullptr, &image.pipeline_memory),
        "vkAllocateMemory (Direct3D frame image, " + std::to_string(requirements.size) + " bytes)");
    ThrowIfVulkanError(
        pipeline.vkBindImageMemory(device, image.pipeline_image, image.pipeline_memory, 0),
        "vkBindImageMemory (Direct3D frame image)");
  } catch (...) {
    DestroyVulkanSharedFrameImage(context, image);
    throw;
  }
  return image;
}

auto ImportDirect3DFence(VulkanContext& context, void* fence_handle) -> VkSemaphore {
  const auto import_handle = LoadPipelineFunction<PFN_vkImportSemaphoreWin32HandleKHR>(
      context, "vkImportSemaphoreWin32HandleKHR");
  const auto&               pipeline = context.PipelineDeviceFunctions();
  const VkDevice            device   = context.PipelineQueue().device;
  VkSemaphoreTypeCreateInfo type_info{};
  type_info.sType         = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
  type_info.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
  VkSemaphoreCreateInfo create{};
  create.sType          = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
  create.pNext          = &type_info;
  VkSemaphore semaphore = VK_NULL_HANDLE;
  ThrowIfVulkanError(pipeline.vkCreateSemaphore(device, &create, nullptr, &semaphore),
                     "vkCreateSemaphore (Direct3D fence)");
  VkImportSemaphoreWin32HandleInfoKHR import_info{};
  import_info.sType      = VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR;
  import_info.semaphore  = semaphore;
  import_info.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D11_FENCE_BIT;
  import_info.handle     = fence_handle;
  const VkResult result  = import_handle(device, &import_info);
  if (result != VK_SUCCESS) {
    pipeline.vkDestroySemaphore(device, semaphore, nullptr);
    ThrowIfVulkanError(result, "vkImportSemaphoreWin32HandleKHR (Direct3D fence)");
  }
  return semaphore;
}

#else

auto ImportDirect3DFrameImage(VulkanContext&, void*, std::uint32_t, std::uint32_t)
    -> VulkanSharedFrameImage {
  throw std::runtime_error("Vulkan frame image: Direct3D textures exist on Windows only.");
}

auto ImportDirect3DFence(VulkanContext&, void*) -> VkSemaphore {
  throw std::runtime_error("Vulkan: Direct3D fences exist on Windows only.");
}

#endif

}  // namespace altraw::vulkan
