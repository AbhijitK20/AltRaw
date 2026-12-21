//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The kernel group local_tone (plan #1036, phase VK10): the kernels of
// opencl/shader/local_tone.cl that the Local Laplacian stage of a Color Grade (Shadows,
// Highlights) dispatches, and two kernels for the copies between a canonical R32F image and a
// plane. The names, the bindings, and the push constant layouts are in
// include/vulkan/vulkan_local_tone_kernels.hpp.
//
// The filter remaps the source around each sample gamma, and takes the Laplacian of each texel from
// the two samples around its Gaussian value. Level 0 of a remap is a function of the source texel,
// so no kernel stores it: local_tone_remap_down writes level 1 of all samples from the source, and
// local_tone_collapse evaluates level 0.
//
// A plane is an R32F row-major range of the transient arena; a kernel reads it by its device
// address. The layers of a level are one plane for each sample, one after the other. A scene image is a cached RGBA32F storage image or a scene-work member (an RGBA32F
// row-major buffer): a kernel reads the buffer when its address is not 0, else the image of its
// binding.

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

// ApplyPushConstants: 88 bytes.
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

// The OpenCL mix(a, b, t).
static float4 Mix4(float4 a, float4 b, float t) { return a + (b - a) * t; }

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
  const float4 b = SceneReadRgbaAt(buffer, int2(x1, y0), width, height);
  const float4 c = SceneReadRgbaAt(buffer, int2(x0, y1), width, height);
  const float4 d = SceneReadRgbaAt(buffer, int2(x1, y1), width, height);
  return Mix4(Mix4(a, b, tx), Mix4(c, d, tx), ty);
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
static int SamplePair(uint64_t samples, int sample_count, float value) {
  const int   last  = sample_count - 2;
  const float first = SampleGamma(samples, 0);
  const float range = SampleGamma(samples, sample_count - 1) - first;
  int         pair  = int(clamp((value - first) / range * float(sample_count - 1), 0.0f, float(last)));
  if (pair > 0 && value < SampleGamma(samples, pair)) {
    --pair;
  } else if (pair < last && value >= SampleGamma(samples, pair + 1)) {
    ++pair;
  }
  return pair;
}

static float2 Transform(float matrix[6], float x, float y) {
  return float2(matrix[0] * x + matrix[1] * y + matrix[2],
                matrix[3] * x + matrix[4] * y + matrix[5]);
}

static float Bilinear(uint64_t plane, int width, int height, float x, float y) {
  x                     = min(max(x, 0.0f), float(width - 1));
  y                     = min(max(y, 0.0f), float(height - 1));
  const int   x0        = int(floor(x));
  const int   y0        = int(floor(y));
  const int   x1        = min(x0 + 1, width - 1);
  const int   y1        = min(y0 + 1, height - 1);
  const float tx        = x - float(x0);
  const float ty        = y - float(y0);
  float*      values    = FloatAt(plane);
  const uint  row0      = uint(y0) * uint(width);
  const uint  row1      = uint(y1) * uint(width);
  const float a         = values[row0 + uint(x0)] + (values[row0 + uint(x1)] - values[row0 + uint(x0)]) * tx;
  const float b         = values[row1 + uint(x0)] + (values[row1 + uint(x1)] - values[row1 + uint(x0)]) * tx;
  return a + (b - a) * ty;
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

// One level down the Gaussian pyramid: the 5 x 5 binomial filter at the even source texels. The
// Clarity of #1493 builds its pyramids with this kernel too.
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

// Level 1 of the remapped source for every sample: the 25 source texels are read once, then each
// sample remaps and filters them.
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_remap_down(uint3 id: SV_DispatchThreadID, uniform RemapDownPushConstants push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.dst_width || y >= push.dst_height) {
    return;
  }
  float texels[25];
  float weights[25];
  for (int ky = -2; ky <= 2; ++ky) {
    for (int kx = -2; kx <= 2; ++kx) {
      const int tap = (ky + 2) * 5 + kx + 2;
      texels[tap] =
          PyramidPlaneRead(push.source, x * 2 + kx, y * 2 + ky, push.src_width, push.src_height);
      weights[tap] = PyramidWeight(kx) * PyramidWeight(ky);
    }
  }
  float*     samples     = FloatAt(push.samples);
  float*     output      = FloatAt(push.output);
  const uint index       = uint(y) * uint(push.dst_width) + uint(x);
  const uint layer_count = uint(push.dst_width) * uint(push.dst_height);
  for (int sample = 0; sample < push.sample_count; ++sample) {
    const uint  first  = uint(sample) * kSampleFloats;
    const float gamma  = samples[first];
    const float target = samples[first + 1u];
    const float beta   = samples[first + 2u];
    float       sum    = 0.0f;
    for (int tap = 0; tap < 25; ++tap) {
      sum += weights[tap] * RemapValue(texels[tap], gamma, target, beta, push.sigma);
    }
    output[uint(sample) * layer_count + index] = sum;
  }
}

// One level down the Gaussian pyramid of every sample; z is the sample.
[shader("compute")]
[numthreads(16, 16, 1)]
void local_tone_layers_down(uint3 id: SV_DispatchThreadID, uniform LayersDownPushConstants push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.dst_width || y >= push.dst_height || int(id.z) >= push.sample_count) {
    return;
  }
  const uint     source_texels = id.z * uint(push.src_width) * uint(push.src_height);
  const uint     output_texels = id.z * uint(push.dst_width) * uint(push.dst_height);
  const uint64_t source        = push.source + uint64_t(source_texels) * 4u;
  FloatAt(push.output)[output_texels + uint(y) * uint(push.dst_width) + uint(x)] =
      PyramidDownAt(source, push.src_width, push.src_height, x, y);
}

// The expand of the coarser result minus the coarser layers of the pair at @p t: the two samples
// and the result are read at the same texels, so one filter gives the sum of the three expands.
static float ExpandResultMinusLayers(CollapsePushConstants push, int pair, float t, int x, int y) {
  float*     result = FloatAt(push.coarse_result);
  float*     layers = FloatAt(push.coarse_layers);
  const uint texels = uint(push.coarse_width) * uint(push.coarse_height);
  const uint lo     = uint(pair) * texels;
  const uint hi     = lo + texels;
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
      sum += 4.0f * PyramidWeight(kx) * PyramidWeight(ky) * (result[index] - (a + (b - a) * t));
    }
  }
  return sum;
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
  const int   pair     = SamplePair(push.samples, push.sample_count, value);
  const float gamma_lo = SampleGamma(push.samples, pair);
  const float gamma_hi = SampleGamma(push.samples, pair + 1);
  const float t =
      min(max((value - gamma_lo) / max(gamma_hi - gamma_lo, 1.0e-6f), 0.0f), 1.0f);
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
    result += ExpandResultMinusLayers(push, pair, t, x, y);
  }
  FloatAt(push.output)[index] = result;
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
  const float  reference_l =
      Bilinear(push.reference, push.adjusted_width, push.adjusted_height, ax, ay);
  const float adjusted_l =
      Bilinear(push.adjusted, push.adjusted_width, push.adjusted_height, ax, ay);
  const uint   index            = uint(y) * uint(push.width) + uint(x);
  const float4 pixel            = Float4At(push.working)[index];
  const float  source_l         = LogIntensity(pixel);
  const float  source_intensity = max(CeAcesccDecode(source_l), 1.0e-5f);
  const float  target_intensity = CeAcesccDecode(source_l + adjusted_l - reference_l);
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
  float4 tone = float4(CeAcesccEncode(r), CeAcesccEncode(g), CeAcesccEncode(b), pixel.w);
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
