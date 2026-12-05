#include "texture_shadow_comparator_tests.h"

#include <pbkit/pbkit.h>

#include <utility>

#include "debug_output.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "shaders/perspective_vertex_shader_no_lighting.h"
#include "test_host.h"
#include "xbox-swizzle/swizzle.h"
#include "xbox_math_matrix.h"
#include "xbox_math_util.h"

// Uncomment to save the depth texture as an additional artifact.
// #define DEBUG_DUMP_DEPTH_TEXTURE

#define SET_MASK(mask, val) (((val) << (__builtin_ffs(mask) - 1)) & (mask))

// NV097_SET_CONTEXT_DMA_ZETA is set to channel 10 by default.
const uint32_t kDefaultDMAZetaChannel = 10;

// Number of small box values to set in the depth texture.
static constexpr int kHorizontal = 15;
static constexpr int kVertical = 15;

// Keep in sync with the value used to set up the default XDK composite matrix.
static constexpr float kCameraZ = -7.0f;
static constexpr float kZNear = kCameraZ + 1.0f;
static constexpr float kZFar = kCameraZ + 200.0f;

// Used to determine the tests around the end and mid/quarter points in projection tests.
static constexpr float kEpsilon = 0.0125f;

// clang-format off
static const uint32_t kCompareFuncs[] = {
    NV097_SET_SHADOW_COMPARE_FUNC_NEVER,  NV097_SET_SHADOW_COMPARE_FUNC_GREATER, NV097_SET_SHADOW_COMPARE_FUNC_EQUAL,
    NV097_SET_SHADOW_COMPARE_FUNC_GEQUAL, NV097_SET_SHADOW_COMPARE_FUNC_LESS,    NV097_SET_SHADOW_COMPARE_FUNC_NOTEQUAL,
    NV097_SET_SHADOW_COMPARE_FUNC_LEQUAL, NV097_SET_SHADOW_COMPARE_FUNC_ALWAYS,
};
// clang-format on

struct BoxLayoutInfo {
  uint32_t box_width;
  uint32_t box_height;
  uint32_t spacing;
  uint32_t first_box_left;
  uint32_t top;
};

static std::string ShortDepthName(const TextureFormatInfo &format, uint32_t depth_format, bool float_depth) {
  switch (depth_format) {
    case NV097_SET_SURFACE_FORMAT_ZETA_Z16:
      return float_depth ? "16f" : "16";

    case NV097_SET_SURFACE_FORMAT_ZETA_Z24S8:
      return float_depth ? "24f" : "24";

    default:
      ASSERT(!"Unhandled depth format");
  }
  return "<<INVALID>>";
}

static std::string CompareFunctionName(uint32_t comp_func) {
  switch (comp_func) {
    case NV097_SET_SHADOW_COMPARE_FUNC_NEVER:
      return "N";

    case NV097_SET_SHADOW_COMPARE_FUNC_GREATER:
      return "GT";

    case NV097_SET_SHADOW_COMPARE_FUNC_EQUAL:
      return "EQ";

    case NV097_SET_SHADOW_COMPARE_FUNC_GEQUAL:
      return "GE";

    case NV097_SET_SHADOW_COMPARE_FUNC_LESS:
      return "LT";

    case NV097_SET_SHADOW_COMPARE_FUNC_NOTEQUAL:
      return "NE";

    case NV097_SET_SHADOW_COMPARE_FUNC_LEQUAL:
      return "LE";

    case NV097_SET_SHADOW_COMPARE_FUNC_ALWAYS:
      return "A";

    default:
      ASSERT(!"Invalid compare function");
  }

  return "<<INVALID>>";
}

static std::string ShortModeName(TestHost::ShaderStageProgram mode) {
  switch (mode) {
    case TestHost::STAGE_3D_PROJECTIVE:
      return "3";
    case TestHost::STAGE_2D_PROJECTIVE:
      return "2";
    default:
      ASSERT(!"Unimplemented texture projection mode.");
      return "";
  }
}

static std::string MakeRawValueTestName(const TextureFormatInfo &format, TestHost::ShaderStageProgram mode,
                                        uint32_t depth_format, uint32_t comp_func, uint32_t min_val, uint32_t max_val,
                                        uint32_t ref) {
  std::string ret = ShortModeName(mode) + "R";
  ret += ShortDepthName(format, depth_format, false);

  char buf[32] = {0};
  sprintf(buf, "_%X-%X_%X_", min_val, max_val, ref);
  ret += buf;

  ret += CompareFunctionName(comp_func);
  return std::move(ret);
}

static std::string MakeFixedFunctionTestName(const TextureFormatInfo &format, TestHost::ShaderStageProgram mode,
                                             uint32_t depth_format, bool float_depth, float min_val, float max_val,
                                             float ref, uint32_t comp_func) {
  std::string ret = ShortModeName(mode) + "F";
  ret += ShortDepthName(format, depth_format, float_depth);

  char buf[32] = {0};
  sprintf(buf, "_%0.02f-%0.02f_%0.04f_", min_val, max_val, ref);
  ret += buf;

  ret += CompareFunctionName(comp_func);
  return std::move(ret);
}

static std::string MakeProgrammableTestName(const TextureFormatInfo &format, TestHost::ShaderStageProgram mode,
                                            uint32_t depth_format, bool float_depth, float min_val, float max_val,
                                            float ref, uint32_t comp_func) {
  std::string ret = ShortModeName(mode) + "P";
  ret += ShortDepthName(format, depth_format, float_depth);

  char buf[32] = {0};
  sprintf(buf, "_%0.02f-%0.02f_%0.04f_", min_val, max_val, ref);
  ret += buf;

  ret += CompareFunctionName(comp_func);
  return std::move(ret);
}

static constexpr uint32_t kCompactTexWidth = 128;
static constexpr uint32_t kCompactTexHeight = 64;
static constexpr uint16_t kCompactBoxCenter = 0x8000;

static void PrepareCompactDepthTexture(uint8_t *memory, uint16_t center) {
  auto *texels = reinterpret_cast<uint16_t *>(memory);
  const uint16_t band_values[7] = {
      0, 1, static_cast<uint16_t>(center - 1), center, static_cast<uint16_t>(center + 1), 0xFFFE, 0xFFFF,
  };
  static constexpr uint32_t kBandWidth = 18;
  const uint32_t half_height = kCompactTexHeight / 2;

  for (uint32_t y = 0; y < half_height; ++y) {
    uint16_t *row = texels + y * kCompactTexWidth;
    for (uint32_t x = 0; x < kCompactTexWidth; ++x) {
      uint32_t band = x / kBandWidth;
      if (band >= 7) {
        band = 6;
      }
      row[x] = band_values[band];
    }
  }

  for (uint32_t y = half_height; y < kCompactTexHeight; ++y) {
    uint16_t *row = texels + y * kCompactTexWidth;
    for (uint32_t x = 0; x < kCompactTexWidth; ++x) {
      row[x] = static_cast<uint16_t>((x * 0xFFFFu) / (kCompactTexWidth - 1));
    }
  }
}

/**
 * Initializes the TextureShadowComparatorTests suite.
 *
 * @tc 2F16_-6.00-193.00_5.9400_A
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels
 *  pass (all white); 7 center marker triangles.
 * @tc 2F16_-6.00-193.00_5.9400_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F16_-6.00-193.00_5.9400_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F16_-6.00-193.00_5.9400_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no
 *  unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2F16_-6.00-193.00_5.9400_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all
 *  unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2F16_-6.00-193.00_5.9400_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero depth
 *  texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F16_-6.00-193.00_5.9400_N
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels
 *  pass (all black); 7 center marker triangles.
 * @tc 2F16_-6.00-193.00_5.9400_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero
 *  depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F16_10.00-20.00_15.0000_A
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels
 *  pass (all white); 7 center marker triangles.
 * @tc 2F16_10.00-20.00_15.0000_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F16_10.00-20.00_15.0000_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F16_10.00-20.00_15.0000_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no
 *  unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2F16_10.00-20.00_15.0000_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all
 *  unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2F16_10.00-20.00_15.0000_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero
 *  depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F16_10.00-20.00_15.0000_N
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels
 *  pass (all black); 7 center marker triangles.
 * @tc 2F16_10.00-20.00_15.0000_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero
 *  depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F16f_-6.00-193.00_4.5669_A
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels
 *  pass (all white); 7 center marker triangles.
 * @tc 2F16f_-6.00-193.00_4.5669_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F16f_-6.00-193.00_4.5669_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F16f_-6.00-193.00_4.5669_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no
 *  unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2F16f_-6.00-193.00_4.5669_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all
 *  unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2F16f_-6.00-193.00_4.5669_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero depth
 *  texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F16f_-6.00-193.00_4.5669_N
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels
 *  pass (all black); 7 center marker triangles.
 * @tc 2F16f_-6.00-193.00_4.5669_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero
 *  depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F16f_10.00-20.00_14.0400_A
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels
 *  pass (all white); 7 center marker triangles.
 * @tc 2F16f_10.00-20.00_14.0400_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F16f_10.00-20.00_14.0400_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F16f_10.00-20.00_14.0400_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no
 *  unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2F16f_10.00-20.00_14.0400_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all
 *  unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2F16f_10.00-20.00_14.0400_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero
 *  depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F16f_10.00-20.00_14.0400_N
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels
 *  pass (all black); 7 center marker triangles.
 * @tc 2F16f_10.00-20.00_14.0400_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero
 *  depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F24_-6.00-193.00_10.6500_A
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all
 *  texels pass (all white); 7 center marker triangles.
 * @tc 2F24_-6.00-193.00_10.6500_EQ
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero
 *  depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F24_-6.00-193.00_10.6500_GE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero
 *  depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F24_-6.00-193.00_10.6500_GT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no
 *  unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2F24_-6.00-193.00_10.6500_LE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all
 *  unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2F24_-6.00-193.00_10.6500_LT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode:
 *  nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F24_-6.00-193.00_10.6500_N
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no
 *  texels pass (all black); 7 center marker triangles.
 * @tc 2F24_-6.00-193.00_10.6500_NE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode:
 *  nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F24_10.00-20.00_11.4700_A
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels
 *  pass (all white); 7 center marker triangles.
 * @tc 2F24_10.00-20.00_11.4700_EQ
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F24_10.00-20.00_11.4700_GE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth
 *  texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2F24_10.00-20.00_11.4700_GT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no
 *  unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2F24_10.00-20.00_11.4700_LE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all
 *  unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2F24_10.00-20.00_11.4700_LT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero
 *  depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2F24_10.00-20.00_11.4700_N
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels
 *  pass (all black); 7 center marker triangles.
 * @tc 2F24_10.00-20.00_11.4700_NE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero
 *  depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P16_-6.00-193.00_5.9400_A
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in
 *  2D mode: all texels pass (all white); 7 center marker triangles.
 * @tc 2P16_-6.00-193.00_5.9400_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P16_-6.00-193.00_5.9400_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P16_-6.00-193.00_5.9400_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel
 *  in 2D mode: no unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2P16_-6.00-193.00_5.9400_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in
 *  2D mode: all unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2P16_-6.00-193.00_5.9400_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in
 *  2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P16_-6.00-193.00_5.9400_N
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in
 *  2D mode: no texels pass (all black); 7 center marker triangles.
 * @tc 2P16_-6.00-193.00_5.9400_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel
 *  in 2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P16_10.00-20.00_15.0000_A
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in
 *  2D mode: all texels pass (all white); 7 center marker triangles.
 * @tc 2P16_10.00-20.00_15.0000_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P16_10.00-20.00_15.0000_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P16_10.00-20.00_15.0000_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel
 *  in 2D mode: no unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2P16_10.00-20.00_15.0000_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in
 *  2D mode: all unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2P16_10.00-20.00_15.0000_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in
 *  2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P16_10.00-20.00_15.0000_N
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in
 *  2D mode: no texels pass (all black); 7 center marker triangles.
 * @tc 2P16_10.00-20.00_15.0000_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel
 *  in 2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P16f_-6.00-193.00_4.5669_A
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in
 *  2D mode: all texels pass (all white); 7 center marker triangles.
 * @tc 2P16f_-6.00-193.00_4.5669_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P16f_-6.00-193.00_4.5669_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P16f_-6.00-193.00_4.5669_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel
 *  in 2D mode: no unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2P16f_-6.00-193.00_4.5669_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in
 *  2D mode: all unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2P16f_-6.00-193.00_4.5669_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in
 *  2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P16f_-6.00-193.00_4.5669_N
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in
 *  2D mode: no texels pass (all black); 7 center marker triangles.
 * @tc 2P16f_-6.00-193.00_4.5669_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel
 *  in 2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P16f_10.00-20.00_14.0400_A
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in
 *  2D mode: all texels pass (all white); 7 center marker triangles.
 * @tc 2P16f_10.00-20.00_14.0400_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P16f_10.00-20.00_14.0400_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P16f_10.00-20.00_14.0400_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel
 *  in 2D mode: no unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2P16f_10.00-20.00_14.0400_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in
 *  2D mode: all unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2P16f_10.00-20.00_14.0400_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in
 *  2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P16f_10.00-20.00_14.0400_N
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in
 *  2D mode: no texels pass (all black); 7 center marker triangles.
 * @tc 2P16f_10.00-20.00_14.0400_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel
 *  in 2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P24_-6.00-193.00_10.6500_A
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel
 *  in 2D mode: all texels pass (all white); 7 center marker triangles.
 * @tc 2P24_-6.00-193.00_10.6500_EQ
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P24_-6.00-193.00_10.6500_GE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel
 *  in 2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P24_-6.00-193.00_10.6500_GT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel
 *  in 2D mode: no unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2P24_-6.00-193.00_10.6500_LE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel
 *  in 2D mode: all unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2P24_-6.00-193.00_10.6500_LT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in
 *  2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P24_-6.00-193.00_10.6500_N
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in
 *  2D mode: no texels pass (all black); 7 center marker triangles.
 * @tc 2P24_-6.00-193.00_10.6500_NE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel
 *  in 2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P24_10.00-20.00_11.4500_A
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in
 *  2D mode: all texels pass (all white); 7 center marker triangles.
 * @tc 2P24_10.00-20.00_11.4500_EQ
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P24_10.00-20.00_11.4500_GE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in
 *  2D mode: zero depth texels pass (white), nonzero fail (black); 7 center marker triangles.
 * @tc 2P24_10.00-20.00_11.4500_GT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel
 *  in 2D mode: no unsigned depth texels satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2P24_10.00-20.00_11.4500_LE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in
 *  2D mode: all unsigned depth texels satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2P24_10.00-20.00_11.4500_LT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in
 *  2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2P24_10.00-20.00_11.4500_N
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in
 *  2D mode: no texels pass (all black); 7 center marker triangles.
 * @tc 2P24_10.00-20.00_11.4500_NE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel
 *  in 2D mode: nonzero depth texels pass (white), zero fails (black); 7 center marker triangles.
 * @tc 2R16_0-100_80_A
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels pass (all white); 7
 *  center marker triangles.
 * @tc 2R16_0-100_80_EQ
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R16_0-100_80_GE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R16_0-100_80_GT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no unsigned depth texels
 *  satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2R16_0-100_80_LE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all unsigned depth texels
 *  satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2R16_0-100_80_LT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero depth texels pass (white),
 *  zero fails (black); 7 center marker triangles.
 * @tc 2R16_0-100_80_N
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels pass (all black); 7
 *  center marker triangles.
 * @tc 2R16_0-100_80_NE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero depth texels pass
 *  (white), zero fails (black); 7 center marker triangles.
 * @tc 2R16_0-FFFF_7FFF_A
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels pass (all white); 7
 *  center marker triangles.
 * @tc 2R16_0-FFFF_7FFF_EQ
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R16_0-FFFF_7FFF_GE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R16_0-FFFF_7FFF_GT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no unsigned depth texels
 *  satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2R16_0-FFFF_7FFF_LE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all unsigned depth texels
 *  satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2R16_0-FFFF_7FFF_LT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero depth texels pass (white),
 *  zero fails (black); 7 center marker triangles.
 * @tc 2R16_0-FFFF_7FFF_N
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels pass (all black); 7
 *  center marker triangles.
 * @tc 2R16_0-FFFF_7FFF_NE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero depth texels pass
 *  (white), zero fails (black); 7 center marker triangles.
 * @tc 2R16_100-200_180_A
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels pass (all white); 7
 *  center marker triangles.
 * @tc 2R16_100-200_180_EQ
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R16_100-200_180_GE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R16_100-200_180_GT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no unsigned depth texels
 *  satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2R16_100-200_180_LE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all unsigned depth texels
 *  satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2R16_100-200_180_LT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero depth texels pass (white),
 *  zero fails (black); 7 center marker triangles.
 * @tc 2R16_100-200_180_N
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels pass (all black); 7
 *  center marker triangles.
 * @tc 2R16_100-200_180_NE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero depth texels pass
 *  (white), zero fails (black); 7 center marker triangles.
 * @tc 2R24_0-100_80_A
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels pass (all white); 7
 *  center marker triangles.
 * @tc 2R24_0-100_80_EQ
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R24_0-100_80_GE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R24_0-100_80_GT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no unsigned depth texels
 *  satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2R24_0-100_80_LE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all unsigned depth texels
 *  satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2R24_0-100_80_LT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero depth texels pass (white),
 *  zero fails (black); 7 center marker triangles.
 * @tc 2R24_0-100_80_N
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels pass (all black); 7
 *  center marker triangles.
 * @tc 2R24_0-100_80_NE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero depth texels pass
 *  (white), zero fails (black); 7 center marker triangles.
 * @tc 2R24_0-FFFFFF_7FFFFF_A
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels pass (all white); 7
 *  center marker triangles.
 * @tc 2R24_0-FFFFFF_7FFFFF_EQ
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R24_0-FFFFFF_7FFFFF_GE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R24_0-FFFFFF_7FFFFF_GT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no unsigned depth texels
 *  satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2R24_0-FFFFFF_7FFFFF_LE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all unsigned depth texels
 *  satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2R24_0-FFFFFF_7FFFFF_LT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero depth texels pass (white),
 *  zero fails (black); 7 center marker triangles.
 * @tc 2R24_0-FFFFFF_7FFFFF_N
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels pass (all black); 7
 *  center marker triangles.
 * @tc 2R24_0-FFFFFF_7FFFFF_NE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero depth texels pass
 *  (white), zero fails (black); 7 center marker triangles.
 * @tc 2R24_100-200_180_A
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare ALWAYS. Compares 0 <op> texel in 2D mode: all texels pass (all white); 7
 *  center marker triangles.
 * @tc 2R24_100-200_180_EQ
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare EQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R24_100-200_180_GE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare GEQUAL. Compares 0 <op> texel in 2D mode: zero depth texels pass (white),
 *  nonzero fail (black); 7 center marker triangles.
 * @tc 2R24_100-200_180_GT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare GREATER. Compares 0 <op> texel in 2D mode: no unsigned depth texels
 *  satisfy 0 > texel (all black); 7 center marker triangles.
 * @tc 2R24_100-200_180_LE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare LEQUAL. Compares 0 <op> texel in 2D mode: all unsigned depth texels
 *  satisfy 0 <= texel (all white); 7 center marker triangles.
 * @tc 2R24_100-200_180_LT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare LESS. Compares 0 <op> texel in 2D mode: nonzero depth texels pass (white),
 *  zero fails (black); 7 center marker triangles.
 * @tc 2R24_100-200_180_N
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare NEVER. Compares 0 <op> texel in 2D mode: no texels pass (all black); 7
 *  center marker triangles.
 * @tc 2R24_100-200_180_NE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_2D_PROJECTIVE with shadow compare NOTEQUAL. Compares 0 <op> texel in 2D mode: nonzero depth texels pass
 *  (white), zero fails (black); 7 center marker triangles.
 * @tc 3F16_-6.00-193.00_5.9400_A
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected 5.9400 ALWAYS texel (all
 *  texels pass (all white)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_-6.00-193.00_5.9400_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected 5.9400 EQUAL texel (texels
 *  where reference == texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_-6.00-193.00_5.9400_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected 5.9400 GEQUAL texel
 *  (texels where reference >= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_-6.00-193.00_5.9400_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected 5.9400 GREATER texel
 *  (texels where reference > texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_-6.00-193.00_5.9400_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected 5.9400 LEQUAL texel
 *  (texels where reference <= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_-6.00-193.00_5.9400_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected 5.9400 LESS texel (texels
 *  where reference < texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_-6.00-193.00_5.9400_N
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected 5.9400 NEVER texel (no
 *  texels pass (all black)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_-6.00-193.00_5.9400_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected 5.9400 NOTEQUAL texel
 *  (texels where reference != texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_10.00-20.00_15.0000_A
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected 15.0000 ALWAYS texel
 *  (all texels pass (all white)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_10.00-20.00_15.0000_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected 15.0000 EQUAL texel
 *  (texels where reference == texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_10.00-20.00_15.0000_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected 15.0000 GEQUAL texel
 *  (texels where reference >= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_10.00-20.00_15.0000_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected 15.0000 GREATER texel
 *  (texels where reference > texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_10.00-20.00_15.0000_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected 15.0000 LEQUAL texel
 *  (texels where reference <= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_10.00-20.00_15.0000_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected 15.0000 LESS texel (texels
 *  where reference < texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_10.00-20.00_15.0000_N
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected 15.0000 NEVER texel (no
 *  texels pass (all black)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16_10.00-20.00_15.0000_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected 15.0000 NOTEQUAL texel
 *  (texels where reference != texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_-6.00-193.00_4.5669_A
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected 4.5669 ALWAYS texel (all
 *  texels pass (all white)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_-6.00-193.00_4.5669_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected 4.5669 EQUAL texel (texels
 *  where reference == texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_-6.00-193.00_4.5669_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected 4.5669 GEQUAL texel
 *  (texels where reference >= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_-6.00-193.00_4.5669_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected 4.5669 GREATER texel
 *  (texels where reference > texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_-6.00-193.00_4.5669_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected 4.5669 LEQUAL texel
 *  (texels where reference <= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_-6.00-193.00_4.5669_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected 4.5669 LESS texel (texels
 *  where reference < texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_-6.00-193.00_4.5669_N
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected 4.5669 NEVER texel (no
 *  texels pass (all black)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_-6.00-193.00_4.5669_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope ..6.00-193.00, boxes
 *  around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected 4.5669 NOTEQUAL texel
 *  (texels where reference != texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_10.00-20.00_14.0400_A
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected 14.0400 ALWAYS texel
 *  (all texels pass (all white)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_10.00-20.00_14.0400_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected 14.0400 EQUAL texel
 *  (texels where reference == texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_10.00-20.00_14.0400_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected 14.0400 GEQUAL texel
 *  (texels where reference >= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_10.00-20.00_14.0400_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected 14.0400 GREATER texel
 *  (texels where reference > texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_10.00-20.00_14.0400_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected 14.0400 LEQUAL texel
 *  (texels where reference <= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_10.00-20.00_14.0400_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected 14.0400 LESS texel (texels
 *  where reference < texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_10.00-20.00_14.0400_N
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected 14.0400 NEVER texel (no
 *  texels pass (all black)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F16f_10.00-20.00_14.0400_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected 14.0400 NOTEQUAL texel
 *  (texels where reference != texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_-6.00-193.00_10.6500_A
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected 10.6500 ALWAYS
 *  texel (all texels pass (all white)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_-6.00-193.00_10.6500_EQ
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected 10.6500 EQUAL texel
 *  (texels where reference == texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_-6.00-193.00_10.6500_GE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected 10.6500 GEQUAL
 *  texel (texels where reference >= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_-6.00-193.00_10.6500_GT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected 10.6500 GREATER
 *  texel (texels where reference > texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_-6.00-193.00_10.6500_LE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected 10.6500 LEQUAL
 *  texel (texels where reference <= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_-6.00-193.00_10.6500_LT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected 10.6500 LESS texel
 *  (texels where reference < texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_-6.00-193.00_10.6500_N
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected 10.6500 NEVER texel
 *  (no texels pass (all black)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_-6.00-193.00_10.6500_NE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope ..6.00-193.00,
 *  boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected 10.6500 NOTEQUAL
 *  texel (texels where reference != texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_10.00-20.00_11.4700_A
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected 11.4700 ALWAYS texel
 *  (all texels pass (all white)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_10.00-20.00_11.4700_EQ
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected 11.4700 EQUAL texel
 *  (texels where reference == texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_10.00-20.00_11.4700_GE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected 11.4700 GEQUAL texel
 *  (texels where reference >= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_10.00-20.00_11.4700_GT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected 11.4700 GREATER texel
 *  (texels where reference > texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_10.00-20.00_11.4700_LE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected 11.4700 LEQUAL texel
 *  (texels where reference <= texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_10.00-20.00_11.4700_LT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected 11.4700 LESS texel (texels
 *  where reference < texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_10.00-20.00_11.4700_N
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected 11.4700 NEVER texel (no
 *  texels pass (all black)); passing regions render white, failing black, with 7 center markers.
 * @tc 3F24_10.00-20.00_11.4700_NE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via fixed-function (depth slope 10.00..20.00, boxes
 *  around 11.4700) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected 11.4700 NOTEQUAL texel
 *  (texels where reference != texel pass); passing regions render white, failing black, with 7 center markers.
 * @tc 3P16_-6.00-193.00_5.9400_A
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected
 *  5.9400 ALWAYS texel (all texels pass (all white)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16_-6.00-193.00_5.9400_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected
 *  5.9400 EQUAL texel (texels where reference == texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_-6.00-193.00_5.9400_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected
 *  5.9400 GEQUAL texel (texels where reference >= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_-6.00-193.00_5.9400_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected
 *  5.9400 GREATER texel (texels where reference > texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_-6.00-193.00_5.9400_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected
 *  5.9400 LEQUAL texel (texels where reference <= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_-6.00-193.00_5.9400_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected 5.9400
 *  LESS texel (texels where reference < texel pass); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16_-6.00-193.00_5.9400_N
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected
 *  5.9400 NEVER texel (no texels pass (all black)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16_-6.00-193.00_5.9400_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 5.9400) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected
 *  5.9400 NOTEQUAL texel (texels where reference != texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_10.00-20.00_15.0000_A
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected
 *  15.0000 ALWAYS texel (all texels pass (all white)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16_10.00-20.00_15.0000_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected
 *  15.0000 EQUAL texel (texels where reference == texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_10.00-20.00_15.0000_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected
 *  15.0000 GEQUAL texel (texels where reference >= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_10.00-20.00_15.0000_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected
 *  15.0000 GREATER texel (texels where reference > texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_10.00-20.00_15.0000_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected
 *  15.0000 LEQUAL texel (texels where reference <= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_10.00-20.00_15.0000_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected
 *  15.0000 LESS texel (texels where reference < texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16_10.00-20.00_15.0000_N
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected
 *  15.0000 NEVER texel (no texels pass (all black)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16_10.00-20.00_15.0000_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 15.0000) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected
 *  15.0000 NOTEQUAL texel (texels where reference != texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_-6.00-193.00_4.5669_A
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected
 *  4.5669 ALWAYS texel (all texels pass (all white)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16f_-6.00-193.00_4.5669_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected
 *  4.5669 EQUAL texel (texels where reference == texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_-6.00-193.00_4.5669_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected
 *  4.5669 GEQUAL texel (texels where reference >= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_-6.00-193.00_4.5669_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected
 *  4.5669 GREATER texel (texels where reference > texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_-6.00-193.00_4.5669_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected
 *  4.5669 LEQUAL texel (texels where reference <= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_-6.00-193.00_4.5669_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected 4.5669
 *  LESS texel (texels where reference < texel pass); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16f_-6.00-193.00_4.5669_N
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected
 *  4.5669 NEVER texel (no texels pass (all black)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16f_-6.00-193.00_4.5669_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 4.5669) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected
 *  4.5669 NOTEQUAL texel (texels where reference != texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_10.00-20.00_14.0400_A
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected
 *  14.0400 ALWAYS texel (all texels pass (all white)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16f_10.00-20.00_14.0400_EQ
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected
 *  14.0400 EQUAL texel (texels where reference == texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_10.00-20.00_14.0400_GE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected
 *  14.0400 GEQUAL texel (texels where reference >= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_10.00-20.00_14.0400_GT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected
 *  14.0400 GREATER texel (texels where reference > texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_10.00-20.00_14.0400_LE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected
 *  14.0400 LEQUAL texel (texels where reference <= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_10.00-20.00_14.0400_LT
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected
 *  14.0400 LESS texel (texels where reference < texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P16f_10.00-20.00_14.0400_N
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected
 *  14.0400 NEVER texel (no texels pass (all black)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P16f_10.00-20.00_14.0400_NE
 *  Projected LU_IMAGE_DEPTH_Y16_FLOAT (Z16 float) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 14.0400) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected
 *  14.0400 NOTEQUAL texel (texels where reference != texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_-6.00-193.00_10.6500_A
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected
 *  10.6500 ALWAYS texel (all texels pass (all white)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P24_-6.00-193.00_10.6500_EQ
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected
 *  10.6500 EQUAL texel (texels where reference == texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_-6.00-193.00_10.6500_GE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected
 *  10.6500 GEQUAL texel (texels where reference >= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_-6.00-193.00_10.6500_GT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected
 *  10.6500 GREATER texel (texels where reference > texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_-6.00-193.00_10.6500_LE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected
 *  10.6500 LEQUAL texel (texels where reference <= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_-6.00-193.00_10.6500_LT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected
 *  10.6500 LESS texel (texels where reference < texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_-6.00-193.00_10.6500_N
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected
 *  10.6500 NEVER texel (no texels pass (all black)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P24_-6.00-193.00_10.6500_NE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  ..6.00-193.00, boxes around 10.6500) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected
 *  10.6500 NOTEQUAL texel (texels where reference != texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_10.00-20.00_11.4500_A
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates projected
 *  11.4500 ALWAYS texel (all texels pass (all white)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P24_10.00-20.00_11.4500_EQ
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates projected
 *  11.4500 EQUAL texel (texels where reference == texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_10.00-20.00_11.4500_GE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates projected
 *  11.4500 GEQUAL texel (texels where reference >= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_10.00-20.00_11.4500_GT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates projected
 *  11.4500 GREATER texel (texels where reference > texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_10.00-20.00_11.4500_LE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates projected
 *  11.4500 LEQUAL texel (texels where reference <= texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_10.00-20.00_11.4500_LT
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates projected
 *  11.4500 LESS texel (texels where reference < texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3P24_10.00-20.00_11.4500_N
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates projected
 *  11.4500 NEVER texel (no texels pass (all black)); passing regions render white, failing black, with 7 center
 *  markers.
 * @tc 3P24_10.00-20.00_11.4500_NE
 *  Projected LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) shadow map via programmable vertex shader (depth slope
 *  10.00..20.00, boxes around 11.4500) under STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates projected
 *  11.4500 NOTEQUAL texel (texels where reference != texel pass); passing regions render white, failing black, with 7
 *  center markers.
 * @tc 3R16_0-100_80_A
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates 0x80 ALWAYS texel (all texels pass (all white)); passing
 *  texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-100_80_EQ
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates 0x80 EQUAL texel (texels where reference == texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-100_80_GE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates 0x80 GEQUAL texel (texels where reference >= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-100_80_GT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates 0x80 GREATER texel (texels where reference > texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-100_80_LE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates 0x80 LEQUAL texel (texels where reference <= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-100_80_LT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates 0x80 LESS texel (texels where reference < texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-100_80_N
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates 0x80 NEVER texel (no texels pass (all black)); passing
 *  texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-100_80_NE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates 0x80 NOTEQUAL texel (texels where reference != texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-FFFF_7FFF_A
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates 0x7FFF ALWAYS texel (all texels pass (all white));
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-FFFF_7FFF_EQ
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates 0x7FFF EQUAL texel (texels where reference == texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-FFFF_7FFF_GE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates 0x7FFF GEQUAL texel (texels where reference >= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-FFFF_7FFF_GT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates 0x7FFF GREATER texel (texels where reference > texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-FFFF_7FFF_LE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates 0x7FFF LEQUAL texel (texels where reference <= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-FFFF_7FFF_LT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates 0x7FFF LESS texel (texels where reference < texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-FFFF_7FFF_N
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates 0x7FFF NEVER texel (no texels pass (all black)); passing
 *  texels render white, failing black, with 7 center markers.
 * @tc 3R16_0-FFFF_7FFF_NE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x0..0xFFFF grid, explicit boxes around 0x7FFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates 0x7FFF NOTEQUAL texel (texels where reference != texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_100-200_180_A
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates 0x180 ALWAYS texel (all texels pass (all white));
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_100-200_180_EQ
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates 0x180 EQUAL texel (texels where reference == texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_100-200_180_GE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates 0x180 GEQUAL texel (texels where reference >= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_100-200_180_GT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates 0x180 GREATER texel (texels where reference > texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_100-200_180_LE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates 0x180 LEQUAL texel (texels where reference <= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_100-200_180_LT
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates 0x180 LESS texel (texels where reference < texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R16_100-200_180_N
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates 0x180 NEVER texel (no texels pass (all black)); passing
 *  texels render white, failing black, with 7 center markers.
 * @tc 3R16_100-200_180_NE
 *  Raw LU_IMAGE_DEPTH_Y16_FIXED (Z16 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates 0x180 NOTEQUAL texel (texels where reference != texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-100_80_A
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates 0x80 ALWAYS texel (all texels pass (all white)); passing
 *  texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-100_80_EQ
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates 0x80 EQUAL texel (texels where reference == texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-100_80_GE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates 0x80 GEQUAL texel (texels where reference >= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-100_80_GT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates 0x80 GREATER texel (texels where reference > texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-100_80_LE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates 0x80 LEQUAL texel (texels where reference <= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-100_80_LT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates 0x80 LESS texel (texels where reference < texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-100_80_N
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates 0x80 NEVER texel (no texels pass (all black)); passing
 *  texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-100_80_NE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0x100 grid, explicit boxes around 0x80) under
 *  STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates 0x80 NOTEQUAL texel (texels where reference != texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-FFFFFF_7FFFFF_A
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates 0x7FFFFF ALWAYS texel (all texels pass (all white));
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-FFFFFF_7FFFFF_EQ
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates 0x7FFFFF EQUAL texel (texels where reference == texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-FFFFFF_7FFFFF_GE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates 0x7FFFFF GEQUAL texel (texels where reference >= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-FFFFFF_7FFFFF_GT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates 0x7FFFFF GREATER texel (texels where reference > texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-FFFFFF_7FFFFF_LE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates 0x7FFFFF LEQUAL texel (texels where reference <= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-FFFFFF_7FFFFF_LT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates 0x7FFFFF LESS texel (texels where reference < texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-FFFFFF_7FFFFF_N
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates 0x7FFFFF NEVER texel (no texels pass (all black));
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_0-FFFFFF_7FFFFF_NE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x0..0xFFFFFF grid, explicit boxes around 0x7FFFFF) under
 *  STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates 0x7FFFFF NOTEQUAL texel (texels where reference !=
 *  texel pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_100-200_180_A
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare ALWAYS. Evaluates 0x180 ALWAYS texel (all texels pass (all white));
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_100-200_180_EQ
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare EQUAL. Evaluates 0x180 EQUAL texel (texels where reference == texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_100-200_180_GE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare GEQUAL. Evaluates 0x180 GEQUAL texel (texels where reference >= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_100-200_180_GT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare GREATER. Evaluates 0x180 GREATER texel (texels where reference > texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_100-200_180_LE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare LEQUAL. Evaluates 0x180 LEQUAL texel (texels where reference <= texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_100-200_180_LT
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare LESS. Evaluates 0x180 LESS texel (texels where reference < texel pass);
 *  passing texels render white, failing black, with 7 center markers.
 * @tc 3R24_100-200_180_N
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare NEVER. Evaluates 0x180 NEVER texel (no texels pass (all black)); passing
 *  texels render white, failing black, with 7 center markers.
 * @tc 3R24_100-200_180_NE
 *  Raw LU_IMAGE_DEPTH_X8_Y24_FIXED (Z24S8 fixed) texture (0x100..0x200 grid, explicit boxes around 0x180) under
 *  STAGE_3D_PROJECTIVE with shadow compare NOTEQUAL. Evaluates 0x180 NOTEQUAL texel (texels where reference != texel
 *  pass); passing texels render white, failing black, with 7 center markers.
 * @tc 3Q16_0.5
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and uniform q=0.5, r=16384 (r/q=0x8000) across 6 compare
 *  functions (LT, LE, EQ, GT, GE, NE). On hardware, r is divided by q to yield ref=0x8000 (matching q=1): LT/LE pass
 *  (white) on the right (texel > 0x8000 / >= 0x8000), GT/GE pass on the left (texel < 0x8000 / <= 0x8000), and EQ/NE
 *  isolate the center 0x8000 band.
 * @tc 3Q16_4
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and uniform q=4.0, r=131072 (r/q=0x8000) across 6 compare
 *  functions. On hardware, r is divided by q to yield ref=0x8000, producing cells identical to 3Q16_0.5.
 * @tc 3Q16_N1
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and uniform negative q=-1.0, r=-32768 (r/q=0x8000) across
 *  6 compare functions. On hardware, negative r divided by negative q yields ref=+0x8000, producing cells identical
 *  to 3Q16_0.5.
 * @tc 3QG16
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and a per-vertex q gradient (q=1 on left to q=4 on right)
 *  with r/q=0x8000 constant. On hardware, s/q and t/q warp hyperbolically across the cell, shifting the 0x8000 band
 *  and threshold to ~20% from the left edge with a slanted band-to-ramp boundary.
 * @tc 3O16_N1
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and out-of-range reference r=-1, q=1. On hardware,
 *  negative r/q clamps to 0: LT/NE pass (white) everywhere except the 0 band, LE is all white, EQ/GE pass only on the
 *  0 band, and GT is all black.
 * @tc 3O16_N65535
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and large negative reference r=-65535, q=1. On hardware,
 *  r/q clamps to 0, producing cells identical to 3O16_N1.
 * @tc 3O16_65536
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and out-of-range reference r=65536, q=1. On hardware, r/q
 *  clamps to 0xFFFF: LT is all black, LE/EQ pass (white) only on the 0xFFFF band, GT/NE pass everywhere except the
 *  0xFFFF band, and GE is all white.
 * @tc 3O16_1E7
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and far out-of-range reference r=1e7, q=1. On hardware,
 *  r/q clamps to 0xFFFF, producing cells identical to 3O16_65536.
 * @tc 3O16_131070Q2
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and r=131070, q=2 (r/q=0xFFFF). On hardware, division by q
 *  precedes clamping to 0xFFFF, producing cells identical to 3O16_65536.
 * @tc 3O16_N65534QN2
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE and negative r=-65534, q=-2 (r/q=0x7FFF). On hardware,
 *  (-65534)/(-2) evaluates to +0x7FFF: EQ/NE isolate the 0x7FFF band, LT/LE pass (white) on the right (texel > 0x7FFF
 *  / >= 0x7FFF), and GT/GE pass on the left (texel < 0x7FFF / <= 0x7FFF).
 * @tc 3M16_CPU
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE on a tilted quad using CPU-computed light-space texcoords
 *  (reference for 3M16_Mat, 3M16_Obj, and 3M16_Eye). On hardware, r/q ramps vertically from 0x6000 (top) to 0xE000
 *  (bottom), splitting the 0x7FFF/0x8000/0x8001 bands in the upper half, forming a diagonal threshold across the
 *  lower-half ramp, and showing a thin horizontal match line across the 0x8000 band in EQ/NE.
 * @tc 3M16_Mat
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE using the fixed-function texture matrix to project
 *  texcoords on a tilted quad. Hardware output is identical to 3M16_CPU.
 * @tc 3M16_Obj
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE using OBJECT_LINEAR texgen and texture matrix. Hardware
 *  output is identical to 3M16_CPU.
 * @tc 3M16_Eye
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE using EYE_LINEAR texgen and texture matrix
 *  (CAMERASPACEPOSITION-style shadow projection). Hardware output is identical to 3M16_CPU.
 * @tc 3PCF16
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE using bilinear (MIN_TENT_LOD0/MAG_TENT_LOD0) filtering
 *  zoomed into texels around 0x8000 at q=1. On hardware, bilinear percentage-closer filtering (PCF) compares each of
 *  the 4 tap texels against 0x8000 and bilinearly blends the 0/1 results, producing smooth grayscale gradients across
 *  every transition edge (including EQ and NE).
 * @tc 3PCF16_Q4
 *  Tests LU_IMAGE_DEPTH_Y16_FIXED with STAGE_3D_PROJECTIVE using bilinear (MIN_TENT_LOD0/MAG_TENT_LOD0) filtering
 *  zoomed into texels around 0x8000 at q=4, r=131072. Hardware output shows identical bilinear PCF gradients to
 *  3PCF16.
 */
TextureShadowComparatorTests::TextureShadowComparatorTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Texture shadow comparator", config) {
  auto add_test = [this](uint32_t texture_format, uint32_t surface_format, uint32_t comp_func, uint32_t min_val,
                         uint32_t max_val, uint32_t ref) {
    const TextureFormatInfo &texture_format_info = GetTextureFormatInfo(texture_format);
    for (auto texture_mode : {TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_3D_PROJECTIVE}) {
      std::string name =
          MakeRawValueTestName(texture_format_info, texture_mode, surface_format, comp_func, min_val, max_val, ref);
      tests_[name] = [this, surface_format, texture_format, texture_mode, comp_func, name, min_val, max_val, ref]() {
        TestRawValues(surface_format, texture_format, texture_mode, comp_func, min_val, max_val, ref, name);
      };
    }
  };

  auto add_perspective_tests = [this](uint32_t texture_format, uint32_t surface_format, bool float_depth,
                                      uint32_t comp_func, float min_val, float max_val, float ref_val) {
    const TextureFormatInfo &texture_format_info = GetTextureFormatInfo(texture_format);
    for (auto texture_mode : {TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_3D_PROJECTIVE}) {
      std::string ff = MakeFixedFunctionTestName(texture_format_info, texture_mode, surface_format, float_depth,
                                                 min_val, max_val, ref_val, comp_func);
      std::string prog = MakeProgrammableTestName(texture_format_info, texture_mode, surface_format, float_depth,
                                                  min_val, max_val, ref_val, comp_func);
      tests_[ff] = [this, surface_format, float_depth, texture_format, texture_mode, comp_func, min_val, max_val,
                    ref_val, ff]() {
        TestFixedFunction(surface_format, float_depth, texture_format, texture_mode, comp_func, min_val, max_val,
                          ref_val, ff);
      };
      tests_[prog] = [this, surface_format, float_depth, texture_format, texture_mode, comp_func, min_val, max_val,
                      ref_val, prog]() {
        TestProgrammable(surface_format, float_depth, texture_format, texture_mode, comp_func, min_val, max_val,
                         ref_val, prog);
      };
    }
  };

  // TODO: Test floating point zeta buffers.
  for (auto comp_func : kCompareFuncs) {
    add_test(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FIXED, NV097_SET_SURFACE_FORMAT_ZETA_Z16, comp_func, 0,
             0xFFFF, 0x7FFF);
    add_test(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FIXED, NV097_SET_SURFACE_FORMAT_ZETA_Z16, comp_func, 0,
             256, 128);
    add_test(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FIXED, NV097_SET_SURFACE_FORMAT_ZETA_Z16, comp_func, 256,
             512, 384);

    add_test(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_X8_Y24_FIXED, NV097_SET_SURFACE_FORMAT_ZETA_Z24S8, comp_func,
             0, 0xFFFFFF, 0x7FFFFF);
    add_test(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_X8_Y24_FIXED, NV097_SET_SURFACE_FORMAT_ZETA_Z24S8, comp_func,
             0, 256, 128);
    add_test(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_X8_Y24_FIXED, NV097_SET_SURFACE_FORMAT_ZETA_Z24S8, comp_func,
             256, 512, 384);

    {
      const float kZRef = kZNear + (kZFar - kZNear) * 0.06f;
      add_perspective_tests(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FIXED, NV097_SET_SURFACE_FORMAT_ZETA_Z16,
                            false, comp_func, kZNear, kZFar, kZRef);
      add_perspective_tests(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FIXED, NV097_SET_SURFACE_FORMAT_ZETA_Z16,
                            false, comp_func, 10.0f, 20.0f, 15.0f);
    }

    {
      const float kZRef = kZNear + (kZFar - kZNear) * 0.0531f;
      add_perspective_tests(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FLOAT, NV097_SET_SURFACE_FORMAT_ZETA_Z16,
                            true, comp_func, kZNear, kZFar, kZRef);
      add_perspective_tests(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FLOAT, NV097_SET_SURFACE_FORMAT_ZETA_Z16,
                            true, comp_func, 10.0f, 20.0f, 14.04f);
    }

    add_perspective_tests(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_X8_Y24_FIXED,
                          NV097_SET_SURFACE_FORMAT_ZETA_Z24S8, false, comp_func, kZNear, kZFar, 10.65f);

    for (auto texture_mode : {TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_3D_PROJECTIVE}) {
      // TODO: Unify these in an add_perspective_tests call.
      // There is some subtle difference between the fixed function pipeline and the programmable shader written to
      // attempt to duplicate it. The depth values at 24 bit end up being ~1 off, making it impossible to choose a
      // reference value that will be matched by both pipelines.
      constexpr uint32_t texture_format = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_X8_Y24_FIXED;
      constexpr uint32_t surface = NV097_SET_SURFACE_FORMAT_ZETA_Z24S8;
      const TextureFormatInfo &texture_format_info = GetTextureFormatInfo(texture_format);
      std::string ff =
          MakeFixedFunctionTestName(texture_format_info, texture_mode, surface, false, 10.0f, 20.0f, 11.47f, comp_func);
      tests_[ff] = [this, comp_func, ff, texture_mode]() {
        TestFixedFunction(surface, false, texture_format, texture_mode, comp_func, 10.0f, 20.0f, 11.47f, ff);
      };

      std::string prog =
          MakeProgrammableTestName(texture_format_info, texture_mode, surface, false, 10.0f, 20.0f, 11.45f, comp_func);
      tests_[prog] = [this, comp_func, prog, texture_mode]() {
        TestProgrammable(surface, false, texture_format, texture_mode, comp_func, 10.0f, 20.0f, 11.45f, prog);
      };
    }
  }

  static const GridScenario kGridScenarios[] = {
      {"3Q16_0.5", "LU_Y16 PROJECT3D q=0.5 r=16384 (r/q=0x8000)", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f, 64.0f,
       16384.0f, 16384.0f, 0.5f, 0.5f, false},
      {"3Q16_4", "LU_Y16 PROJECT3D q=4.0 r=131072 (r/q=0x8000)", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f, 64.0f,
       131072.0f, 131072.0f, 4.0f, 4.0f, false},
      {"3Q16_N1", "LU_Y16 PROJECT3D q=-1.0 r=-32768 (r/q=0x8000)", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f, 64.0f,
       -32768.0f, -32768.0f, -1.0f, -1.0f, false},
      {"3QG16", "LU_Y16 PROJECT3D q=1->4 r/q=0x8000 gradient", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f, 64.0f,
       32768.0f, 131072.0f, 1.0f, 4.0f, false},
      {"3O16_N1", "LU_Y16 PROJECT3D r=-1 q=1 (below 0)", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f, 64.0f, -1.0f,
       -1.0f, 1.0f, 1.0f, false},
      {"3O16_N65535", "LU_Y16 PROJECT3D r=-65535 q=1 (below 0)", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f, 64.0f,
       -65535.0f, -65535.0f, 1.0f, 1.0f, false},
      {"3O16_65536", "LU_Y16 PROJECT3D r=65536 q=1 (above 0xFFFF)", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f,
       64.0f, 65536.0f, 65536.0f, 1.0f, 1.0f, false},
      {"3O16_1E7", "LU_Y16 PROJECT3D r=1e7 q=1 (far above 0xFFFF)", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f,
       64.0f, 1e7f, 1e7f, 1.0f, 1.0f, false},
      {"3O16_131070Q2", "LU_Y16 PROJECT3D r=131070 q=2 (r/q=0xFFFF)", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f,
       64.0f, 131070.0f, 131070.0f, 2.0f, 2.0f, false},
      {"3O16_N65534QN2", "LU_Y16 PROJECT3D r=-65534 q=-2 (r/q=0x7FFF)", TexcoordSource::kExplicit, 0.0f, 128.0f, 0.0f,
       64.0f, -65534.0f, -65534.0f, -2.0f, -2.0f, false},
      {"3M16_CPU", "LU_Y16 PROJECT3D CPU-projected tilted quad", TexcoordSource::kCPU, 0.0f, 128.0f, 0.0f, 64.0f, 0.0f,
       0.0f, 1.0f, 1.0f, false},
      {"3M16_Mat", "LU_Y16 PROJECT3D Texture matrix tilted quad", TexcoordSource::kMatrix, 0.0f, 128.0f, 0.0f, 64.0f,
       0.0f, 0.0f, 1.0f, 1.0f, false},
      {"3M16_Obj", "LU_Y16 PROJECT3D OBJECT_LINEAR texgen + mat", TexcoordSource::kObjectLinear, 0.0f, 128.0f, 0.0f,
       64.0f, 0.0f, 0.0f, 1.0f, 1.0f, false},
      {"3M16_Eye", "LU_Y16 PROJECT3D EYE_LINEAR texgen + mat", TexcoordSource::kEyeLinear, 0.0f, 128.0f, 0.0f, 64.0f,
       0.0f, 0.0f, 1.0f, 1.0f, false},
      {"3PCF16", "LU_Y16 PROJECT3D Linear filter zoom q=1", TexcoordSource::kExplicit, 50.0f, 76.0f, 26.0f, 38.0f,
       32768.0f, 32768.0f, 1.0f, 1.0f, true},
      {"3PCF16_Q4", "LU_Y16 PROJECT3D Linear filter zoom q=4", TexcoordSource::kExplicit, 50.0f, 76.0f, 26.0f, 38.0f,
       131072.0f, 131072.0f, 4.0f, 4.0f, true},
  };

  for (const auto &scenario : kGridScenarios) {
    tests_[scenario.name] = [this, scenario]() { TestGrid(scenario); };
  }
}

void TextureShadowComparatorTests::Initialize() {
  TestSuite::Initialize();

  auto channel = kNextContextChannel;
  pb_create_dma_ctx(channel++, DMA_CLASS_3D, 0, MAXRAM, &texture_target_ctx_);
  pb_bind_channel(&texture_target_ctx_);

  raw_value_shader_ = std::make_shared<PassthroughVertexShader>();
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::End();
}

void TextureShadowComparatorTests::Deinitialize() {
  TestSuite::Deinitialize();
  raw_value_shader_.reset();
}

static BoxLayoutInfo GetExplicitBoxLayout(uint32_t buffer_width, uint32_t buffer_height) {
  const uint32_t box_width = buffer_width / kHorizontal;
  const uint32_t box_height = buffer_height / kVertical;

  BoxLayoutInfo info;
  info.box_width = box_width / 2;
  info.box_height = box_height * 2;
  info.spacing = (box_width - info.box_width) * 2;

  info.first_box_left = (buffer_width / 2) - (info.box_width + info.spacing) * 3 + (info.box_width / 2);
  info.top = buffer_height / 2 - (info.box_width / 2);

  return info;
}

template <typename T>
static void PrepareRawValueTestTexture(uint8_t *memory, uint32_t width, uint32_t height, T min_val, T max_val,
                                       T default_val, uint32_t left_shift = 0) {
  static constexpr int kTotal = kHorizontal * kVertical;

  const uint32_t box_width = width / kHorizontal;
  const uint32_t box_height = height / kVertical;

  const uint32_t x_indent = width - (box_width * kHorizontal);
  const uint32_t y_indent = height - (box_height * kVertical);

  const uint32_t pitch = width * sizeof(T);
  auto buffer = reinterpret_cast<T *>(memory);
  for (auto i = 0; i < width * height; ++i) {
    buffer[i] = default_val;
  }

  auto row = buffer;

  auto value = static_cast<float>(min_val);
  float val_inc = static_cast<float>(max_val) / static_cast<float>(kTotal);
  auto row_data = new T[width];
  for (auto i = 0; i < width; ++i) {
    row_data[i] = default_val << left_shift;
  }

  for (auto y = y_indent >> 1; y < kVertical; ++y) {
    auto box_pixel = row_data + (x_indent >> 1);
    for (auto x = 0; x < kHorizontal; ++x) {
      for (auto i = 0; i < box_width; ++i, ++box_pixel) {
        *box_pixel = static_cast<T>(value);
      }
      value += val_inc;
    }

    for (auto y_row = 0; y_row < box_height; ++y_row, row += width) {
      memcpy(row, row_data, pitch);
    }
  }

  delete[] row_data;

  // Place a few small boxes of known values near the middle.
  // Values:
  // {0, 1, default - 1, default, default + 1, max - 1, max}
  auto layout = GetExplicitBoxLayout(width, height);

  uint32_t left = layout.first_box_left;
  uint32_t top = layout.top;
  row = buffer + top * width;

  auto set_box = [&layout, left_shift](T *row, uint32_t left, T value) {
    T *pixel = row + left;
    value <<= left_shift;
    for (auto x = 0; x < layout.box_width; ++x) {
      *pixel++ = value;
    }
  };

  for (uint32_t y = top; y < top + layout.box_height; ++y, row += width) {
    auto x = left;
    set_box(row, x, 0);
    x += layout.box_width + layout.spacing;

    set_box(row, x, 1);
    x += layout.box_width + layout.spacing;

    set_box(row, x, default_val - 1);
    x += layout.box_width + layout.spacing;

    set_box(row, x, default_val);
    x += layout.box_width + layout.spacing;

    set_box(row, x, default_val + 1);
    x += layout.box_width + layout.spacing;

    set_box(row, x, static_cast<T>(max_val) - 1);
    x += layout.box_width + layout.spacing;

    set_box(row, x, static_cast<T>(max_val));
  }
}

void TextureShadowComparatorTests::TestRawValues(uint32_t depth_format, uint32_t texture_format,
                                                 TestHost::ShaderStageProgram mode, uint32_t shadow_comp_function,
                                                 uint32_t min_val, uint32_t max_val, uint32_t ref,
                                                 const std::string &name) {
  host_.SetVertexShaderProgram(raw_value_shader_);

  host_.PrepareDraw(0xFE112233);

  switch (depth_format) {
    case NV097_SET_SURFACE_FORMAT_ZETA_Z16:
      PrepareRawValueTestTexture<uint16_t>(host_.GetTextureMemory(), host_.GetFramebufferWidth(),
                                           host_.GetFramebufferHeight(), min_val, max_val, ref);
      break;

    case NV097_SET_SURFACE_FORMAT_ZETA_Z24S8:
      PrepareRawValueTestTexture<uint32_t>(host_.GetTextureMemory(), host_.GetFramebufferWidth(),
                                           host_.GetFramebufferHeight(), min_val, max_val, ref, 8);
      break;
  }

#ifdef DEBUG_DUMP_DEPTH_TEXTURE
  if (allow_saving_) {
    std::string z_buffer_name = name + "_DT";
    const uint32_t bpp = depth_format == NV097_SET_SURFACE_FORMAT_ZETA_Z16 ? 16 : 32;
    const uint32_t texture_pitch = host_.GetFramebufferWidth() * (bpp >> 3);
    host_.SaveRawTexture(output_dir_, z_buffer_name, host_.GetTextureMemory(), host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight(), texture_pitch, bpp);
  }
#endif

  // Render a quad using the zeta buffer as a shadow map applied to the diffuse color.

  // The texture map is used as a color source and will either be 0xFFFFFFFF or 0x00000000 for any given texel.
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  auto &stage = host_.GetTextureStage(0);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_SHADOW_COMPARE_FUNC, shadow_comp_function);
  Pushbuffer::End();

  stage.SetFormat(GetTextureFormatInfo(texture_format));
  host_.SetShaderStageProgram(mode);
  stage.SetFormat(GetTextureFormatInfo(texture_format));
  stage.SetTextureDimensions(1, 1, 1);
  stage.SetImageDimensions(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetTextureStageEnabled(0, true);
  host_.SetupTextureStages();

  {
    const float kLeft = 0.0f;
    const float kRight = host_.GetFramebufferWidthF() - kLeft;
    const float kTop = 100.0f;
    const float kBottom = host_.GetFramebufferHeightF() - kTop;

    const auto tex_depth = static_cast<float>(ref);
    const float z = 1.5f;
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0xFF2277FF);
    host_.SetTexCoord0(0.0f, 0.0f, tex_depth, 1.0f);
    host_.SetVertex(kLeft, kTop, z, 1.0f);

    host_.SetTexCoord0(host_.GetFramebufferWidthF(), 0.0f, tex_depth, 1.0f);
    host_.SetVertex(kRight, kTop, z, 1.0f);

    host_.SetTexCoord0(host_.GetFramebufferWidthF(), host_.GetFramebufferHeightF(), tex_depth, 1.0f);
    host_.SetVertex(kRight, kBottom, z, 1.0f);

    host_.SetTexCoord0(0.0, host_.GetFramebufferHeightF(), tex_depth, 1.0f);
    host_.SetVertex(kLeft, kBottom, z, 1.0f);
    host_.End();
  }

  // Render tiny triangles in the center of each explicit value box to make them visible regardless of the comparison.
  {
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetShaderStageProgram(TestHost::STAGE_NONE);
    host_.SetTextureStageEnabled(0, false);
    host_.SetupTextureStages();

    auto layout = GetExplicitBoxLayout(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
    static constexpr uint32_t kMarkerColors[] = {
        0xFFFFAA00, 0xFFFF7700, 0xFFCC5500, 0xFF00FF00, 0xFF00AACC, 0xFF005577, 0xFF002266,
    };
    const float left_offset = static_cast<float>(layout.box_width) / 4.0f;
    const float mid_offset = left_offset * 2.0f;
    const float right_offset = mid_offset + left_offset;
    auto left = static_cast<float>(layout.first_box_left);

    const float top_offset = static_cast<float>(layout.box_height) / 4.0f;
    const float bottom_offset = top_offset * 2.0f;
    const float top = static_cast<float>(layout.top) + top_offset;
    const float bottom = static_cast<float>(layout.top) + bottom_offset;

    for (auto color : kMarkerColors) {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetDiffuse(color);
      host_.SetVertex(left + left_offset, bottom, 0.0f, 1.0f);

      host_.SetVertex(left + mid_offset, top, 0.0f, 1.0f);

      host_.SetVertex(left + right_offset, bottom, 0.0f, 1.0f);

      left += static_cast<float>(layout.spacing + layout.box_width);
      host_.End();
    }
  }

  pb_print("%s\n", name.c_str());
  pb_print("Rng 0x%X-0x%x\n", min_val, max_val);
  pb_print("Ref, edges, center: 0x%X\n", ref);
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureShadowComparatorTests::TestFixedFunction(uint32_t depth_format, bool float_depth, uint32_t texture_format,
                                                     TestHost::ShaderStageProgram mode, uint32_t shadow_comp_function,
                                                     float min_val, float max_val, float ref_val,
                                                     const std::string &name) {
  host_.SetVertexShaderProgram(nullptr);
  host_.SetSurfaceFormatImmediate(host_.GetColorBufferFormat(), static_cast<TestHost::SurfaceZetaFormat>(depth_format),
                                  host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(float_depth);

  auto project_point = [this](vector_t &out, const vector_t &in) { host_.ProjectPoint(out, in); };
  auto unproject_point = [this](vector_t &out, const vector_t &in, float z) { host_.UnprojectPoint(out, in, z); };
  TestProjected(depth_format, texture_format, mode, shadow_comp_function, min_val, max_val, ref_val, project_point,
                unproject_point, name);
}

void TextureShadowComparatorTests::TestProgrammable(uint32_t depth_format, bool float_depth, uint32_t texture_format,
                                                    TestHost::ShaderStageProgram mode, uint32_t shadow_comp_function,
                                                    float min_val, float max_val, float ref_val,
                                                    const std::string &name) {
  float depth_buffer_max_value = host_.MaxDepthBufferValue(depth_format, float_depth);
  auto shader =
      std::make_shared<PerspectiveVertexShaderNoLighting>(host_.GetFramebufferWidth(), host_.GetFramebufferHeight(),
                                                          0.0f, depth_buffer_max_value, M_PI * 0.25f, 1.0f, 200.0f);
  {
    shader->SetUseD3DStyleViewport();
    vector_t camera_position = {0.0f, 0.0f, kCameraZ, 1.0f};
    vector_t camera_look_at = {0.0f, 0.0f, 0.0f, 1.0f};
    shader->LookAt(camera_position, camera_look_at);
  }
  host_.SetVertexShaderProgram(shader);
  host_.SetSurfaceFormatImmediate(host_.GetColorBufferFormat(), static_cast<TestHost::SurfaceZetaFormat>(depth_format),
                                  host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(float_depth);

  auto project_point = [shader](vector_t &out, const vector_t &in) { shader->ProjectPoint(out, in); };
  auto unproject_point = [shader](vector_t &out, const vector_t &in, float z) { shader->UnprojectPoint(out, in, z); };

  TestProjected(depth_format, texture_format, mode, shadow_comp_function, min_val, max_val, ref_val, project_point,
                unproject_point, name);
}

void TextureShadowComparatorTests::TestProjected(
    uint32_t depth_format, uint32_t texture_format, TestHost::ShaderStageProgram mode, uint32_t shadow_comp_function,
    float min_val, float max_val, float ref_val, std::function<void(vector_t &, const vector_t &)> project_point,
    std::function<void(vector_t &, const vector_t &, float)> unproject_point, const std::string &name) {
  Pushbuffer::Begin();
  // Depth test must be enabled or nothing will be written to the depth target.
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);

  // Point the depth buffer at the base of texture memory.
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_ZETA, texture_target_ctx_.ChannelID);
  Pushbuffer::Push(NV097_SET_SURFACE_ZETA_OFFSET, reinterpret_cast<uint32_t>(host_.GetTextureMemory()) & 0x03FFFFFF);
  Pushbuffer::End();

  host_.PrepareDraw(0xFE332211);

  // Override the depth clip to ensure that max_val depths (post-projection) are never clipped.
  host_.SetDepthClip(0.0f, 16777216);

  // Render test quads into the depth buffer.
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  // Coordinates are unprojected from screen space to allow a sloped Z that still appears rectangular.
  const float sLeft = host_.GetFramebufferWidthF() * 0.00125f;
  float sTop = host_.GetFramebufferHeightF() * 0.0125f;
  const float sRight = host_.GetFramebufferWidthF() - sLeft;
  float sBottom = host_.GetFramebufferHeightF() - sTop;

  {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    // Render a background quad from min depth at the top to max depth along the bottom.
    host_.SetDiffuse(0xFF440044);

    float z_top = min_val;
    float z_bottom = max_val;

    vector_t ul;
    vector_t screen_point = {sLeft, sTop, 0.0f, 1.0f};
    unproject_point(ul, screen_point, z_top);

    vector_t ur;
    screen_point[0] = sRight;
    unproject_point(ur, screen_point, z_top);

    vector_t lr;
    screen_point[1] = sBottom;
    unproject_point(lr, screen_point, z_bottom);

    vector_t ll;
    screen_point[0] = sLeft;
    unproject_point(ll, screen_point, z_bottom);

    host_.SetVertex(ul[0], ul[1], z_top, 1.0f);
    host_.SetVertex(ur[0], ur[1], z_top, 1.0f);
    host_.SetVertex(lr[0], lr[1], z_bottom, 1.0f);
    host_.SetVertex(ll[0], ll[1], z_bottom, 1.0f);
    host_.End();
  }

  auto layout = GetExplicitBoxLayout(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());

  // Render quads at various depths along the center of the screen.
  {
    auto box = [this, &unproject_point](float left, float top, float right, float bottom, float z) {
      host_.SetDiffuse(0xFFAA11AA);
      vector_t ul;
      vector_t screen_point = {left, top, 0.0f, 1.0f};
      unproject_point(ul, screen_point, z);

      vector_t ur;
      screen_point[0] = right;
      unproject_point(ur, screen_point, z);

      vector_t lr;
      screen_point[1] = bottom;
      unproject_point(lr, screen_point, z);

      vector_t ll;
      screen_point[0] = left;
      unproject_point(ll, screen_point, z);

      host_.SetVertex(ul[0], ul[1], z, 1.0f);
      host_.SetVertex(ur[0], ur[1], z, 1.0f);
      host_.SetVertex(lr[0], lr[1], z, 1.0f);
      host_.SetVertex(ll[0], ll[1], z, 1.0f);
    };
    auto left = static_cast<float>(layout.first_box_left);
    const auto top = static_cast<float>(layout.top);
    const auto box_width = static_cast<float>(layout.box_width);
    const auto box_height = static_cast<float>(layout.box_height);

    const float kZValues[] = {
        min_val, min_val + kEpsilon, ref_val - kEpsilon, ref_val, ref_val + kEpsilon, max_val - kEpsilon, max_val,
    };

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    for (auto z : kZValues) {
      box(left, top, left + box_width, top + box_height, z);
      left += static_cast<float>(layout.spacing + layout.box_width);
    }
    host_.End();
  }

  // The zeta buffer is configured by pbkit to be 32-bpp. This is independent of the actual surface format being used,
  // and is tied to the tile assignment. Rather than modify tiling, a 32-bpp pitch is used.
  const uint32_t texture_pitch = host_.GetFramebufferWidth() * 4;

#ifdef DEBUG_DUMP_DEPTH_TEXTURE
  if (allow_saving_) {
    std::string z_buffer_name = name + "_DT";
    const uint32_t bpp = depth_format == NV097_SET_SURFACE_FORMAT_ZETA_Z16 ? 16 : 32;

    host_.SaveRawTexture(output_dir_, z_buffer_name, host_.GetTextureMemory(), host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight(), texture_pitch, bpp);
  }
#endif

  Pushbuffer::Begin();
  // Restore the depth buffer.
  Pushbuffer::Push(NV097_SET_SURFACE_ZETA_OFFSET, 0);
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_ZETA, kDefaultDMAZetaChannel);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();

  // Clear the visible part.
  host_.ClearColorRegion(0xFE443333);

  // Render a quad using the zeta buffer as a shadow map applied to the diffuse color.
  // The texture map is used as a color source and will either be 0xFFFFFFFF or 0x00000000 for any given texel.
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  auto &stage = host_.GetTextureStage(0);
  PGRAPHDiffToken diff_token(true, false);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_SHADOW_COMPARE_FUNC, shadow_comp_function);
  Pushbuffer::End();
  diff_token.DumpDiff();

  host_.SetShaderStageProgram(mode);
  stage.SetFormat(GetTextureFormatInfo(texture_format));
  stage.SetTextureDimensions(1, 1, 1);
  stage.SetImageDimensions(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetTextureStageEnabled(0, true);
  host_.SetupTextureStages();

  // Override the texture-format dependent pitch since it is governed by the zeta buffer tiling strategy which has not
  // been updated.
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_TEXTURE_CONTROL1, texture_pitch << 16);
  Pushbuffer::End();

  float projected_ref_val = ref_val;
  {
    // The comparison value needs to go through the same projection as the depth values themselves.
    vector_t projected_point;
    vector_t world_point = {0.0f, 0.0f, projected_ref_val, 1.0f};
    project_point(projected_point, world_point);

    // There is a half texel offset difference between the shadow lookup and the actual location.
    projected_ref_val = projected_point[2];
  }

  {
    // The left/right coordinates match the depth buffer creation and the quad is centered on the screen so that the
    // rough centers of the known-value boxes can be tagged with triangles below.
    sTop = host_.GetFramebufferHeightF() * 0.2f;
    sBottom = host_.GetFramebufferHeightF() - sTop;

    const float z = 1.5f;
    vector_t ul;
    vector_t screen_point = {sLeft, sTop, 0.0f, 1.0f};
    unproject_point(ul, screen_point, z);

    vector_t lr;
    screen_point[0] = sRight;
    screen_point[1] = sBottom;
    unproject_point(lr, screen_point, z);

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0xFF2277FF);
    host_.SetTexCoord0(0.0f, 0.0f, projected_ref_val, 1.0f);
    host_.SetVertex(ul[0], ul[1], z, 1.0f);

    host_.SetTexCoord0(host_.GetFramebufferWidthF(), 0.0f, projected_ref_val, 1.0f);
    host_.SetVertex(lr[0], ul[1], z, 1.0f);

    host_.SetTexCoord0(host_.GetFramebufferWidthF(), host_.GetFramebufferHeightF(), projected_ref_val, 1.0f);
    host_.SetVertex(lr[0], lr[1], z, 1.0f);

    host_.SetTexCoord0(0.0, host_.GetFramebufferHeightF(), projected_ref_val, 1.0f);
    host_.SetVertex(ul[0], lr[1], z, 1.0f);
    host_.End();
  }

  // Render tiny triangles in the center of each explicit value box to make them visible regardless of the comparison.
  {
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetShaderStageProgram(TestHost::STAGE_NONE);
    host_.SetTextureStageEnabled(0, false);
    host_.SetupTextureStages();

    static constexpr uint32_t kMarkerColors[] = {
        0xFFFFAA00, 0xFFFF7700, 0xFFCC5500, 0xFF00FF00, 0xFF00AACC, 0xFF005577, 0xFF002266,
    };

    const float left_offset = static_cast<float>(layout.box_width) / 4.0f;
    const float mid_offset = left_offset * 2.0f;
    const float right_offset = mid_offset + left_offset;
    auto left = static_cast<float>(layout.first_box_left);

    const float top_offset = static_cast<float>(layout.box_height) / 4.0f;
    const float bottom_offset = top_offset * 2.0f;
    const float top = static_cast<float>(layout.top) + top_offset;
    const float bottom = static_cast<float>(layout.top) + bottom_offset;

    for (auto color : kMarkerColors) {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetDiffuse(color);

      vector_t pt;

      vector_t screen_point = {left + left_offset, bottom, 0.0f, 1.0f};
      unproject_point(pt, screen_point, 0.0f);
      host_.SetVertex(pt);

      screen_point[0] = left + mid_offset;
      screen_point[1] = top;
      unproject_point(pt, screen_point, 0.0f);
      host_.SetVertex(pt);

      screen_point[0] = left + right_offset;
      screen_point[1] = bottom;
      unproject_point(pt, screen_point, 0.0f);
      host_.SetVertex(pt);

      left += static_cast<float>(layout.spacing + layout.box_width);
      host_.End();
    }
  }

  pb_print("%s\n", name.c_str());
  pb_print("Rng %.02f-%.02f\n", min_val, max_val);
  pb_print("Ref: %.02f (0x%X)\n", ref_val, static_cast<uint32_t>(projected_ref_val));

  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureShadowComparatorTests::TestGrid(const GridScenario &scenario) {
  struct CellCompareInfo {
    uint32_t func;
    const char *label;
  };
  static constexpr CellCompareInfo kCellFuncs[2][3] = {
      {
          {NV097_SET_SHADOW_COMPARE_FUNC_LESS, "LT"},
          {NV097_SET_SHADOW_COMPARE_FUNC_LEQUAL, "LE"},
          {NV097_SET_SHADOW_COMPARE_FUNC_EQUAL, "EQ"},
      },
      {
          {NV097_SET_SHADOW_COMPARE_FUNC_GREATER, "GT"},
          {NV097_SET_SHADOW_COMPARE_FUNC_GEQUAL, "GE"},
          {NV097_SET_SHADOW_COMPARE_FUNC_NOTEQUAL, "NE"},
      },
  };

  static constexpr float kCellWidth = 170.0f;
  static constexpr float kCellHeight = 120.0f;
  static constexpr float kCellLefts[3] = {45.0f, 250.0f, 455.0f};
  static constexpr float kCellTops[2] = {100.0f, 275.0f};
  static constexpr int kLabelCols[3] = {10, 30, 51};

  host_.SetTextureStageEnabled(0, false);
  host_.SetSurfaceFormatImmediate(host_.GetColorBufferFormat(), TestHost::SZF_Z16, host_.GetFramebufferWidth(),
                                  host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(false);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();

  if (scenario.source == TexcoordSource::kExplicit) {
    host_.SetVertexShaderProgram(raw_value_shader_);
  } else {
    host_.SetVertexShaderProgram(nullptr);
    host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
    host_.SetDepthClip(0.0f, 65535.0f);
  }

  host_.PrepareDraw(0xFE112233);

  PrepareCompactDepthTexture(host_.GetTextureMemoryForStage(0), kCompactBoxCenter);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  auto &stage = host_.GetTextureStage(0);
  host_.SetShaderStageProgram(TestHost::STAGE_3D_PROJECTIVE);
  stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FIXED));
  stage.SetTextureDimensions(1, 1, 1);
  stage.SetImageDimensions(kCompactTexWidth, kCompactTexHeight);
  stage.SetUWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
  stage.SetVWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
  if (scenario.linear_filter) {
    stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
  } else {
    stage.SetFilter();
  }

  TextureStage::TexGen texgen_mode = TextureStage::TG_DISABLE;
  bool matrix_enable = false;
  switch (scenario.source) {
    case TexcoordSource::kExplicit:
    case TexcoordSource::kCPU:
      break;
    case TexcoordSource::kMatrix:
      matrix_enable = true;
      break;
    case TexcoordSource::kObjectLinear:
      texgen_mode = TextureStage::TG_OBJECT_LINEAR;
      matrix_enable = true;
      break;
    case TexcoordSource::kEyeLinear:
      texgen_mode = TextureStage::TG_EYE_LINEAR;
      matrix_enable = true;
      break;
  }
  stage.SetTexgenS(texgen_mode);
  stage.SetTexgenT(texgen_mode);
  stage.SetTexgenR(texgen_mode);
  stage.SetTexgenQ(texgen_mode);
  stage.SetTextureMatrixEnable(matrix_enable);

  if (texgen_mode != TextureStage::TG_DISABLE) {
    Pushbuffer::Begin();
    Pushbuffer::PushF(NV097_SET_TEXGEN_PLANE_S, 1.0f, 0.0f, 0.0f, 0.0f);
    Pushbuffer::PushF(NV097_SET_TEXGEN_PLANE_T, 0.0f, 1.0f, 0.0f, 0.0f);
    Pushbuffer::PushF(NV097_SET_TEXGEN_PLANE_R, 0.0f, 0.0f, 1.0f, 0.0f);
    Pushbuffer::PushF(NV097_SET_TEXGEN_PLANE_Q, 0.0f, 0.0f, 0.0f, 1.0f);
    Pushbuffer::End();
  }

  host_.SetTextureStageEnabled(0, true);
  host_.SetupTextureStages();

  matrix4_t composite;
  matrix4_t inv_mv;
  static constexpr float kWorldZTop = -3.0f;
  static constexpr float kWorldZBottom = 5.0f;
  float sz_top = 0.0f;
  float sz_bot = 1.0f;
  if (scenario.source != TexcoordSource::kExplicit) {
    matrix4_t mv;
    matrix4_t proj;
    MatrixCopyMatrix(mv, host_.GetFixedFunctionModelViewMatrix());
    MatrixCopyMatrix(proj, host_.GetFixedFunctionProjectionMatrix());
    XboxMath::BuildCompositeMatrix(mv, proj, composite);
    XboxMath::MatrixInvert(mv, inv_mv);

    vector_t p_top;
    vector_t p_bot;
    vector_t w_top = {0.0f, 0.0f, kWorldZTop, 1.0f};
    vector_t w_bot = {0.0f, 0.0f, kWorldZBottom, 1.0f};
    host_.ProjectPoint(p_top, w_top);
    host_.ProjectPoint(p_bot, w_bot);
    sz_top = p_top[2];
    sz_bot = p_bot[2];
  }

  for (uint32_t row = 0; row < 2; ++row) {
    const float top = kCellTops[row];
    const float bottom = top + kCellHeight;
    for (uint32_t col = 0; col < 3; ++col) {
      const float left = kCellLefts[col];
      const float right = left + kCellWidth;
      const auto &info = kCellFuncs[row][col];

      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_SHADOW_COMPARE_FUNC, info.func);
      Pushbuffer::End();

      if (scenario.source == TexcoordSource::kExplicit) {
        const float z = 1.5f;
        const float ql = scenario.q_left;
        const float qr = scenario.q_right;
        host_.Begin(TestHost::PRIMITIVE_QUADS);
        host_.SetDiffuse(0xFF2277FF);

        host_.SetTexCoord0(scenario.u_min * ql, scenario.v_min * ql, scenario.r_left, ql);
        host_.SetVertex(left, top, z, 1.0f);

        host_.SetTexCoord0(scenario.u_max * qr, scenario.v_min * qr, scenario.r_right, qr);
        host_.SetVertex(right, top, z, 1.0f);

        host_.SetTexCoord0(scenario.u_max * qr, scenario.v_max * qr, scenario.r_right, qr);
        host_.SetVertex(right, bottom, z, 1.0f);

        host_.SetTexCoord0(scenario.u_min * ql, scenario.v_max * ql, scenario.r_left, ql);
        host_.SetVertex(left, bottom, z, 1.0f);

        host_.End();
      } else {
        vector_t corners[4];
        vector_t screen_tl = {left, top, 0.0f, 1.0f};
        vector_t screen_tr = {right, top, 0.0f, 1.0f};
        vector_t screen_br = {right, bottom, 0.0f, 1.0f};
        vector_t screen_bl = {left, bottom, 0.0f, 1.0f};
        host_.UnprojectPoint(corners[0], screen_tl, kWorldZTop);
        host_.UnprojectPoint(corners[1], screen_tr, kWorldZTop);
        host_.UnprojectPoint(corners[2], screen_br, kWorldZBottom);
        host_.UnprojectPoint(corners[3], screen_bl, kWorldZBottom);

        matrix4_t cell_to_tex;
        MatrixSetIdentity(cell_to_tex);
        const float ax = static_cast<float>(kCompactTexWidth) / (right - left);
        const float bx = -left * ax;
        const float ay = static_cast<float>(kCompactTexHeight) / (bottom - top);
        const float by = -top * ay;
        const float az = (57344.0f - 24576.0f) / (sz_bot - sz_top);
        const float bz = 24576.0f - sz_top * az;
        cell_to_tex[0][0] = ax;
        cell_to_tex[3][0] = bx;
        cell_to_tex[1][1] = ay;
        cell_to_tex[3][1] = by;
        cell_to_tex[2][2] = az;
        cell_to_tex[3][2] = bz;

        matrix4_t light_mat;
        XboxMath::MatrixMultMatrix(composite, cell_to_tex, light_mat);

        if (scenario.source == TexcoordSource::kMatrix || scenario.source == TexcoordSource::kObjectLinear) {
          matrix4_t tex_mat;
          XboxMath::MatrixTranspose(light_mat, tex_mat);
          stage.SetTextureMatrix(tex_mat);
          host_.SetupTextureStages();
        } else if (scenario.source == TexcoordSource::kEyeLinear) {
          matrix4_t eye_light;
          XboxMath::MatrixMultMatrix(inv_mv, light_mat, eye_light);
          matrix4_t tex_mat;
          XboxMath::MatrixTranspose(eye_light, tex_mat);
          stage.SetTextureMatrix(tex_mat);
          host_.SetupTextureStages();
        }

        host_.Begin(TestHost::PRIMITIVE_QUADS);
        host_.SetDiffuse(0xFF2277FF);
        for (const auto &w : corners) {
          if (scenario.source == TexcoordSource::kCPU) {
            vector_t tc;
            XboxMath::VectorMultMatrix(w, light_mat, tc);
            host_.SetTexCoord0(tc[0], tc[1], tc[2], tc[3]);
          } else if (scenario.source == TexcoordSource::kMatrix) {
            host_.SetTexCoord0(w[0], w[1], w[2], 1.0f);
          }
          host_.SetVertex(w[0], w[1], w[2], 1.0f);
        }
        host_.End();
      }

      pb_printat(row == 0 ? 8 : 15, kLabelCols[col], (char *)"%s", info.label);
    }
  }

  pb_printat(0, 0, (char *)"%s", scenario.name);
  pb_printat(1, 0, (char *)"%s", scenario.subtitle);
  pb_draw_text_screen();

  FinishDraw(scenario.name);

  stage.SetTexgenS(TextureStage::TG_DISABLE);
  stage.SetTexgenT(TextureStage::TG_DISABLE);
  stage.SetTexgenR(TextureStage::TG_DISABLE);
  stage.SetTexgenQ(TextureStage::TG_DISABLE);
  stage.SetTextureMatrixEnable(false);
  stage.SetFilter();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetTextureStageEnabled(0, false);
  host_.SetupTextureStages();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_SHADOW_COMPARE_FUNC, NV097_SET_SHADOW_COMPARE_FUNC_NEVER);
  Pushbuffer::End();
}
