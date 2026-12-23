//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The kernel group `local_tone` (src/edit/runtime/vulkan/shader/local_tone.slang): the kernels of
// the OpenCL program opencl_dag_local_tone (local_tone.cl) that the Local Laplacian stage of a
// Color Grade dispatches (Shadows, Highlights; phase VK10), and two kernels for the copies between
// a canonical R32F image and a plane.

#pragma once

#include <volk.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "vulkan/vulkan_compute_pipeline_cache.hpp"

namespace altraw::vulkan::local_tone_kernels {

/// The log intensity of a scene image, resized to the plane (`local_tone_extract_scene`).
inline constexpr std::string_view kExtract          = "local_tone_extract_scene";
/// The log intensity of the canonical plane through the reference-to-render transform.
inline constexpr std::string_view kExtractReference = "local_tone_extract_reference_scene";
/// The binomial reduction used by Clarity.
inline constexpr std::string_view kPyramidDown      = "local_tone_pyr_down";
/// Level 1 of all remapped samples and their guide.
inline constexpr std::string_view kRemapDown        = "local_tone_remap_down";
/// Reduce the sample layers and their guide with the same spatial weights.
inline constexpr std::string_view kLayersDown       = "local_tone_layers_down";
/// One level of the result: the selected Laplacian plus the expand of the coarser result.
inline constexpr std::string_view kCollapse         = "local_tone_collapse";
/// The tone of the working scene-work member and the optional (masked) mix.
inline constexpr std::string_view kApply            = "local_tone_apply_scene";
/// A canonical R32F image into a plane.
inline constexpr std::string_view kCopyImageToPlane = "local_tone_copy_image_to_plane";
/// A plane into a canonical R32F image.
inline constexpr std::string_view kCopyPlaneToImage = "local_tone_copy_plane_to_image";

/// Workgroup 16 x 16 x 1 of every kernel (the OpenCL local size).
inline constexpr uint32_t         kGroupSize        = 16;
/// The RGBA32F storage image of a cached scene source (the extract input, the mix source of the
/// apply); a dummy when the scene is a scene-work buffer.
inline constexpr uint32_t         kSceneBinding     = 0;
/// The R8 storage image of the mask of the apply; a dummy without a mask.
inline constexpr uint32_t         kMaskBinding      = 1;
/// The R32F storage image of a canonical plane (the two copies).
inline constexpr uint32_t         kPlaneBinding     = 2;

/// Push constants of `local_tone_extract_scene` (scalar layout).
struct ExtractPushConstants {
  VkDeviceAddress source        = 0;  ///< RGBA32F row-major, or 0: the scene image binding
  VkDeviceAddress output        = 0;  ///< R32F plane
  int32_t         input_width   = 0;
  int32_t         input_height  = 0;
  int32_t         output_width  = 0;
  int32_t         output_height = 0;
};
static_assert(sizeof(ExtractPushConstants) == 32);

/// Push constants of `local_tone_extract_reference_scene` (scalar layout).
struct ExtractReferencePushConstants {
  VkDeviceAddress source                 = 0;  ///< RGBA32F row-major, or 0: the scene image
  VkDeviceAddress output                 = 0;  ///< R32F plane
  int32_t         input_width            = 0;
  int32_t         input_height           = 0;
  int32_t         output_width           = 0;
  int32_t         output_height          = 0;
  float           full_ref_w             = 0.0F;
  float           full_ref_h             = 0.0F;
  float           reference_to_render[6] = {};  ///< The first two rows of the 3 x 3 matrix
};
static_assert(sizeof(ExtractReferencePushConstants) == 64);

/// Push constants of `local_tone_pyr_down` (scalar layout).
struct PyramidDownPushConstants {
  VkDeviceAddress source     = 0;
  VkDeviceAddress output     = 0;
  int32_t         src_width  = 0;
  int32_t         src_height = 0;
  int32_t         dst_width  = 0;
  int32_t         dst_height = 0;
};
static_assert(sizeof(PyramidDownPushConstants) == 32);

/// The floats of one sample record in the sample buffer: gamma, target, beta.
inline constexpr uint32_t kSampleFloats = 3;

/// Push constants of `local_tone_remap_down` (scalar layout).
struct RemapDownPushConstants {
  VkDeviceAddress source       = 0;  ///< R32F plane, level 0
  VkDeviceAddress output       = 0;  ///< Level 1 sample planes followed by their guide
  VkDeviceAddress samples      = 0;  ///< kSampleFloats floats for each sample
  int32_t         src_width    = 0;
  int32_t         src_height   = 0;
  int32_t         dst_width    = 0;
  int32_t         dst_height   = 0;
  int32_t         sample_count = 0;
  float           sigma        = 0.0F;
};
static_assert(sizeof(RemapDownPushConstants) == 48);

/// Push constants of `local_tone_layers_down` (scalar layout).
struct LayersDownPushConstants {
  VkDeviceAddress source       = 0;  ///< Finer sample planes followed by their guide
  VkDeviceAddress output       = 0;  ///< Coarser sample planes followed by their guide
  int32_t         src_width    = 0;
  int32_t         src_height   = 0;
  int32_t         dst_width    = 0;
  int32_t         dst_height   = 0;
  int32_t         sample_count = 0;
  int32_t         pad          = 0;
};
static_assert(sizeof(LayersDownPushConstants) == 40);

/// Push constants of `local_tone_collapse` (scalar layout).
struct CollapsePushConstants {
  VkDeviceAddress source        = 0;  ///< Log intensity at level zero or the guide at higher levels
  VkDeviceAddress layers        = 0;  ///< The layers of the level, or 0 at level 0
  VkDeviceAddress coarse_layers = 0;  ///< The layers of the coarser level, or 0 at the top level
  VkDeviceAddress coarse_result = 0;  ///< The result of the coarser level, or 0 at the top level
  VkDeviceAddress output        = 0;  ///< R32F result plane
  VkDeviceAddress samples       = 0;  ///< kSampleFloats floats for each sample
  int32_t         width         = 0;
  int32_t         height        = 0;
  int32_t         coarse_width  = 0;
  int32_t         coarse_height = 0;
  int32_t         sample_count  = 0;
  float           sigma         = 0.0F;
};
static_assert(sizeof(CollapsePushConstants) == 72);

/// Push constants of `local_tone_apply_scene` (scalar layout).
struct ApplyPushConstants {
  VkDeviceAddress working         = 0;  ///< RGBA32F row-major (a scene-work member)
  VkDeviceAddress mix_source      = 0;  ///< RGBA32F row-major, or 0: the scene image binding
  VkDeviceAddress reference       = 0;  ///< R32F plane
  VkDeviceAddress adjusted        = 0;  ///< R32F plane
  int32_t         width           = 0;
  int32_t         height          = 0;
  int32_t         adjusted_width  = 0;
  int32_t         adjusted_height = 0;
  float           render_to_uv[6] = {};  ///< The first two rows of the 3 x 3 matrix
  int32_t         apply_mix       = 0;
  int32_t         has_mask        = 0;
  float           grade_mix       = 1.0F;
  int32_t         sample_count    = 0;
  VkDeviceAddress samples         = 0;
  float           sigma           = 0.0F;
  int32_t         pad             = 0;
};
static_assert(sizeof(ApplyPushConstants) == 104);

/// Push constants of the two copies (scalar layout).
struct PlanePushConstants {
  VkDeviceAddress plane  = 0;  ///< R32F plane of width x height texels
  int32_t         width  = 0;
  int32_t         height = 0;
};
static_assert(sizeof(PlanePushConstants) == 16);

template <class PushConstants>
[[nodiscard]] inline auto Descriptor(std::string_view                 kernel,
                                     std::vector<VulkanKernelBinding> bindings)
    -> VulkanKernelDescriptor {
  return {std::string(kernel), std::move(bindings), sizeof(PushConstants), {}};
}

[[nodiscard]] inline auto ExtractDescriptor() -> VulkanKernelDescriptor {
  return Descriptor<ExtractPushConstants>(kExtract,
                                          {{kSceneBinding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE}});
}

[[nodiscard]] inline auto ExtractReferenceDescriptor() -> VulkanKernelDescriptor {
  return Descriptor<ExtractReferencePushConstants>(
      kExtractReference, {{kSceneBinding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE}});
}

[[nodiscard]] inline auto PyramidDownDescriptor() -> VulkanKernelDescriptor {
  return Descriptor<PyramidDownPushConstants>(kPyramidDown, {});
}

[[nodiscard]] inline auto RemapDownDescriptor() -> VulkanKernelDescriptor {
  return Descriptor<RemapDownPushConstants>(kRemapDown, {});
}

[[nodiscard]] inline auto LayersDownDescriptor() -> VulkanKernelDescriptor {
  return Descriptor<LayersDownPushConstants>(kLayersDown, {});
}

[[nodiscard]] inline auto CollapseDescriptor() -> VulkanKernelDescriptor {
  return Descriptor<CollapsePushConstants>(kCollapse, {});
}

[[nodiscard]] inline auto ApplyDescriptor() -> VulkanKernelDescriptor {
  return Descriptor<ApplyPushConstants>(kApply, {{kSceneBinding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE},
                                                 {kMaskBinding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE}});
}

[[nodiscard]] inline auto CopyImageToPlaneDescriptor() -> VulkanKernelDescriptor {
  return Descriptor<PlanePushConstants>(kCopyImageToPlane,
                                        {{kPlaneBinding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE}});
}

[[nodiscard]] inline auto CopyPlaneToImageDescriptor() -> VulkanKernelDescriptor {
  return Descriptor<PlanePushConstants>(kCopyPlaneToImage,
                                        {{kPlaneBinding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE}});
}

/// The descriptors of the nine kernels of the group, for the kernel catalog.
[[nodiscard]] inline auto AllDescriptors() -> std::array<VulkanKernelDescriptor, 9> {
  return {ExtractDescriptor(),   ExtractReferenceDescriptor(), PyramidDownDescriptor(),
          RemapDownDescriptor(), LayersDownDescriptor(),       CollapseDescriptor(),
          ApplyDescriptor(),     CopyImageToPlaneDescriptor(), CopyPlaneToImageDescriptor()};
}

}  // namespace altraw::vulkan::local_tone_kernels
