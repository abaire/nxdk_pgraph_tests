#include "fog_exceptional_value_tests.h"

#include <pbkit/pbkit.h>

#include <cstdio>

#include "debug_output.h"
#include "fog_test_helpers.h"
#include "light.h"
#include "models/flat_mesh_grid_model.h"
#include "shaders/perspective_vertex_shader.h"
#include "test_host.h"

// clang-format off
static constexpr uint32_t kVertexShader[] = {
#include "projection_vertex_shader_no_lighting_explicit_fog.vshinc"
};
// clang-format on

// clang-format off
static constexpr uint32_t kRCPFogVertexShader[] = {
#include "projection_vertex_shader_no_lighting_rcp_fog.vshinc"
};
// clang-format on

static constexpr float kFogStart = 1.0f;
static constexpr float kFogEnd = 200.0f;

using namespace FogTestHelpers;

static constexpr uint32_t kFogColor = 0xDD0000FF;

static constexpr vector_t kDiffuseUL{0.25f, 0.5f, 0.5f, 1.f};
static constexpr vector_t kDiffuseUR{0.25f, 0.25f, 0.75f, 1.f};
static constexpr vector_t kDiffuseLR{0.25f, 0.f, 1.f, 1.f};
static constexpr vector_t kDiffuseLL{0.25f, 0.75f, 0.25f, 1.f};

// Specular alpha is used for NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA
static constexpr vector_t kSpecularUL{0.f, 0.f, 0.f, 0.f};
static constexpr vector_t kSpecularUR{0.f, 0.f, 0.f, 1.f};
static constexpr vector_t kSpecularLR{0.f, 0.f, 0.f, 0.75f};
static constexpr vector_t kSpecularLL{0.f, 0.f, 0.f, 0.25f};

// Infinities
static constexpr uint32_t kPositiveInfinity = 0x7F800000;
static constexpr uint32_t kNegativeInfinity = 0xFF800000;
// Quiet NaN on x86
static constexpr uint32_t kPositiveNaNQuiet = 0x7FC00000;
static constexpr uint32_t kNegativeNaNQuiet = 0xFFC00000;
// Signalling NaN on x86
static constexpr uint32_t kPositiveNaNSignaling = 0x7F800001;
static constexpr uint32_t kNegativeNaNSignaling = 0xFF800001;
// Max normal
static constexpr uint32_t kPositiveMax = 0x7F7FFFFF;
static constexpr uint32_t kNegativeMax = 0xFF7FFFFF;
// Min normal
static constexpr uint32_t kPositiveMinNorm = 0x00800000;
static constexpr uint32_t kNegativeMinNorm = 0x80800000;
// Max subnormal
static constexpr uint32_t kPositiveMaxSubnorm = 0x007FFFFF;
static constexpr uint32_t kNegativeMaxSubnorm = 0x807FFFFF;
// Min subnormal
static constexpr uint32_t kPositiveMinSubnorm = 0x00000001;
static constexpr uint32_t kNegativeMinSubnorm = 0x80000001;

struct FogEntry {
  std::string name;
  uint32_t int_value;
};

static const FogEntry kFogValues[] = {
    {"0", 0},
    {"1", 0x3f800000},
    {"10", 0x41200000},
    {"100", 0x42c80000},
    {"1000", 0x447a0000},
    {"-1.24", 0xbf9eb852},
    {"-10.75", 0xc12c0000},
    {"Inf", kPositiveInfinity},
    {"-Inf", kNegativeInfinity},
    {"NanQ", kPositiveNaNQuiet},
    {"-NanQ", kNegativeNaNQuiet},
    {"NanS", kPositiveNaNSignaling},
    {"-NanS", kNegativeNaNSignaling},
    {"Max", kPositiveMax},
    {"-Max", kNegativeMax},
    {"MinNorm", kPositiveMinNorm},
    {"-MinNorm", kNegativeMinNorm},
    {"MaxSubn", kPositiveMaxSubnorm},
    {"-MaxSubn", kNegativeMaxSubnorm},
    {"MinSubn", kPositiveMinSubnorm},
    {"-MinSubn", kNegativeMinSubnorm},
};

static constexpr uint32_t kFogModes[] = {
    NV097_SET_FOG_MODE_V_LINEAR,  NV097_SET_FOG_MODE_V_EXP,      NV097_SET_FOG_MODE_V_EXP2,
    NV097_SET_FOG_MODE_V_EXP_ABS, NV097_SET_FOG_MODE_V_EXP2_ABS, NV097_SET_FOG_MODE_V_LINEAR_ABS,
};

static constexpr uint32_t kFogGenModes[] = {
    NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA,
    // TODO(214): Radial cases are non-deterministic
    // NV097_SET_FOG_GEN_MODE_V_RADIAL,
    NV097_SET_FOG_GEN_MODE_V_PLANAR,
    NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR,
    NV097_SET_FOG_GEN_MODE_V_FOG_X,
};

static constexpr char kFactorQuantizationTestName[] = "FogQuant-linear";
static constexpr char kSpecialValueMultiplierTestName[] = "InfNaNMul-fog_x";
static constexpr char kVshFogMixedTestPrefix[] = "VshFogMix-";
static constexpr char kVshFogMixedZeroMultiplierTestPrefix[] = "VshFogMix0-";
static constexpr char kVshFogLargeSmallWTestPrefix[] = "VshFogBigW-";

static constexpr uint32_t kVshFogLargeSmallWFogModes[] = {NV097_SET_FOG_MODE_V_LINEAR, NV097_SET_FOG_MODE_V_EXP};

//! Mixes between the output pixel color and the fog color using the fog alpha value.
static void SetFogMixFinalCombiner(TestHost& host) {
  host.SetFinalCombiner0(TestHost::SRC_FOG, true, false, TestHost::SRC_DIFFUSE, false, false, TestHost::SRC_FOG, false,
                         false);
  host.SetFinalCombiner1(TestHost::SRC_ZERO, false, false, TestHost::SRC_ZERO, false, false, TestHost::SRC_DIFFUSE,
                         true, false, /*specular_add_invert_r0*/ false, /* specular_add_invert_v1*/ false,
                         /* specular_clamp */ true);
}

static std::string MakeTestName(uint32_t fog_mode, uint32_t gen_mode) {
  std::string ret = "FogExc-";
  ret += FogModeName(fog_mode);

  switch (gen_mode) {
    case NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA:
      ret += "-spec_alpha";
      break;
    case NV097_SET_FOG_GEN_MODE_V_RADIAL:
      ret += "-radial";
      break;
    case NV097_SET_FOG_GEN_MODE_V_PLANAR:
      ret += "-planar";
      break;
    case NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR:
      ret += "-abs_planar";
      break;
    case NV097_SET_FOG_GEN_MODE_V_FOG_X:
      ret += "-fog_x";
      break;
    default:
      ASSERT(!"Unhandled fog gen mode");
  }

  return std::move(ret);
}

/**
 * @tc FogExc-exp-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR.
 *
 * @tc FogExc-exp-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X.
 *
 * @tc FogExc-exp-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_PLANAR.
 *
 * @tc FogExc-exp-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_RADIAL.
 *
 * @tc FogExc-exp-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA.
 *
 * @tc FogExc-exp2-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR.
 *
 * @tc FogExc-exp2-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X.
 *
 * @tc FogExc-exp2-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR.
 *
 * @tc FogExc-exp2-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL.
 *
 * @tc FogExc-exp2-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA.
 *
 * @tc FogExc-exp2_abs-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR.
 *
 * @tc FogExc-exp2_abs-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X.
 *
 * @tc FogExc-exp2_abs-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR.
 *
 * @tc FogExc-exp2_abs-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL.
 *
 * @tc FogExc-exp2_abs-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA.
 *
 * @tc FogExc-exp_abs-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR.
 *
 * @tc FogExc-exp_abs-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X.
 *
 * @tc FogExc-exp_abs-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR.
 *
 * @tc FogExc-exp_abs-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL.
 *
 * @tc FogExc-exp_abs-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA.
 *
 * @tc FogExc-linear-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR.
 *
 * @tc FogExc-linear-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X.
 *
 * @tc FogExc-linear-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR.
 *
 * @tc FogExc-linear-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL.
 *
 * @tc FogExc-linear-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA.
 *
 * @tc FogExc-linear_abs-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR.
 *
 * @tc FogExc-linear_abs-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X.
 *
 * @tc FogExc-linear_abs-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR.
 *
 * @tc FogExc-linear_abs-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL.
 *
 * @tc FogExc-linear_abs-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA.
 *
 * @tc RCP-FogExc-exp-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_RADIAL. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2_abs-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2_abs-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2_abs-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2_abs-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp2_abs-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp_abs-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp_abs-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp_abs-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp_abs-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-exp_abs-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear_abs-abs_planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear_abs-fog_x
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear_abs-planar
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear_abs-radial
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The vertex shader uses RCP to determine the fog value.
 *
 * @tc RCP-FogExc-linear_abs-spec_alpha
 *     Tests various fog values with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The vertex shader uses RCP to determine the fog value.
 *
 * @tc INF-FogExc-exp-abs_planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. The multiplier 0 quads in the bias -1 and bias 1 rows are fully
 *     fogged (solid fog color); every other quad is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp-fog_x
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. Each row uses the bias listed on the right edge of the screen and each column the
 *     multiplier listed above the quad. The multiplier 0 quads in the bias -1 and bias 1 rows are fully fogged (solid
 *     fog color); every other quad is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp-planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. Each row uses the bias listed on the right edge of the screen and each column
 *     the multiplier listed above the quad. The multiplier 0 quads in the bias -1 and bias 1 rows are fully fogged
 *     (solid fog color); every other quad is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc INF-FogExc-exp-spec_alpha
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. The multiplier 0 quads in the bias -1 and bias 1 rows are fully
 *     fogged (solid fog color); every other quad is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp2-abs_planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0
 *     quad in the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp2-fog_x
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. Each row uses the bias listed on the right edge of the screen and each column the
 *     multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0 quad in
 *     the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp2-planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. Each row uses the bias listed on the right edge of the screen and each column
 *     the multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0 quad
 *     in the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp2-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc INF-FogExc-exp2-spec_alpha
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0
 *     quad in the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp2_abs-abs_planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0
 *     quad in the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp2_abs-fog_x
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. Each row uses the bias listed on the right edge of the screen and each column the
 *     multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0 quad in
 *     the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp2_abs-planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. Each row uses the bias listed on the right edge of the screen and each column
 *     the multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0 quad
 *     in the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp2_abs-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc INF-FogExc-exp2_abs-spec_alpha
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0
 *     quad in the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp_abs-abs_planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0
 *     quad in the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp_abs-fog_x
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. Each row uses the bias listed on the right edge of the screen and each column the
 *     multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0 quad in
 *     the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp_abs-planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. Each row uses the bias listed on the right edge of the screen and each column
 *     the multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0 quad
 *     in the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-exp_abs-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc INF-FogExc-exp_abs-spec_alpha
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is fully fogged (solid fog color) except the multiplier 0
 *     quad in the bias 1.5 row, which is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-linear-abs_planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is unfogged. The image is identical for every fog
 *     generation mode.
 *
 * @tc INF-FogExc-linear-fog_x
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. Each row uses the bias listed on the right edge of the screen and each column the
 *     multiplier listed above the quad. Every quad is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-linear-planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. Each row uses the bias listed on the right edge of the screen and each column
 *     the multiplier listed above the quad. Every quad is unfogged. The image is identical for every fog generation
 *     mode.
 *
 * @tc INF-FogExc-linear-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc INF-FogExc-linear-spec_alpha
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is unfogged. The image is identical for every fog
 *     generation mode.
 *
 * @tc INF-FogExc-linear_abs-abs_planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is unfogged. The image is identical for every fog
 *     generation mode.
 *
 * @tc INF-FogExc-linear_abs-fog_x
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. Each row uses the bias listed on the right edge of the screen and each column the
 *     multiplier listed above the quad. Every quad is unfogged. The image is identical for every fog generation mode.
 *
 * @tc INF-FogExc-linear_abs-planar
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. Each row uses the bias listed on the right edge of the screen and each column
 *     the multiplier listed above the quad. Every quad is unfogged. The image is identical for every fog generation
 *     mode.
 *
 * @tc INF-FogExc-linear_abs-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc INF-FogExc-linear_abs-spec_alpha
 *     A vertex program writes oFog = +inf with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. Each row uses the bias listed on the right edge of the screen and each
 *     column the multiplier listed above the quad. Every quad is unfogged. The image is identical for every fog
 *     generation mode.
 *
 * @tc NaN-FogExc-exp-abs_planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and
 *     the multiplier above each quad.
 *
 * @tc NaN-FogExc-exp-fog_x
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the
 *     multiplier above each quad.
 *
 * @tc NaN-FogExc-exp-planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the
 *     multiplier above each quad.
 *
 * @tc NaN-FogExc-exp-radial
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the
 *     multiplier above each quad.
 *
 * @tc NaN-FogExc-exp-spec_alpha
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp2-abs_planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp2-fog_x
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc NaN-FogExc-exp2-planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp2-radial
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp2-spec_alpha
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp2_abs-abs_planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp2_abs-fog_x
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc NaN-FogExc-exp2_abs-planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp2_abs-radial
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp2_abs-spec_alpha
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp_abs-abs_planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp_abs-fog_x
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc NaN-FogExc-exp_abs-planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp_abs-radial
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-exp_abs-spec_alpha
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-linear-abs_planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-linear-fog_x
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc NaN-FogExc-linear-planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-linear-radial
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-linear-spec_alpha
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-linear_abs-abs_planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-linear_abs-fog_x
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc NaN-FogExc-linear_abs-planar
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-linear_abs-radial
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc NaN-FogExc-linear_abs-spec_alpha
 *     Tests NaN fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc FogQuant-linear
 *     A vertex program writes oFog = 0 with fog mode NV097_SET_FOG_MODE_V_LINEAR, fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X, a multiplier of 0 and a bias of 1 + (k + offset) / 255. Each row uses a base step
 *     k (0, 127, 254) and the columns add an offset of 0 or 0.75. The final combiner outputs the fog alpha as grey, and
 *     the red channel read back from the center of each quad is printed above it. Both quads in a row read back k.
 *
 * @tc InfNaNMul-fog_x
 *     Fog generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X with a bias of 1.375. Each column uses the fog mode labeled
 *     above it (exp, exp2, exp_abs, exp2_abs, linear, linear_abs). Each row uses a vertex program that writes the oFog
 *     value and a fog multiplier given by its label: 0 * 0 (reference), +inf * 0, -inf * 0, quiet NaN * 0, signaling
 *     NaN (0x7F800001) * 0, +inf * 1 and -inf * 1. The final combiner outputs the fog alpha as grey, and the red
 *     channel read back from the center of each quad is printed to its right. The reference row reads 64, 180, 64, 180,
 *     95, 95. In the four exponential modes the +inf * 0, -inf * 0 and signaling NaN * 0 rows match the reference row;
 *     in both linear modes they read 255. The quiet NaN * 0, +inf * 1 and -inf * 1 rows all read 255, 0, 0, 0, 255,
 *     255.
 *
 * @tc VshFogMix-exp
 *     A passthrough vertex program copies the per-vertex fog coordinate to oFog, with fog mode
 *     NV097_SET_FOG_MODE_V_EXP, fog generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X, w = 1, fog multiplier -1/60 and
 *     bias 1.5. Each quad's left edge vertices have a finite fog value: 0 in the "U" row (chosen to be unfogged) and
 *     60 in the "F" row (chosen to be fully fogged). The right edge vertices use the value labeled above the column:
 *     the same finite value ("ref"), +inf, -inf, quiet NaN (0x7FC00000) or signaling NaN (0x7F800001). The final
 *     combiner outputs the fog alpha as grey, and the red channel of the leftmost and rightmost pixel of each quad
 *     is printed below it.
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The ref quads read 255 (U) and 0 (F). Every quad with an infinite
 *     or NaN right edge reads 255 in both rows, regardless of the finite value on its left edge.
 *
 * @tc VshFogMix-exp2
 *     A passthrough vertex program copies the per-vertex fog coordinate to oFog, with fog mode
 *     NV097_SET_FOG_MODE_V_EXP2, fog generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X, w = 1, fog multiplier -1/60 and
 *     bias 1.5. Each quad's left edge vertices have a finite fog value: 0 in the "U" row (chosen to be unfogged) and
 *     60 in the "F" row (chosen to be fully fogged). The right edge vertices use the value labeled above the column:
 *     the same finite value ("ref"), +inf, -inf, quiet NaN (0x7FC00000) or signaling NaN (0x7F800001). The final
 *     combiner outputs the fog alpha as grey, and the red channel of the leftmost and rightmost pixel of each quad
 *     is printed below it.
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The ref quads read 255 (U) and 0 (F). Every quad with an infinite
 *     or NaN right edge reads 0 in both rows, regardless of the finite value on its left edge.
 *
 * @tc VshFogMix-exp2_abs
 *     A passthrough vertex program copies the per-vertex fog coordinate to oFog, with fog mode
 *     NV097_SET_FOG_MODE_V_EXP2_ABS, fog generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X, w = 1, fog multiplier -1/60
 *     and bias 1.5. Each quad's left edge vertices have a finite fog value: 0 in the "U" row (chosen to be unfogged)
 *     and 60 in the "F" row (chosen to be fully fogged). The right edge vertices use the value labeled above the
 *     column: the same finite value ("ref"), +inf, -inf, quiet NaN (0x7FC00000) or signaling NaN (0x7F800001). The
 *     final combiner outputs the fog alpha as grey, and the red channel of the leftmost and rightmost pixel of each
 *     quad is printed below it.
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The ref quads read 255 (U) and 0 (F). Every quad with an infinite
 *     or NaN right edge reads 0 in both rows, regardless of the finite value on its left edge.
 *
 * @tc VshFogMix-exp_abs
 *     A passthrough vertex program copies the per-vertex fog coordinate to oFog, with fog mode
 *     NV097_SET_FOG_MODE_V_EXP_ABS, fog generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X, w = 1, fog multiplier -1/60
 *     and bias 1.5. Each quad's left edge vertices have a finite fog value: 0 in the "U" row (chosen to be unfogged)
 *     and 60 in the "F" row (chosen to be fully fogged). The right edge vertices use the value labeled above the
 *     column: the same finite value ("ref"), +inf, -inf, quiet NaN (0x7FC00000) or signaling NaN (0x7F800001). The
 *     final combiner outputs the fog alpha as grey, and the red channel of the leftmost and rightmost pixel of each
 *     quad is printed below it.
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The ref quads read 255 (U) and 0 (F). Every quad with an infinite
 *     or NaN right edge reads 0 in both rows, regardless of the finite value on its left edge.
 *
 * @tc VshFogMix-linear
 *     A passthrough vertex program copies the per-vertex fog coordinate to oFog, with fog mode
 *     NV097_SET_FOG_MODE_V_LINEAR, fog generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X, w = 1, fog multiplier -1/60
 *     and bias 2. Each quad's left edge vertices have a finite fog value: 0 in the "U" row (chosen to be unfogged)
 *     and 60 in the "F" row (chosen to be fully fogged). The right edge vertices use the value labeled above the
 *     column: the same finite value ("ref"), +inf, -inf, quiet NaN (0x7FC00000) or signaling NaN (0x7F800001). The
 *     final combiner outputs the fog alpha as grey, and the red channel of the leftmost and rightmost pixel of each
 *     quad is printed below it.
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The ref quads read 255 (U) and 0 (F). Every quad with an infinite
 *     or NaN right edge reads 255 in both rows, regardless of the finite value on its left edge.
 *
 * @tc VshFogMix-linear_abs
 *     A passthrough vertex program copies the per-vertex fog coordinate to oFog, with fog mode
 *     NV097_SET_FOG_MODE_V_LINEAR_ABS, fog generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X, w = 1, fog multiplier
 *     -1/60 and bias 2. Each quad's left edge vertices have a finite fog value: 0 in the "U" row (chosen to be
 *     unfogged) and 60 in the "F" row (chosen to be fully fogged). The right edge vertices use the value labeled
 *     above the column: the same finite value ("ref"), +inf, -inf, quiet NaN (0x7FC00000) or signaling NaN
 *     (0x7F800001). The final combiner outputs the fog alpha as grey, and the red channel of the leftmost and
 *     rightmost pixel of each quad is printed below it.
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The ref quads read 255 (U) and 0 (F). Every quad with an infinite
 *     or NaN right edge reads 255 in both rows, regardless of the finite value on its left edge.
 *
 * @tc VshFogMix0-exp
 *     The VshFogMix-exp setup with fog multiplier 0 and a finite fog value of 0 on the left edge of every quad. The
 *     "U" row uses bias 1.5 (chosen to be unfogged) and the "F" row uses bias 0.5 (chosen to be fully fogged).
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The +inf, -inf and signaling NaN quads match the ref quad of their
 *     row (255 in U, 0 in F). The quiet NaN quad reads 255 in both rows.
 *
 * @tc VshFogMix0-exp2
 *     The VshFogMix-exp2 setup with fog multiplier 0 and a finite fog value of 0 on the left edge of every quad. The
 *     "U" row uses bias 1.5 (chosen to be unfogged) and the "F" row uses bias 0.5 (chosen to be fully fogged).
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The +inf, -inf and signaling NaN quads match the ref quad of their
 *     row (255 in U, 0 in F). The quiet NaN quad reads 0 in both rows.
 *
 * @tc VshFogMix0-exp2_abs
 *     The VshFogMix-exp2_abs setup with fog multiplier 0 and a finite fog value of 0 on the left edge of every quad.
 *     The "U" row uses bias 1.5 (chosen to be unfogged) and the "F" row uses bias 0.5 (chosen to be fully fogged).
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The +inf, -inf and signaling NaN quads match the ref quad of their
 *     row (255 in U, 0 in F). The quiet NaN quad reads 0 in both rows.
 *
 * @tc VshFogMix0-exp_abs
 *     The VshFogMix-exp_abs setup with fog multiplier 0 and a finite fog value of 0 on the left edge of every quad.
 *     The "U" row uses bias 1.5 (chosen to be unfogged) and the "F" row uses bias 0.5 (chosen to be fully fogged).
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The +inf, -inf and signaling NaN quads match the ref quad of their
 *     row (255 in U, 0 in F). The quiet NaN quad reads 0 in both rows.
 *
 * @tc VshFogMix0-linear
 *     The VshFogMix-linear setup with fog multiplier 0 and a finite fog value of 0 on the left edge of every quad.
 *     The "U" row uses bias 2 (chosen to be unfogged) and the "F" row uses bias 0.5 (chosen to be fully fogged).
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The ref quads read 255 (U) and 0 (F). Every quad with an infinite
 *     or NaN right edge reads 255 in both rows.
 *
 * @tc VshFogMix0-linear_abs
 *     The VshFogMix-linear_abs setup with fog multiplier 0 and a finite fog value of 0 on the left edge of every
 *     quad. The "U" row uses bias 2 (chosen to be unfogged) and the "F" row uses bias 0.5 (chosen to be fully
 *     fogged).
 *     Every quad is a single solid level from its leftmost to its rightmost pixel; an infinite or NaN fog value on
 *     one edge sets the factor of the whole quad. The ref quads read 255 (U) and 0 (F). Every quad with an infinite
 *     or NaN right edge reads 255 in both rows.
 *
 * @tc VshFogBigW-exp
 *     A passthrough vertex program copies the per-vertex fog coordinate to oFog, with fog mode
 *     NV097_SET_FOG_MODE_V_EXP, fog generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X, fog params (1.5, -1/60, 0) and
 *     perspective correct interpolation enabled. Each triangle has its apex at the left and a vertical edge at the
 *     right; the two right vertices have oFog 6 and w = 1. Each row uses the apex oFog labeled above it (20, 3.0e38
 *     = 0x7F61B1E6, and the largest finite float 0x7F7FFFFF), and the apex has w = 1 in the left column and w = 0.25
 *     in the right column. The final combiner outputs the fog alpha as grey, and the red channel at the center of
 *     each triangle ("mid") and 1 pixel inside its right edge ("edge") is printed below it.
 *     Apex oFog 20 gives a ramp from dark at the apex to 84 at the right edge; with apex w = 0.25 the dark region
 *     extends further toward the right edge (mid 10 instead of 24, edge 83 instead of 84). With apex oFog 3.0e38 or
 *     0x7F7FFFFF every pixel of the triangle reads 0 (fully fogged) for both w = 1 and w = 0.25, including 1 pixel
 *     inside the right edge.
 *
 * @tc VshFogBigW-linear
 *     A passthrough vertex program copies the per-vertex fog coordinate to oFog, with fog mode
 *     NV097_SET_FOG_MODE_V_LINEAR, fog generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X, fog params (1.5, -1/60, 0)
 *     and perspective correct interpolation enabled. Each triangle has its apex at the left and a vertical edge at
 *     the right; the two right vertices have oFog 6 and w = 1. Each row uses the apex oFog labeled above it (20,
 *     3.0e38 = 0x7F61B1E6, and the largest finite float 0x7F7FFFFF), and the apex has w = 1 in the left column and w
 *     = 0.25 in the right column. The final combiner outputs the fog alpha as grey, and the red channel at the
 *     center of each triangle ("mid") and 1 pixel inside its right edge ("edge") is printed below it.
 *     Apex oFog 20 gives a ramp from dark at the apex to 101 at the right edge; with apex w = 0.25 the dark region
 *     extends further toward the right edge (mid 54 instead of 72, edge 101 in both). With apex oFog 3.0e38 or
 *     0x7F7FFFFF every pixel of the triangle reads 0 (fully fogged) for both w = 1 and w = 0.25, including 1 pixel
 *     inside the right edge.
 */
FogExceptionalValueTests::FogExceptionalValueTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Fog exceptional value", config) {
  for (auto fog_gen_mode : kFogGenModes) {
    for (auto fog_mode : kFogModes) {
      std::string name = MakeTestName(fog_mode, fog_gen_mode);
      tests_[name] = [this, name, fog_mode, fog_gen_mode]() { Test(name, fog_mode, fog_gen_mode, false); };

      std::string rcp_name = "RCP-";
      rcp_name += name;
      tests_[rcp_name] = [this, rcp_name, fog_mode, fog_gen_mode]() { Test(rcp_name, fog_mode, fog_gen_mode, true); };

      std::string inf_name = "INF-";
      inf_name += name;
      tests_[inf_name] = [this, inf_name, fog_mode, fog_gen_mode]() {
        TestParams(inf_name, fog_mode, fog_gen_mode, kPositiveInfinity);
      };

      std::string nan_name = "NaN-";
      nan_name += name;
      tests_[nan_name] = [this, nan_name, fog_mode, fog_gen_mode]() {
        TestParams(nan_name, fog_mode, fog_gen_mode, kPositiveNaNQuiet);
      };
    }
  }

  tests_[kFactorQuantizationTestName] = [this]() { TestFactorQuantization(kFactorQuantizationTestName); };
  tests_[kSpecialValueMultiplierTestName] = [this]() { TestSpecialValueMultiplier(kSpecialValueMultiplierTestName); };

  for (auto fog_mode : kFogModes) {
    std::string mixed_name = std::string(kVshFogMixedTestPrefix) + FogModeName(fog_mode);
    tests_[mixed_name] = [this, mixed_name, fog_mode]() { TestVshFogMixed(mixed_name, fog_mode, false); };

    std::string mixed_zero_name = std::string(kVshFogMixedZeroMultiplierTestPrefix) + FogModeName(fog_mode);
    tests_[mixed_zero_name] = [this, mixed_zero_name, fog_mode]() { TestVshFogMixed(mixed_zero_name, fog_mode, true); };
  }

  for (auto fog_mode : kVshFogLargeSmallWFogModes) {
    std::string name = std::string(kVshFogLargeSmallWTestPrefix) + FogModeName(fog_mode);
    tests_[name] = [this, name, fog_mode]() { TestVshFogLargeSmallW(name, fog_mode); };
  }
}

void FogExceptionalValueTests::Initialize() {
  TestSuite::Initialize();

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_FOG_ENABLE, true);
    Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);
    Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR);
    Pushbuffer::End();
  }

  // Just pass through the diffuse color.
  host_.SetCombinerControl(1);
  host_.SetInputColorCombiner(0, TestHost::SRC_DIFFUSE, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);
  host_.SetInputAlphaCombiner(0, TestHost::SRC_DIFFUSE, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  SetFogMixFinalCombiner(host_);
}

static std::shared_ptr<PerspectiveVertexShader> SetupVertexShader(TestHost& host, bool use_rcp_shader = false) {
  // Note: This could just as easily use the PassthroughVertexShader and specify all values via vertex vals, but a
  // transforming shader is used to better reproduce observed issues with Otogi:
  // https://github.com/xemu-project/xemu/issues/365
  float depth_buffer_max_value = host.GetMaxDepthBufferValue();
  auto shader = std::make_shared<PerspectiveVertexShader>(host.GetFramebufferWidth(), host.GetFramebufferHeight(), 0.0f,
                                                          depth_buffer_max_value, M_PI * 0.25f, 1.0f, 200.0f);
  if (use_rcp_shader) {
    shader->SetShader(kRCPFogVertexShader, sizeof(kRCPFogVertexShader));
  } else {
    shader->SetShader(kVertexShader, sizeof(kVertexShader));
  }
  shader->SetTransposeOnUpload();
  vector_t camera_position = {0.0f, 0.0f, -7.0f, 1.0f};
  vector_t camera_look_at = {0.0f, 0.0f, 0.0f, 1.0f};
  shader->LookAt(camera_position, camera_look_at);

  host.SetVertexShaderProgram(shader);

  return shader;
}

static void SetupFogParams(uint32_t fog_mode, uint32_t fog_gen_mode) {
  Pushbuffer::Begin();
  // Note: Fog color is ABGR and not ARGB
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kFogColor);

  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, fog_gen_mode);
  Pushbuffer::Push(NV097_SET_FOG_MODE, fog_mode);

  // Linear parameters.
  // TODO: Parameterize.
  // Right now these are just the near and far planes.
  // Exponential parameters.
  const float fog_density = 0.025f;

  static constexpr float LN_256 = 5.5452f;
  static constexpr float SQRT_LN_256 = 2.3548f;

  float bias_param = 0.0f;
  float multiplier_param = 1.0f;

  switch (fog_mode) {
    case NV097_SET_FOG_MODE_V_LINEAR:
    case NV097_SET_FOG_MODE_V_LINEAR_ABS:
      multiplier_param = -1.0f / (kFogEnd - kFogStart);
      bias_param = 1.0f + -kFogEnd * multiplier_param;
      break;

    case NV097_SET_FOG_MODE_V_EXP:
    case NV097_SET_FOG_MODE_V_EXP_ABS:
      bias_param = 1.5f;
      multiplier_param = -fog_density / (2.0f * LN_256);
      break;

    case NV097_SET_FOG_MODE_V_EXP2:
    case NV097_SET_FOG_MODE_V_EXP2_ABS:
      bias_param = 1.5f;
      multiplier_param = -fog_density / (2.0f * SQRT_LN_256);
      break;

    default:
      break;
  }

  // TODO: Figure out what the third parameter is. In all examples I've seen it's always been 0.
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, bias_param, multiplier_param, 0.0f);

  Pushbuffer::End();
}

void FogExceptionalValueTests::Test(const std::string& name, uint32_t fog_mode, uint32_t fog_gen_mode, bool use_rcp) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  auto shader = SetupVertexShader(host_, use_rcp);
  static constexpr auto kFogValueIndex = 120 - PerspectiveVertexShader::kShaderUserConstantOffset;

  SetupFogParams(fog_mode, fog_gen_mode);

  static constexpr uint32_t kBackgroundColor = 0xFF232623;
  host_.PrepareDraw(kBackgroundColor);

  static constexpr float kQuadWidth = 64.f;
  static constexpr float kQuadHeight = 64.f;
  static constexpr float kQuadZ = 0.f;

  auto unproject = [shader](vector_t& world_point, float x, float y, float z) {
    vector_t screen_point{x, y, z, 1.f};
    shader->UnprojectPoint(world_point, screen_point, z);
  };

  auto draw_quad = [this, unproject](float left, float top) {
    const auto right = left + kQuadWidth;
    const auto bottom = top + kQuadHeight;

    host_.Begin(TestHost::PRIMITIVE_QUADS);

    vector_t world_point{0.f, 0.f, 0.f, 1.f};

    host_.SetDiffuse(kDiffuseUL);
    host_.SetSpecular(kSpecularUL);
    host_.SetNormal(-0.099014754297667f, -0.099014754297667, -0.990147542976674f);
    unproject(world_point, left, top, kQuadZ);
    host_.SetVertex(world_point);

    host_.SetDiffuse(kDiffuseUR);
    host_.SetSpecular(kSpecularUR);
    host_.SetNormal(0.099014754297667f, -0.099014754297667, -0.990147542976674f);
    unproject(world_point, right, top, kQuadZ + 2.f);
    host_.SetVertex(world_point);

    host_.SetDiffuse(kDiffuseLR);
    host_.SetSpecular(kSpecularLR);
    host_.SetNormal(0.099014754297667f, 0.099014754297667, -0.990147542976674f);
    unproject(world_point, right, bottom, kQuadZ + 2.f);
    host_.SetVertex(world_point);

    host_.SetDiffuse(kDiffuseLL);
    host_.SetSpecular(kSpecularLL);
    host_.SetNormal(-0.099014754297667f, 0.099014754297667, -0.990147542976674f);
    unproject(world_point, left, bottom, kQuadZ);
    host_.SetVertex(world_point);

    host_.End();
  };

  static constexpr float kTopPadding = 70.f;
  static constexpr float kSidePadding = 48.f;
  static constexpr float kQuadSpacingH = 24.f;
  static constexpr float kQuadSpacingV = 38.f;

  const float right = host_.GetFramebufferWidthF() - (kSidePadding + kQuadWidth);
  float left = kSidePadding;
  float top = kTopPadding;
  int text_row = 1;
  int text_col = 2;

  for (auto& fog_entry : kFogValues) {
    // Set #fog_value
    shader->SetUniformF(kFogValueIndex, *(float*)(&fog_entry.int_value), 0.f, 0.f, 0.f);
    shader->PrepareDraw();

    draw_quad(left, top);

    pb_printat(text_row, text_col, "%s%s", use_rcp ? "1/" : "", fog_entry.name.c_str());

    left += kQuadWidth + kQuadSpacingH;
    text_col += 9;
    if (left >= right) {
      left = kSidePadding;
      top += kQuadHeight + kQuadSpacingV;
      text_row += 4;
      text_col = 2;
    }
  }

  pb_printat(0, 0, "%s\n", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}

void FogExceptionalValueTests::TestParams(const std::string& name, uint32_t fog_mode, uint32_t fog_gen_mode,
                                          uint32_t fog_test_value) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  auto shader = SetupVertexShader(host_, false);
  static constexpr auto kFogValueIndex = 120 - PerspectiveVertexShader::kShaderUserConstantOffset;
  shader->SetUniformF(kFogValueIndex, *(float*)(&fog_test_value), 0.f, 0.f, 0.f);
  shader->PrepareDraw();

  static constexpr uint32_t kBackgroundColor = 0xFF232623;
  host_.PrepareDraw(kBackgroundColor);

  static constexpr float kQuadWidth = 64.f;
  static constexpr float kQuadHeight = 64.f;
  static constexpr float kQuadZ = 0.f;

  auto unproject = [shader](vector_t& world_point, float x, float y, float z) {
    vector_t screen_point{x, y, z, 1.f};
    shader->UnprojectPoint(world_point, screen_point, z);
  };

  auto draw_quad = [this, unproject](float left, float top) {
    const auto right = left + kQuadWidth;
    const auto bottom = top + kQuadHeight;

    host_.Begin(TestHost::PRIMITIVE_QUADS);

    vector_t world_point{0.f, 0.f, 0.f, 1.f};

    host_.SetDiffuse(kDiffuseUL);
    host_.SetSpecular(kSpecularUL);
    host_.SetNormal(-0.099014754297667f, -0.099014754297667, -0.990147542976674f);
    unproject(world_point, left, top, kQuadZ);
    host_.SetVertex(world_point);

    host_.SetDiffuse(kDiffuseUR);
    host_.SetSpecular(kSpecularUR);
    host_.SetNormal(0.099014754297667f, -0.099014754297667, -0.990147542976674f);
    unproject(world_point, right, top, kQuadZ + 2.f);
    host_.SetVertex(world_point);

    host_.SetDiffuse(kDiffuseLR);
    host_.SetSpecular(kSpecularLR);
    host_.SetNormal(0.099014754297667f, 0.099014754297667, -0.990147542976674f);
    unproject(world_point, right, bottom, kQuadZ + 2.f);
    host_.SetVertex(world_point);

    host_.SetDiffuse(kDiffuseLL);
    host_.SetSpecular(kSpecularLL);
    host_.SetNormal(-0.099014754297667f, 0.099014754297667, -0.990147542976674f);
    unproject(world_point, left, bottom, kQuadZ);
    host_.SetVertex(world_point);

    host_.End();
  };

  Pushbuffer::Begin();
  // Note: Fog color is ABGR and not ARGB
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kFogColor);

  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, fog_gen_mode);
  Pushbuffer::Push(NV097_SET_FOG_MODE, fog_mode);
  Pushbuffer::End();

  static constexpr float kTopPadding = 70.f;
  static constexpr float kSidePadding = 48.f;
  static constexpr float kQuadSpacingH = 24.f;
  static constexpr float kQuadSpacingV = 38.f;

  const float right = host_.GetFramebufferWidthF() - (kSidePadding + kQuadWidth);
  float left = kSidePadding;
  float top = kTopPadding;
  static constexpr int kTextColStart = 5;
  static constexpr int kTextColAdvance = 9;
  static constexpr int kTextRowStart = 1;
  static constexpr int kTextRowAdvance = 4;
  int text_row = kTextRowStart;
  int text_col = kTextColStart;

  static constexpr float kFogDensity = 0.025f;
  static constexpr float LN_256 = 5.5452f;
  static constexpr float SQRT_LN_256 = 2.3548f;

  struct NamedValue {
    const char* name;
    float value;
  };
  static constexpr NamedValue kBiasValues[] = {{"-1", -1.f}, {"1", 1.f}, {"1.5", 1.5f}, {"1k", 1000.f}};
  static constexpr NamedValue kMultiplierValues[] = {
      {"Lin", -1.0f / (kFogEnd - kFogStart)},
      {"Exp", -kFogDensity / (2.0f * LN_256)},
      {"Exp2", -kFogDensity / (2.0f * SQRT_LN_256)},
      {"1", 1.f},
      {"0", 0.f},
      {"-1k", -1000.f},
  };

  for (auto& bias_param : kBiasValues) {
    for (auto& multiplier_param : kMultiplierValues) {
      Pushbuffer::Begin();
      Pushbuffer::PushF(NV097_SET_FOG_PARAMS, bias_param.value, multiplier_param.value, 0.0f);
      Pushbuffer::End();

      draw_quad(left, top);

      pb_printat(text_row, text_col, "%s", multiplier_param.name);

      left += kQuadWidth + kQuadSpacingH;
      text_col += kTextColAdvance;
      if (left >= right) {
        left = kSidePadding;
        top += kQuadHeight + kQuadSpacingV;
        text_row += kTextRowAdvance;
        text_col = kTextColStart;
      }
    }
  }

  text_row = kTextRowStart + 2;
  for (auto& bias_param : kBiasValues) {
    pb_printat(text_row, 54, "B %s", bias_param.name);
    text_row += kTextRowAdvance;
  }

  pb_printat(0, 0, "%s\n", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}

//! Draws an untextured quad at the given screen position through the perspective vertex shader.
static void DrawFlatQuad(TestHost& host, const std::shared_ptr<PerspectiveVertexShader>& shader, float left, float top,
                         float width, float height) {
  auto vertex = [&host, &shader](float x, float y) {
    vector_t screen_point{x, y, 0.f, 1.f};
    vector_t world_point{0.f, 0.f, 0.f, 1.f};
    shader->UnprojectPoint(world_point, screen_point, 0.f);
    host.SetVertex(world_point);
  };

  host.Begin(TestHost::PRIMITIVE_QUADS);
  host.SetDiffuse(1.f, 1.f, 1.f, 1.f);
  vertex(left, top);
  vertex(left + width, top);
  vertex(left + width, top + height);
  vertex(left, top + height);
  host.End();
}

//! Returns the red channel of the given backbuffer pixel. The caller must wait for the GPU to finish first.
static uint32_t ReadBackbufferRed(uint32_t x, uint32_t y) {
  auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  return (fb[y * pitch_pixels + x] >> 16) & 0xFF;
}

//! Configures the final combiner to output the fog alpha as an opaque grey value.
void FogExceptionalValueTests::TestFactorQuantization(const std::string& name) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  auto shader = SetupVertexShader(host_, false);
  static constexpr auto kFogValueIndex = 120 - PerspectiveVertexShader::kShaderUserConstantOffset;
  shader->SetUniformF(kFogValueIndex, 0.f, 0.f, 0.f, 0.f);
  shader->PrepareDraw();

  host_.PrepareDraw(0xFF402020);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0x00000000);
  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, NV097_SET_FOG_GEN_MODE_V_FOG_X);
  Pushbuffer::Push(NV097_SET_FOG_MODE, NV097_SET_FOG_MODE_V_LINEAR);
  Pushbuffer::End();
  SetFogAlphaFinalCombiner(host_);

  static constexpr uint32_t kSteps[] = {0, 127, 254};
  static constexpr float kOffsets[] = {0.f, 0.75f};
  static constexpr const char* kOffsetLabels[] = {"+0", "+.75"};

  // Each row occupies three text rows: a label row followed by a 40 pixel tall quad.
  static constexpr uint32_t kFirstTextRow = 2;
  static constexpr uint32_t kTextRowStride = 3;
  static constexpr uint32_t kFirstTextCol = 10;
  static constexpr uint32_t kTextColStride = 12;
  static constexpr float kQuadWidth = 100.f;
  static constexpr float kQuadHeight = 40.f;

  auto quad_left = [](uint32_t col) { return static_cast<float>(20 + 10 * (kFirstTextCol + col * kTextColStride)); };
  auto quad_top = [](uint32_t row) { return static_cast<float>(25 + 25 * (kFirstTextRow + row * kTextRowStride + 1)); };

  for (uint32_t row = 0; row < sizeof(kSteps) / sizeof(kSteps[0]); ++row) {
    for (uint32_t col = 0; col < sizeof(kOffsets) / sizeof(kOffsets[0]); ++col) {
      const float factor = (static_cast<float>(kSteps[row]) + kOffsets[col]) / 255.f;
      Pushbuffer::Begin();
      Pushbuffer::PushF(NV097_SET_FOG_PARAMS, 1.f + factor, 0.f, 0.f);
      Pushbuffer::End();
      DrawFlatQuad(host_, shader, quad_left(col), quad_top(row), kQuadWidth, kQuadHeight);
    }
  }

  host_.PBKitBusyWait();

  for (uint32_t row = 0; row < sizeof(kSteps) / sizeof(kSteps[0]); ++row) {
    const uint32_t text_row = kFirstTextRow + row * kTextRowStride;
    pb_printat(text_row, 0, "k=%d", kSteps[row]);
    for (uint32_t col = 0; col < sizeof(kOffsets) / sizeof(kOffsets[0]); ++col) {
      const auto x = static_cast<uint32_t>(quad_left(col) + kQuadWidth * 0.5f);
      const auto y = static_cast<uint32_t>(quad_top(row) + kQuadHeight * 0.5f);
      pb_printat(text_row, kFirstTextCol + col * kTextColStride, "%s %d", kOffsetLabels[col], ReadBackbufferRed(x, y));
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Fog factor (k + offset) / 255, read back value");
  pb_draw_text_screen();

  FinishDraw(name);

  SetFogMixFinalCombiner(host_);
}

void FogExceptionalValueTests::TestSpecialValueMultiplier(const std::string& name) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  auto shader = SetupVertexShader(host_, false);
  static constexpr auto kFogValueIndex = 120 - PerspectiveVertexShader::kShaderUserConstantOffset;

  host_.PrepareDraw(0xFF402020);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0x00000000);
  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, NV097_SET_FOG_GEN_MODE_V_FOG_X);
  Pushbuffer::End();
  SetFogAlphaFinalCombiner(host_);

  // Gives a partially fogged result for a fog value of 0 in every fog mode.
  static constexpr float kBias = 1.375f;

  struct Row {
    const char* label;
    uint32_t fog_value;
    float multiplier;
  };
  static constexpr Row kRows[] = {
      {"0*0", 0, 0.f},
      {"Inf*0", kPositiveInfinity, 0.f},
      {"-Inf*0", kNegativeInfinity, 0.f},
      {"NanQ*0", kPositiveNaNQuiet, 0.f},
      {"NanS*0", kPositiveNaNSignaling, 0.f},
      {"Inf*1", kPositiveInfinity, 1.f},
      {"-Inf*1", kNegativeInfinity, 1.f},
  };
  struct Column {
    const char* label;
    uint32_t fog_mode;
  };
  static constexpr Column kColumns[] = {
      {"exp", NV097_SET_FOG_MODE_V_EXP},         {"exp2", NV097_SET_FOG_MODE_V_EXP2},
      {"exp_abs", NV097_SET_FOG_MODE_V_EXP_ABS}, {"exp2abs", NV097_SET_FOG_MODE_V_EXP2_ABS},
      {"lin", NV097_SET_FOG_MODE_V_LINEAR},      {"lin_abs", NV097_SET_FOG_MODE_V_LINEAR_ABS},
  };
  static constexpr uint32_t kNumRows = sizeof(kRows) / sizeof(kRows[0]);
  static constexpr uint32_t kNumColumns = sizeof(kColumns) / sizeof(kColumns[0]);

  // Each row occupies one text row. The read back value is printed to the right of each quad.
  static constexpr uint32_t kFirstTextRow = 3;
  static constexpr uint32_t kFirstTextCol = 8;
  static constexpr uint32_t kTextColStride = 8;
  static constexpr uint32_t kValueTextColOffset = 4;
  static constexpr float kQuadWidth = 30.f;
  static constexpr float kQuadHeight = 20.f;

  auto quad_left = [](uint32_t col) { return static_cast<float>(20 + 10 * (kFirstTextCol + col * kTextColStride)); };
  auto quad_top = [](uint32_t row) { return static_cast<float>(25 + 25 * (kFirstTextRow + row)); };

  for (uint32_t row = 0; row < kNumRows; ++row) {
    shader->SetUniformF(kFogValueIndex, *reinterpret_cast<const float*>(&kRows[row].fog_value), 0.f, 0.f, 0.f);
    shader->PrepareDraw();
    for (uint32_t col = 0; col < kNumColumns; ++col) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_FOG_MODE, kColumns[col].fog_mode);
      Pushbuffer::PushF(NV097_SET_FOG_PARAMS, kBias, kRows[row].multiplier, 0.f);
      Pushbuffer::End();
      DrawFlatQuad(host_, shader, quad_left(col), quad_top(row), kQuadWidth, kQuadHeight);
    }
  }

  host_.PBKitBusyWait();

  for (uint32_t col = 0; col < kNumColumns; ++col) {
    pb_printat(kFirstTextRow - 1, kFirstTextCol + col * kTextColStride, "%s", kColumns[col].label);
  }
  for (uint32_t row = 0; row < kNumRows; ++row) {
    const uint32_t text_row = kFirstTextRow + row;
    pb_printat(text_row, 0, "%s", kRows[row].label);
    for (uint32_t col = 0; col < kNumColumns; ++col) {
      const auto x = static_cast<uint32_t>(quad_left(col) + kQuadWidth * 0.5f);
      const auto y = static_cast<uint32_t>(quad_top(row) + kQuadHeight * 0.5f);
      pb_printat(text_row, kFirstTextCol + col * kTextColStride + kValueTextColOffset, "%d", ReadBackbufferRed(x, y));
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "oFog * multiplier per row, bias 1.375");
  pb_draw_text_screen();

  FinishDraw(name);

  SetFogMixFinalCombiner(host_);
}

void FogExceptionalValueTests::TestVshFogMixed(const std::string& name, uint32_t fog_mode, bool zero_multiplier) {
  SetupVshFogAlpha(host_, fog_mode);
  host_.PrepareDraw(0xFF402020);

  const bool is_linear = fog_mode == NV097_SET_FOG_MODE_V_LINEAR || fog_mode == NV097_SET_FOG_MODE_V_LINEAR_ABS;
  // Bias that gives a factor of 1 for a finite fog value of 0 in this mode.
  const float unfogged_bias = is_linear ? 2.f : 1.5f;
  static constexpr float kMultiplier = -1.f / 60.f;
  static constexpr float kFoggedFiniteValue = 60.f;
  // Gives a factor of 0 in every mode when the multiplier is 0.
  static constexpr float kFoggedZeroMultiplierBias = 0.5f;

  struct Group {
    const char* label;
    float bias;
    float multiplier;
    float finite_fog;
  };
  Group groups[2];
  if (zero_multiplier) {
    groups[0] = {"U", unfogged_bias, 0.f, 0.f};
    groups[1] = {"F", kFoggedZeroMultiplierBias, 0.f, 0.f};
  } else {
    groups[0] = {"U", unfogged_bias, kMultiplier, 0.f};
    groups[1] = {"F", unfogged_bias, kMultiplier, kFoggedFiniteValue};
  }

  struct RightEdge {
    const char* label;
    //! If false, the right edge uses the group's finite fog value.
    bool exceptional;
    uint32_t bits;
  };
  static constexpr RightEdge kRightEdges[] = {
      {"ref", false, 0},
      {"Inf", true, kPositiveInfinity},
      {"-Inf", true, kNegativeInfinity},
      {"NanQ", true, kPositiveNaNQuiet},
      {"NanS", true, kPositiveNaNSignaling},
  };
  static constexpr uint32_t kNumRightEdges = sizeof(kRightEdges) / sizeof(kRightEdges[0]);

  // Each group is a row of quads that covers four text rows, followed by a row with the read back values. Each quad
  // starts at text column 2 + 12 * column.
  static constexpr uint32_t kFirstQuadTextRow = 3;
  static constexpr uint32_t kTextRowsPerGroup = 5;
  static constexpr uint32_t kQuadTextRows = 4;
  static constexpr uint32_t kQuadLeft = 40;
  static constexpr uint32_t kQuadSpacing = 120;
  static constexpr uint32_t kQuadWidth = 100;
  static constexpr uint32_t kQuadHeight = 25 * kQuadTextRows - 10;

  auto quad_text_row = [](uint32_t group) { return kFirstQuadTextRow + group * kTextRowsPerGroup; };
  auto quad_left = [](uint32_t column) { return kQuadLeft + kQuadSpacing * column; };
  auto quad_text_col = [&quad_left](uint32_t column) { return (quad_left(column) - 20) / 10; };
  auto quad_top = [&quad_text_row](uint32_t group) { return 25 + 25 * quad_text_row(group); };

  for (uint32_t g = 0; g < 2; ++g) {
    const auto& group = groups[g];
    SetFogParams(group.bias, group.multiplier);
    const uint32_t finite_bits = FloatBits(group.finite_fog);

    for (uint32_t e = 0; e < kNumRightEdges; ++e) {
      const auto& edge = kRightEdges[e];
      DrawFogQuad(host_, static_cast<float>(quad_left(e)), static_cast<float>(quad_top(g)),
                  static_cast<float>(kQuadWidth), static_cast<float>(kQuadHeight), finite_bits,
                  edge.exceptional ? edge.bits : finite_bits);
    }
  }

  host_.PBKitBusyWait();

  for (uint32_t e = 0; e < kNumRightEdges; ++e) {
    pb_printat(kFirstQuadTextRow - 1, quad_text_col(e), "%s", kRightEdges[e].label);
  }

  for (uint32_t g = 0; g < 2; ++g) {
    pb_printat(quad_text_row(g) + 1, 0, "%s", groups[g].label);
    const uint32_t value_row = quad_text_row(g) + kQuadTextRows;
    const uint32_t y = quad_top(g) + kQuadHeight / 2;
    for (uint32_t e = 0; e < kNumRightEdges; ++e) {
      PrintFogFactor(value_row, quad_text_col(e), quad_left(e), y);
      PrintFogFactor(value_row, quad_text_col(e) + 5, quad_left(e) + kQuadWidth - 1, y);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Left edge finite, right edge labeled");
  char params[64];
  if (zero_multiplier) {
    snprintf(params, sizeof(params), "fog 0, mult 0; U bias %.1f, F bias %.1f", unfogged_bias,
             kFoggedZeroMultiplierBias);
  } else {
    snprintf(params, sizeof(params), "bias %.1f, mult -1/60; U fog 0, F fog %.0f", unfogged_bias, kFoggedFiniteValue);
  }
  pb_printat(13, 0, "%s", params);
  pb_printat(14, 0, "Values: leftmost and rightmost pixel of each quad");
  pb_draw_text_screen();

  FinishDraw(name);

  SetFogMixFinalCombiner(host_);
}

void FogExceptionalValueTests::TestVshFogLargeSmallW(const std::string& name, uint32_t fog_mode) {
  SetupVshFogAlpha(host_, fog_mode);
  host_.PrepareDraw(0xFF402020);

  static constexpr float kBias = 1.5f;
  static constexpr float kMultiplier = -1.f / 60.f;
  SetFogParams(kBias, kMultiplier);

  static constexpr float kOtherFog = 6.f;

  struct ApexFog {
    const char* label;
    uint32_t bits;
  };
  static constexpr uint32_t k3e38 = 0x7F61B1E6;
  static const ApexFog kApexFogs[] = {
      {"20", FloatBits(20.f)},
      {"3e38", k3e38},
      {"Max (0x7F7FFFFF)", kPositiveMax},
  };
  static constexpr uint32_t kNumApexFogs = sizeof(kApexFogs) / sizeof(kApexFogs[0]);
  static constexpr float kApexWs[] = {1.f, 0.25f};
  static constexpr const char* kApexWLabels[] = {"apex w 1", "apex w 0.25"};
  static constexpr uint32_t kNumApexWs = sizeof(kApexWs) / sizeof(kApexWs[0]);

  // Each apex fog value uses four text rows: a label, two rows covered by the triangles and the read back values.
  // The triangles have their apex at the left and the opposite edge vertical at the right.
  static constexpr uint32_t kFirstTextRow = 3;
  static constexpr uint32_t kTextRowsPerFog = 4;
  static constexpr uint32_t kTriangleLefts[] = {40, 340};
  static constexpr uint32_t kTriangleWidth = 260;
  static constexpr uint32_t kTriangleHeight = 45;

  auto label_row = [](uint32_t i) { return kFirstTextRow + i * kTextRowsPerFog; };
  auto triangle_top = [&label_row](uint32_t i) { return 25 + 25 * (label_row(i) + 1); };
  auto text_col = [](uint32_t c) { return (kTriangleLefts[c] - 20) / 10; };

  const uint32_t other_bits = FloatBits(kOtherFog);
  for (uint32_t i = 0; i < kNumApexFogs; ++i) {
    for (uint32_t c = 0; c < kNumApexWs; ++c) {
      const auto left = static_cast<float>(kTriangleLefts[c]);
      const auto right = left + static_cast<float>(kTriangleWidth);
      const auto top = static_cast<float>(triangle_top(i));
      const auto bottom = top + static_cast<float>(kTriangleHeight);
      const auto middle = top + static_cast<float>(kTriangleHeight) * 0.5f;

      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetDiffuse(1.f, 1.f, 1.f, 1.f);
      SetFogCoordBits(kApexFogs[i].bits);
      host_.SetVertex(left, middle, 1.f, kApexWs[c]);
      SetFogCoordBits(other_bits);
      host_.SetVertex(right, top, 1.f, 1.f);
      host_.SetVertex(right, bottom, 1.f, 1.f);
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  for (uint32_t c = 0; c < kNumApexWs; ++c) {
    pb_printat(kFirstTextRow - 1, text_col(c), "%s", kApexWLabels[c]);
  }

  for (uint32_t i = 0; i < kNumApexFogs; ++i) {
    pb_printat(label_row(i), 0, "apex oFog %s", kApexFogs[i].label);
    const uint32_t value_row = label_row(i) + 3;
    const uint32_t y = triangle_top(i) + kTriangleHeight / 2;
    for (uint32_t c = 0; c < kNumApexWs; ++c) {
      pb_printat(value_row, text_col(c), "mid");
      PrintFogFactor(value_row, text_col(c) + 4, kTriangleLefts[c] + kTriangleWidth / 2, y);
      pb_printat(value_row, text_col(c) + 9, "edge");
      PrintFogFactor(value_row, text_col(c) + 14, kTriangleLefts[c] + kTriangleWidth - 1, y);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Right vertices oFog 6 w 1; fog params (1.5, -1/60)");
  pb_printat(15, 0, "mid: center of triangle, edge: 1 px inside right edge");
  pb_draw_text_screen();

  FinishDraw(name);

  SetFogMixFinalCombiner(host_);
}
