//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The Local Laplacian stage of a Color Grade (Shadows and Highlights).
// See include/vulkan/vulkan_local_tone_kernels.hpp for bindings and layouts.
//
// Each pyramid level stores one R32F plane per remap followed by the log intensity guide.
// The guide sets the spatial weights and selects the two remaps for the Laplacian.
// At level zero the source is the guide and the remaps are evaluated directly.

#include "color/color_encoding_math.h"
#include "pyramid.slangh"

[[vk::binding(0, 0)]] [vk::image_format("rgba32f")] RWTexture2D<float4> scene_image;
[[vk::binding(1, 0)]] [vk::image_format("r8")] RWTexture2D<float> mask_image;
[[vk::binding(2, 0)]] [vk::image_format("r32f")] RWTexture2D<float> plane_image;

// ExtractPushConstants: 32 bytes.
struct ExtractPushConstants {
  uint64_t source;  // float4 row-major, or 0: scene_image
  uint64_t output;  // float plane
  int      input_width;
  int      input_height;
  int      output_width;
  int      output_height;
};

// ExtractReferencePushConstants: 64 bytes.
struct ExtractReferencePushConstants {
  uint64_t source;  // float4 row-major, or 0: scene_image
  uint64_t output;  // float plane
  int      input_width;
  int      input_height;
  int      output_width;
  int      output_height;
  float    full_ref_w;
  float    full_ref_h;
  float    reference_to_render[6];  // the first two rows of the 3 x 3 matrix
};

// PyramidDownPushConstants: 32 bytes.
struct PyramidDownPushConstants {
  uint64_t source;
  uint64_t output;
  int      src_width;
  int      src_height;
  int      dst_width;
  int      dst_height;
};

// RemapDownPushConstants: 48 bytes.
struct RemapDownPushConstants {
  uint64_t source;   // float plane, level 0
  uint64_t output;   // the layers of level 1
  uint64_t samples;  // sample_count records of kSampleFloats floats
  int      src_width;
  int      src_height;
  int      dst_width;
  int      dst_height;
  int      sample_count;
  float    sigma;
};

// LayersDownPushConstants: 40 bytes.
struct LayersDownPushConstants {
  uint64_t source;  // the layers of the finer level
  uint64_t output;  // the layers of the coarser level
  int      src_width;
  int      src_height;
  int      dst_width;
  int      dst_height;
  int      sample_count;
  int      pad;
};

// CollapsePushConstants: 72 bytes.
struct CollapsePushConstants {
  uint64_t source;         // float plane, the Gaussian level of the source
  uint64_t layers;         // the layers of the level, or 0 at level 0
  uint64_t coarse_layers;  // the layers of the coarser level, or 0 at the top level
  uint64_t coarse_result;  // float plane, the result of the coarser level, or 0 at the top level
  uint64_t output;         // float plane; can be the source plane
  uint64_t samples;        // sample_count records of kSampleFloats floats
  int      width;
  int      height;
  int      coarse_width;
  int      coarse_height;
  int      sample_count;
  float    sigma;
};

// ApplyPushConstants: 104 bytes.
struct ApplyPushConstants {
  uint64_t working;     // float4 row-major (a scene-work member)
  uint64_t mix_source;  // float4 row-major, or 0: scene_image
  uint64_t reference;   // float plane
  uint64_t adjusted;    // float plane
  int      width;
  int      height;
  int      adjusted_width;
  int      adjusted_height;
  float    render_to_uv[6];  // the first two rows of the 3 x 3 matrix
  int      apply_mix;        // 0: no mix; 1: the mix with the mix source
  int      has_mask;         // 1: the mix is multiplied by mask_image
  float    grade_mix;
  int      sample_count;
  uint64_t samples;
  float    sigma;
  int      pad;
};

// PlanePushConstants: 16 bytes (the two copies).
struct PlanePushConstants {
  uint64_t plane;
  int      width;
  int      height;
};

static float*  FloatAt(uint64_t address) { return (float*)address; }
static float4* Float4At(uint64_t address) { return (float4*)address; }

static float   Ap1Intensity(float4 pixel) {
  return 0.272229f * pixel.x + 0.674082f * pixel.y + 0.053689f * pixel.z;
}

static float LogIntensity(float4 acescc) {
  const float4 linear = float4(CeAcesccDecode(acescc.x), CeAcesccDecode(acescc.y),
                               CeAcesccDecode(acescc.z), acescc.w);
  return CeAcesccEncode(max(Ap1Intensity(linear), 1.0e-6f));
}

// The guide is in ACEScc. Keep the binomial filter for ordinary texture and
// exclude samples across a silhouette, with a smooth transition in between.
static float SameSideWeight(float difference) {
  // A soft edge spans several taps. Attenuate their combined leakage early
  // in the transition while leaving all differences through two stops intact.
  float weight = 1.0f - smoothstep(2.0f * CE_ACESCC_CODE_PER_STOP,
                                   3.5f * CE_ACESCC_CODE_PER_STOP, abs(difference));
  weight *= weight;
  weight *= weight;
  return weight * weight;
}

static const float kMinSupport = 0.125f;

static float4 BilinearWeights(float tx, float ty) {
  return float4(1.0f - tx, tx, 1.0f - tx, tx) * float4(1.0f - ty, 1.0f - ty, ty, ty);
}

static float4 SceneReadRgbaAt(uint64_t buffer, int2 coord, int width, int height) {
  const int x = clamp(coord.x, 0, width - 1);
  const int y = clamp(coord.y, 0, height - 1);
  if (buffer != 0u) {
    return Float4At(buffer)[uint(y) * uint(width) + uint(x)];
  }
  return scene_image[uint2(uint(x), uint(y))];
}

static float4 SceneReadRgbaBilinear(uint64_t buffer, int width, int height, float x, float y) {
  x              = min(max(x, 0.0f), float(width - 1));
  y              = min(max(y, 0.0f), float(height - 1));
  const int   x0 = int(floor(x));
  const int   y0 = int(floor(y));
  const int   x1 = min(x0 + 1, width - 1);
  const int   y1 = min(y0 + 1, height - 1);
  const float tx = x - float(x0);
  const float ty = y - float(y0);
  const float4 a = SceneReadRgbaAt(buffer, int2(x0, y0), width, height);
  if (tx == 0.0f && ty == 0.0f) {
    return a;
  }
  const float4 b = SceneReadRgbaAt(buffer, int2(x1, y0), width, height);
  const float4 c = SceneReadRgbaAt(buffer, int2(x0, y1), width, height);
  const float4 d = SceneReadRgbaAt(buffer, int2(x1, y1), width, height);
  const float4 guide = float4(LogIntensity(a), LogIntensity(b), LogIntensity(c), LogIntensity(d));
  const float center = ty < 0.5f ? (tx < 0.5f ? guide.x : guide.y)
                                 : (tx < 0.5f ? guide.z : guide.w);
  const float4 weights = BilinearWeights(tx, ty) *
      float4(SameSideWeight(guide.x - center), SameSideWeight(guide.y - center),
             SameSideWeight(guide.z - center), SameSideWeight(guide.w - center));
  return (weights.x * a + weights.y * b + weights.z * c + weights.w * d) /
         dot(weights, float4(1.0f));
}

// A sample record: gamma, target, beta (LlfSample).
static const uint kSampleFloats = 3u;

// The remap of @p value around the sample (@p gamma, @p target, @p beta): the detail inside sigma
// keeps its size, the edges beyond it scale by beta.
static float RemapValue(float value, float gamma, float target, float beta, float sigma) {
  const float delta = value - gamma;
  const float edge  = clamp(delta, -sigma, sigma);
  return target + edge + beta * (delta - edge);
}

static float RemapSample(uint64_t samples, int sample, float value, float sigma) {
  float*     record = FloatAt(samples);
  const uint first  = uint(sample) * kSampleFloats;
  return RemapValue(value, record[first], record[first + 1u], record[first + 2u], sigma);
}

static float SampleGamma(uint64_t samples, int sample) {
  return FloatAt(samples)[uint(sample) * kSampleFloats];
}

// The lower sample of the pair around @p value; the first or the last pair for a value outside the
// samples. The gammas have equal steps, so the step gives the pair within one, and the table
// decides.
static int SampleInterval(uint64_t samples, int sample_count, float value, out float t) {
  const int   last  = sample_count - 2;
  const float first = SampleGamma(samples, 0);
  const float range = SampleGamma(samples, sample_count - 1) - first;
  int         pair  = int(clamp((value - first) / range * float(sample_count - 1), 0.0f, float(last)));
  if (pair > 0 && value < SampleGamma(samples, pair)) {
    --pair;
  } else if (pair < last && value >= SampleGamma(samples, pair + 1)) {
    ++pair;
  }
  const float lo = SampleGamma(samples, pair);
  const float hi = SampleGamma(samples, pair + 1);
  t = saturate((value - lo) / max(hi - lo, 1.0e-6f));
  return pair;
}

static float2 Transform(float matrix[6], float x, float y) {
  return float2(matrix[0] * x + matrix[1] * y + matrix[2],
                matrix[3] * x + matrix[4] * y + matrix[5]);
}

// Interpolate the adjustment on the same side of the contour as the full-resolution pixel.
static float SampleAdjustment(ApplyPushConstants push, float value, float x, float y) {
  x = clamp(x, 0.0f, float(push.adjusted_width - 1));
  y = clamp(y, 0.0f, float(push.adjusted_height - 1));
  const int x0 = int(floor(x));
  const int y0 = int(floor(y));
  const int x1 = min(x0 + 1, push.adjusted_width - 1);
  const int y1 = min(y0 + 1, push.adjusted_height - 1);
  const uint4 indices = uint4(y0, y0, y1, y1) * uint(push.adjusted_width) + uint4(x0, x1, x0, x1);
  const float4 spatial = BilinearWeights(x - float(x0), y - float(y0));
  float sum = 0.0f;
  float mass = 0.0f;
  [unroll]
  for (int i = 0; i < 4; ++i) {
    const float reference = FloatAt(push.reference)[indices[i]];
    const float weight = spatial[i] * SameSideWeight(reference - value);
    sum += weight * (FloatAt(push.adjusted)[indices[i]] - reference);
    mass += weight;
  }
  // A subpixel rail may be absent in the canonical plane. Give the missing support
  // to the pixel's own level-zero LLF term, as in the pyramid expansion.
  if (mass < kMinSupport) {
    float t;
    const int pair = SampleInterval(push.samples, push.sample_count, value, t);
    const float lo = RemapSample(push.samples, pair, value, push.sigma);
    const float hi = RemapSample(push.samples, pair + 1, value, push.sigma);
    sum += (kMinSupport - mass) * (lo + (hi - lo) * t - value);
  }
  return sum / max(mass, kMinSupport);
}

// The log intensity of the bilinear read of the scene image, resized to the plane.
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_extract_scene(uint3 id: SV_DispatchThreadID, uniform ExtractPushConstants push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.output_width || y >= push.output_height) {
    return;
  }
  const float sx =
      (float(x) + 0.5f) * float(push.input_width) / float(push.output_width) - 0.5f;
  const float sy =
      (float(y) + 0.5f) * float(push.input_height) / float(push.output_height) - 0.5f;
  FloatAt(push.output)[uint(y) * uint(push.output_width) + uint(x)] = LogIntensity(
      SceneReadRgbaBilinear(push.source, push.input_width, push.input_height, sx, sy));
}

// The log intensity of the canonical plane: each plane texel maps through the reference-to-render
// transform to the scene image.
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_extract_reference_scene(uint3 id: SV_DispatchThreadID,
                                        uniform ExtractReferencePushConstants push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.output_width || y >= push.output_height) {
    return;
  }
  const float  u      = (float(x) + 0.5f) / float(push.output_width);
  const float  v      = (float(y) + 0.5f) / float(push.output_height);
  const float2 source = Transform(push.reference_to_render, u * push.full_ref_w, v * push.full_ref_h);
  FloatAt(push.output)[uint(y) * uint(push.output_width) + uint(x)] =
      LogIntensity(SceneReadRgbaBilinear(push.source, push.input_width, push.input_height,
                                         source.x - 0.5f, source.y - 0.5f));
}

// Clarity uses the original 5 x 5 binomial filter at even source texels.
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_pyr_down(uint3 id: SV_DispatchThreadID, uniform PyramidDownPushConstants push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.dst_width || y >= push.dst_height) {
    return;
  }
  FloatAt(push.output)[uint(y) * uint(push.dst_width) + uint(x)] =
      PyramidDownAt(push.source, push.src_width, push.src_height, x, y);
}

// All remapped layers use the weights of the unmodified guide. The center
// contributes even when every other tap is on the opposite side of an edge.
static float ReduceGuide(float* guide, int width, int height, int x, int y,
                         out uint indices[25], out float texels[25], out float weights[25]) {
  const float center = guide[uint(y * 2) * uint(width) + uint(x * 2)];
  float mass = 0.0f;
  float sum = 0.0f;
  [unroll]
  for (int ky = -2; ky <= 2; ++ky) {
    const uint row = uint(clamp(y * 2 + ky, 0, height - 1)) * uint(width);
    [unroll]
    for (int kx = -2; kx <= 2; ++kx) {
      const int tap = (ky + 2) * 5 + kx + 2;
      indices[tap] = row + uint(clamp(x * 2 + kx, 0, width - 1));
      texels[tap]  = guide[indices[tap]];
      weights[tap] = PyramidWeight(kx) * PyramidWeight(ky) * SameSideWeight(texels[tap] - center);
      mass += weights[tap];
      sum += weights[tap] * texels[tap];
    }
  }
  const float norm = 1.0f / mass;
  [unroll]
  for (int tap = 0; tap < 25; ++tap) {
    weights[tap] *= norm;
  }
  return sum * norm;
}

// Remap and reduce directly from level zero.
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_remap_down(uint3 id: SV_DispatchThreadID, uniform RemapDownPushConstants push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.dst_width || y >= push.dst_height) {
    return;
  }
  uint indices[25];
  float texels[25];
  float weights[25];
  const float guide = ReduceGuide(FloatAt(push.source), push.src_width, push.src_height,
                                  x, y, indices, texels, weights);
  float*     samples     = FloatAt(push.samples);
  float*     output      = FloatAt(push.output);
  const uint index       = uint(y) * uint(push.dst_width) + uint(x);
  const uint layer_count = uint(push.dst_width) * uint(push.dst_height);
  output[uint(push.sample_count) * layer_count + index] = guide;
  for (int sample = 0; sample < push.sample_count; ++sample) {
    const uint  first  = uint(sample) * kSampleFloats;
    const float gamma  = samples[first];
    const float target = samples[first + 1u];
    const float beta   = samples[first + 2u];
    float       sum    = 0.0f;
    [unroll]
    for (int tap = 0; tap < 25; ++tap) {
      sum += weights[tap] * RemapValue(texels[tap], gamma, target, beta, push.sigma);
    }
    output[uint(sample) * layer_count + index] = sum;
  }
}

// Reduce all samples using one set of weights per output texel.
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_layers_down(uint3 id: SV_DispatchThreadID, uniform LayersDownPushConstants push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.dst_width || y >= push.dst_height) {
    return;
  }
  const uint src_size = uint(push.src_width) * uint(push.src_height);
  const uint dst_size = uint(push.dst_width) * uint(push.dst_height);
  const uint index = uint(y) * uint(push.dst_width) + uint(x);
  float* source = FloatAt(push.source);
  float* output = FloatAt(push.output);
  uint indices[25];
  float texels[25];
  float weights[25];
  output[uint(push.sample_count) * dst_size + index] =
      ReduceGuide(source + uint(push.sample_count) * src_size, push.src_width, push.src_height,
                  x, y, indices, texels, weights);
  for (int sample = 0; sample < push.sample_count; ++sample) {
    float sum = 0.0f;
    [unroll]
    for (int tap = 0; tap < 25; ++tap) {
      sum += weights[tap] * source[uint(sample) * src_size + indices[tap]];
    }
    output[uint(sample) * dst_size + index] = sum;
  }
}

// The expand of the coarser result minus the coarser layers of the pair at @p t: the two samples
// and the result are read at the same texels, so one filter gives the sum of the three expands.
static float ExpandResultMinusLayers(CollapsePushConstants push, int pair, float t, int x, int y,
                                     float value) {
  float*     result = FloatAt(push.coarse_result);
  float*     layers = FloatAt(push.coarse_layers);
  const uint texels = uint(push.coarse_width) * uint(push.coarse_height);
  const uint lo     = uint(pair) * texels;
  const uint hi     = lo + texels;
  const uint guide  = uint(push.sample_count) * texels;
  float      mass   = 0.0f;
  float      sum    = 0.0f;
  for (int ky = -2; ky <= 2; ++ky) {
    const int sample_y = y - ky;
    if ((sample_y & 1) != 0) {
      continue;
    }
    const uint row =
        uint(min(max(sample_y >> 1, 0), push.coarse_height - 1)) * uint(push.coarse_width);
    for (int kx = -2; kx <= 2; ++kx) {
      const int sample_x = x - kx;
      if ((sample_x & 1) != 0) {
        continue;
      }
      const uint  index = row + uint(min(max(sample_x >> 1, 0), push.coarse_width - 1));
      const float a     = layers[lo + index];
      const float b     = layers[hi + index];
      const float weight = 4.0f * PyramidWeight(kx) * PyramidWeight(ky) *
                           SameSideWeight(layers[guide + index] - value);
      sum += weight * (result[index] - (a + (b - a) * t));
      mass += weight;
    }
  }
  // Fade the coarse correction when very little same-side support remains.
  return sum / max(mass, kMinSupport);
}

// One level of the result: the Laplacian of the two samples around the source value, interpolated
// by that value, plus the expand of the coarser result. The top level has no Laplacian and takes
// the interpolated layers.
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_collapse(uint3 id: SV_DispatchThreadID, uniform CollapsePushConstants push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.width || y >= push.height) {
    return;
  }
  const uint  index    = uint(y) * uint(push.width) + uint(x);
  const float value    = FloatAt(push.source)[index];
  float t;
  const int pair = SampleInterval(push.samples, push.sample_count, value, t);
  float lo;
  float hi;
  if (push.layers != 0u) {
    const uint texels = uint(push.width) * uint(push.height);
    lo                = FloatAt(push.layers)[uint(pair) * texels + index];
    hi                = FloatAt(push.layers)[uint(pair + 1) * texels + index];
  } else {
    lo = RemapSample(push.samples, pair, value, push.sigma);
    hi = RemapSample(push.samples, pair + 1, value, push.sigma);
  }
  float result = lo + (hi - lo) * t;
  if (push.coarse_result != 0u) {
    result += ExpandResultMinusLayers(push, pair, t, x, y, value);
  }
  FloatAt(push.output)[index] = result;
}

static float4 ApplyAdjustment(float4 pixel, float source_l, float adjustment) {
  // In the log segment the linear ratio is an addition in ACEScc. Retain the
  // original linear math for the toe, negative channels and ratios above 32.
  const float lowest = min(pixel.x, min(pixel.y, pixel.z));
  if (lowest + min(adjustment, 0.0f) > CE_ACESCC_DENORM_THRESHOLD &&
      adjustment <= 5.0f * CE_ACESCC_CODE_PER_STOP) {
    return float4(pixel.xyz + adjustment, pixel.w);
  }
  const float  source_intensity = max(CeAcesccDecode(source_l), 1.0e-5f);
  const float  target_intensity = CeAcesccDecode(source_l + adjustment);
  const float  ratio            = min(max(target_intensity / source_intensity, 0.0f), 32.0f);
  float        r                = CeAcesccDecode(pixel.x) * ratio;
  float        g                = CeAcesccDecode(pixel.y) * ratio;
  float        b                = CeAcesccDecode(pixel.z) * ratio;
  const float  kLower           = -1.0e-5f;
  float        gamut_scale      = 1.0f;
  if (r < kLower && target_intensity > r) {
    gamut_scale = min(gamut_scale, (target_intensity - kLower) / (target_intensity - r));
  }
  if (g < kLower && target_intensity > g) {
    gamut_scale = min(gamut_scale, (target_intensity - kLower) / (target_intensity - g));
  }
  if (b < kLower && target_intensity > b) {
    gamut_scale = min(gamut_scale, (target_intensity - kLower) / (target_intensity - b));
  }
  gamut_scale = min(max(gamut_scale, 0.0f), 1.0f);
  r           = target_intensity + (r - target_intensity) * gamut_scale;
  g           = target_intensity + (g - target_intensity) * gamut_scale;
  b           = target_intensity + (b - target_intensity) * gamut_scale;
  return float4(CeAcesccEncode(r), CeAcesccEncode(g), CeAcesccEncode(b), pixel.w);
}

// The tone of the working texel by the ratio of the adjusted and the reference log intensity,
// the gamut scale toward the target intensity, then the optional (masked) mix with the mix source.
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_apply_scene(uint3 id: SV_DispatchThreadID, uniform ApplyPushConstants push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.width || y >= push.height) {
    return;
  }
  const float2 uv = Transform(push.render_to_uv, float(x) + 0.5f, float(y) + 0.5f);
  const float  ax = uv.x * float(push.adjusted_width) - 0.5f;
  const float  ay = uv.y * float(push.adjusted_height) - 0.5f;
  const uint   index      = uint(y) * uint(push.width) + uint(x);
  const float4 pixel      = Float4At(push.working)[index];
  const float  source_l   = LogIntensity(pixel);
  const float  adjustment = SampleAdjustment(push, source_l, ax, ay);
  float4 tone = ApplyAdjustment(pixel, source_l, adjustment);
  if (push.apply_mix != 0) {
    const float4 original = SceneReadRgbaAt(push.mix_source, int2(x, y), push.width, push.height);
    float        mix      = push.grade_mix;
    if (push.has_mask != 0) {
      mix *= mask_image[uint2(uint(x), uint(y))];
    }
    mix  = clamp(mix, 0.0f, 1.0f);
    tone = float4(original.xyz + (tone.xyz - original.xyz) * mix, original.w);
  }
  Float4At(push.working)[index] = tone;
}

// The R32F image at binding 2 into the plane (OpenClBackend::CopyImageToDeviceMemory).
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_copy_image_to_plane(uint3 id: SV_DispatchThreadID, uniform PlanePushConstants push) {
  if (int(id.x) >= push.width || int(id.y) >= push.height) {
    return;
  }
  FloatAt(push.plane)[id.y * uint(push.width) + id.x] = plane_image[id.xy];
}

// The plane into the R32F image at binding 2 (OpenClBackend::CopyDeviceMemoryToImage).
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_copy_plane_to_image(uint3 id: SV_DispatchThreadID, uniform PlanePushConstants push) {
  if (int(id.x) >= push.width || int(id.y) >= push.height) {
    return;
  }
  plane_image[id.xy] = FloatAt(push.plane)[id.y * uint(push.width) + id.x];
}
