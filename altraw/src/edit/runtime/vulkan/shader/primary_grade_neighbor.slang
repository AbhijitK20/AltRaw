//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The kernel group primary_grade_neighbor (plan #1036, phase VK9): the separable neighborhood
// kernels of opencl/shader/primary_grade_neighbor.cl that the product dispatches,
// primary_grade_neighbor_blur_h_scene_rgba32f and primary_grade_neighbor_apply_v_scene_rgba32f.
// The DRT finish runs Halation with them; Sharpen (#1492) and Clarity (#1493) have kernel groups
// of their own. The names, the bindings, and the push constant layouts are in
// include/vulkan/vulkan_primary_grade_neighbor_kernels.hpp.
//
// A scene image is a cached RGBA32F storage image or a scene-work member (an RGBA32F row-major
// buffer). A kernel reads the buffer when its address is not 0, else the image of its binding.
// GradeNeighborParams (adjustment_runtime.hpp, 320 bytes) is read by address arithmetic: a
// pointer to a record struct crashes the Intel compiler (phase VK4 record).
//
// Both kernels copy the texels of their workgroup and its halo into a tile first. A workgroup is
// long along the blur, so each texel is read by few workgroups.

#include "vulkan/shader/math.slangh"

[[vk::binding(0, 0)]] [vk::image_format("rgba32f")] RWTexture2D<float4> source_image;
[[vk::binding(1, 0)]] [vk::image_format("rgba32f")] RWTexture2D<float4> blur_image;
[[vk::binding(2, 0)]] [vk::image_format("rgba32f")] RWTexture2D<float4> destination_image;
[[vk::binding(3, 0)]] [vk::image_format("rgba32f")] RWTexture2D<float4> mix_image;
[[vk::binding(4, 0)]] [vk::image_format("r8")] RWTexture2D<float> mask_image;

// NeighborBlurPushConstants: 24 bytes.
struct NeighborBlurPushConstants {
  uint64_t params;  // GradeNeighborParams
  uint64_t source;  // float4 row-major, or 0: source_image
  uint     width;
  uint     height;
};

// NeighborApplyPushConstants: 64 bytes.
struct NeighborApplyPushConstants {
  uint64_t params;       // GradeNeighborParams
  uint64_t source;       // float4 row-major, or 0: source_image
  uint64_t destination;  // float4 row-major, or 0: destination_image
  uint64_t mix_source;   // float4 row-major, or 0: mix_image
  uint     width;
  uint     height;
  uint     apply_mix;  // 0: no mix; 1: the mix with the mix source
  uint     has_mask;   // 1: the mix is multiplied by mask_image
  float    grade_mix;
  uint     pad[3];
};

// Byte layout of GradeNeighborParams.
static const uint kAmountOffset   = 12u;
static const uint kSigmaXOffset   = 280u;
static const uint kSigmaYOffset   = 284u;
static const uint kRedshiftOffset = 288u;

// GRADE_NEIGHBOR_MAX_TAPS - 1: the largest radius, which sizes the workgroup tile.
static const int  kMaxRadius   = 63;
static const uint kGroupAlong  = 32u;  // the texels of a workgroup along the blur
static const uint kGroupAcross = 8u;   // the texels of a workgroup across the blur
static const uint kLanes       = kGroupAlong * kGroupAcross;
static const uint kTileCount   = kGroupAcross * (kGroupAlong + 2u * uint(kMaxRadius));

static uint  ParamUint(uint64_t params, uint offset) { return *((uint*)(params + offset)); }
static float ParamFloat(uint64_t params, uint offset) { return *((float*)(params + offset)); }

static float4* Float4At(uint64_t address) { return (float4*)address; }

static int GradeHalationRadius(float sigma) {
  if (!(sigma > 0.0f)) {
    return 0;
  }
  return clamp(int(ceil(sigma * 3.0f)), 1, kMaxRadius);
}

// A texel of a scene image with the coordinate clamped to the image: SceneTap of the OpenCL file.
static float4 SceneTap(uint64_t buffer, RWTexture2D<float4> image, int2 coord, uint width,
                       uint height) {
  const uint x = uint(clamp(coord.x, 0, int(width) - 1));
  const uint y = uint(clamp(coord.y, 0, int(height) - 1));
  if (buffer != 0u) {
    return Float4At(buffer)[y * width + x];
  }
  return image[uint2(x, y)];
}

// The red, green, and blue of the workgroup and its halo in three planes (15 168 bytes, inside the
// Vulkan minimum of 16 KiB), row-major along the blur: every adjustment reads only the color.
groupshared float tile_r[kTileCount];
groupshared float tile_g[kTileCount];
groupshared float tile_b[kTileCount];

static float3 TileAt(int index) { return float3(tile_r[index], tile_g[index], tile_b[index]); }

static void StoreTile(uint index, float3 value) {
  tile_r[index] = value.x;
  tile_g[index] = value.y;
  tile_b[index] = value.z;
}

// The exponential window of the Halation along the tile: the weight of tap n is exp(-n / sigma), a
// power of the weight of tap 1, and the sum of the weights normalizes the result.
static float3 GradeHalationWindow(int center, float sigma) {
  const int   radius = GradeHalationRadius(sigma);
  const float decay  = AlcedoExp(-1.0f / max(sigma, 1.0e-6f));
  float       weight = 1.0f;
  float       sum    = 1.0f;
  float3      blur   = TileAt(center);
  for (int tap = 1; tap <= radius; ++tap) {
    const int offset = tap * int(kGroupAcross);
    weight *= decay;
    sum += 2.0f * weight;
    blur += (TileAt(center - offset) + TileAt(center + offset)) * weight;
  }
  return blur / sum;
}

// The horizontal blur of the source into blur_image (sigma_x).
[shader("compute")]
[numthreads(kGroupAlong, kGroupAcross, 1)]
void primary_grade_neighbor_blur_h_scene_rgba32f(uint3 id: SV_DispatchThreadID,
                                                 uint3 group: SV_GroupID,
                                                 uint3 local_id: SV_GroupThreadID,
                                                 uniform NeighborBlurPushConstants push) {
  const float sigma       = ParamFloat(push.params, kSigmaXOffset);
  const int   radius      = GradeHalationRadius(sigma);
  const uint  tile_texels = kGroupAcross * (kGroupAlong + 2u * uint(radius));
  for (uint tile_index = local_id.y * kGroupAlong + local_id.x; tile_index < tile_texels;
       tile_index += kLanes) {
    const uint y = group.y * kGroupAcross + tile_index % kGroupAcross;
    const int  x = int(group.x * kGroupAlong + tile_index / kGroupAcross) - radius;
    StoreTile(tile_index, y < push.height ? SceneTap(push.source, source_image, int2(x, int(y)),
                                                     push.width, push.height).xyz
                                          : float3(0.0f));
  }
  GroupMemoryBarrierWithGroupSync();
  if (id.x >= push.width || id.y >= push.height) {
    return;
  }
  const int center  = int((local_id.x + uint(radius)) * kGroupAcross + local_id.y);
  blur_image[id.xy] = float4(GradeHalationWindow(center, sigma), 1.0f);
}

// The vertical blur of blur_image in the workgroup tile, then Halation on the source, then the
// optional (masked) mix with the mix source. The host sends no other behavior
// (RequireVulkanNeighborhoodKernelBehavior).
[shader("compute")]
[numthreads(kGroupAcross, kGroupAlong, 1)]
void primary_grade_neighbor_apply_v_scene_rgba32f(uint3 id: SV_DispatchThreadID,
                                                  uint3 group: SV_GroupID,
                                                  uint3 local_id: SV_GroupThreadID,
                                                  uniform NeighborApplyPushConstants push) {
  const float sigma       = ParamFloat(push.params, kSigmaYOffset);
  const int   radius      = GradeHalationRadius(sigma);
  const uint  tile_texels = kGroupAcross * (kGroupAlong + 2u * uint(radius));
  for (uint tile_index = local_id.y * kGroupAcross + local_id.x; tile_index < tile_texels;
       tile_index += kLanes) {
    const uint x = group.x * kGroupAcross + tile_index % kGroupAcross;
    const int  y = clamp(int(group.y * kGroupAlong + tile_index / kGroupAcross) - radius, 0,
                         int(push.height) - 1);
    StoreTile(tile_index, x < push.width ? blur_image[uint2(x, uint(y))].xyz : float3(0.0f));
  }
  GroupMemoryBarrierWithGroupSync();
  if (id.x >= push.width || id.y >= push.height) {
    return;
  }
  const int2   gid    = int2(id.xy);
  const float4 source = SceneTap(push.source, source_image, gid, push.width, push.height);
  const int    center = int((local_id.y + uint(radius)) * kGroupAcross + local_id.x);
  const float  amount   = ParamFloat(push.params, kAmountOffset);
  const float3 blur     = GradeHalationWindow(center, sigma);
  const float3 spill    = max(blur - source.xyz, float3(0.0f));
  const float3 redshift = float3(ParamFloat(push.params, kRedshiftOffset),
                                 ParamFloat(push.params, kRedshiftOffset + 4u),
                                 ParamFloat(push.params, kRedshiftOffset + 8u));
  float4       adjusted = float4(source.xyz + spill * amount * redshift, source.w);
  if (push.apply_mix != 0u) {
    const float4 original = SceneTap(push.mix_source, mix_image, gid, push.width, push.height);
    float        mix      = push.grade_mix;
    if (push.has_mask != 0u) {
      mix *= mask_image[id.xy];
    }
    mix      = clamp(mix, 0.0f, 1.0f);
    adjusted = float4(original.xyz + (adjusted.xyz - original.xyz) * mix, original.w);
  }
  if (push.destination != 0u) {
    Float4At(push.destination)[id.y * push.width + id.x] = adjusted;
  } else {
    destination_image[id.xy] = adjusted;
  }
}
