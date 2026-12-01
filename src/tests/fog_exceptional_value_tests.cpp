#include "fog_exceptional_value_tests.h"

#include <pbkit/pbkit.h>

#include "debug_output.h"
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

static std::string MakeInfZeroMultiplierTestName(uint32_t fog_mode) {
  switch (fog_mode) {
    case NV097_SET_FOG_MODE_V_EXP:
      return "InfZeroMul-exp";
    case NV097_SET_FOG_MODE_V_EXP2:
      return "InfZeroMul-exp2";
    case NV097_SET_FOG_MODE_V_LINEAR:
      return "InfZeroMul-linear";
    default:
      ASSERT(!"Unhandled fog mode");
  }
  return "";
}

//! Mixes between the output pixel color and the fog color using the fog alpha value.
static void SetFogMixFinalCombiner(TestHost& host) {
  host.SetFinalCombiner0(TestHost::SRC_FOG, true, false, TestHost::SRC_DIFFUSE, false, false, TestHost::SRC_FOG, false,
                         false);
  host.SetFinalCombiner1(TestHost::SRC_ZERO, false, false, TestHost::SRC_ZERO, false, false, TestHost::SRC_DIFFUSE,
                         true, false, /*specular_add_invert_r0*/ false, /* specular_add_invert_v1*/ false,
                         /* specular_clamp */ true);
}

static std::string MakeTestName(uint32_t fog_mode, uint32_t gen_mode) {
  std::string ret = "FogExc";

  switch (fog_mode) {
    case NV097_SET_FOG_MODE_V_LINEAR:
      ret += "-linear";
      break;
    case NV097_SET_FOG_MODE_V_EXP:
      ret += "-exp";
      break;
    case NV097_SET_FOG_MODE_V_EXP2:
      ret += "-exp2";
      break;
    case NV097_SET_FOG_MODE_V_EXP_ABS:
      ret += "-exp_abs";
      break;
    case NV097_SET_FOG_MODE_V_EXP2_ABS:
      ret += "-exp2_abs";
      break;
    case NV097_SET_FOG_MODE_V_LINEAR_ABS:
      ret += "-linear_abs";
      break;
    default:
      ASSERT(!"Unhandled fog mode");
  }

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
 * @tc Inf-FogExc-exp-abs_planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and
 *     the multiplier above each quad.
 *
 * @tc Inf-FogExc-exp-fog_x
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the
 *     multiplier above each quad.
 *
 * @tc Inf-FogExc-exp-planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the
 *     multiplier above each quad.
 *
 * @tc Inf-FogExc-exp-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog
 *     generation mode NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the
 *     multiplier above each quad.
 *
 * @tc Inf-FogExc-exp-spec_alpha
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp2-abs_planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp2-fog_x
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc Inf-FogExc-exp2-planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp2-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp2-spec_alpha
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2 and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp2_abs-abs_planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp2_abs-fog_x
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc Inf-FogExc-exp2_abs-planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp2_abs-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp2_abs-spec_alpha
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP2_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp_abs-abs_planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp_abs-fog_x
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc Inf-FogExc-exp_abs-planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp_abs-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-exp_abs-spec_alpha
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_EXP_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-linear-abs_planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-linear-fog_x
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc Inf-FogExc-linear-planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-linear-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-linear-spec_alpha
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-linear_abs-abs_planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-linear_abs-fog_x
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_FOG_X. The bias param is listed on the right edge of the screen and the multiplier above
 *     each quad.
 *
 * @tc Inf-FogExc-linear_abs-planar
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_PLANAR. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-linear_abs-radial
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_RADIAL. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
 * @tc Inf-FogExc-linear_abs-spec_alpha
 *     Tests infinite fog value with fog mode NV097_SET_FOG_MODE_V_LINEAR_ABS and fog generation mode
 *     NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA. The bias param is listed on the right edge of the screen and the multiplier
 *     above each quad.
 *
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
 *     Determines whether the per-pixel fog factor is truncated or rounded to 8 bits. A vertex program writes oFog = 0
 *     and NV097_SET_FOG_MODE_V_LINEAR is used with a multiplier of 0, so the fog factor is the constant (bias - 1).
 *     Each row uses a base step k (0, 1, 127, 254) and each column adds an offset of 0, 0.25, 0.5 or 0.75 of one step
 *     (factor = (k + offset) / 255). The final combiner outputs the fog alpha directly as grey, and the value of the
 *     red channel read back from the center of each quad is printed above it. Truncation gives k in all four columns;
 *     rounding gives k, k, k + 1, k + 1 (or k + 1 starting at the 0.5 column).
 *
 * @tc InfZeroMul-exp
 *     Determines what the fog unit does with an infinite fog coordinate multiplied by a zero multiplier. A vertex
 *     program writes oFog = +inf (top row), 0 (middle row, finite control) and -inf (bottom row), the fog multiplier
 *     is 0 and the bias of each column is 1.5 - n/16 for n = 0, 1, 2, 4, 8 (NV097_SET_FOG_MODE_V_EXP). The fog alpha
 *     is drawn as grey and the read back value is printed above each quad. If inf * 0 is taken as 0, the +inf and -inf
 *     rows match the control row (a factor that changes with the bias); if it is taken as NaN, each infinite row shows
 *     a single value regardless of the bias.
 *
 * @tc InfZeroMul-exp2
 *     As InfZeroMul-exp with NV097_SET_FOG_MODE_V_EXP2.
 *
 * @tc InfZeroMul-linear
 *     As InfZeroMul-exp with NV097_SET_FOG_MODE_V_LINEAR, as a control for the exponential modes.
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
  for (auto fog_mode : {NV097_SET_FOG_MODE_V_EXP, NV097_SET_FOG_MODE_V_EXP2, NV097_SET_FOG_MODE_V_LINEAR}) {
    std::string name = MakeInfZeroMultiplierTestName(fog_mode);
    tests_[name] = [this, name, fog_mode]() { TestInfiniteTimesZeroMultiplier(name, fog_mode); };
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
static void SetFogAlphaFinalCombiner(TestHost& host) {
  host.SetFinalCombiner0Just(TestHost::SRC_FOG, true);
  host.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
}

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

  static constexpr uint32_t kSteps[] = {0, 1, 127, 254};
  static constexpr float kOffsets[] = {0.f, 0.25f, 0.5f, 0.75f};
  static constexpr const char* kOffsetLabels[] = {"+0", "+.25", "+.5", "+.75"};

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

void FogExceptionalValueTests::TestInfiniteTimesZeroMultiplier(const std::string& name, uint32_t fog_mode) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  auto shader = SetupVertexShader(host_, false);
  static constexpr auto kFogValueIndex = 120 - PerspectiveVertexShader::kShaderUserConstantOffset;

  host_.PrepareDraw(0xFF402020);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0x00000000);
  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, NV097_SET_FOG_GEN_MODE_V_FOG_X);
  Pushbuffer::Push(NV097_SET_FOG_MODE, fog_mode);
  Pushbuffer::End();
  SetFogAlphaFinalCombiner(host_);

  struct FogValue {
    const char* label;
    uint32_t bits;
  };
  static constexpr FogValue kFogValues[] = {{"+inf", kPositiveInfinity}, {"0", 0}, {"-inf", kNegativeInfinity}};
  static constexpr uint32_t kBiasSteps[] = {0, 1, 2, 4, 8};

  static constexpr uint32_t kFirstTextRow = 3;
  static constexpr uint32_t kTextRowStride = 4;
  static constexpr uint32_t kFirstTextCol = 8;
  static constexpr uint32_t kTextColStride = 10;
  static constexpr float kQuadWidth = 80.f;
  static constexpr float kQuadHeight = 60.f;

  auto quad_left = [](uint32_t col) { return static_cast<float>(20 + 10 * (kFirstTextCol + col * kTextColStride)); };
  auto quad_top = [](uint32_t row) { return static_cast<float>(25 + 25 * (kFirstTextRow + row * kTextRowStride + 1)); };

  for (uint32_t row = 0; row < sizeof(kFogValues) / sizeof(kFogValues[0]); ++row) {
    shader->SetUniformF(kFogValueIndex, *reinterpret_cast<const float*>(&kFogValues[row].bits), 0.f, 0.f, 0.f);
    shader->PrepareDraw();
    for (uint32_t col = 0; col < sizeof(kBiasSteps) / sizeof(kBiasSteps[0]); ++col) {
      const float bias = 1.5f - static_cast<float>(kBiasSteps[col]) / 16.f;
      Pushbuffer::Begin();
      Pushbuffer::PushF(NV097_SET_FOG_PARAMS, bias, 0.f, 0.f);
      Pushbuffer::End();
      DrawFlatQuad(host_, shader, quad_left(col), quad_top(row), kQuadWidth, kQuadHeight);
    }
  }

  host_.PBKitBusyWait();

  for (uint32_t col = 0; col < sizeof(kBiasSteps) / sizeof(kBiasSteps[0]); ++col) {
    pb_printat(kFirstTextRow - 1, kFirstTextCol + col * kTextColStride, "n=%d", kBiasSteps[col]);
  }
  for (uint32_t row = 0; row < sizeof(kFogValues) / sizeof(kFogValues[0]); ++row) {
    const uint32_t text_row = kFirstTextRow + row * kTextRowStride;
    pb_printat(text_row + 2, 0, "%s", kFogValues[row].label);
    for (uint32_t col = 0; col < sizeof(kBiasSteps) / sizeof(kBiasSteps[0]); ++col) {
      const auto x = static_cast<uint32_t>(quad_left(col) + kQuadWidth * 0.5f);
      const auto y = static_cast<uint32_t>(quad_top(row) + kQuadHeight * 0.5f);
      pb_printat(text_row, kFirstTextCol + col * kTextColStride, "%d", ReadBackbufferRed(x, y));
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "oFog per row, multiplier 0, bias 1.5 - n/16");
  pb_draw_text_screen();

  FinishDraw(name);

  SetFogMixFinalCombiner(host_);
}
