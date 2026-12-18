#include "fog_eye_space_w_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <string>
#include <utility>

#include "debug_output.h"
#include "test_host.h"
#include "xbox_math_matrix.h"

static constexpr uint32_t kFogColor = 0xFF64B4D2;
static constexpr vector_t kDiffuse{0.15f, 0.15f, 0.2f, 1.f};

static constexpr float kNearEyeZ = 3.f;
static constexpr float kFarEyeZ = 40.f;

static constexpr float kLinearFogEnd = 60.f;
static constexpr float kExpDensity = 0.03f;
static constexpr float kExp2Density = 0.04f;

static constexpr uint32_t kFogModes[] = {
    NV097_SET_FOG_MODE_V_LINEAR,
    NV097_SET_FOG_MODE_V_EXP,
    NV097_SET_FOG_MODE_V_EXP2,
};

static constexpr uint32_t kFogGenModes[] = {
    NV097_SET_FOG_GEN_MODE_V_PLANAR,
    NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR,
    NV097_SET_FOG_GEN_MODE_V_RADIAL,
};

struct LabeledValue {
  float value;
  const char *label;
  //! MV_ZERO_W only: also zero the xyz columns so eye xyz = 0.
  bool zero_xyz = false;
};

static constexpr LabeledValue kScales[] = {
    {1.f, "k 1"}, {0.5f, "k 0.5"}, {2.f, "k 2"}, {18.f, "k 18"}, {-1.f, "k -1"},
};

// Negative w is avoided for vertex positions since it would be clipped.
static constexpr LabeledValue kVertexWs[] = {
    {1.f, "w 1"},
    {0.5f, "w 0.5"},
    {2.f, "w 2"},
    {18.f, "w 18"},
};

static constexpr LabeledValue kProjectiveFactors[] = {
    {0.f, "a 0"},
    {0.02f, "a 0.02"},
    {0.05f, "a 0.05"},
    {-0.02f, "a -0.02"},
};

// The default model view w column is already (0, 0, 0, 1), so w 1 is the reference.
static constexpr LabeledValue kZeroWs[] = {
    {1.f, "w 1"}, {0.f, "w 0"}, {-0.f, "w -0"}, {1e-6f, "w 1e-6"}, {-1e-6f, "w -1e-6"}, {0.f, "w 0 xyz 0", true},
};

static constexpr char kConstantEyePositionTestName[] = "ConstEyePos-lin";
static constexpr char kConstantEyePositionSignTestName[] = "ConstEyePosSign-lin";

static constexpr FogEyeSpaceWTests::EyePosition kConstantEyePositions[] = {
    {10.f, 1.f, "z 10 w 1"},
    {-10.f, 1.f, "z -10 w 1"},
    {10.f, -1.f, "z 10 w -1"},
};

static constexpr FogEyeSpaceWTests::EyePosition kConstantEyePositionSigns[] = {
    {10.f, 1.f, "z 10 w 1"},          {10.f, -1.f, "z 10 w -1"},    {10.f, 1e-6f, "z 10 w 1e-6"},
    {10.f, -1e-6f, "z 10 w -1e-6"},   {10.f, 0.5f, "z 10 w 0.5"},   {10.f, -0.5f, "z 10 w -0.5"},
    {-10.f, 1.f, "z -10 w 1"},        {-10.f, -1.f, "z -10 w -1"},  {-10.f, 1e-6f, "z -10 w 1e-6"},
    {-10.f, -1e-6f, "z -10 w -1e-6"}, {-10.f, 0.5f, "z -10 w 0.5"}, {-10.f, -0.5f, "z -10 w -0.5"},
};

static constexpr char kConstantEyePositionAbsTestName[] = "ConstEyePosAbs";

static constexpr FogEyeSpaceWTests::EyePosition kConstantEyePositionAbs[] = {
    {10.f, 1.f, "z 10 w 1"},        {10.f, -1.f, "z 10 w -1"},        {10.f, 1e-6f, "z 10 w 1e-6"},
    {10.f, -1e-6f, "z 10 w -1e-6"}, {10.f, 0.5f, "z 10 w 0.5"},       {10.f, -0.5f, "z 10 w -0.5"},
    {90.f, 1.f, "z 90 w 1"},        {-10.f, 1.f, "z -10 w 1"},        {-10.f, -1.f, "z -10 w -1"},
    {-10.f, 1e-6f, "z -10 w 1e-6"}, {-10.f, -1e-6f, "z -10 w -1e-6"}, {-10.f, 0.5f, "z -10 w 0.5"},
    {-10.f, -0.5f, "z -10 w -0.5"}, {-90.f, 1.f, "z -90 w 1"},
};

static constexpr char kConstantEyePositionPlaneWTestName[] = "ConstEyePlaneW";

// Labels are "z w plane_w".
static constexpr FogEyeSpaceWTests::EyePosition kConstantEyePositionPlaneW[] = {
    {10.f, 1.f, "10 1 10", 10.f},      {-10.f, 1.f, "-10 1 10", 10.f},  {10.f, 1.f, "10 1 -10", -10.f},
    {-10.f, 1.f, "-10 1 -10", -10.f},  {5.f, 1.f, "5 1 -10", -10.f},    {-5.f, 1.f, "-5 1 10", 10.f},
    {5.f, 0.5f, "5 0.5 5", 5.f},       {-5.f, 0.5f, "-5 0.5 -5", -5.f}, {5.f, -1.f, "5 -1 10", 10.f},
    {-5.f, -1.f, "-5 -1 -10", -10.f},  {5.f, 2.f, "5 2 10", 10.f},      {5.f, -0.5f, "5 -0.5 5", 5.f},
    {-5.f, -0.5f, "-5 -0.5 -5", -5.f}, {0.f, 0.f, "0 0 10", 10.f},
};

static constexpr char kConstantEyePositionExpTestName[] = "ConstEyePosExp";

static constexpr FogEyeSpaceWTests::EyePosition kConstantEyePositionExp[] = {
    {10.f, 1.f, "z 10 w 1"},        {-10.f, 1.f, "z -10 w 1"},    {90.f, 1.f, "z 90 w 1"},
    {-90.f, 1.f, "z -90 w 1"},      {10.f, 1e-6f, "z 10 w 1e-6"}, {10.f, -1e-6f, "z 10 w -1e-6"},
    {-10.f, 1e-6f, "z -10 w 1e-6"}, {10.f, 0.f, "z 10 w 0"},      {10.f, -0.f, "z 10 w -0"},
    {-10.f, 0.f, "z -10 w 0"},      {-10.f, -0.f, "z -10 w -0"},  {0.f, 0.f, "z 0 w 0"},
    {0.f, 1.f, "z 0 w 1"},
};

static constexpr uint32_t kGenModeQuadWidthCols = 12;
static constexpr FogEyeSpaceWTests::FogModeColumn kGenModeColumns[] = {
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_LINEAR, 14, {nullptr, "planar"}},
    {NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR, NV097_SET_FOG_MODE_V_LINEAR, 32, {nullptr, "abs_planar"}},
};

static constexpr uint32_t kAbsModeQuadWidthCols = 6;
static constexpr FogEyeSpaceWTests::FogModeColumn kAbsModeColumns[] = {
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_LINEAR, 15, {"planar", "linear"}},
    {NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR, NV097_SET_FOG_MODE_V_LINEAR, 26, {"abs_planar", "linear"}},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_LINEAR_ABS, 37, {"planar", "linear_abs"}},
    {NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR, NV097_SET_FOG_MODE_V_LINEAR_ABS, 48, {"abs_planar", "linear_abs"}},
};

static constexpr uint32_t kExpModeQuadWidthCols = 2;
static constexpr FogEyeSpaceWTests::FogModeColumn kExpModeColumns[] = {
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_LINEAR, 15, {"lin", nullptr}},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_LINEAR_ABS, 22, {"lin", "abs"}},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_EXP, 29, {"exp", nullptr}},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_EXP_ABS, 36, {"exp", "abs"}},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_EXP2, 43, {"exp2", nullptr}},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_EXP2_ABS, 50, {"exp2", "abs"}},
};

static constexpr char kFogCoordTestName[] = "FogCoordFF";
static constexpr char kSpecAlphaTestName[] = "SpecAlphaFF";

struct DirectFogValue {
  uint32_t bits;
  const char *label;
};

static constexpr DirectFogValue kDirectFogValues[] = {
    {0x41200000, "10"},   {0xC1200000, "-10"}, {0x42B40000, "90"},   {0xC2B40000, "-90"}, {0x3F000000, "0.5"},
    {0xBF000000, "-0.5"}, {0x3FC00000, "1.5"}, {0x00000000, "0"},    {0x80000000, "-0"},  {0x4B189680, "1e7"},
    {0xCB189680, "-1e7"}, {0x7F800000, "inf"}, {0xFF800000, "-inf"}, {0x7FC00000, "NaN"},
};

static constexpr char kEyeGradientTestName[] = "ConstEyeGradient";
static constexpr char kEyeGradientExpTestName[] = "ConstEyeGradExp";
static constexpr char kFactorCurvesTestName[] = "FactorCurves";

static constexpr FogEyeSpaceWTests::EyeGradientRange kEyeGradientRanges[] = {
    {-30.f, 30.f, "z -30 to 30"},
    {-10.f, 30.f, "z -10 to 30"},
};

static constexpr FogEyeSpaceWTests::EyeGradientMode kEyeGradientModes[] = {
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_LINEAR, "pl lin"},
    {NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR, NV097_SET_FOG_MODE_V_LINEAR, "abs lin"},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_LINEAR_ABS, "pl lin_abs"},
    {NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR, NV097_SET_FOG_MODE_V_LINEAR_ABS, "abs lin_abs"},
};

static constexpr FogEyeSpaceWTests::EyeGradientRange kEyeGradientExpRanges[] = {
    {0.f, 30.f, "z 0 to 30"},
    {-30.f, 30.f, "z -30 to 30"},
};

static constexpr FogEyeSpaceWTests::EyeGradientMode kEyeGradientExpModes[] = {
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_LINEAR, "lin"},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_EXP, "exp"},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_EXP_ABS, "exp_abs"},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_EXP2, "exp2"},
    {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_MODE_V_EXP2_ABS, "exp2_abs"},
};

static std::string VariantName(FogEyeSpaceWTests::Variant variant) {
  switch (variant) {
    case FogEyeSpaceWTests::Variant::MV_SCALE:
      return "MVScale";
    case FogEyeSpaceWTests::Variant::VERTEX_W:
      return "VertexW";
    case FogEyeSpaceWTests::Variant::MV_PROJECTIVE:
      return "MVProjective";
    case FogEyeSpaceWTests::Variant::MV_ZERO_W:
      return "MVZeroW";
  }
  return "<UNKNOWN>";
}

static std::string FogGenModeName(uint32_t gen_mode) {
  switch (gen_mode) {
    case NV097_SET_FOG_GEN_MODE_V_PLANAR:
      return "planar";
    case NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR:
      return "abs_planar";
    case NV097_SET_FOG_GEN_MODE_V_RADIAL:
      return "radial";
    default:
      return "<UNKNOWN>";
  }
}

static std::string FogModeName(uint32_t fog_mode) {
  switch (fog_mode) {
    case NV097_SET_FOG_MODE_V_LINEAR:
      return "lin";
    case NV097_SET_FOG_MODE_V_EXP:
      return "exp";
    case NV097_SET_FOG_MODE_V_EXP2:
      return "exp2";
    default:
      return "<UNKNOWN>";
  }
}

/**
 * Initializes the test suite and creates test cases.
 *
 * The hardware dehomogenizes the eye-space position before fog generation, so in the MVScale and VertexW tests every
 * strip matches the reference (first) strip.
 *
 * @tc MVScale-planar-lin
 *  Linear planar fog. The model view matrix is scaled by k (eye w = k) for each strip; k = 1 is the reference. All
 * strips are identical to the reference.
 *
 * @tc MVScale-planar-exp
 *  Exponential planar fog. The model view matrix is scaled by k (eye w = k) for each strip; k = 1 is the reference. All
 * strips are identical to the reference.
 *
 * @tc MVScale-planar-exp2
 *  Exponential squared planar fog. The model view matrix is scaled by k (eye w = k) for each strip; k = 1 is the
 * reference. All strips are identical to the reference.
 *
 * @tc MVScale-abs_planar-lin
 *  Linear absolute planar fog. The model view matrix is scaled by k (eye w = k) for each strip; k = 1 is the reference.
 * All strips are identical to the reference.
 *
 * @tc MVScale-abs_planar-exp
 *  Exponential absolute planar fog. The model view matrix is scaled by k (eye w = k) for each strip; k = 1 is the
 * reference. All strips are identical to the reference.
 *
 * @tc MVScale-abs_planar-exp2
 *  Exponential squared absolute planar fog. The model view matrix is scaled by k (eye w = k) for each strip; k = 1 is
 * the reference. All strips are identical to the reference.
 *
 * @tc MVScale-radial-lin
 *  Linear radial fog. The model view matrix is scaled by k (eye w = k) for each strip; k = 1 is the reference. All
 * strips are identical to the reference.
 *
 * @tc MVScale-radial-exp
 *  Exponential radial fog. The model view matrix is scaled by k (eye w = k) for each strip; k = 1 is the reference. All
 * strips are identical to the reference.
 *
 * @tc MVScale-radial-exp2
 *  Exponential squared radial fog. The model view matrix is scaled by k (eye w = k) for each strip; k = 1 is the
 * reference. All strips are identical to the reference.
 *
 * @tc VertexW-planar-lin
 *  Linear planar fog. Vertices are submitted as w * (x, y, z, 1) with default matrices; w = 1 is the reference. All
 * strips are identical to the reference.
 *
 * @tc VertexW-planar-exp
 *  Exponential planar fog. Vertices are submitted as w * (x, y, z, 1) with default matrices; w = 1 is the reference.
 * All strips are identical to the reference.
 *
 * @tc VertexW-planar-exp2
 *  Exponential squared planar fog. Vertices are submitted as w * (x, y, z, 1) with default matrices; w = 1 is the
 * reference. All strips are identical to the reference.
 *
 * @tc VertexW-abs_planar-lin
 *  Linear absolute planar fog. Vertices are submitted as w * (x, y, z, 1) with default matrices; w = 1 is the
 * reference. All strips are identical to the reference.
 *
 * @tc VertexW-abs_planar-exp
 *  Exponential absolute planar fog. Vertices are submitted as w * (x, y, z, 1) with default matrices; w = 1 is the
 * reference. All strips are identical to the reference.
 *
 * @tc VertexW-abs_planar-exp2
 *  Exponential squared absolute planar fog. Vertices are submitted as w * (x, y, z, 1) with default matrices; w = 1 is
 * the reference. All strips are identical to the reference.
 *
 * @tc VertexW-radial-lin
 *  Linear radial fog. Vertices are submitted as w * (x, y, z, 1) with default matrices; w = 1 is the reference. All
 * strips are identical to the reference.
 *
 * @tc VertexW-radial-exp
 *  Exponential radial fog. Vertices are submitted as w * (x, y, z, 1) with default matrices; w = 1 is the reference.
 * All strips are identical to the reference.
 *
 * @tc VertexW-radial-exp2
 *  Exponential squared radial fog. Vertices are submitted as w * (x, y, z, 1) with default matrices; w = 1 is the
 * reference. All strips are identical to the reference.
 *
 * @tc MVProjective-planar-lin
 *  Linear planar fog. The model view w column is modified so eye w = 1 + a * eye_x while eye xyz are unchanged; a = 0
 * is the reference. The fog distance is divided by eye w, so positive a reduces fog right of the screen center (where
 * eye_x > 0) and slightly increases it left of center; negative a does the opposite.
 *
 * @tc MVProjective-planar-exp
 *  Exponential planar fog. The model view w column is modified so eye w = 1 + a * eye_x while eye xyz are unchanged; a
 * = 0 is the reference. The fog distance is divided by eye w, so positive a reduces fog right of the screen center
 * (where eye_x > 0) and slightly increases it left of center; negative a does the opposite.
 *
 * @tc MVProjective-planar-exp2
 *  Exponential squared planar fog. The model view w column is modified so eye w = 1 + a * eye_x while eye xyz are
 * unchanged; a = 0 is the reference. The fog distance is divided by eye w, so positive a reduces fog right of the
 * screen center (where eye_x > 0) and slightly increases it left of center; negative a does the opposite.
 *
 * @tc MVProjective-abs_planar-lin
 *  Linear absolute planar fog. The model view w column is modified so eye w = 1 + a * eye_x while eye xyz are
 * unchanged; a = 0 is the reference. The fog distance is divided by eye w, so positive a reduces fog right of the
 * screen center (where eye_x > 0) and slightly increases it left of center; negative a does the opposite.
 *
 * @tc MVProjective-abs_planar-exp
 *  Exponential absolute planar fog. The model view w column is modified so eye w = 1 + a * eye_x while eye xyz are
 * unchanged; a = 0 is the reference. The fog distance is divided by eye w, so positive a reduces fog right of the
 * screen center (where eye_x > 0) and slightly increases it left of center; negative a does the opposite.
 *
 * @tc MVProjective-abs_planar-exp2
 *  Exponential squared absolute planar fog. The model view w column is modified so eye w = 1 + a * eye_x while eye xyz
 * are unchanged; a = 0 is the reference. The fog distance is divided by eye w, so positive a reduces fog right of the
 * screen center (where eye_x > 0) and slightly increases it left of center; negative a does the opposite.
 *
 * @tc MVProjective-radial-lin
 *  Linear radial fog. The model view w column is modified so eye w = 1 + a * eye_x while eye xyz are unchanged; a = 0
 * is the reference. The fog distance is divided by eye w, so positive a reduces fog right of the screen center (where
 * eye_x > 0) and slightly increases it left of center; negative a does the opposite.
 *
 * @tc MVProjective-radial-exp
 *  Exponential radial fog. The model view w column is modified so eye w = 1 + a * eye_x while eye xyz are unchanged; a
 * = 0 is the reference. The fog distance is divided by eye w, so positive a reduces fog right of the screen center
 * (where eye_x > 0) and slightly increases it left of center; negative a does the opposite.
 *
 * @tc MVProjective-radial-exp2
 *  Exponential squared radial fog. The model view w column is modified so eye w = 1 + a * eye_x while eye xyz are
 * unchanged; a = 0 is the reference. The fog distance is divided by eye w, so positive a reduces fog right of the
 * screen center (where eye_x > 0) and slightly increases it left of center; negative a does the opposite.
 *
 * @tc MVZeroW-planar-lin
 *  Linear planar fog. The model view w column is replaced with (0, 0, 0, w) so eye xyz are unchanged and eye w is 1
 * (reference), +0, -0, 1e-6, or -1e-6. The final strip zeroes the entire matrix so eye position is (0, 0, 0, 0). The w
 * 1e-6 strip is entirely fogged. The w 0, w -0, w -1e-6, and w 0 xyz 0 strips are entirely unfogged (w 0 behaves like a
 * large negative distance).
 *
 * @tc MVZeroW-planar-exp
 *  Exponential planar fog. The model view w column is replaced with (0, 0, 0, w) so eye xyz are unchanged and eye w is
 * 1 (reference), +0, -0, 1e-6, or -1e-6. The final strip zeroes the entire matrix so eye position is (0, 0, 0, 0). The
 * w 1e-6 strip is entirely fogged. The w 0, w -0, w -1e-6, and w 0 xyz 0 strips are entirely unfogged (w 0 behaves like
 * a large negative distance).
 *
 * @tc MVZeroW-planar-exp2
 *  Exponential squared planar fog. The model view w column is replaced with (0, 0, 0, w) so eye xyz are unchanged and
 * eye w is 1 (reference), +0, -0, 1e-6, or -1e-6. The final strip zeroes the entire matrix so eye position is (0, 0, 0,
 * 0). The w 0, w -0, w 1e-6, and w -1e-6 strips are entirely fogged. The w 0 xyz 0 strip is entirely unfogged.
 *
 * @tc MVZeroW-abs_planar-lin
 *  Linear absolute planar fog. The model view w column is replaced with (0, 0, 0, w) so eye xyz are unchanged and eye w
 * is 1 (reference), +0, -0, 1e-6, or -1e-6. The final strip zeroes the entire matrix so eye position is (0, 0, 0, 0).
 * The w 1e-6 strip is entirely fogged. The w 0, w -0, w -1e-6, and w 0 xyz 0 strips are entirely unfogged (w 0 behaves
 * like a large negative distance). Despite the absolute value gen mode, the sign of the distance is not discarded.
 *
 * @tc MVZeroW-abs_planar-exp
 *  Exponential absolute planar fog. The model view w column is replaced with (0, 0, 0, w) so eye xyz are unchanged and
 * eye w is 1 (reference), +0, -0, 1e-6, or -1e-6. The final strip zeroes the entire matrix so eye position is (0, 0, 0,
 * 0). The w 1e-6 strip is entirely fogged. The w 0, w -0, w -1e-6, and w 0 xyz 0 strips are entirely unfogged (w 0
 * behaves like a large negative distance). Despite the absolute value gen mode, the sign of the distance is not
 * discarded.
 *
 * @tc MVZeroW-abs_planar-exp2
 *  Exponential squared absolute planar fog. The model view w column is replaced with (0, 0, 0, w) so eye xyz are
 * unchanged and eye w is 1 (reference), +0, -0, 1e-6, or -1e-6. The final strip zeroes the entire matrix so eye
 * position is (0, 0, 0, 0). The w 0, w -0, w 1e-6, and w -1e-6 strips are entirely fogged. The w 0 xyz 0 strip is
 * entirely unfogged.
 *
 * @tc MVZeroW-radial-lin
 *  Linear radial fog. The model view w column is replaced with (0, 0, 0, w) so eye xyz are unchanged and eye w is 1
 * (reference), +0, -0, 1e-6, or -1e-6. The final strip zeroes the entire matrix so eye position is (0, 0, 0, 0). The w
 * 0, w -0, and w 0 xyz 0 strips are entirely unfogged. The w 1e-6 and w -1e-6 strips are entirely fogged (the radial
 * distance is positive regardless of the sign of w).
 *
 * @tc MVZeroW-radial-exp
 *  Exponential radial fog. The model view w column is replaced with (0, 0, 0, w) so eye xyz are unchanged and eye w is
 * 1 (reference), +0, -0, 1e-6, or -1e-6. The final strip zeroes the entire matrix so eye position is (0, 0, 0, 0). The
 * w 0, w -0, and w 0 xyz 0 strips are entirely unfogged. The w 1e-6 and w -1e-6 strips are entirely fogged (the radial
 * distance is positive regardless of the sign of w).
 *
 * @tc MVZeroW-radial-exp2
 *  Exponential squared radial fog. The model view w column is replaced with (0, 0, 0, w) so eye xyz are unchanged and
 * eye w is 1 (reference), +0, -0, 1e-6, or -1e-6. The final strip zeroes the entire matrix so eye position is (0, 0, 0,
 * 0). The w 0, w -0, and w 0 xyz 0 strips are entirely unfogged. The w 1e-6 and w -1e-6 strips are entirely fogged (the
 * radial distance is positive regardless of the sign of w).
 *
 * @tc ConstEyePos-lin
 *  The model view matrix is replaced by one that maps every vertex to the constant eye position (0, 0, z, w) (all
 *  columns zero except the translation row), leaving the composite matrix and thus the screen position unchanged. The
 *  rows use (z, w) = (10, 1), (-10, 1) and (10, -1). The left quad uses planar and the right quad absolute planar fog
 *  generation, both with plane (0, 0, 1, 0) and linear fog with bias 1.5 and multiplier -1/60. Fog color is white and
 *  diffuse black. The red channel read back from the center of each quad is printed to its right. Planar and absolute
 *  planar read back the same value in every row: 170, 85 and 85.
 *
 * @tc ConstEyePosSign-lin
 *  Same setup as ConstEyePos-lin, sweeping z in {10, -10} against w in {1, -1, 1e-6, -1e-6, 0.5, -0.5}. Planar and
 *  absolute planar read back the same value in every row, matching the signed distance z / w:
 *    z 10: w 1 170, w -1 85, w 1e-6 255, w -1e-6 0, w 0.5 213, w -0.5 43.
 *    z -10: w 1 85, w -1 170, w 1e-6 0, w -1e-6 255, w 0.5 43, w -0.5 213.
 *
 * @tc ConstEyePosAbs
 *  Same eye positions and fog parameters as ConstEyePosSign-lin, plus (z, w) = (90, 1) and (-90, 1). Four columns
 *  combine planar and absolute planar fog generation with the linear and linear_abs fog modes. The red channel read
 *  back from the center of each quad is printed to its right. Absolute planar generation reads back the same value as
 *  planar in every row for both fog modes. The linear fog mode matches the signed distance z / w and the linear_abs
 *  fog mode matches its absolute value |z / w|:
 *    linear, z 10: w 1 170, w -1 85, w 1e-6 255, w -1e-6 0, w 0.5 213, w -0.5 43. z 90 w 1 255.
 *    linear, z -10: w 1 85, w -1 170, w 1e-6 0, w -1e-6 255, w 0.5 43, w -0.5 213. z -90 w 1 0.
 *    linear_abs, z 10 and z -10: w 1 170, w -1 170, w 1e-6 255, w -1e-6 255, w 0.5 213, w -0.5 213. z 90 and z -90 w 1
 *    255.
 *
 * @tc ConstEyePlaneW
 *  Same setup as ConstEyePosAbs, except that each row also sets the fog plane to (0, 0, 1, plane_w). Rows are labeled
 *  "z w plane_w". Absolute planar generation reads back the same value as planar in every row. The linear fog mode
 *  matches the distance z / w + plane_w, and linear_abs matches its absolute value |z / w + plane_w|. Reading down the
 *  rows:
 *    linear: 213, 128, 128, 43, 107, 149, 192, 64, 149, 107, 181, 107, 149, 128.
 *    linear_abs: 213, 128, 128, 213, 149, 149, 192, 192, 149, 149, 181, 149, 149, 128.
 *  The last row, eye position (0, 0, 0, 0) with plane_w 10, reads 128 in every column, matching a distance of 0.
 *
 * @tc ConstEyePosExp
 *  The constant eye position setup of ConstEyePos-lin with planar fog generation, fog plane (0, 0, 1, 0), bias 1.5 and
 *  multiplier -1/60. The columns use the linear, linear_abs, exp, exp_abs, exp2 and exp2_abs fog modes. Reading across
 *  the columns:
 *    z 10 w 1: 170, 170, 215, 215, 118, 118.
 *    z -10 w 1: 85, 170, 0, 215, 117, 117.
 *    z 90 w 1: 255 in every column.
 *    z -90 w 1: 0, 255, 0, 255, 255, 255.
 *    z 10 w 1e-6: 255 in every column.
 *    z 10 w -1e-6 and z -10 w 1e-6: 0, 255, 0, 255, 255, 255.
 *    z 10 and z -10 with w 0 or w -0: 0, 0, 0, 255, 255, 255.
 *    z 0 w 0 and z 0 w 1: 128, 128, 0, 0, 0, 0.
 *
 * @tc FogCoordFF
 *  Fixed function fog with FOG_X generation, bias 1.5 and multiplier -1/60. Each row submits the labeled value as the
 *  fog coordinate of every vertex, with specular alpha 0. The columns use the linear, linear_abs, exp, exp_abs, exp2
 * and exp2_abs fog modes, and the red channel read back from the center of each quad is printed to its right. The *_abs
 *  modes match the absolute value of the fog coordinate. Reading across the columns:
 *    10: 170, 170, 215, 215, 118, 118.
 *    -10: 85, 170, 0, 215, 117, 117.
 *    90 and 1e7: 255 in every column.
 *    -90 and -1e7: 0, 255, 0, 255, 255, 255.
 *    0.5: 130, 130, 22, 22, 1, 1.
 *    -0.5: 126, 130, 0, 22, 1, 1.
 *    1.5: 134, 134, 62, 62, 3, 3.
 *    0 and -0: 128, 128, 0, 0, 0, 0.
 *    inf, -inf and NaN: 0, 0, 0, 255, 255, 255.
 *
 * @tc SpecAlphaFF
 *  Same as FogCoordFF with SPEC_ALPHA generation: each row submits the labeled value as the specular alpha of every
 *  vertex, with fog coordinate 0. Specular alpha is not clamped to [0, 1]; every value reads back the same as
 *  FogCoordFF.
 *
 * @tc ConstEyeGradient
 *  Fixed function fog with fog plane (0, 0, 1, 0), bias 1.5 and multiplier -1/60. Each quad's model view matrix maps
 *  its vertices to eye position (0, 0, z, 1), where z varies linearly across the width of the quad between the labeled
 *  values. The four quads in each group use planar/linear, absolute planar/linear, planar/linear_abs and absolute
 *  planar/linear_abs. The red channel is read back at 10%, 30%, 50%, 70% and 90% of the quad's width, and the eye z
 *  at those points is printed above the values. Absolute planar matches planar in every quad. The linear_abs quads
 *  take the absolute value of the interpolated distance at each pixel, so a quad whose z changes sign is darkest
 *  where z is 0 rather than at its edge.
 *    z -30 to 30, linear: 26, 77, 128, 179, 230.
 *    z -30 to 30, linear_abs: 230, 179, 128, 179, 230.
 *    z -10 to 30, linear: 102, 136, 170, 204, 238.
 *    z -10 to 30, linear_abs: 153, 136, 170, 204, 238.
 *
 * @tc ConstEyeGradExp
 *  The ConstEyeGradient setup with planar fog generation and the linear, exp, exp_abs, exp2 and exp2_abs fog modes.
 *  The exp and exp2 quads are not linear ramps between their edge values: the fog factor follows the exp or exp2 curve
 *  of the distance interpolated at each pixel. Where z changes sign, exp_abs and exp2 are darkest at z = 0 and
 *  symmetric about it, and exp2_abs matches exp2.
 *    z 0 to 30, linear: 141, 166, 192, 217, 243.
 *    z 0 to 30, exp and exp_abs: 108, 206, 239, 249, 253.
 *    z 0 to 30, exp2 and exp2_abs: 14, 101, 191, 238, 252.
 *    z -30 to 30, linear: 26, 77, 128, 179, 230.
 *    z -30 to 30, exp: 0, 0, 1, 227, 252.
 *    z -30 to 30, exp_abs: 252, 227, 1, 227, 252.
 *    z -30 to 30, exp2 and exp2_abs: 247, 150, 0, 150, 247.
 *
 * @tc FactorCurves
 *  Reads the 8-bit fog factor of the exp, exp2 and linear fog modes at 2048 closely spaced inputs each, to show how
 *  the hardware evaluates the exp and exp2 curves. Fixed function fog with FOG_X generation and fog params
 *  (1.5, -1/4096, 0); fog color black, diffuse white, so the red channel of a pixel is the fog factor. Each block
 *  has 8 rows of 256 cells of 2 x 4 pixels; the cell in row r and column c has fog coordinate k = 256r + c (an
 *  integer, so 1.5 - k/4096 is exact). With x = -k/4096 the reference curves are exp 255 * 2^(16x) = 255 * 2^(-k/256),
 *  exp2 255 * 2^(-32x^2) and linear 255 * (0.5 + x). Below each block the page prints the factor at
 *  k = 0, 256, ..., 1792 and the number of cells whose factor differs from the previous cell; the debug output lists
 *  every k at which the factor changes, with the new factor. Every block decreases monotonically, one level per step:
 *    exp: 255 128 64 32 16 8 4 2; 254 steps (every level from 255 to 1 appears). It halves every 256 cells and
 *    stays within 1.5 of the reference curve. The last steps are on a coarse grid of k: 1377, 1441, 1505, 1569, 1697,
 *    and 1 from k 1889 on.
 *    exp2: 255 234 180 117 64 29 11 4; 254 steps, within 1.1 of the reference curve. The first step (to 254) is at
 *    k 33, and it reads 1 from k 1953 on.
 *    linear: 127 111 95 79 63 47 31 15; 127 steps, one every 16 or 17 cells starting at k 10, and 0 from k 2033 on.
 */
FogEyeSpaceWTests::FogEyeSpaceWTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Fog eye space W", config) {
  for (auto variant : {Variant::MV_SCALE, Variant::VERTEX_W, Variant::MV_PROJECTIVE, Variant::MV_ZERO_W}) {
    for (auto gen_mode : kFogGenModes) {
      for (auto fog_mode : kFogModes) {
        std::string name = VariantName(variant) + "-" + FogGenModeName(gen_mode) + "-" + FogModeName(fog_mode);
        tests_[name] = [this, name, variant, gen_mode, fog_mode]() { Test(name, variant, gen_mode, fog_mode); };
      }
    }
  }

  tests_[kConstantEyePositionTestName] = [this]() {
    TestConstantEyePosition(kConstantEyePositionTestName, kConstantEyePositions,
                            sizeof(kConstantEyePositions) / sizeof(kConstantEyePositions[0]), kGenModeColumns,
                            sizeof(kGenModeColumns) / sizeof(kGenModeColumns[0]), kGenModeQuadWidthCols);
  };
  tests_[kConstantEyePositionSignTestName] = [this]() {
    TestConstantEyePosition(kConstantEyePositionSignTestName, kConstantEyePositionSigns,
                            sizeof(kConstantEyePositionSigns) / sizeof(kConstantEyePositionSigns[0]), kGenModeColumns,
                            sizeof(kGenModeColumns) / sizeof(kGenModeColumns[0]), kGenModeQuadWidthCols);
  };
  tests_[kConstantEyePositionAbsTestName] = [this]() {
    TestConstantEyePosition(kConstantEyePositionAbsTestName, kConstantEyePositionAbs,
                            sizeof(kConstantEyePositionAbs) / sizeof(kConstantEyePositionAbs[0]), kAbsModeColumns,
                            sizeof(kAbsModeColumns) / sizeof(kAbsModeColumns[0]), kAbsModeQuadWidthCols);
  };
  tests_[kConstantEyePositionPlaneWTestName] = [this]() {
    TestConstantEyePosition(kConstantEyePositionPlaneWTestName, kConstantEyePositionPlaneW,
                            sizeof(kConstantEyePositionPlaneW) / sizeof(kConstantEyePositionPlaneW[0]), kAbsModeColumns,
                            sizeof(kAbsModeColumns) / sizeof(kAbsModeColumns[0]), kAbsModeQuadWidthCols, "z w plane_w");
  };
  tests_[kFogCoordTestName] = [this]() { TestDirectFogValue(kFogCoordTestName, NV097_SET_FOG_GEN_MODE_V_FOG_X); };
  tests_[kSpecAlphaTestName] = [this]() {
    TestDirectFogValue(kSpecAlphaTestName, NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA);
  };
  tests_[kEyeGradientTestName] = [this]() {
    TestEyeGradient(kEyeGradientTestName, kEyeGradientRanges,
                    sizeof(kEyeGradientRanges) / sizeof(kEyeGradientRanges[0]), kEyeGradientModes,
                    sizeof(kEyeGradientModes) / sizeof(kEyeGradientModes[0]));
  };
  tests_[kEyeGradientExpTestName] = [this]() {
    TestEyeGradient(kEyeGradientExpTestName, kEyeGradientExpRanges,
                    sizeof(kEyeGradientExpRanges) / sizeof(kEyeGradientExpRanges[0]), kEyeGradientExpModes,
                    sizeof(kEyeGradientExpModes) / sizeof(kEyeGradientExpModes[0]));
  };
  tests_[kFactorCurvesTestName] = [this]() { TestFactorCurves(kFactorCurvesTestName); };
  tests_[kConstantEyePositionExpTestName] = [this]() {
    TestConstantEyePosition(kConstantEyePositionExpTestName, kConstantEyePositionExp,
                            sizeof(kConstantEyePositionExp) / sizeof(kConstantEyePositionExp[0]), kExpModeColumns,
                            sizeof(kExpModeColumns) / sizeof(kExpModeColumns[0]), kExpModeQuadWidthCols);
  };
}

void FogEyeSpaceWTests::Initialize() {
  TestSuite::Initialize();

  host_.SetVertexShaderProgram(nullptr);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, false);
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, true);
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kFogColor);
  Pushbuffer::PushF(NV097_SET_FOG_PLANE, 0.f, 0.f, 1.f, 0.f);
  Pushbuffer::End();

  host_.SetFinalCombiner0(TestHost::SRC_FOG, true, false, TestHost::SRC_DIFFUSE, false, false, TestHost::SRC_FOG, false,
                          false);
  host_.SetFinalCombiner1(TestHost::SRC_ZERO, false, false, TestHost::SRC_ZERO, false, false, TestHost::SRC_DIFFUSE,
                          true, false);
}

static void SetupFogParams(uint32_t fog_gen_mode, uint32_t fog_mode) {
  static constexpr float kLn256 = 5.5452f;
  static constexpr float kSqrtLn256 = 2.3548f;

  float bias = 0.f;
  float multiplier = 0.f;
  switch (fog_mode) {
    case NV097_SET_FOG_MODE_V_LINEAR:
      multiplier = -1.f / kLinearFogEnd;
      bias = 1.f + -kLinearFogEnd * multiplier;
      break;
    case NV097_SET_FOG_MODE_V_EXP:
      bias = 1.5f;
      multiplier = -kExpDensity / (2.f * kLn256);
      break;
    case NV097_SET_FOG_MODE_V_EXP2:
      bias = 1.5f;
      multiplier = -kExp2Density / (2.f * kSqrtLn256);
      break;
    default:
      break;
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, fog_gen_mode);
  Pushbuffer::Push(NV097_SET_FOG_MODE, fog_mode);
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, bias, multiplier, 0.f);
  Pushbuffer::End();
}

void FogEyeSpaceWTests::Test(const std::string &name, Variant variant, uint32_t fog_gen_mode, uint32_t fog_mode) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  SetupFogParams(fog_gen_mode, fog_mode);

  host_.PrepareDraw(0xFF232623);

  const LabeledValue *values;
  uint32_t num_values;
  switch (variant) {
    case Variant::MV_SCALE:
      values = kScales;
      num_values = sizeof(kScales) / sizeof(kScales[0]);
      break;
    case Variant::VERTEX_W:
      values = kVertexWs;
      num_values = sizeof(kVertexWs) / sizeof(kVertexWs[0]);
      break;
    case Variant::MV_PROJECTIVE:
      values = kProjectiveFactors;
      num_values = sizeof(kProjectiveFactors) / sizeof(kProjectiveFactors[0]);
      break;
    case Variant::MV_ZERO_W:
      values = kZeroWs;
      num_values = sizeof(kZeroWs) / sizeof(kZeroWs[0]);
      break;
  }

  matrix4_t default_model_view;
  TestHost::BuildDefaultXDKModelViewMatrix(default_model_view);
  const float eye_to_world_z = -default_model_view[3][2];

  // Strips occupy two text rows each, starting at text row 2, between columns 11 and 60.
  static constexpr float kLeft = 130.f;
  static constexpr float kRight = 620.f;
  static constexpr float kStripHeight = 45.f;
  static constexpr uint32_t kSegments = 16;
  static constexpr float kSegmentWidth = (kRight - kLeft) / static_cast<float>(kSegments);

  for (uint32_t i = 0; i < num_values; ++i) {
    const auto &entry = values[i];
    const int text_row = 2 + static_cast<int>(i) * 2;
    const float top = 25.f + 25.f * static_cast<float>(text_row);
    const float bottom = top + kStripHeight;

    float vertex_scale = 1.f;
    matrix4_t model_view;
    MatrixCopyMatrix(model_view, default_model_view);
    switch (variant) {
      case Variant::MV_SCALE:
        for (auto &row : model_view) {
          for (auto &col : row) {
            col *= entry.value;
          }
        }
        break;
      case Variant::VERTEX_W:
        vertex_scale = entry.value;
        break;
      case Variant::MV_PROJECTIVE:
        // eye_w = sum_i(v_i * M[i][3]), eye_x = sum_i(v_i * M[i][0]) so this yields eye_w = 1 + a * eye_x.
        for (auto &row : model_view) {
          row[3] += entry.value * row[0];
        }
        break;
      case Variant::MV_ZERO_W:
        for (auto &row : model_view) {
          if (entry.zero_xyz) {
            row[0] = row[1] = row[2] = 0.f;
          }
          row[3] = 0.f;
        }
        model_view[3][3] = entry.value;
        break;
    }

    // The composite matrix is intentionally left at the default so the screen position is unaffected. The inverse
    // model view is also left stale since lighting and texgen are disabled.
    Pushbuffer::Begin();
    Pushbuffer::PushTransposedMatrix(NV097_SET_MODEL_VIEW_MATRIX, model_view[0]);
    Pushbuffer::End();

    auto emit_vertex = [this, vertex_scale, eye_to_world_z](float x, float y, float eye_z) {
      const float world_z = eye_z + eye_to_world_z;
      const vector_t screen_point{x, y, world_z, 1.f};
      vector_t world_point{0.f, 0.f, 0.f, 1.f};
      host_.UnprojectPoint(world_point, screen_point, world_z);
      host_.SetVertex(world_point[0] * vertex_scale, world_point[1] * vertex_scale, world_point[2] * vertex_scale,
                      vertex_scale);
    };

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(kDiffuse);
    for (uint32_t s = 0; s < kSegments; ++s) {
      const float x0 = kLeft + kSegmentWidth * static_cast<float>(s);
      const float x1 = x0 + kSegmentWidth;
      const float z0 = kNearEyeZ + (kFarEyeZ - kNearEyeZ) * (x0 - kLeft) / (kRight - kLeft);
      const float z1 = kNearEyeZ + (kFarEyeZ - kNearEyeZ) * (x1 - kLeft) / (kRight - kLeft);
      emit_vertex(x0, top, z0);
      emit_vertex(x1, top, z1);
      emit_vertex(x1, bottom, z1);
      emit_vertex(x0, bottom, z0);
    }
    host_.End();

    pb_printat(text_row, 0, "%s", entry.label);
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}

void FogEyeSpaceWTests::TestConstantEyePosition(const std::string &name, const EyePosition *positions,
                                                uint32_t num_positions, const FogModeColumn *columns,
                                                uint32_t num_columns, uint32_t quad_width_cols,
                                                const char *label_header) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  Pushbuffer::Begin();
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, 1.5f, -1.f / 60.f, 0.f);
  // Fog color is ABGR.
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0xFFFFFFFF);
  Pushbuffer::End();

  host_.PrepareDraw(0xFF402020);

  // Each quad occupies one text row, starting at text row 2. Values are printed to the right of each quad.
  static constexpr uint32_t kFirstTextRow = 2;
  static constexpr float kQuadHeight = 20.f;
  const float quad_width = 10.f * static_cast<float>(quad_width_cols);

  auto quad_left = [](uint32_t col) { return static_cast<float>(20 + 10 * col); };
  auto quad_top = [](uint32_t row) { return static_cast<float>(25 + 25 * (kFirstTextRow + row)); };

  for (uint32_t c = 0; c < num_columns; ++c) {
    const auto &column = columns[c];
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, column.fog_gen_mode);
    Pushbuffer::Push(NV097_SET_FOG_MODE, column.fog_mode);
    Pushbuffer::End();

    for (uint32_t i = 0; i < num_positions; ++i) {
      const auto &entry = positions[i];

      // Every vertex maps to eye position (0, 0, z, w). The composite matrix is left at the default so the screen
      // position is unaffected.
      matrix4_t model_view;
      MatrixSetIdentity(model_view);
      for (auto &row : model_view) {
        row[0] = row[1] = row[2] = row[3] = 0.f;
      }
      model_view[3][2] = entry.z;
      model_view[3][3] = entry.w;
      Pushbuffer::Begin();
      Pushbuffer::PushTransposedMatrix(NV097_SET_MODEL_VIEW_MATRIX, model_view[0]);
      Pushbuffer::PushF(NV097_SET_FOG_PLANE, 0.f, 0.f, 1.f, entry.plane_w);
      Pushbuffer::End();

      const float left = quad_left(column.text_col);
      const float top = quad_top(i);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetDiffuse(0.f, 0.f, 0.f, 1.f);
      host_.SetScreenVertex(left, top, 0.f);
      host_.SetScreenVertex(left + quad_width, top, 0.f);
      host_.SetScreenVertex(left + quad_width, top + kQuadHeight, 0.f);
      host_.SetScreenVertex(left, top + kQuadHeight, 0.f);
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  for (uint32_t i = 0; i < num_positions; ++i) {
    const uint32_t text_row = kFirstTextRow + i;
    pb_printat(text_row, 0, "%s", positions[i].label);
    for (uint32_t c = 0; c < num_columns; ++c) {
      const auto x = static_cast<uint32_t>(quad_left(columns[c].text_col) + quad_width * 0.5f);
      const auto y = static_cast<uint32_t>(quad_top(i) + kQuadHeight * 0.5f);
      const uint32_t red = (fb[y * pitch_pixels + x] >> 16) & 0xFF;
      pb_printat(text_row, columns[c].text_col + quad_width_cols + 1, "%d", red);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  if (label_header) {
    pb_printat(1, 0, "%s", label_header);
  }
  for (uint32_t c = 0; c < num_columns; ++c) {
    for (uint32_t row = 0; row < 2; ++row) {
      if (columns[c].header[row]) {
        pb_printat(row, columns[c].text_col, "%s", columns[c].header[row]);
      }
    }
  }
  pb_draw_text_screen();

  FinishDraw(name);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kFogColor);
  Pushbuffer::PushF(NV097_SET_FOG_PLANE, 0.f, 0.f, 1.f, 0.f);
  Pushbuffer::End();
}

void FogEyeSpaceWTests::TestDirectFogValue(const std::string &name, uint32_t fog_gen_mode) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, fog_gen_mode);
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, 1.5f, -1.f / 60.f, 0.f);
  // Fog color is ABGR.
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0xFFFFFFFF);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);
  Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR);
  Pushbuffer::End();

  host_.PrepareDraw(0xFF402020);

  static constexpr uint32_t kFirstTextRow = 2;
  static constexpr float kQuadHeight = 20.f;
  static constexpr uint32_t kNumValues = sizeof(kDirectFogValues) / sizeof(kDirectFogValues[0]);
  static constexpr float kQuadWidth = 10.f * static_cast<float>(kExpModeQuadWidthCols);

  auto quad_left = [](uint32_t col) { return static_cast<float>(20 + 10 * col); };
  auto quad_top = [](uint32_t row) { return static_cast<float>(25 + 25 * (kFirstTextRow + row)); };

  for (const auto &column : kExpModeColumns) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_FOG_MODE, column.fog_mode);
    Pushbuffer::End();

    for (uint32_t i = 0; i < kNumValues; ++i) {
      float value;
      memcpy(&value, &kDirectFogValues[i].bits, sizeof(value));

      const float left = quad_left(column.text_col);
      const float top = quad_top(i);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetDiffuse(0.f, 0.f, 0.f, 1.f);
      const bool use_fog_coord = fog_gen_mode == NV097_SET_FOG_GEN_MODE_V_FOG_X;
      host_.SetSpecular(0.f, 0.f, 0.f, use_fog_coord ? 0.f : value);
      host_.SetFogCoord(use_fog_coord ? value : 0.f);
      host_.SetScreenVertex(left, top, 0.f);
      host_.SetScreenVertex(left + kQuadWidth, top, 0.f);
      host_.SetScreenVertex(left + kQuadWidth, top + kQuadHeight, 0.f);
      host_.SetScreenVertex(left, top + kQuadHeight, 0.f);
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  for (uint32_t i = 0; i < kNumValues; ++i) {
    const uint32_t text_row = kFirstTextRow + i;
    pb_printat(text_row, 0, "%s", kDirectFogValues[i].label);
    for (const auto &column : kExpModeColumns) {
      const auto x = static_cast<uint32_t>(quad_left(column.text_col) + kQuadWidth * 0.5f);
      const auto y = static_cast<uint32_t>(quad_top(i) + kQuadHeight * 0.5f);
      const uint32_t red = (fb[y * pitch_pixels + x] >> 16) & 0xFF;
      pb_printat(text_row, column.text_col + kExpModeQuadWidthCols + 1, "%d", red);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "%s", fog_gen_mode == NV097_SET_FOG_GEN_MODE_V_FOG_X ? "fog coord" : "spec alpha");
  for (const auto &column : kExpModeColumns) {
    for (uint32_t row = 0; row < 2; ++row) {
      if (column.header[row]) {
        pb_printat(row, column.text_col, "%s", column.header[row]);
      }
    }
  }
  pb_draw_text_screen();

  FinishDraw(name);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kFogColor);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, false);
  Pushbuffer::End();
}

void FogEyeSpaceWTests::TestEyeGradient(const std::string &name, const EyeGradientRange *ranges, uint32_t num_ranges,
                                        const EyeGradientMode *modes, uint32_t num_modes) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  Pushbuffer::Begin();
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, 1.5f, -1.f / 60.f, 0.f);
  // Fog color is ABGR.
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0xFFFFFFFF);
  Pushbuffer::PushF(NV097_SET_FOG_PLANE, 0.f, 0.f, 1.f, 0.f);
  Pushbuffer::End();

  host_.PrepareDraw(0xFF402020);

  static constexpr uint32_t kQuadTextCol = 12;
  static constexpr uint32_t kQuadWidthCols = 25;
  static constexpr float kQuadLeft = 20.f + 10.f * kQuadTextCol;
  static constexpr float kQuadWidth = 10.f * kQuadWidthCols;
  static constexpr float kQuadHeight = 20.f;
  static constexpr uint32_t kValueTextCol = kQuadTextCol + kQuadWidthCols + 1;
  static constexpr uint32_t kValueWidthCols = 4;
  static constexpr float kSamplePositions[] = {0.1f, 0.3f, 0.5f, 0.7f, 0.9f};
  auto text_row = [num_modes](uint32_t range, uint32_t mode) { return 1 + range * (num_modes + 1) + 1 + mode; };
  auto quad_top = [](uint32_t row) { return static_cast<float>(25 + 25 * row); };

  // The eye z varies linearly with the world x coordinate of each vertex, so it changes along the width of the quad.
  vector_t world_left;
  vector_t world_right;
  host_.UnprojectPoint(world_left, vector_t{kQuadLeft, 0.f, 0.f, 1.f}, 0.f);
  host_.UnprojectPoint(world_right, vector_t{kQuadLeft + kQuadWidth, 0.f, 0.f, 1.f}, 0.f);

  for (uint32_t r = 0; r < num_ranges; ++r) {
    const auto &range = ranges[r];
    const float slope = (range.right_z - range.left_z) / (world_right[0] - world_left[0]);
    matrix4_t model_view;
    MatrixSetIdentity(model_view);
    for (auto &row : model_view) {
      row[0] = row[1] = row[2] = row[3] = 0.f;
    }
    model_view[0][2] = slope;
    model_view[3][2] = range.left_z - slope * world_left[0];
    model_view[3][3] = 1.f;
    Pushbuffer::Begin();
    Pushbuffer::PushTransposedMatrix(NV097_SET_MODEL_VIEW_MATRIX, model_view[0]);
    Pushbuffer::End();

    for (uint32_t m = 0; m < num_modes; ++m) {
      const auto &mode = modes[m];
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, mode.fog_gen_mode);
      Pushbuffer::Push(NV097_SET_FOG_MODE, mode.fog_mode);
      Pushbuffer::End();

      const float top = quad_top(text_row(r, m));
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetDiffuse(0.f, 0.f, 0.f, 1.f);
      host_.SetScreenVertex(kQuadLeft, top, 0.f);
      host_.SetScreenVertex(kQuadLeft + kQuadWidth, top, 0.f);
      host_.SetScreenVertex(kQuadLeft + kQuadWidth, top + kQuadHeight, 0.f);
      host_.SetScreenVertex(kQuadLeft, top + kQuadHeight, 0.f);
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  for (uint32_t r = 0; r < num_ranges; ++r) {
    const auto &range = ranges[r];
    const uint32_t header_row = text_row(r, 0) - 1;
    pb_printat(header_row, 0, "%s", range.label);
    uint32_t sample_index = 0;
    for (auto position : kSamplePositions) {
      const float z = range.left_z + (range.right_z - range.left_z) * position;
      pb_printat(header_row, kValueTextCol + sample_index * kValueWidthCols, "%d", static_cast<int>(z));
      ++sample_index;
    }

    for (uint32_t m = 0; m < num_modes; ++m) {
      const auto &mode = modes[m];
      const uint32_t row = text_row(r, m);
      pb_printat(row, 0, "%s", mode.label);
      sample_index = 0;
      for (auto position : kSamplePositions) {
        const auto x = static_cast<uint32_t>(kQuadLeft + kQuadWidth * position);
        const auto y = static_cast<uint32_t>(quad_top(row) + kQuadHeight * 0.5f);
        const uint32_t red = (fb[y * pitch_pixels + x] >> 16) & 0xFF;
        pb_printat(row, kValueTextCol + sample_index * kValueWidthCols, "%d", red);
        ++sample_index;
      }
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kFogColor);
  Pushbuffer::End();
}

void FogEyeSpaceWTests::TestFactorCurves(const std::string &name) {
  struct Block {
    uint32_t fog_mode;
    const char *label;
    uint32_t text_row;
  };
  static constexpr Block kBlocks[] = {
      {NV097_SET_FOG_MODE_V_EXP, "EXP: 255 * 2^(-k/256)", 1},
      {NV097_SET_FOG_MODE_V_EXP2, "EXP2: 255 * 2^(-32 (k/4096)^2)", 5},
      {NV097_SET_FOG_MODE_V_LINEAR, "LINEAR: 255 * (0.5 - k/4096)", 9},
  };
  static constexpr uint32_t kColumns = 256;
  static constexpr uint32_t kRows = 8;
  static constexpr uint32_t kSteps = kColumns * kRows;
  static constexpr uint32_t kCellWidth = 2;
  static constexpr uint32_t kCellHeight = 4;
  static constexpr uint32_t kBlockLeft = 64;

  // Text row r is at Y = 25 + 25r; a block covers the two text rows below its label.
  auto cell_left = [](uint32_t column) { return kBlockLeft + kCellWidth * column; };
  auto cell_top = [](const Block &block, uint32_t row) { return 25 + 25 * (block.text_row + 1) + kCellHeight * row; };

  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, false);
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, true);
  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, NV097_SET_FOG_GEN_MODE_V_FOG_X);
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, 1.5f, -1.f / 4096.f, 0.f);
  // Fog color is ABGR.
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0xFF000000);
  Pushbuffer::End();

  host_.PrepareDraw(0xFF402020);

  for (const auto &block : kBlocks) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_FOG_MODE, block.fog_mode);
    Pushbuffer::End();

    for (uint32_t row = 0; row < kRows; ++row) {
      const auto top = static_cast<float>(cell_top(block, row));
      const auto bottom = top + static_cast<float>(kCellHeight);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetDiffuse(1.f, 1.f, 1.f, 1.f);
      for (uint32_t column = 0; column < kColumns; ++column) {
        const auto left = static_cast<float>(cell_left(column));
        const auto right = left + static_cast<float>(kCellWidth);
        host_.SetFogCoord(static_cast<float>(row * kColumns + column));
        host_.SetScreenVertex(left, top, 0.f);
        host_.SetScreenVertex(right, top, 0.f);
        host_.SetScreenVertex(right, bottom, 0.f);
        host_.SetScreenVertex(left, bottom, 0.f);
      }
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  for (const auto &block : kBlocks) {
    auto factor = [&](uint32_t k) {
      const uint32_t x = cell_left(k % kColumns) + kCellWidth / 2;
      const uint32_t y = cell_top(block, k / kColumns) + kCellHeight / 2;
      return (fb[y * pitch_pixels + x] >> 16) & 0xFF;
    };

    PrintMsg("%s: k 0 F %u", block.label, factor(0));
    uint32_t changes = 0;
    for (uint32_t k = 1; k < kSteps; ++k) {
      if (factor(k) != factor(k - 1)) {
        ++changes;
        PrintMsg(", %u %u", k, factor(k));
      }
    }
    PrintMsg("\n");

    pb_printat(block.text_row, 0, "%s", block.label);
    char summary[64];
    int length = snprintf(summary, sizeof(summary), "k 0, 256..1792:");
    for (uint32_t row = 0; row < kRows; ++row) {
      length += snprintf(summary + length, sizeof(summary) - length, " %u", factor(row * kColumns));
    }
    snprintf(summary + length, sizeof(summary) - length, "; %u steps", changes);
    pb_printat(block.text_row + 3, 0, "%s", summary);
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(13, 0, "Fog coord k per 2x4 cell: 256 row + column; fog params");
  pb_printat(14, 0, "1.5, -1/4096. Red channel is the 8-bit fog factor.");
  pb_draw_text_screen();

  FinishDraw(name);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kFogColor);
  Pushbuffer::End();
}
