//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The kernel group film_print (plan #1036, phase VK13): the kernels of opencl/shader/film_print.cl
// that a print and a colour reversal film on the light table dispatch (steps FP1 to FP6 of the
// Film Print DRT Plan), with the same arithmetic in the same order, except in the blur passes. The
// names, the bindings, and the push constant layouts are in
// include/vulkan/vulkan_film_print_kernels.hpp. Phase VK14 adds film_print_display_grain (FP6 with
// the grain of the negative, film_grain.slangh) and the Negative Scan branch of FP1; the Negative
// Scan kernels of FP6 are the group film_print_scan.
//
// A thread of a blur pass computes ALCEDO_VK_FP_SLIDE outputs along the line of the pass from one
// window of texels (FilmBlurSlide), and adds the taps from one end of the kernel to the other. With
// one output per thread, a pass read each texel once for each tap: on an Apple M4 and an Intel Iris
// Xe, which the bytes of a pass limit, the blur passes then took most of the time of the film
// print (issue 1639).
//
// The images between the steps are row-major arrays of 8-byte texels (three values of 21 bits
// each: FilmLoad and FilmStore) in the transient arena of the render (a device address). The
// canonical Halation and flare results are RGBA32F storage images. The scene and the display output are a cached RGBA32F storage image or a
// scene-work member (an RGBA32F row-major buffer): a kernel reads or writes the buffer when its
// address is not 0, else the image of its binding. An image read clamps to the edge (the OpenCL
// sampler CLK_ADDRESS_CLAMP_TO_EDGE with nearest filter).
//
// The fixed values (FilmKernelParams, FilmBlurKernel, FilmNarrowKernel) are read by device address
// and word position (vulkan_film_print_layout.h).

#include "edit/runtime/aces_reference_gamut_compression.h"
#include "color/color_encoding_math.h"
#include "edit/runtime/vulkan/shader/film_grain.slangh"
#include "edit/runtime/vulkan/shader/film_print.slangh"

[[vk::binding(0, 0)]] [vk::image_format("rgba32f")] RWTexture2D<float4> scene_image;
[[vk::binding(1, 0)]] [vk::image_format("rgba32f")] RWTexture2D<float4> destination_image;
[[vk::binding(2, 0)]] [vk::image_format("rgba32f")] RWTexture2D<float4> canvas_image;
[[vk::binding(3, 0)]] [vk::image_format("rgba32f")] RWTexture2D<float4> result_image;

// ---- Push constants (scalar layout; the C++ structs of vulkan_film_print_kernels.hpp) ----------

struct ExposurePush {  // 48 bytes
  uint64_t source;     // float4 row-major, or 0: scene_image
  uint64_t q;
  uint64_t values;
  uint64_t params;
  uint     width;
  uint     height;
  uint     source_acescc;  // 1: the source is ACEScc AP1 (the DiffusionFilter pass did not run)
  uint     reserved;
};

struct FirstAmountsPush {  // 48 bytes
  uint64_t q;
  uint64_t a;
  uint64_t values;
  uint64_t params;
  uint     width;
  uint     height;
  int      inhibitor_blur;
  int      reserved;
};

struct HalationPush {  // 96 bytes: film_print_halation_first_amounts, _reduced_first_amounts
  uint64_t q;
  uint64_t a;  // the amounts, or the reduced amounts
  uint64_t values;
  uint64_t params;
  float    render_to_canvas[6];
  float    strength_r;
  float    strength_g;
  float    strength_b;
  int      canvas_width;
  int      canvas_height;
  int      width;
  int      height;
  int      columns;
  int      rows;
  int      flag;  // inhibitor_blur, or has_canvas
};

struct StepPush {  // 56 bytes: film_print_step_half_size, _step_to_reduced
  uint64_t log_q;
  uint64_t output;  // the amounts, or the reduced step
  uint64_t inhibitor;
  uint64_t values;
  uint64_t params;
  int      width;
  int      height;
  int      columns;
  int      rows;
};

struct StepVerticalPush {  // 56 bytes
  uint64_t middle;
  uint64_t log_q;
  uint64_t amounts;
  uint64_t blur;
  uint64_t values;
  uint64_t params;
  int      width;
  int      height;
};

struct BlurPush {  // 40 bytes: the three blur kernels
  uint64_t source;
  uint64_t destination;  // 0 for film_print_blur_vertical_to_image (result_image)
  uint64_t blur;
  int      width;
  int      height;
  float    weight;
  int      accumulate;
};

struct SpreadVerticalPush {  // 56 bytes
  uint64_t middle;
  uint64_t exposure;
  uint64_t destination;
  uint64_t wide;
  uint64_t narrow;
  int      width;
  int      height;
  float    wide_weight;
  float    narrow_weight;
};

struct ReducePush {  // 32 bytes: film_print_box_reduce, _amounts_reduce
  uint64_t source;
  uint64_t destination;
  int      src_width;
  int      src_height;
  int      columns;
  int      rows;
};

struct CanvasReducePush {  // 80 bytes
  uint64_t source;
  uint64_t destination;
  uint64_t print;
  uint64_t params;
  float    canvas_to_render[6];
  int      width;
  int      height;
  int      dst_width;
  int      dst_height;
  int      samples;
  int      mode;
};

struct DisplayPush {  // 112 bytes
  uint64_t amounts;
  uint64_t scene;        // float4 row-major, or 0: scene_image (for alpha)
  uint64_t destination;  // float4 row-major, or 0: destination_image
  uint64_t print;
  uint64_t params;
  uint64_t soft;  // 0: no blurred amounts
  float    render_to_flare[6];
  float    flare_strength;
  int      width;
  int      height;
  int      has_flare;  // canvas_image holds the flare canvas
  int      flare_width;
  int      flare_height;
  int      soft_columns;
  int      soft_rows;
  int      soft_half_size;
};

struct DisplayGrainPush {  // 120 bytes: film_print_display_grain
  DisplayPush display;
  uint64_t    grain;  // FilmGrainFieldParams, then FilmGrainNegativeParams
};

// ---- Helpers of film_print.cl ------------------------------------------------------------------

static float4* Float4At(uint64_t address) { return (float4*)address; }

static float2 FilmTransform(float m0, float m1, float m2, float m3, float m4, float m5, float x,
                            float y) {
  return float2(m0 * x + m1 * y + m2, m3 * x + m4 * y + m5);
}

// The boundary rule 'reflect' of scipy.ndimage: (d c b a | a b c d | d c b a). The remainder of a
// negative position is taken on the unsigned distance (the OpSRem rule of phase VK4).
static int FilmReflect(int position, int size) {
  if (position >= 0 && position < size) return position;
  const int period = 2 * size;
  int       wrapped;
  if (position < 0) {
    wrapped = period - 1 - int(uint(-position - 1) % uint(period));
  } else {
    wrapped = int(uint(position) % uint(period));
  }
  return wrapped < size ? wrapped : period - 1 - wrapped;
}

static float4 CanvasAt(int x, int y, int width, int height) {
  return canvas_image[uint2(uint(clamp(x, 0, width - 1)), uint(clamp(y, 0, height - 1)))];
}

// The bilinear read of the lab, where texel `i` covers [i, i + 1).
static float3 FilmReadBilinear(uint64_t image, int width, int height, float px, float py) {
  const float  x  = min(max(px - 0.5f, 0.0f), float(width - 1));
  const float  y  = min(max(py - 0.5f, 0.0f), float(height - 1));
  const int    x0 = int(x);
  const int    y0 = int(y);
  const int    x1 = min(x0 + 1, width - 1);
  const int    y1 = min(y0 + 1, height - 1);
  const float  fx = x - float(x0);
  const float  fy = y - float(y0);
  const float  gx = 1.0f - fx;
  const float  gy = 1.0f - fy;
  const float3 a  = FilmLoad(image, uint(y0 * width + x0));
  const float3 b  = FilmLoad(image, uint(y0 * width + x1));
  const float3 c  = FilmLoad(image, uint(y1 * width + x0));
  const float3 d  = FilmLoad(image, uint(y1 * width + x1));
  return float3(gy * (gx * a.x + fx * b.x) + fy * (gx * c.x + fx * d.x),
                gy * (gx * a.y + fx * b.y) + fy * (gx * c.y + fx * d.y),
                gy * (gx * a.z + fx * b.z) + fy * (gx * c.z + fx * d.z));
}

// The same read of the canonical result in canvas_image.
static float3 FilmReadBilinearCanvas(int width, int height, float px, float py) {
  const float  x  = min(max(px - 0.5f, 0.0f), float(width - 1));
  const float  y  = min(max(py - 0.5f, 0.0f), float(height - 1));
  const int    x0 = int(x);
  const int    y0 = int(y);
  const int    x1 = min(x0 + 1, width - 1);
  const int    y1 = min(y0 + 1, height - 1);
  const float  fx = x - float(x0);
  const float  fy = y - float(y0);
  const float  gx = 1.0f - fx;
  const float  gy = 1.0f - fy;
  const float4 a  = CanvasAt(x0, y0, width, height);
  const float4 b  = CanvasAt(x1, y0, width, height);
  const float4 c  = CanvasAt(x0, y1, width, height);
  const float4 d  = CanvasAt(x1, y1, width, height);
  return float3(gy * (gx * a.x + fx * b.x) + fy * (gx * c.x + fx * d.x),
                gy * (gx * a.y + fx * b.y) + fy * (gx * c.y + fx * d.y),
                gy * (gx * a.z + fx * b.z) + fy * (gx * c.z + fx * d.z));
}

// The first source pixel of cell `index`, for cells that cover the image exactly.
static int FilmBoxCellStart(int index, int size, int count) {
  return int((uint64_t(index) * uint64_t(size) + uint64_t(count) - 1u) / uint64_t(count));
}

// The first source pixel of cell `index` of a half-size image with `count` cells.
static int FilmHalfCellStart(int index, int size, int count) {
  return index == count ? size : 2 * index;
}

static float3 FilmStepWithHalfSizeInhibitor(float3 log_q, int x, int y, uint64_t inhibitor,
                                            int columns, int rows, uint64_t values,
                                            uint64_t params) {
  const float3 i = FilmReadBilinear(inhibitor, columns, rows, (float(x) + 0.5f) * 0.5f,
                                    (float(y) + 0.5f) * 0.5f);
  return FilmStep(params, values, ALCEDO_VK_FP_INHIBITION_IMAGE_K, log_q, i);
}

static float3 FilmMixHalation(float3 value, float3 blurred, float3 strength) {
  return float3((1.0f - strength.x) * value.x + strength.x * blurred.x,
                (1.0f - strength.y) * value.y + strength.y * blurred.y,
                (1.0f - strength.z) * value.z + strength.z * blurred.z);
}

// FP4 at one pixel (FilmFirstStage of film_print.cl).
static void FilmFirstStage(float3 value, uint64_t q, uint64_t a, uint index, int inhibitor_blur,
                           uint64_t values, uint64_t params) {
  if (inhibitor_blur != 0) {
    const FilmFirstStageResult first = FilmFirstAmountsWithPointPart(params, values, value);
    FilmStore(q, index, first.log_q);
    FilmStore(a, index, first.amounts);
  } else {
    FilmStore(a, index, FilmPointAmounts(params, values, value));
  }
}

// The tap sums of ALCEDO_VK_FP_SLIDE outputs of one blur pass.
struct FilmSlideSums {
  float3 v[ALCEDO_VK_FP_SLIDE];
};

// Position p of the line whose position 0 is texel `base` of `image` and whose next position is
// `step` texels on. An interior line keeps p inside by `min`, another line by rule 'reflect'.
static float3 FilmLineLoad(uint64_t image, uint base, int step, int size, int p, bool interior) {
  const int q = interior ? min(p, size - 1) : FilmReflect(p, size);
  return FilmLoad(image, base + uint(q * step));
}

// The tap sums of the outputs at positions p0 to p0 + ALCEDO_VK_FP_SLIDE - 1 of one line. At tap t
// the window holds the positions p0 + k + t, and it moves one position per tap, so one thread
// reads each texel of its reach once for its ALCEDO_VK_FP_SLIDE outputs.
static FilmSlideSums FilmBlurSlideOf(uint64_t image, uint base, int step, int size, int p0,
                                     uint64_t taps, bool interior) {
  const int     radius = int(FilmU(taps, ALCEDO_VK_FP_BLUR_RADIUS));
  const uint    w      = ALCEDO_VK_FP_BLUR_WEIGHTS;
  const uint    n      = ALCEDO_VK_FP_BLUR_TAPS;
  FilmSlideSums sums;
  float3        window[ALCEDO_VK_FP_SLIDE];
  [ForceUnroll]
  for (int k = 0; k < ALCEDO_VK_FP_SLIDE; ++k) {
    sums.v[k] = float3(0.0f, 0.0f, 0.0f);
    window[k] = FilmLineLoad(image, base, step, size, p0 - radius + k, interior);
  }
  for (int t = -radius; t <= radius; ++t) {
    const uint   tap    = uint(t < 0 ? -t : t);
    const float3 weight = float3(FilmF(taps, w + tap), FilmF(taps, w + n + tap),
                                 FilmF(taps, w + 2u * n + tap));
    [ForceUnroll]
    for (int k = 0; k < ALCEDO_VK_FP_SLIDE; ++k) {
      sums.v[k] += weight * window[k];
    }
    [ForceUnroll]
    for (int k = 0; k + 1 < ALCEDO_VK_FP_SLIDE; ++k) {
      window[k] = window[k + 1];
    }
    window[ALCEDO_VK_FP_SLIDE - 1] =
        FilmLineLoad(image, base, step, size, p0 + t + ALCEDO_VK_FP_SLIDE, interior);
  }
  return sums;
}

// A block that the reach of the blur keeps inside the line has no reflect: its one read past that
// reach has no output and stays inside the line by `min`.
static FilmSlideSums FilmBlurSlide(uint64_t image, uint base, int step, int size, int p0,
                                   uint64_t taps) {
  const int radius = int(FilmU(taps, ALCEDO_VK_FP_BLUR_RADIUS));
  if (p0 - radius >= 0 && p0 + ALCEDO_VK_FP_SLIDE + radius <= size) {
    return FilmBlurSlideOf(image, base, step, size, p0, taps, true);
  }
  return FilmBlurSlideOf(image, base, step, size, p0, taps, false);
}

// The vertical pass of column x at rows y0 to y0 + ALCEDO_VK_FP_SLIDE - 1.
static FilmSlideSums FilmBlurDown(uint64_t src, int x, int y0, int width, int height,
                                  uint64_t taps) {
  return FilmBlurSlide(src, uint(x), width, height, y0, taps);
}

// ---- FP1 ---------------------------------------------------------------------------------------

// Linear AP1 to the exposure, after the entry reference gamut compression (lab rule
// 'entry_reference_gamut_compression'), except on Negative Scan, whose display transform has its
// own entry compression.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_exposure(uint3 id: SV_DispatchThreadID, uniform ExposurePush push) {
  if (id.x >= push.width || id.y >= push.height) return;
  const uint   index  = id.y * push.width + id.x;
  float4       source = push.source != 0u ? Float4At(push.source)[index] : scene_image[id.xy];
  if (push.source_acescc != 0u) {
    // The decode of the DiffusionFilter pass with strength 0 (diffusion_filter_decode_scene_rgba32f).
    source = float4(CeAcesccDecode(source.x), CeAcesccDecode(source.y), CeAcesccDecode(source.z),
                    source.w);
  }
  if (FilmU(push.params, ALCEDO_VK_FP_SCAN) != 0u) {
    FilmStore(push.q, index, FilmLayerExposure(push.params, push.values, source.x, source.y,
                                               source.z));
    return;
  }
  const AcesRgcRgb compressed = AcesReferenceGamutCompress(source.x, source.y, source.z);
  FilmStore(push.q, index,
            FilmLayerExposure(push.params, push.values, compressed.r, compressed.g, compressed.b));
}

// ---- FP3, FP4, FP5 -----------------------------------------------------------------------------

[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_first_amounts(uint3 id: SV_DispatchThreadID, uniform FirstAmountsPush push) {
  if (id.x >= push.width || id.y >= push.height) return;
  const uint index = id.y * push.width + id.x;
  FilmFirstStage(FilmLoad(push.q, index), push.q, push.a, index, push.inhibitor_blur, push.values,
                 push.params);
}

// FP3 and FP4 in one dispatch.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_halation_first_amounts(uint3 id: SV_DispatchThreadID, uniform HalationPush push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.width || y >= push.height) return;
  const uint   index    = uint(y * push.width + x);
  const float2 position = FilmTransform(push.render_to_canvas[0], push.render_to_canvas[1],
                                        push.render_to_canvas[2], push.render_to_canvas[3],
                                        push.render_to_canvas[4], push.render_to_canvas[5],
                                        float(x) + 0.5f, float(y) + 0.5f);
  const float3 blurred =
      FilmReadBilinearCanvas(push.canvas_width, push.canvas_height, position.x, position.y);
  const float3 mix = FilmMixHalation(FilmLoad(push.q, index), blurred,
                                     float3(push.strength_r, push.strength_g, push.strength_b));
  FilmFirstStage(mix, push.q, push.a, index, push.flag, push.values, push.params);
}

// FP4 for a half-size inhibitor, with FP3 when `flag` (has_canvas) is not 0: the box mean of the
// first amounts per cell.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_reduced_first_amounts(uint3 id: SV_DispatchThreadID, uniform HalationPush push) {
  const int j = int(id.x);
  const int i = int(id.y);
  if (i >= push.rows || j >= push.columns) return;
  const int    y0       = FilmHalfCellStart(i, push.height, push.rows);
  const int    y1       = FilmHalfCellStart(i + 1, push.height, push.rows);
  const int    x0       = FilmHalfCellStart(j, push.width, push.columns);
  const int    x1       = FilmHalfCellStart(j + 1, push.width, push.columns);
  const float3 strength = float3(push.strength_r, push.strength_g, push.strength_b);
  float        r        = 0.0f;
  float        g        = 0.0f;
  float        b        = 0.0f;
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      const uint index = uint(y * push.width + x);
      float3     value = FilmLoad(push.q, index);
      if (push.flag != 0) {
        const float2 position = FilmTransform(push.render_to_canvas[0], push.render_to_canvas[1],
                                              push.render_to_canvas[2], push.render_to_canvas[3],
                                              push.render_to_canvas[4], push.render_to_canvas[5],
                                              float(x) + 0.5f, float(y) + 0.5f);
        value = FilmMixHalation(value,
                                FilmReadBilinearCanvas(push.canvas_width, push.canvas_height,
                                                       position.x, position.y),
                                strength);
      }
      const FilmFirstStageResult first =
          FilmFirstAmountsWithPointPart(push.params, push.values, value);
      FilmStore(push.q, index, first.log_q);
      r += first.amounts.x;
      g += first.amounts.y;
      b += first.amounts.z;
    }
  }
  const float scale = 1.0f / float((y1 - y0) * (x1 - x0));
  FilmStore(push.a, uint(i * push.columns + j), float3(r * scale, g * scale, b * scale));
}

// The last step with a half-size inhibitor.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_step_half_size(uint3 id: SV_DispatchThreadID, uniform StepPush push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.width || y >= push.height) return;
  const uint index = uint(y * push.width + x);
  FilmStore(push.output, index,
            FilmStepWithHalfSizeInhibitor(FilmLoad(push.log_q, index), x, y, push.inhibitor,
                                          push.columns, push.rows, push.values, push.params));
}

// A step with a half-size inhibitor before the last step: the box mean of the step per cell.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_step_to_reduced(uint3 id: SV_DispatchThreadID, uniform StepPush push) {
  const int j = int(id.x);
  const int i = int(id.y);
  if (i >= push.rows || j >= push.columns) return;
  const int y0 = FilmHalfCellStart(i, push.height, push.rows);
  const int y1 = FilmHalfCellStart(i + 1, push.height, push.rows);
  const int x0 = FilmHalfCellStart(j, push.width, push.columns);
  const int x1 = FilmHalfCellStart(j + 1, push.width, push.columns);
  float     r  = 0.0f;
  float     g  = 0.0f;
  float     b  = 0.0f;
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      const float3 a = FilmStepWithHalfSizeInhibitor(
          FilmLoad(push.log_q, uint(y * push.width + x)), x, y, push.inhibitor, push.columns,
          push.rows, push.values, push.params);
      r += a.x;
      g += a.y;
      b += a.z;
    }
  }
  const float scale = 1.0f / float((y1 - y0) * (x1 - x0));
  FilmStore(push.output, uint(i * push.columns + j), float3(r * scale, g * scale, b * scale));
}

// FP4 and FP5 in one dispatch at full size: the vertical pass of the inhibitor blur, then one
// step. `middle` holds the horizontal pass.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_step_vertical(uint3 id: SV_DispatchThreadID, uniform StepVerticalPush push) {
  const int x  = int(id.x);
  const int y0 = int(id.y) * ALCEDO_VK_FP_SLIDE;
  if (x >= push.width || y0 >= push.height) return;
  const FilmSlideSums sums = FilmBlurDown(push.middle, x, y0, push.width, push.height, push.blur);
  [ForceUnroll]
  for (int k = 0; k < ALCEDO_VK_FP_SLIDE; ++k) {
    if (y0 + k < push.height) {
      const uint index = uint((y0 + k) * push.width + x);
      FilmStore(push.amounts, index,
                FilmStep(push.params, push.values, ALCEDO_VK_FP_INHIBITION_IMAGE_K,
                         FilmLoad(push.log_q, index), sums.v[k]));
    }
  }
}

// ---- Blurs and reductions ----------------------------------------------------------------------

[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_blur_horizontal(uint3 id: SV_DispatchThreadID, uniform BlurPush push) {
  const int x0 = int(id.x) * ALCEDO_VK_FP_SLIDE;
  const int y  = int(id.y);
  if (x0 >= push.width || y >= push.height) return;
  const uint          row  = uint(y * push.width);
  const FilmSlideSums sums = FilmBlurSlide(push.source, row, 1, push.width, x0, push.blur);
  [ForceUnroll]
  for (int k = 0; k < ALCEDO_VK_FP_SLIDE; ++k) {
    if (x0 + k < push.width) FilmStore(push.destination, row + uint(x0 + k), sums.v[k]);
  }
}

// `dst = weight * blur`, or with `accumulate`, `dst += weight * blur`. The first form does not
// read the output (a new transient allocation can hold NaN).
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_blur_vertical(uint3 id: SV_DispatchThreadID, uniform BlurPush push) {
  const int x  = int(id.x);
  const int y0 = int(id.y) * ALCEDO_VK_FP_SLIDE;
  if (x >= push.width || y0 >= push.height) return;
  const FilmSlideSums sums = FilmBlurDown(push.source, x, y0, push.width, push.height, push.blur);
  [ForceUnroll]
  for (int k = 0; k < ALCEDO_VK_FP_SLIDE; ++k) {
    if (y0 + k < push.height) {
      const uint index = uint((y0 + k) * push.width + x);
      if (push.accumulate != 0) {
        FilmStore(push.destination, index,
                  FilmLoad(push.destination, index) + push.weight * sums.v[k]);
      } else {
        FilmStore(push.destination, index, push.weight * sums.v[k]);
      }
    }
  }
}

// The last pass of a canonical result into result_image, with opaque alpha.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_blur_vertical_to_image(uint3 id: SV_DispatchThreadID, uniform BlurPush push) {
  const int x  = int(id.x);
  const int y0 = int(id.y) * ALCEDO_VK_FP_SLIDE;
  if (x >= push.width || y0 >= push.height) return;
  const FilmSlideSums sums = FilmBlurDown(push.source, x, y0, push.width, push.height, push.blur);
  [ForceUnroll]
  for (int k = 0; k < ALCEDO_VK_FP_SLIDE; ++k) {
    if (y0 + k < push.height) {
      result_image[uint2(id.x, uint(y0 + k))] = float4(sums.v[k], 1.0f);
    }
  }
}

// FP2 in one vertical dispatch: `dst = wide_weight * wide + narrow_weight * narrow`.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_spread_vertical(uint3 id: SV_DispatchThreadID, uniform SpreadVerticalPush push) {
  const int x  = int(id.x);
  const int y0 = int(id.y) * ALCEDO_VK_FP_SLIDE;
  if (x >= push.width || y0 >= push.height) return;
  const FilmSlideSums wide = FilmBlurDown(push.middle, x, y0, push.width, push.height, push.wide);
  const uint          nx      = ALCEDO_VK_FP_NARROW_X;
  const uint          ny      = ALCEDO_VK_FP_NARROW_Y;
  const uint          n       = ALCEDO_VK_FP_NARROW_TAPS;
  const int           nradius = int(FilmU(push.narrow, ALCEDO_VK_FP_NARROW_RADIUS));
  [ForceUnroll]
  for (int k = 0; k < ALCEDO_VK_FP_SLIDE; ++k) {
    const int y = y0 + k;
    if (y < push.height) {
      float3 narrow = float3(0.0f, 0.0f, 0.0f);
      for (int dy = -nradius; dy <= nradius; ++dy) {
        const uint   row = uint(FilmReflect(y + dy, push.height) * push.width);
        const uint   ay  = uint(dy < 0 ? -dy : dy);
        const float3 wy  = float3(FilmF(push.narrow, ny + ay), FilmF(push.narrow, ny + n + ay),
                                  FilmF(push.narrow, ny + 2u * n + ay));
        for (int dx = -nradius; dx <= nradius; ++dx) {
          const uint   ax = uint(dx < 0 ? -dx : dx);
          const float3 wx = float3(FilmF(push.narrow, nx + ax), FilmF(push.narrow, nx + n + ax),
                                   FilmF(push.narrow, nx + 2u * n + ax));
          narrow += wy * wx *
                    FilmLoad(push.exposure, row + uint(FilmReflect(x + dx, push.width)));
        }
      }
      FilmStore(push.destination, uint(y * push.width + x),
                push.wide_weight * wide.v[k] + push.narrow_weight * narrow);
    }
  }
}

// Box mean with cells that cover the image exactly.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_box_reduce(uint3 id: SV_DispatchThreadID, uniform ReducePush push) {
  const int j = int(id.x);
  const int i = int(id.y);
  if (i >= push.rows || j >= push.columns) return;
  const int y0 = FilmBoxCellStart(i, push.src_height, push.rows);
  const int y1 = FilmBoxCellStart(i + 1, push.src_height, push.rows);
  const int x0 = FilmBoxCellStart(j, push.src_width, push.columns);
  const int x1 = FilmBoxCellStart(j + 1, push.src_width, push.columns);
  float     r  = 0.0f;
  float     g  = 0.0f;
  float     b  = 0.0f;
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      const float3 value = FilmLoad(push.source, uint(y * push.src_width + x));
      r += value.x;
      g += value.y;
      b += value.z;
    }
  }
  const float scale = 1.0f / float((y1 - y0) * (x1 - x0));
  FilmStore(push.destination, uint(i * push.columns + j), float3(r * scale, g * scale, b * scale));
}

// Rule 'negative_show_grade': the box mean of the amounts on the half-size image.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_amounts_reduce(uint3 id: SV_DispatchThreadID, uniform ReducePush push) {
  const int j = int(id.x);
  const int i = int(id.y);
  if (i >= push.rows || j >= push.columns) return;
  const int y0 = FilmHalfCellStart(i, push.src_height, push.rows);
  const int y1 = FilmHalfCellStart(i + 1, push.src_height, push.rows);
  const int x0 = FilmHalfCellStart(j, push.src_width, push.columns);
  const int x1 = FilmHalfCellStart(j + 1, push.src_width, push.columns);
  float     r  = 0.0f;
  float     g  = 0.0f;
  float     b  = 0.0f;
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      const float3 value = FilmLoad(push.source, uint(y * push.src_width + x));
      r += value.x;
      g += value.y;
      b += value.z;
    }
  }
  const float scale = 1.0f / float((y1 - y0) * (x1 - x0));
  FilmStore(push.destination, uint(i * push.columns + j), float3(r * scale, g * scale, b * scale));
}

// Canvas from the render: the mean of samples x samples render pixels in the footprint of one
// texel, of the value that `mode` selects (ALCEDO_VK_FP_CANVAS_*).
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_canvas_reduce(uint3 id: SV_DispatchThreadID, uniform CanvasReducePush push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.dst_width || y >= push.dst_height) return;
  const float step = 1.0f / float(push.samples);
  float       r    = 0.0f;
  float       g    = 0.0f;
  float       b    = 0.0f;
  for (int j = 0; j < push.samples; ++j) {
    const float cy = float(y) + (float(j) + 0.5f) * step;
    for (int i = 0; i < push.samples; ++i) {
      const float  cx     = float(x) + (float(i) + 0.5f) * step;
      const float2 render = FilmTransform(push.canvas_to_render[0], push.canvas_to_render[1],
                                          push.canvas_to_render[2], push.canvas_to_render[3],
                                          push.canvas_to_render[4], push.canvas_to_render[5], cx,
                                          cy);
      const int    sx     = min(max(int(floor(render.x)), 0), push.width - 1);
      const int    sy     = min(max(int(floor(render.y)), 0), push.height - 1);
      const float3 value  = FilmLoad(push.source, uint(sy * push.width + sx));
      if (push.mode == ALCEDO_VK_FP_CANVAS_TRANSMITTANCE) {
        r += FilmTransmittance(value.x);
        g += FilmTransmittance(value.y);
        b += FilmTransmittance(value.z);
      } else if (push.mode == ALCEDO_VK_FP_CANVAS_DISPLAY_LIGHT) {
        const float3 light = FilmPrintDisplay(push.params, push.print, value);
        r += light.x;
        g += light.y;
        b += light.z;
      } else {
        r += value.x;
        g += value.y;
        b += value.z;
      }
    }
  }
  const float scale = step * step;
  FilmStore(push.destination, uint(y * push.dst_width + x),
            float3(r * scale, g * scale, b * scale));
}

// ---- FP6 ---------------------------------------------------------------------------------------

// FP6 of a print: the Enlarger flare in density, the negative grade, the print table, the display
// compression, and the cinema look (FilmPrintFinishedLinear of film_print.cl).
static float3 FilmPrintFinishedLinear(DisplayPush push, float3 record, int x, int y, uint index) {
  const uint64_t params      = push.params;
  const bool     grade       = FilmU(params, ALCEDO_VK_FP_NEGATIVE_GRADE) != 0u;
  float3         soft_record = record;
  if (grade && push.soft != 0u) {
    soft_record = push.soft_half_size != 0
                      ? FilmReadBilinear(push.soft, push.soft_columns, push.soft_rows,
                                         (float(x) + 0.5f) * 0.5f, (float(y) + 0.5f) * 0.5f)
                      : FilmLoad(push.soft, index);
  }
  if (push.has_flare != 0) {
    const float2 position = FilmTransform(push.render_to_flare[0], push.render_to_flare[1],
                                          push.render_to_flare[2], push.render_to_flare[3],
                                          push.render_to_flare[4], push.render_to_flare[5],
                                          float(x) + 0.5f, float(y) + 0.5f);
    record = FilmFlareAmounts(
        record,
        FilmReadBilinearCanvas(push.flare_width, push.flare_height, position.x, position.y),
        push.flare_strength);
  }
  if (grade) {
    if (push.soft == 0u) soft_record = record;
    record = FilmNegativeGrade(params, record, soft_record);
  }
  const float3 finished = FilmFinishDisplay(params, FilmPrintDisplay(params, push.print, record));
  return FilmU(params, ALCEDO_VK_FP_CINEMA_LOOK) != 0u ? FilmCinemaLook(finished) : finished;
}

// FP6, fused, at pixel (@p x, @p y) with the record @p record of the negative: the print form,
// or on a light table the light table form with the loupe flare (FilmPrintDisplayPixel of
// film_print.cl). Alpha comes from the scene.
static void FilmPrintDisplayPixel(DisplayPush push, float3 record, int x, int y) {
  const uint     index  = uint(y * push.width + x);
  const uint64_t params = push.params;
  float3         linear;
  if (FilmU(params, ALCEDO_VK_FP_LIGHT_TABLE) != 0u) {
    // Lab rules 'light_table_view', 'loupe_flare', and 'dark_surround_on_display'.
    float3 light = FilmPrintDisplay(params, push.print, record);
    if (push.has_flare != 0) {
      const float2 position = FilmTransform(push.render_to_flare[0], push.render_to_flare[1],
                                            push.render_to_flare[2], push.render_to_flare[3],
                                            push.render_to_flare[4], push.render_to_flare[5],
                                            float(x) + 0.5f, float(y) + 0.5f);
      light = FilmLoupeFlare(
          light,
          FilmReadBilinearCanvas(push.flare_width, push.flare_height, position.x, position.y),
          push.flare_strength);
    }
    linear = FilmFinishDisplay(params, FilmDisplaySurround(params, light));
  } else {
    linear = FilmPrintFinishedLinear(push, record, x, y, index);
  }
  const uint2  texel = uint2(uint(x), uint(y));
  const float  alpha = push.scene != 0u ? Float4At(push.scene)[index].w : scene_image[texel].w;
  const int    tf     = int(FilmU(params, ALCEDO_VK_FP_DISPLAY_ENCODING));
  const float4 output = float4(CeDisplayEncodeChannel(tf, linear.x, 1.0f),
                               CeDisplayEncodeChannel(tf, linear.y, 1.0f),
                               CeDisplayEncodeChannel(tf, linear.z, 1.0f), alpha);
  if (push.destination != 0u) {
    Float4At(push.destination)[index] = output;
  } else {
    destination_image[texel] = output;
  }
}

[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_display(uint3 id: SV_DispatchThreadID, uniform DisplayPush push) {
  const int x = int(id.x);
  const int y = int(id.y);
  if (x >= push.width || y >= push.height) return;
  FilmPrintDisplayPixel(push, FilmLoad(push.amounts, uint(y * push.width + x)), x, y);
}

// FP6 of the print and the light table with the grain of the negative (film_print_display_grain
// of film_print.cl, phase G6 of the film grain plan), in the steps of film_grain.slangh. Each
// 16 x 16 workgroup covers a tile of 16 x 32 pixels, and each lane applies the grain to the pixels
// of rows r and r + 16 of its column. The grain goes into the record of each pixel before the flare
// amounts, the negative grade, and the table read, so the amounts with grain are never written.
[shader("compute")]
[numthreads(16, 16, 1)]
void film_print_display_grain(uint3 group: SV_GroupID, uint3 local: SV_GroupThreadID,
                              uniform DisplayGrainPush push) {
  const int lane = int(local.y) * ALCEDO_VK_FG_TILE + int(local.x);
  GrainCopyWords(push.grain, ALCEDO_VK_FG_FIELD_WORDS + ALCEDO_VK_FG_NEGATIVE_WORDS, lane);
  const int halo = GrainHalo();
  GrainTileAcross(halo, ALCEDO_VK_FG_NEGATIVE_TILE_ROWS, int(group.x), int(group.y), lane);

  const int x = int(group.x) * ALCEDO_VK_FG_TILE + int(local.x);
  if (x >= push.display.width) return;
  for (int half_index = 0; half_index < ALCEDO_VK_FG_NEGATIVE_TILE_ROWS / ALCEDO_VK_FG_TILE;
       ++half_index) {
    const int tile_row = int(local.y) + half_index * ALCEDO_VK_FG_TILE;
    const int y        = int(group.y) * ALCEDO_VK_FG_NEGATIVE_TILE_ROWS + tile_row;
    if (y >= push.display.height) return;
    const float3 grain =
        GrainTileGrain(halo, ALCEDO_VK_FG_NEGATIVE_TILE_ROWS, tile_row, int(local.x));
    const float3 record = GrainNegativeRecord(
        FilmLoad(push.display.amounts, uint(y * push.display.width + x)), grain);
    FilmPrintDisplayPixel(push.display, record, x, y);
  }
}
