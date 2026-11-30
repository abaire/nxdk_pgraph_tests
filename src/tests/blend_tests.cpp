#include "blend_tests.h"

#include <pbkit/pbkit.h>

#include <memory>
#include <utility>
#include <vector>

#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_generator.h"

// From pbkit.c, DMA_A is set to channel 3 by default
// NV097_SET_CONTEXT_DMA_A == NV20_TCL_PRIMITIVE_3D_SET_OBJECT1
static constexpr uint32_t kDefaultDMAChannelA = 3;
// From pbkit.c, DMA_B is set to channel 11 by default
// NV097_SET_CONTEXT_DMA_B == NV20_TCL_PRIMITIVE_3D_SET_OBJECT2
// static constexpr uint32_t kDefaultDMAChannelB = 11;
// From pbkit.c, DMA_COLOR is set to channel 9 by default.
// NV097_SET_CONTEXT_DMA_COLOR == NV20_TCL_PRIMITIVE_3D_SET_OBJECT3
static constexpr uint32_t kDefaultDMAColorChannel = 9;

static constexpr uint32_t kCheckerboardA = 0xFF202020;
static constexpr uint32_t kCheckerboardB = 0xFF000000;

static constexpr uint32_t kBlendColorConstant = 0x55555555;
static constexpr uint32_t kColorSwatchBackground = 0x33333333;
static constexpr uint32_t kBlendCheckerboardSize = 16;

struct BlendFunc {
  const char *name;
  uint32_t value;
};

static constexpr struct BlendFunc kBlendEqns[] = {
    {"ADD", NV097_SET_BLEND_EQUATION_V_FUNC_ADD},
    {"SUB", NV097_SET_BLEND_EQUATION_V_FUNC_SUBTRACT},
    {"REVSUB", NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT},
    {"MIN", NV097_SET_BLEND_EQUATION_V_MIN},
    {"MAX", NV097_SET_BLEND_EQUATION_V_MAX},
    {"SADD", NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED},
    {"SREVSUB", NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED},
};

// SFACTORs and DFACTORS are all identical
static constexpr struct BlendFunc kBlendFactors[] = {
    {"0", NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO},
    {"1", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE},
    {"srcRGB", NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_COLOR},
    {"1-srcRGB", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_SRC_COLOR},
    {"srcA", NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA},
    {"1-srcA", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_SRC_ALPHA},
    {"dstA", NV097_SET_BLEND_FUNC_SFACTOR_V_DST_ALPHA},
    {"1-dstA", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_DST_ALPHA},
    {"dstRGB", NV097_SET_BLEND_FUNC_SFACTOR_V_DST_COLOR},
    {"1-dstRGB", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_DST_COLOR},
    {"srcAsat", NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA_SATURATE},
    {"cRGB", NV097_SET_BLEND_FUNC_SFACTOR_V_CONSTANT_COLOR},
    {"1-cRGB", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_CONSTANT_COLOR},
    {"cA", NV097_SET_BLEND_FUNC_SFACTOR_V_CONSTANT_ALPHA},
    {"1-cA", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_CONSTANT_ALPHA},
};

static constexpr auto kNumBlendFactors = sizeof(kBlendFactors) / sizeof(kBlendFactors[0]);

static constexpr uint32_t kTextureSize = 256;
static constexpr uint32_t kTexturePitch = kTextureSize * 4;

static constexpr uint32_t kColorSwatchSize = kTextureSize / 4;
static constexpr uint32_t kColorSwatchTextureHeight = kColorSwatchSize * 4;
static constexpr uint32_t kColorSwatchTexturePitch = kColorSwatchSize * 4;

static constexpr char kSignedAddTestName[] = "SignedAdd";
static constexpr char kSignedReverseSubtractTestName[] = "SignedReverseSubtract";
static constexpr char kSignedAddOrderTestName[] = "SignedAddOrder";
static constexpr char kSignedReverseSubtractOrderTestName[] = "SignedReverseSubtractOrder";
static constexpr char kSignedAddOverlapDepthTestName[] = "SignedAddOverlapDepth";
static constexpr char kSignedReverseSubtractOverlapDepthTestName[] = "SignedReverseSubtractOverlapDepth";
static constexpr char kSignedAddOverlapStencilTestName[] = "SignedAddOverlapStencil";
static constexpr char kSignedReverseSubtractOverlapStencilTestName[] = "SignedReverseSubtractOverlapStencil";
static constexpr char kSignedAddDrawArraysTestName[] = "SignedAddDrawArrays";
static constexpr char kSignedReverseSubtractDrawArraysTestName[] = "SignedReverseSubtractDrawArrays";
static constexpr char kSignedAddTriangleStripTestName[] = "SignedAddTriangleStrip";
static constexpr char kSignedAddTriangleFanTestName[] = "SignedAddTriangleFan";
static constexpr char kSignedAddQuadStripTestName[] = "SignedAddQuadStrip";

/**
 * Initializes the test suite and creates test cases.
 *
 * Each #spot_<sfactor>_<equation> test renders 15 cells into a 512x512 A8R8G8B8 surface that is pre-filled with an
 * 8 pixel checkerboard of 0x33333333 and 0xFF000000, then composites that surface with SRC_ALPHA/ONE_MINUS_SRC_ALPHA
 * over a checkerboard background. The cells are laid out in rows of five, one per destination factor in the order
 * ZERO, ONE, SRC_COLOR, ONE_MINUS_SRC_COLOR, SRC_ALPHA, ONE_MINUS_SRC_ALPHA, DST_ALPHA, ONE_MINUS_DST_ALPHA,
 * DST_COLOR, ONE_MINUS_DST_COLOR, SRC_ALPHA_SATURATE, CONSTANT_COLOR, ONE_MINUS_CONSTANT_COLOR, CONSTANT_ALPHA,
 * ONE_MINUS_CONSTANT_ALPHA. The blend constant color is 0x55555555. Each cell contains a column of green, red, blue
 * and white swatches with alpha 0xDD whose color channels are blended and alpha is written unblended, a column of
 * white, blue, red and green swatches with alpha 0xDD whose color and alpha are both blended, and a stack of
 * concentric green, red, blue and white squares with alphas 0x7F, 0xFF, 0x80 and 0x00 whose colors are written
 * unblended and alpha is blended.
 *
 * The <sfactor>_<equation>_<dfactor> tests are interactive only. Each renders the same three groups as one cell of
 * the corresponding #spot test, enlarged, over a 16 pixel checkerboard, and produces the same per-channel results.
 *
 * @tc #spot_0_ADD
 *   Renders one cell per destination factor with source factor ZERO and blend equation V_FUNC_ADD. Each channel is
 *   source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_1_ADD
 *   Renders one cell per destination factor with source factor ONE and blend equation V_FUNC_ADD. Each channel is
 *   source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_srcRGB_ADD
 *   Renders one cell per destination factor with source factor SRC_COLOR and blend equation V_FUNC_ADD. Each channel is
 *   source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_1-srcRGB_ADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_COLOR and blend equation V_FUNC_ADD. Each
 *   channel is source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_srcA_ADD
 *   Renders one cell per destination factor with source factor SRC_ALPHA and blend equation V_FUNC_ADD. Each channel is
 *   source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_1-srcA_ADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_ALPHA and blend equation V_FUNC_ADD. Each
 *   channel is source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_dstA_ADD
 *   Renders one cell per destination factor with source factor DST_ALPHA and blend equation V_FUNC_ADD. Each channel is
 *   source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_1-dstA_ADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_ALPHA and blend equation V_FUNC_ADD. Each
 *   channel is source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_dstRGB_ADD
 *   Renders one cell per destination factor with source factor DST_COLOR and blend equation V_FUNC_ADD. Each channel is
 *   source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_1-dstRGB_ADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_COLOR and blend equation V_FUNC_ADD. Each
 *   channel is source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_srcAsat_ADD
 *   Renders one cell per destination factor with source factor SRC_ALPHA_SATURATE and blend equation V_FUNC_ADD. Each
 *   channel is source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_cRGB_ADD
 *   Renders one cell per destination factor with source factor CONSTANT_COLOR and blend equation V_FUNC_ADD. Each
 *   channel is source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_1-cRGB_ADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_COLOR and blend equation V_FUNC_ADD.
 *   Each channel is source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_cA_ADD
 *   Renders one cell per destination factor with source factor CONSTANT_ALPHA and blend equation V_FUNC_ADD. Each
 *   channel is source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_1-cA_ADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_ALPHA and blend equation V_FUNC_ADD.
 *   Each channel is source * sfactor + destination * dfactor, saturated at 0xFF.
 *
 * @tc #spot_0_SUB
 *   Renders one cell per destination factor with source factor ZERO and blend equation V_FUNC_SUBTRACT. Each channel is
 *   source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_1_SUB
 *   Renders one cell per destination factor with source factor ONE and blend equation V_FUNC_SUBTRACT. Each channel is
 *   source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_srcRGB_SUB
 *   Renders one cell per destination factor with source factor SRC_COLOR and blend equation V_FUNC_SUBTRACT. Each
 *   channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_1-srcRGB_SUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_COLOR and blend equation V_FUNC_SUBTRACT.
 *   Each channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_srcA_SUB
 *   Renders one cell per destination factor with source factor SRC_ALPHA and blend equation V_FUNC_SUBTRACT. Each
 *   channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_1-srcA_SUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_ALPHA and blend equation V_FUNC_SUBTRACT.
 *   Each channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_dstA_SUB
 *   Renders one cell per destination factor with source factor DST_ALPHA and blend equation V_FUNC_SUBTRACT. Each
 *   channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_1-dstA_SUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_ALPHA and blend equation V_FUNC_SUBTRACT.
 *   Each channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_dstRGB_SUB
 *   Renders one cell per destination factor with source factor DST_COLOR and blend equation V_FUNC_SUBTRACT. Each
 *   channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_1-dstRGB_SUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_COLOR and blend equation V_FUNC_SUBTRACT.
 *   Each channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_srcAsat_SUB
 *   Renders one cell per destination factor with source factor SRC_ALPHA_SATURATE and blend equation V_FUNC_SUBTRACT.
 *   Each channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_cRGB_SUB
 *   Renders one cell per destination factor with source factor CONSTANT_COLOR and blend equation V_FUNC_SUBTRACT. Each
 *   channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_1-cRGB_SUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_COLOR and blend equation
 *   V_FUNC_SUBTRACT. Each channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_cA_SUB
 *   Renders one cell per destination factor with source factor CONSTANT_ALPHA and blend equation V_FUNC_SUBTRACT. Each
 *   channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_1-cA_SUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_ALPHA and blend equation
 *   V_FUNC_SUBTRACT. Each channel is source * sfactor - destination * dfactor, clamped at 0x00.
 *
 * @tc #spot_0_REVSUB
 *   Renders one cell per destination factor with source factor ZERO and blend equation V_FUNC_REVERSE_SUBTRACT. Each
 *   channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_1_REVSUB
 *   Renders one cell per destination factor with source factor ONE and blend equation V_FUNC_REVERSE_SUBTRACT. Each
 *   channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_srcRGB_REVSUB
 *   Renders one cell per destination factor with source factor SRC_COLOR and blend equation V_FUNC_REVERSE_SUBTRACT.
 *   Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_1-srcRGB_REVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT. Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_srcA_REVSUB
 *   Renders one cell per destination factor with source factor SRC_ALPHA and blend equation V_FUNC_REVERSE_SUBTRACT.
 *   Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_1-srcA_REVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT. Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_dstA_REVSUB
 *   Renders one cell per destination factor with source factor DST_ALPHA and blend equation V_FUNC_REVERSE_SUBTRACT.
 *   Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_1-dstA_REVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT. Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_dstRGB_REVSUB
 *   Renders one cell per destination factor with source factor DST_COLOR and blend equation V_FUNC_REVERSE_SUBTRACT.
 *   Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_1-dstRGB_REVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT. Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_srcAsat_REVSUB
 *   Renders one cell per destination factor with source factor SRC_ALPHA_SATURATE and blend equation
 *   V_FUNC_REVERSE_SUBTRACT. Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_cRGB_REVSUB
 *   Renders one cell per destination factor with source factor CONSTANT_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT. Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_1-cRGB_REVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT. Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_cA_REVSUB
 *   Renders one cell per destination factor with source factor CONSTANT_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT. Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_1-cA_REVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT. Each channel is destination * dfactor - source * sfactor, clamped at 0x00.
 *
 * @tc #spot_0_MIN
 *   Renders one cell per destination factor with source factor ZERO and blend equation V_MIN. The blend factors have no
 *   effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_1_MIN
 *   Renders one cell per destination factor with source factor ONE and blend equation V_MIN. The blend factors have no
 *   effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_srcRGB_MIN
 *   Renders one cell per destination factor with source factor SRC_COLOR and blend equation V_MIN. The blend factors
 *   have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_1-srcRGB_MIN
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_COLOR and blend equation V_MIN. The blend
 *   factors have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_srcA_MIN
 *   Renders one cell per destination factor with source factor SRC_ALPHA and blend equation V_MIN. The blend factors
 *   have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_1-srcA_MIN
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_ALPHA and blend equation V_MIN. The blend
 *   factors have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_dstA_MIN
 *   Renders one cell per destination factor with source factor DST_ALPHA and blend equation V_MIN. The blend factors
 *   have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_1-dstA_MIN
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_ALPHA and blend equation V_MIN. The blend
 *   factors have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_dstRGB_MIN
 *   Renders one cell per destination factor with source factor DST_COLOR and blend equation V_MIN. The blend factors
 *   have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_1-dstRGB_MIN
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_COLOR and blend equation V_MIN. The blend
 *   factors have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_srcAsat_MIN
 *   Renders one cell per destination factor with source factor SRC_ALPHA_SATURATE and blend equation V_MIN. The blend
 *   factors have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_cRGB_MIN
 *   Renders one cell per destination factor with source factor CONSTANT_COLOR and blend equation V_MIN. The blend
 *   factors have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_1-cRGB_MIN
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_COLOR and blend equation V_MIN. The
 *   blend factors have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_cA_MIN
 *   Renders one cell per destination factor with source factor CONSTANT_ALPHA and blend equation V_MIN. The blend
 *   factors have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_1-cA_MIN
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_ALPHA and blend equation V_MIN. The
 *   blend factors have no effect, so every cell is identical. Each channel is the minimum of source and destination.
 *
 * @tc #spot_0_MAX
 *   Renders one cell per destination factor with source factor ZERO and blend equation V_MAX. The blend factors have no
 *   effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_1_MAX
 *   Renders one cell per destination factor with source factor ONE and blend equation V_MAX. The blend factors have no
 *   effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_srcRGB_MAX
 *   Renders one cell per destination factor with source factor SRC_COLOR and blend equation V_MAX. The blend factors
 *   have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_1-srcRGB_MAX
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_COLOR and blend equation V_MAX. The blend
 *   factors have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_srcA_MAX
 *   Renders one cell per destination factor with source factor SRC_ALPHA and blend equation V_MAX. The blend factors
 *   have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_1-srcA_MAX
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_ALPHA and blend equation V_MAX. The blend
 *   factors have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_dstA_MAX
 *   Renders one cell per destination factor with source factor DST_ALPHA and blend equation V_MAX. The blend factors
 *   have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_1-dstA_MAX
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_ALPHA and blend equation V_MAX. The blend
 *   factors have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_dstRGB_MAX
 *   Renders one cell per destination factor with source factor DST_COLOR and blend equation V_MAX. The blend factors
 *   have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_1-dstRGB_MAX
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_COLOR and blend equation V_MAX. The blend
 *   factors have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_srcAsat_MAX
 *   Renders one cell per destination factor with source factor SRC_ALPHA_SATURATE and blend equation V_MAX. The blend
 *   factors have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_cRGB_MAX
 *   Renders one cell per destination factor with source factor CONSTANT_COLOR and blend equation V_MAX. The blend
 *   factors have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_1-cRGB_MAX
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_COLOR and blend equation V_MAX. The
 *   blend factors have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_cA_MAX
 *   Renders one cell per destination factor with source factor CONSTANT_ALPHA and blend equation V_MAX. The blend
 *   factors have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_1-cA_MAX
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_ALPHA and blend equation V_MAX. The
 *   blend factors have no effect, so every cell is identical. Each channel is the maximum of source and destination.
 *
 * @tc #spot_0_SADD
 *   Renders one cell per destination factor with source factor ZERO and blend equation V_FUNC_ADD_SIGNED. The blend
 *   factors have no effect, so every cell is identical. Each channel is the destination plus the source interpreted as
 *   a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1_SADD
 *   Renders one cell per destination factor with source factor ONE and blend equation V_FUNC_ADD_SIGNED. The blend
 *   factors have no effect, so every cell is identical. Each channel is the destination plus the source interpreted as
 *   a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_srcRGB_SADD
 *   Renders one cell per destination factor with source factor SRC_COLOR and blend equation V_FUNC_ADD_SIGNED. The
 *   blend factors have no effect, so every cell is identical. Each channel is the destination plus the source
 *   interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-srcRGB_SADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_COLOR and blend equation
 *   V_FUNC_ADD_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the destination
 *   plus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_srcA_SADD
 *   Renders one cell per destination factor with source factor SRC_ALPHA and blend equation V_FUNC_ADD_SIGNED. The
 *   blend factors have no effect, so every cell is identical. Each channel is the destination plus the source
 *   interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-srcA_SADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_ALPHA and blend equation
 *   V_FUNC_ADD_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the destination
 *   plus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_dstA_SADD
 *   Renders one cell per destination factor with source factor DST_ALPHA and blend equation V_FUNC_ADD_SIGNED. The
 *   blend factors have no effect, so every cell is identical. Each channel is the destination plus the source
 *   interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-dstA_SADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_ALPHA and blend equation
 *   V_FUNC_ADD_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the destination
 *   plus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_dstRGB_SADD
 *   Renders one cell per destination factor with source factor DST_COLOR and blend equation V_FUNC_ADD_SIGNED. The
 *   blend factors have no effect, so every cell is identical. Each channel is the destination plus the source
 *   interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-dstRGB_SADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_COLOR and blend equation
 *   V_FUNC_ADD_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the destination
 *   plus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_srcAsat_SADD
 *   Renders one cell per destination factor with source factor SRC_ALPHA_SATURATE and blend equation V_FUNC_ADD_SIGNED.
 *   The blend factors have no effect, so every cell is identical. Each channel is the destination plus the source
 *   interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_cRGB_SADD
 *   Renders one cell per destination factor with source factor CONSTANT_COLOR and blend equation V_FUNC_ADD_SIGNED. The
 *   blend factors have no effect, so every cell is identical. Each channel is the destination plus the source
 *   interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-cRGB_SADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_COLOR and blend equation
 *   V_FUNC_ADD_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the destination
 *   plus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_cA_SADD
 *   Renders one cell per destination factor with source factor CONSTANT_ALPHA and blend equation V_FUNC_ADD_SIGNED. The
 *   blend factors have no effect, so every cell is identical. Each channel is the destination plus the source
 *   interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-cA_SADD
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_ALPHA and blend equation
 *   V_FUNC_ADD_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the destination
 *   plus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_0_SREVSUB
 *   Renders one cell per destination factor with source factor ZERO and blend equation V_FUNC_REVERSE_SUBTRACT_SIGNED.
 *   The blend factors have no effect, so every cell is identical. Each channel is the destination minus the source
 *   interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1_SREVSUB
 *   Renders one cell per destination factor with source factor ONE and blend equation V_FUNC_REVERSE_SUBTRACT_SIGNED.
 *   The blend factors have no effect, so every cell is identical. Each channel is the destination minus the source
 *   interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_srcRGB_SREVSUB
 *   Renders one cell per destination factor with source factor SRC_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-srcRGB_SREVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_srcA_SREVSUB
 *   Renders one cell per destination factor with source factor SRC_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-srcA_SREVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_SRC_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_dstA_SREVSUB
 *   Renders one cell per destination factor with source factor DST_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-dstA_SREVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_dstRGB_SREVSUB
 *   Renders one cell per destination factor with source factor DST_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-dstRGB_SREVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_DST_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_srcAsat_SREVSUB
 *   Renders one cell per destination factor with source factor SRC_ALPHA_SATURATE and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_cRGB_SREVSUB
 *   Renders one cell per destination factor with source factor CONSTANT_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-cRGB_SREVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_COLOR and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_cA_SREVSUB
 *   Renders one cell per destination factor with source factor CONSTANT_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc #spot_1-cA_SREVSUB
 *   Renders one cell per destination factor with source factor ONE_MINUS_CONSTANT_ALPHA and blend equation
 *   V_FUNC_REVERSE_SUBTRACT_SIGNED. The blend factors have no effect, so every cell is identical. Each channel is the
 *   destination minus the source interpreted as a two's complement byte, saturated to [0x00, 0xFF].
 *
 * @tc SignedAdd
 *   Fills a 128x32 linear A8R8G8B8 surface in texture memory with 0xFFC08040 and renders four vertical strips into it
 *   with blend equation V_FUNC_ADD_SIGNED and factors ONE/ONE. Every channel of each strip's diffuse color has the
 *   same byte: 0x01, 0xFF, 0x7F, and 0x80 from left to right. The CPU-read value at the center of each strip is
 *   printed. Each destination channel differs, so a single strip shows mid-range arithmetic (0x80), saturation
 *   towards 0xFF (0xC0, 0xFF), and saturation towards 0x00 (0x40). The source is added to the destination as a two's
 *   complement byte, saturating at 0x00 and 0xFF: the strips read 0xFFC18141, 0xFEBF7F3F, 0xFFFFFFBF, and 0x7F400000.
 *
 * @tc SignedReverseSubtract
 *   Identical to SignedAdd, except that the blend equation is V_FUNC_REVERSE_SUBTRACT_SIGNED. The source, as a two's
 *   complement byte, is subtracted from the destination, saturating at 0x00 and 0xFF: the strips read 0xFEBF7F3F,
 *   0xFFC18141, 0x80410100, and 0xFFFFFFC0.
 *
 * @tc SignedAddOrder
 *   Renders six vertical 32x32 strips into a 192x32 linear A8R8G8B8 surface in texture memory with blend equation
 *   V_FUNC_ADD_SIGNED and factors ONE/ONE, depth and stencil tests disabled. Each strip is pre-filled with a flat
 *   destination byte (same in all channels) and receives two overlapping quads covering the whole strip, drawn in order
 *   with flat diffuse colors whose channels all have the same byte. Bytes are listed as destination, first quad,
 *   second quad:
 *     strip 0: 0x01, 0xFE, 0x02, both quads in a single begin/end pair
 *     strip 1: 0xFE, 0xFE, 0x02, single begin/end pair
 *     strip 2: 0x80, 0xFE, 0x02, single begin/end pair
 *     strip 3: 0x01, 0xFE, 0x02, quads in separate begin/end pairs
 *     strip 4: 0xFE, 0x02, 0xFE, single begin/end pair
 *     strip 5: 0x01, 0x02, 0xFE, single begin/end pair
 *   The CPU-read value at the center of each strip is printed. Each quad is applied in draw order and saturated before
 *   the next, including within a single begin/end pair: the strips read 0x02020202, 0xFEFEFEFE, 0x80808080,
 *   0x02020202, 0xFDFDFDFD, and 0x01010101.
 *
 * @tc SignedReverseSubtractOrder
 *   Identical to SignedAddOrder, except that the blend equation is V_FUNC_REVERSE_SUBTRACT_SIGNED and the source bytes
 *   are swapped (0x02 and 0xFE exchanged). Bytes are listed as destination, first quad, second quad:
 *     strip 0: 0x01, 0x02, 0xFE, single begin/end pair
 *     strip 1: 0xFE, 0x02, 0xFE, single begin/end pair
 *     strip 2: 0x80, 0x02, 0xFE, single begin/end pair
 *     strip 3: 0x01, 0x02, 0xFE, quads in separate begin/end pairs
 *     strip 4: 0xFE, 0xFE, 0x02, single begin/end pair
 *     strip 5: 0x01, 0xFE, 0x02, single begin/end pair
 *   As with SignedAddOrder, each quad is applied in draw order and saturated before the next: the strips read
 *   0x02020202, 0xFEFEFEFE, 0x80808080, 0x02020202, 0xFDFDFDFD, and 0x01010101.
 *
 * @tc SignedAddDrawArrays
 *   Renders four vertical 32x32 strips into a 128x32 linear A8R8G8B8 surface in texture memory, with a Z24S8 zeta
 *   buffer, blend equation V_FUNC_ADD_SIGNED and factors ONE/ONE, stencil test disabled. Each strip is pre-filled with
 *   a flat destination byte (same in all channels) and receives two quads covering the whole strip, each drawn by its
 *   own BEGIN(QUADS), DRAW_ARRAYS, END sequence from a single vertex buffer, with the two sequences pushed back to
 *   back. Diffuse colors have the same byte in all channels. The depth buffer is cleared to the far value and, for
 *   strip 3 only, the depth test is enabled with LESS and depth writes on. Values are listed as destination, first
 *   quad, second quad:
 *     strip 0: 0x01, 0xFE, 0x02, no depth test
 *     strip 1: 0xFE, 0x02, 0xFE, no depth test
 *     strip 2: 0xFE, 0xFE, 0x02, no depth test
 *     strip 3: 0x80, 0x02, 0x02, depth test on, first quad nearer than the second
 *   The CPU-read value at the center of each strip is printed.
 *   Each quad is applied in draw order and saturated before the next, and the second quad of strip 3 fails the depth
 *   test against the depth written by the first: the strips read 0x02020202, 0xFDFDFDFD, 0xFEFEFEFE, and 0x82828282.
 *
 * @tc SignedReverseSubtractDrawArrays
 *   Identical to SignedAddDrawArrays, except that the blend equation is V_FUNC_REVERSE_SUBTRACT_SIGNED and the source
 *   bytes are negated (0x02 and 0xFE exchanged).
 *   The strips read the same values as in SignedAddDrawArrays: 0x02020202, 0xFDFDFDFD, 0xFEFEFEFE, and 0x82828282.
 *
 * @tc SignedAddOverlapDepth
 *   Renders into a 32x32 linear A8R8G8B8 surface in texture memory pre-filled with 0x80808080, with a Z24S8 zeta
 *   buffer cleared to the far value, blend equation V_FUNC_ADD_SIGNED and factors ONE/ONE. The depth test is enabled
 *   with LESS and depth writes on, and the stencil test is disabled. A single begin/end pair draws two quads covering
 *   the whole surface: the first is nearer and has diffuse bytes 0x02, the second is farther and has diffuse bytes
 *   0x02. The CPU-read value at the center is printed.
 *   The second quad fails the depth test against the depth written by the first, so the surface reads 0x82828282.
 *
 * @tc SignedReverseSubtractOverlapDepth
 *   Identical to SignedAddOverlapDepth, except that the blend equation is V_FUNC_REVERSE_SUBTRACT_SIGNED and the
 *   diffuse bytes are 0xFE. The second quad is rejected as in that test, so the surface reads 0x82828282.
 *
 * @tc SignedAddOverlapStencil
 *   Renders into a 32x32 linear A8R8G8B8 surface in texture memory pre-filled with 0x80808080, with a Z24S8 zeta
 *   buffer cleared to depth far and stencil 0, blend equation V_FUNC_ADD_SIGNED and factors ONE/ONE. The depth test is
 *   disabled. The stencil test is enabled with func EQUAL, reference 0, mask 0xFF, write mask 0xFF, and ops
 *   KEEP/KEEP/INCR for fail/zfail/zpass. A single begin/end pair draws two quads covering the whole surface, both
 *   with diffuse bytes 0x02. The CPU-read value at the center is printed.
 *   The second quad fails the stencil test against the stencil written by the first, so the surface reads 0x82828282.
 *
 * @tc SignedReverseSubtractOverlapStencil
 *   Identical to SignedAddOverlapStencil, except that the blend equation is V_FUNC_REVERSE_SUBTRACT_SIGNED and the
 *   diffuse bytes are 0xFE. The second quad is rejected as in that test, so the surface reads 0x82828282.
 *
 * @tc SignedAddTriangleStrip
 *   Renders twelve 32x32 cells into a 384x32 linear A8R8G8B8 surface in texture memory pre-filled with 0x10101010,
 *   with a Z24S8 zeta buffer, blend equation V_FUNC_ADD_SIGNED and factors ONE/ONE, depth and stencil tests disabled,
 *   flat shading, front face CCW, and cull face BACK. Each cell is one begin/end pair drawing a TRIANGLE_STRIP of five
 *   vertices at (0,0), (0,32), (32,0), (0,0), (0,32) relative to the cell, so all three triangles cover the same
 *   pixels. The first and third triangles are counter-clockwise on screen; the second, whose vertex order the strip
 *   reverses, is clockwise. Diffuse colors have the same byte in all channels: 0xEC, 0x04, 0x08, 0x40, 0x20 with
 *   FLAT_SHADE_OP FIRST and 0x40, 0x20, 0xEC, 0x04, 0x08 with LAST, so the provoking vertices of the three triangles
 *   (vertex i for FIRST, i + 2 for LAST) have bytes 0xEC, 0x04, 0x08 in draw order. From left to right, the cells
 *   cover every combination of submission (inline SET_VERTEX4F vertices, DRAW_ARRAYS, ARRAY_ELEMENT16/32 inline
 *   elements), FLAT_SHADE_OP (FIRST, LAST), and culling (off, on). The CPU-read value at (10, 10) in each cell is
 *   printed.
 *   Each triangle is applied in draw order and saturated before the next, so 0x10 - 0x14 saturates to 0x00 and then
 *   0x04 and 0x08 are added. Cells without culling read 0x0C0C0C0C. With culling, the clockwise second triangle is
 *   discarded and the cells read 0x08080808.
 *
 * @tc SignedAddTriangleFan
 *   Identical to SignedAddTriangleStrip, except that each cell draws a TRIANGLE_FAN with its hub at (0,0) and the
 *   remaining vertices at (0,32), (32,0), (0,32), (32,0). Triangle i uses the hub and vertices i + 1 and i + 2; the
 *   first and third are counter-clockwise and the second is clockwise. Diffuse bytes are 0x30, 0xEC, 0x04, 0x08, 0x40
 *   with FLAT_SHADE_OP FIRST and 0x30, 0x40, 0xEC, 0x04, 0x08 with LAST, so the provoking vertices (vertex i + 1 for
 *   FIRST, i + 2 for LAST, never the hub) have bytes 0xEC, 0x04, 0x08 in draw order.
 *   As in SignedAddTriangleStrip, cells without culling read 0x0C0C0C0C and cells with culling read 0x08080808.
 *
 * @tc SignedAddQuadStrip
 *   Identical to SignedAddTriangleStrip, except that each cell draws a QUAD_STRIP of eight vertices at (2,2), (2,30),
 *   (30,2), (30,30), repeated twice. Quad i uses vertices 2i, 2i + 1, 2i + 3, 2i + 2, so all three quads cover the
 *   same pixels; the first and third are counter-clockwise and the second is clockwise. Diffuse bytes are 0x40, 0x40,
 *   0x40, 0xEC, 0x40, 0x04, 0x40, 0x08 with either FLAT_SHADE_OP, so the provoking vertices (vertex 2i + 3 in both
 *   modes) have bytes 0xEC, 0x04, 0x08 in draw order. The CPU-read value at (16, 8) in each cell is printed.
 *   As in SignedAddTriangleStrip, cells without culling read 0x0C0C0C0C and cells with culling read 0x08080808.
 */
BlendTests::BlendTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Blend tests", config) {
  tests_[kSignedAddTestName] = [this]() {
    TestSigned(kSignedAddTestName, NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED, "ADD_SIGNED");
  };
  tests_[kSignedReverseSubtractTestName] = [this]() {
    TestSigned(kSignedReverseSubtractTestName, NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED,
               "REVERSE_SUBTRACT_SIGNED");
  };
  tests_[kSignedAddOrderTestName] = [this]() {
    TestSignedOrder(kSignedAddOrderTestName, NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED, "ADD_SIGNED");
  };
  tests_[kSignedReverseSubtractOrderTestName] = [this]() {
    TestSignedOrder(kSignedReverseSubtractOrderTestName, NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED,
                    "REVERSE_SUBTRACT_SIGNED");
  };
  tests_[kSignedAddOverlapDepthTestName] = [this]() {
    TestSignedOverlap(kSignedAddOverlapDepthTestName, NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED, "ADD_SIGNED", false);
  };
  tests_[kSignedReverseSubtractOverlapDepthTestName] = [this]() {
    TestSignedOverlap(kSignedReverseSubtractOverlapDepthTestName,
                      NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED, "REVERSE_SUBTRACT_SIGNED", false);
  };
  tests_[kSignedAddOverlapStencilTestName] = [this]() {
    TestSignedOverlap(kSignedAddOverlapStencilTestName, NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED, "ADD_SIGNED", true);
  };
  tests_[kSignedReverseSubtractOverlapStencilTestName] = [this]() {
    TestSignedOverlap(kSignedReverseSubtractOverlapStencilTestName,
                      NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED, "REVERSE_SUBTRACT_SIGNED", true);
  };
  tests_[kSignedAddDrawArraysTestName] = [this]() {
    TestSignedDrawArrays(kSignedAddDrawArraysTestName, NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED, "ADD_SIGNED");
  };
  tests_[kSignedReverseSubtractDrawArraysTestName] = [this]() {
    TestSignedDrawArrays(kSignedReverseSubtractDrawArraysTestName,
                         NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED, "REVERSE_SUBTRACT_SIGNED");
  };
  tests_[kSignedAddTriangleStripTestName] = [this]() {
    TestSignedPrimitive(kSignedAddTriangleStripTestName, TestHost::PRIMITIVE_TRIANGLE_STRIP);
  };
  tests_[kSignedAddTriangleFanTestName] = [this]() {
    TestSignedPrimitive(kSignedAddTriangleFanTestName, TestHost::PRIMITIVE_TRIANGLE_FAN);
  };
  tests_[kSignedAddQuadStripTestName] = [this]() {
    TestSignedPrimitive(kSignedAddQuadStripTestName, TestHost::PRIMITIVE_QUAD_STRIP);
  };

  for (const auto &test_eqn : kBlendEqns) {
    for (const auto &test_sfactor : kBlendFactors) {
      uint32_t sfactor = test_sfactor.value;

      for (const auto &test_dfactor : kBlendFactors) {
        uint32_t dfactor = test_dfactor.value;
        std::string name = test_sfactor.name;
        name += "_";
        name += test_eqn.name;
        name += "_";
        name += test_dfactor.name;
        if (sfactor != NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO || dfactor != NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO) {
          tests_[name] = [this, name, &test_eqn, sfactor, dfactor]() {
            TestDetailed(name, test_eqn.value, sfactor, dfactor);
          };
          interactive_only_tests_.insert(name);
        }
      }

      std::string name = "#spot_";
      name += test_sfactor.name;
      name += "_";
      name += test_eqn.name;

      tests_[name] = [this, name, &test_eqn, sfactor] { TestSpot(name, test_eqn.value, sfactor); };
    }
  }
}

void BlendTests::Initialize() {
  TestSuite::Initialize();

  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetCombinerControl(1);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ALPHA_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();
}

namespace {
void RenderTexturedQuad(TestHost &host, float left, float top, uint32_t texture_width, uint32_t texture_height) {
  constexpr uint32_t kStage = 1;
  host.SetFinalCombiner0Just(TestHost::SRC_TEX1);
  host.SetFinalCombiner1Just(TestHost::SRC_TEX1, true);
  host.SetTextureStageEnabled(kStage, true);
  host.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_2D_PROJECTIVE);
  auto &texture_stage = host.GetTextureStage(kStage);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
  texture_stage.SetTextureDimensions(texture_width, texture_height);
  host.SetupTextureStages();

  const float kRight = left + static_cast<float>(texture_width);
  const float kBottom = top + static_cast<float>(texture_height);

  host.SetBlend(true);

  host.Begin(TestHost::PRIMITIVE_QUADS);
  host.SetTexCoord1(0.0f, 0.0f);
  host.SetVertex(left, top, 0.1f, 1.0f);
  host.SetTexCoord1(1.0f, 0.0f);
  host.SetVertex(kRight, top, 0.1f, 1.0f);
  host.SetTexCoord1(1.0f, 1.0f);
  host.SetVertex(kRight, kBottom, 0.1f, 1.0f);
  host.SetTexCoord1(0.0f, 1.0f);
  host.SetVertex(left, kBottom, 0.1f, 1.0f);
  host.End();

  host.SetTextureStageEnabled(kStage, false);
  host.SetShaderStageProgram(TestHost::STAGE_NONE);
}

void PrepareBlendBackground(TestHost &host, uint32_t texture_width, uint32_t texture_height, uint32_t texture_pitch,
                            uint32_t checkerboard_size = kBlendCheckerboardSize) {
  auto texture_memory = host.GetTextureMemoryForStage(1);
  GenerateSwizzledRGBACheckerboard(texture_memory, 0, 0, texture_width, texture_height, texture_pitch,
                                   kColorSwatchBackground, kCheckerboardB, checkerboard_size);
}

}  // namespace

void BlendTests::TestSigned(const char *name, uint32_t blend_equation, const char *equation_name) {
  static constexpr uint32_t kSurfaceWidth = 128;
  static constexpr uint32_t kSurfaceHeight = 32;
  static constexpr uint32_t kDestinationValue = 0xFFC08040;
  static constexpr uint32_t kSourceBytes[] = {0x01, 0xFF, 0x7F, 0x80};
  static constexpr uint32_t kNumStrips = sizeof(kSourceBytes) / sizeof(kSourceBytes[0]);
  static constexpr uint32_t kStripWidth = kSurfaceWidth / kNumStrips;

  host_.SetBlend(false);
  host_.PrepareDraw(0xFE312F31);

  uint8_t *surface = host_.GetTextureMemoryForStage(0);
  auto pixels = reinterpret_cast<uint32_t *>(surface);
  for (uint32_t i = 0; i < kSurfaceWidth * kSurfaceHeight; ++i) {
    pixels[i] = kDestinationValue;
  }

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  host_.RenderToSurfaceStart(surface, TestHost::SCF_A8R8G8B8, kSurfaceWidth, kSurfaceHeight);
  host_.SetColorMask();
  host_.SetBlend(true, blend_equation, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);

  for (uint32_t i = 0; i < kNumStrips; ++i) {
    const uint32_t value = kSourceBytes[i];
    const float left = static_cast<float>(i * kStripWidth);
    const float right = left + static_cast<float>(kStripWidth);
    const float bottom = static_cast<float>(kSurfaceHeight);

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(value | (value << 8) | (value << 16) | (value << 24));
    host_.SetVertex(left, 0.f, 0.1f, 1.0f);
    host_.SetVertex(right, 0.f, 0.1f, 1.0f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();
  }

  host_.SetBlend(false);
  host_.RenderToSurfaceEnd();

  host_.PBKitBusyWait();
  auto result = reinterpret_cast<volatile uint32_t *>(surface);
  const uint32_t middle_row = (kSurfaceHeight / 2) * kSurfaceWidth;

  pb_printat(0, 0, "%s", name);
  pb_printat(1, 0, "%s ONE/ONE onto 0x%08X", equation_name, kDestinationValue);
  for (uint32_t i = 0; i < kNumStrips; ++i) {
    const uint32_t value = result[middle_row + i * kStripWidth + kStripWidth / 2];
    pb_printat(3 + i, 0, "Source 0x%02X: 0x%08X", kSourceBytes[i], value);
  }
  pb_draw_text_screen();

  FinishDraw(name);
}

void BlendTests::TestSignedOrder(const char *name, uint32_t blend_equation, const char *equation_name) {
  // Deltas are the effective signed contribution of each quad; the source byte is derived from the equation.
  struct Strip {
    uint32_t destination;
    int32_t first_delta;
    int32_t second_delta;
    bool separate_draws;
  };
  static constexpr Strip kStrips[] = {
      {0x01, -2, 2, false}, {0xFE, -2, 2, false}, {0x80, -2, 2, false},
      {0x01, -2, 2, true},  {0xFE, 2, -2, false}, {0x01, 2, -2, false},
  };
  const bool reverse = blend_equation == NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED;
  auto source_byte = [reverse](int32_t delta) { return static_cast<uint32_t>(reverse ? -delta : delta) & 0xFF; };
  static constexpr uint32_t kNumStrips = sizeof(kStrips) / sizeof(kStrips[0]);
  static constexpr uint32_t kStripWidth = 32;
  static constexpr uint32_t kSurfaceWidth = kStripWidth * kNumStrips;
  static constexpr uint32_t kSurfaceHeight = 32;

  auto replicate = [](uint32_t value) { return value | (value << 8) | (value << 16) | (value << 24); };

  host_.SetBlend(false);
  host_.PrepareDraw(0xFE312F31);

  uint8_t *surface = host_.GetTextureMemoryForStage(0);
  auto pixels = reinterpret_cast<uint32_t *>(surface);
  for (uint32_t y = 0; y < kSurfaceHeight; ++y) {
    for (uint32_t x = 0; x < kSurfaceWidth; ++x) {
      pixels[y * kSurfaceWidth + x] = replicate(kStrips[x / kStripWidth].destination);
    }
  }

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  host_.RenderToSurfaceStart(surface, TestHost::SCF_A8R8G8B8, kSurfaceWidth, kSurfaceHeight);
  host_.SetColorMask();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::End();
  host_.SetBlend(true, blend_equation, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);

  auto quad = [this](float left, float right, float bottom, uint32_t color) {
    host_.SetDiffuse(color);
    host_.SetVertex(left, 0.f, 0.1f, 1.0f);
    host_.SetVertex(right, 0.f, 0.1f, 1.0f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
  };

  for (uint32_t i = 0; i < kNumStrips; ++i) {
    const auto &strip = kStrips[i];
    const float left = static_cast<float>(i * kStripWidth);
    const float right = left + static_cast<float>(kStripWidth);
    const float bottom = static_cast<float>(kSurfaceHeight);

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    quad(left, right, bottom, replicate(source_byte(strip.first_delta)));
    if (strip.separate_draws) {
      host_.End();
      host_.Begin(TestHost::PRIMITIVE_QUADS);
    }
    quad(left, right, bottom, replicate(source_byte(strip.second_delta)));
    host_.End();
  }

  host_.SetBlend(false);
  host_.RenderToSurfaceEnd();

  host_.PBKitBusyWait();
  auto result = reinterpret_cast<volatile uint32_t *>(surface);
  const uint32_t middle_row = (kSurfaceHeight / 2) * kSurfaceWidth;

  pb_printat(0, 0, "%s", name);
  pb_printat(1, 0, "%s ONE/ONE", equation_name);
  for (uint32_t i = 0; i < kNumStrips; ++i) {
    const auto &strip = kStrips[i];
    const uint32_t value = result[middle_row + i * kStripWidth + kStripWidth / 2];
    pb_printat(3 + i, 0, "%02X %02X,%02X%s: 0x%08X", strip.destination, source_byte(strip.first_delta),
               source_byte(strip.second_delta), strip.separate_draws ? " sep" : "", value);
  }
  pb_printat(10, 0, "dst first,second [sep = separate draws]");
  pb_draw_text_screen();

  FinishDraw(name);
}

void BlendTests::TestSignedDrawArrays(const char *name, uint32_t blend_equation, const char *equation_name) {
  // Deltas are the effective signed contribution of each quad; the source byte is derived from the equation.
  struct Strip {
    uint32_t destination;
    int32_t first_delta;
    int32_t second_delta;
    float first_z;
    float second_z;
    bool depth_test;
  };
  static constexpr Strip kStrips[] = {
      {0x01, -2, 2, 1000.f, 1000.f, false},
      {0xFE, 2, -2, 1000.f, 1000.f, false},
      {0xFE, -2, 2, 1000.f, 1000.f, false},
      {0x80, 2, 2, 1000.f, 2000.f, true},
  };
  const bool reverse = blend_equation == NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED;
  auto source_byte = [reverse](int32_t delta) { return static_cast<uint32_t>(reverse ? -delta : delta) & 0xFF; };
  static constexpr uint32_t kNumStrips = sizeof(kStrips) / sizeof(kStrips[0]);
  static constexpr uint32_t kStripWidth = 32;
  static constexpr uint32_t kSurfaceWidth = kStripWidth * kNumStrips;
  static constexpr uint32_t kSurfaceHeight = 32;
  static constexpr uint32_t kVerticesPerStrip = 8;

  auto replicate = [](uint32_t value) { return value | (value << 8) | (value << 16) | (value << 24); };

  host_.SetBlend(false);
  host_.PrepareDraw(0xFE312F31);

  uint8_t *surface = host_.GetTextureMemoryForStage(0);
  auto pixels = reinterpret_cast<uint32_t *>(surface);
  for (uint32_t y = 0; y < kSurfaceHeight; ++y) {
    for (uint32_t x = 0; x < kSurfaceWidth; ++x) {
      pixels[y * kSurfaceWidth + x] = replicate(kStrips[x / kStripWidth].destination);
    }
  }

  auto buffer = host_.AllocateVertexBuffer(kNumStrips * kVerticesPerStrip);
  {
    auto vertex = buffer->Lock();
    for (const auto &strip : kStrips) {
      const float left = static_cast<float>((&strip - kStrips) * kStripWidth);
      const float right = left + static_cast<float>(kStripWidth);
      const float bottom = static_cast<float>(kSurfaceHeight);
      for (uint32_t quad = 0; quad < 2; ++quad) {
        const float value = static_cast<float>(source_byte(quad ? strip.second_delta : strip.first_delta)) / 255.f;
        const float z = quad ? strip.second_z : strip.first_z;
        const float xs[] = {left, right, right, left};
        const float ys[] = {0.f, 0.f, bottom, bottom};
        for (uint32_t i = 0; i < 4; ++i, ++vertex) {
          vertex->SetPosition(xs[i], ys[i], z);
          vertex->SetDiffuse(value, value, value, value);
        }
      }
    }
    buffer->Unlock();
  }
  host_.SetVertexBuffer(buffer);

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  host_.RenderToSurfaceStart(surface, TestHost::SCF_A8R8G8B8, host_.GetTextureMemoryForStage(1), TestHost::SZF_Z24S8,
                             kSurfaceWidth, kSurfaceHeight);
  host_.ClearDepthStencilRegion(0xFFFFFFFF, 0, 0, 0, kSurfaceWidth, kSurfaceHeight);
  host_.SetColorMask();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::End();
  host_.SetBlend(true, blend_equation, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);
  host_.SetVertexBufferAttributes(TestHost::POSITION | TestHost::DIFFUSE);

  for (uint32_t i = 0; i < kNumStrips; ++i) {
    const uint32_t start = i * kVerticesPerStrip;
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, kStrips[i].depth_test);
    Pushbuffer::End();

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_QUADS);
    Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 3) | MASK(NV097_DRAW_ARRAYS_START_INDEX, start));
    Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_QUADS);
    Pushbuffer::Push(NV097_DRAW_ARRAYS,
                     MASK(NV097_DRAW_ARRAYS_COUNT, 3) | MASK(NV097_DRAW_ARRAYS_START_INDEX, start + 4));
    Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    Pushbuffer::End();
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();
  host_.SetBlend(false);
  host_.RenderToSurfaceEnd();

  host_.PBKitBusyWait();
  auto result = reinterpret_cast<volatile uint32_t *>(surface);
  const uint32_t middle_row = (kSurfaceHeight / 2) * kSurfaceWidth;

  pb_printat(0, 0, "%s", name);
  pb_printat(1, 0, "%s ONE/ONE", equation_name);
  for (uint32_t i = 0; i < kNumStrips; ++i) {
    const auto &strip = kStrips[i];
    const uint32_t value = result[middle_row + i * kStripWidth + kStripWidth / 2];
    pb_printat(3 + i, 0, "%02X %02X,%02X%s: 0x%08X", strip.destination, source_byte(strip.first_delta),
               source_byte(strip.second_delta), strip.depth_test ? " z" : "", value);
  }
  pb_printat(7, 0, "dst first,second [z = LESS depth test, second farther]");
  pb_draw_text_screen();

  FinishDraw(name);
}

void BlendTests::TestSignedOverlap(const char *name, uint32_t blend_equation, const char *equation_name,
                                   bool use_stencil) {
  static constexpr uint32_t kSize = 32;
  static constexpr uint32_t kDestination = 0x80808080;
  static constexpr float kNearZ = 1000.f;
  static constexpr float kFarZ = 2000.f;
  const bool reverse = blend_equation == NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED;
  const uint32_t source = reverse ? 0xFE : 0x02;
  const uint32_t color = source | (source << 8) | (source << 16) | (source << 24);

  host_.SetBlend(false);
  host_.PrepareDraw(0xFE312F31);

  uint8_t *surface = host_.GetTextureMemoryForStage(0);
  auto pixels = reinterpret_cast<uint32_t *>(surface);
  for (uint32_t i = 0; i < kSize * kSize; ++i) {
    pixels[i] = kDestination;
  }

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  host_.RenderToSurfaceStart(surface, TestHost::SCF_A8R8G8B8, host_.GetTextureMemoryForStage(1), TestHost::SZF_Z24S8,
                             kSize, kSize);
  host_.ClearDepthStencilRegion(0xFFFFFF, 0, 0, 0, kSize, kSize);
  host_.SetColorMask();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, !use_stencil);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, use_stencil);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC, NV097_SET_STENCIL_FUNC_V_EQUAL);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_REF, 0);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_FAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZFAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZPASS, NV097_SET_STENCIL_OP_V_INCR);
  Pushbuffer::End();
  host_.SetBlend(true, blend_equation, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);

  auto quad = [this, color](float z) {
    host_.SetDiffuse(color);
    host_.SetVertex(0.f, 0.f, z, 1.0f);
    host_.SetVertex(kSize, 0.f, z, 1.0f);
    host_.SetVertex(kSize, kSize, z, 1.0f);
    host_.SetVertex(0.f, kSize, z, 1.0f);
  };

  host_.Begin(TestHost::PRIMITIVE_QUADS);
  quad(kNearZ);
  quad(use_stencil ? kNearZ : kFarZ);
  host_.End();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::End();
  host_.SetBlend(false);
  host_.RenderToSurfaceEnd();

  host_.PBKitBusyWait();
  auto result = reinterpret_cast<volatile uint32_t *>(surface);

  pb_printat(0, 0, "%s", name);
  pb_printat(1, 0, "%s ONE/ONE onto 0x%08X", equation_name, kDestination);
  pb_printat(2, 0, "Two overlapping quads, source 0x%02X", source);
  pb_printat(3, 0, "Reject second quad via: %s", use_stencil ? "stencil EQUAL 0, INCR" : "depth LESS");
  pb_printat(5, 0, "Center: 0x%08X", result[(kSize / 2) * kSize + kSize / 2]);
  pb_draw_text_screen();

  FinishDraw(name);
}

void BlendTests::TestSignedPrimitive(const char *name, TestHost::DrawPrimitive primitive) {
  enum class Path { kInline, kArrays, kElements };
  struct Cell {
    Path path;
    bool provoking_first;
    bool cull;
  };
  static constexpr Cell kCells[] = {
      {Path::kInline, true, false},  {Path::kInline, true, true},     {Path::kInline, false, false},
      {Path::kInline, false, true},  {Path::kArrays, true, false},    {Path::kArrays, true, true},
      {Path::kArrays, false, false}, {Path::kArrays, false, true},    {Path::kElements, true, false},
      {Path::kElements, true, true}, {Path::kElements, false, false}, {Path::kElements, false, true},
  };
  static constexpr uint32_t kNumCells = sizeof(kCells) / sizeof(kCells[0]);
  static constexpr uint32_t kCellSize = 32;
  static constexpr uint32_t kSurfaceWidth = kCellSize * kNumCells;
  static constexpr uint32_t kSurfaceHeight = kCellSize;
  static constexpr uint32_t kDestination = 0x10;
  static constexpr uint32_t kMaxVertices = 8;

  // Signed contributions of the provoking vertices of the first, second, and third primitive, and of vertices that
  // should never provoke.
  static constexpr int32_t kA = -0x14;
  static constexpr int32_t kB = 0x04;
  static constexpr int32_t kC = 0x08;
  static constexpr int32_t kW1 = 0x40;
  static constexpr int32_t kW2 = 0x20;
  static constexpr int32_t kHub = 0x30;

  // Every primitive covers the same front facing (counter-clockwise on screen) region, except the second which covers
  // it with the opposite winding.
  struct Layout {
    uint32_t count;
    float xy[kMaxVertices][2];
    int32_t first_deltas[kMaxVertices];
    int32_t last_deltas[kMaxVertices];
    uint32_t sample_x;
    uint32_t sample_y;
  };
  static constexpr float kS = static_cast<float>(kCellSize);
  static constexpr Layout kTriangleStrip = {
      5, {{0.f, 0.f}, {0.f, kS}, {kS, 0.f}, {0.f, 0.f}, {0.f, kS}}, {kA, kB, kC, kW1, kW2}, {kW1, kW2, kA, kB, kC}, 10,
      10};
  static constexpr Layout kTriangleFan = {
      5, {{0.f, 0.f}, {0.f, kS}, {kS, 0.f}, {0.f, kS}, {kS, 0.f}}, {kHub, kA, kB, kC, kW1}, {kHub, kW1, kA, kB, kC}, 10,
      10};
  static constexpr float kQ0 = 2.f;
  static constexpr float kQ1 = kS - 2.f;
  static constexpr Layout kQuadStrip = {
      8,
      {{kQ0, kQ0}, {kQ0, kQ1}, {kQ1, kQ0}, {kQ1, kQ1}, {kQ0, kQ0}, {kQ0, kQ1}, {kQ1, kQ0}, {kQ1, kQ1}},
      {kW1, kW1, kW1, kA, kW1, kB, kW1, kC},
      {kW1, kW1, kW1, kA, kW1, kB, kW1, kC},
      16,
      8};

  const Layout *layout;
  const char *primitive_name;
  switch (primitive) {
    case TestHost::PRIMITIVE_TRIANGLE_STRIP:
      layout = &kTriangleStrip;
      primitive_name = "TRIANGLE_STRIP";
      break;
    case TestHost::PRIMITIVE_TRIANGLE_FAN:
      layout = &kTriangleFan;
      primitive_name = "TRIANGLE_FAN";
      break;
    case TestHost::PRIMITIVE_QUAD_STRIP:
      layout = &kQuadStrip;
      primitive_name = "QUAD_STRIP";
      break;
    default:
      ASSERT(!"Unsupported primitive");
      return;
  }

  auto replicate = [](uint32_t value) { return value | (value << 8) | (value << 16) | (value << 24); };
  auto delta_byte = [](int32_t delta) { return static_cast<uint32_t>(delta) & 0xFF; };
  auto deltas = [layout](const Cell &cell) {
    return cell.provoking_first ? layout->first_deltas : layout->last_deltas;
  };

  host_.SetBlend(false);
  host_.PrepareDraw(0xFE312F31);

  uint8_t *surface = host_.GetTextureMemoryForStage(0);
  auto pixels = reinterpret_cast<uint32_t *>(surface);
  for (uint32_t i = 0; i < kSurfaceWidth * kSurfaceHeight; ++i) {
    pixels[i] = replicate(kDestination);
  }

  auto buffer = host_.AllocateVertexBuffer(kNumCells * layout->count);
  {
    auto vertex = buffer->Lock();
    for (uint32_t c = 0; c < kNumCells; ++c) {
      const float left = static_cast<float>(c * kCellSize);
      const int32_t *cell_deltas = deltas(kCells[c]);
      for (uint32_t i = 0; i < layout->count; ++i, ++vertex) {
        const float value = static_cast<float>(delta_byte(cell_deltas[i])) / 255.f;
        vertex->SetPosition(left + layout->xy[i][0], layout->xy[i][1], 0.1f);
        vertex->SetDiffuse(value, value, value, value);
      }
    }
    buffer->Unlock();
  }
  host_.SetVertexBuffer(buffer);

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  host_.RenderToSurfaceStart(surface, TestHost::SCF_A8R8G8B8, host_.GetTextureMemoryForStage(1), TestHost::SZF_Z24S8,
                             kSurfaceWidth, kSurfaceHeight);
  host_.ClearDepthStencilRegion(0xFFFFFF, 0, 0, 0, kSurfaceWidth, kSurfaceHeight);
  host_.SetColorMask();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_FRONT_FACE, NV097_SET_FRONT_FACE_V_CCW);
  Pushbuffer::Push(NV097_SET_CULL_FACE, NV097_SET_CULL_FACE_V_BACK);
  Pushbuffer::Push(NV097_SET_SHADE_MODEL, NV097_SET_SHADE_MODEL_FLAT);
  Pushbuffer::End();
  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE,
                 NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);

  // Inline vertices are drawn before vertex arrays are configured.
  for (uint32_t c = 0; c < kNumCells; ++c) {
    const auto &cell = kCells[c];
    const uint32_t base = c * layout->count;

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, cell.cull);
    Pushbuffer::Push(NV097_SET_FLAT_SHADE_OP,
                     cell.provoking_first ? NV097_SET_FLAT_SHADE_OP_VERTEX_FIRST : NV097_SET_FLAT_SHADE_OP_VERTEX_LAST);
    Pushbuffer::End();

    switch (cell.path) {
      case Path::kInline: {
        const float left = static_cast<float>(c * kCellSize);
        const int32_t *cell_deltas = deltas(cell);
        host_.Begin(primitive);
        for (uint32_t i = 0; i < layout->count; ++i) {
          host_.SetDiffuse(replicate(delta_byte(cell_deltas[i])));
          host_.SetVertex(left + layout->xy[i][0], layout->xy[i][1], 0.1f, 1.0f);
        }
        host_.End();
      } break;

      case Path::kArrays:
        host_.SetVertexBufferAttributes(TestHost::POSITION | TestHost::DIFFUSE);
        Pushbuffer::Begin();
        Pushbuffer::Push(NV097_SET_BEGIN_END, primitive);
        Pushbuffer::Push(NV097_DRAW_ARRAYS,
                         MASK(NV097_DRAW_ARRAYS_COUNT, layout->count - 1) | MASK(NV097_DRAW_ARRAYS_START_INDEX, base));
        Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
        Pushbuffer::End();
        break;

      case Path::kElements: {
        std::vector<uint32_t> indices;
        for (uint32_t i = 0; i < layout->count; ++i) {
          indices.push_back(base + i);
        }
        host_.DrawInlineElements16(indices, TestHost::POSITION | TestHost::DIFFUSE, primitive);
      } break;
    }
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_SHADE_MODEL, NV097_SET_SHADE_MODEL_SMOOTH);
  Pushbuffer::End();
  host_.SetBlend(false);
  host_.RenderToSurfaceEnd();

  host_.PBKitBusyWait();
  auto result = reinterpret_cast<volatile uint32_t *>(surface);

  pb_printat(0, 0, "%s", name);
  pb_printat(1, 0, "%s ADD_SIGNED ONE/ONE onto 0x%08X", primitive_name, replicate(kDestination));
  pb_printat(2, 0, "Provoking bytes in order: %02X,%02X,%02X; 2nd is back facing", delta_byte(kA), delta_byte(kB),
             delta_byte(kC));
  static constexpr const char *kPathNames[] = {"Inline", "Arrays", "Elem16"};
  for (uint32_t c = 0; c < kNumCells; ++c) {
    const auto &cell = kCells[c];
    const uint32_t value = result[layout->sample_y * kSurfaceWidth + c * kCellSize + layout->sample_x];
    pb_printat(3 + c, 0, "%s %s %s: 0x%08X", kPathNames[static_cast<uint32_t>(cell.path)],
               cell.provoking_first ? "FIRST" : "LAST ", cell.cull ? "cull" : "    ", value);
  }
  pb_draw_text_screen();

  FinishDraw(name);
}

void BlendTests::TestSpot(const std::string &name, uint32_t blend_function, uint32_t src_factor) {
  host_.SetBlend(false);
  host_.PrepareDraw(0xFE312F31);

  DrawCheckerboardBackground(true);

  host_.SetBlendColorConstant(kBlendColorConstant);

  static constexpr auto kRenderTargetTextureSize = 512;
  static constexpr auto kRenderTargetTexturePitch = kRenderTargetTextureSize * 4;

  RenderToTextureStart(1, kRenderTargetTexturePitch);
  PrepareBlendBackground(host_, kRenderTargetTextureSize, kRenderTargetTextureSize, kRenderTargetTexturePitch, 8);
  host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kRenderTargetTextureSize,
                                  kRenderTargetTextureSize, true);

  static constexpr float kTopMargin = 64.f;
  float left = 0.f;
  float top = 0.f;
  static constexpr auto kTestsPerRow = 5;
  static constexpr auto kNumRows = (kNumBlendFactors + (kTestsPerRow - 1)) / kTestsPerRow;

  static constexpr auto kSpacing = 4.f;
  static constexpr auto kRowSpace = kSpacing * (kTestsPerRow - 1);
  float test_width = floorf((kRenderTargetTextureSize - kRowSpace) / kTestsPerRow);

  static constexpr auto kColumnSpace = kSpacing * (kNumRows - 1);
  float test_height = floorf((host_.GetFramebufferHeightF() - (kTopMargin + kColumnSpace)) / kNumRows);
  float color_swatch_size = floorf(test_width / 4);
  auto x_index = 0;

  for (auto dst_factor : kBlendFactors) {
    // Draw color swatches with fixed alpha.
    {
      host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
      host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

      DrawColorStack(blend_function, src_factor, dst_factor.value, left, top, color_swatch_size);
      DrawColorAndAlphaStack(blend_function, src_factor, dst_factor.value, left + color_swatch_size, top,
                             color_swatch_size);
      DrawAlphaStack(blend_function, src_factor, dst_factor.value, left + color_swatch_size * 2, top,
                     test_width - (color_swatch_size * 2), 4);
    }

    if (++x_index >= kTestsPerRow) {
      left = 0.f;
      top += test_height;
      x_index = 0;
    } else {
      left += test_width + kSpacing;
    }
  }

  host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                                  host_.GetFramebufferHeight());

  RenderToTextureEnd();

  RenderTexturedQuad(host_, host_.CenterX(kRenderTargetTextureSize), 64.f, kRenderTargetTextureSize,
                     kRenderTargetTextureSize);

  pb_printat(0, 0, (char *)"%s\n", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}

void BlendTests::TestDetailed(const std::string &name, uint32_t blend_function, uint32_t src_factor,
                              uint32_t dst_factor) {
  host_.SetBlend(false);
  host_.PrepareDraw(0xFE312F31);

  DrawCheckerboardBackground();

  host_.SetBlendColorConstant(kBlendColorConstant);

  {
    RenderToTextureStart(1, kTexturePitch);

    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kTextureSize, kTextureSize, true);

    PrepareBlendBackground(host_, kTextureSize, kTextureSize, kTexturePitch);

    DrawAlphaStack(blend_function, src_factor, dst_factor);

    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                                    host_.GetFramebufferHeight());

    RenderToTextureEnd();

    const float kLeft = (host_.GetFramebufferWidthF() - kTextureSize) * 0.5f;
    const float kTop = (host_.GetFramebufferHeightF() - kTextureSize) * 0.5f;
    RenderTexturedQuad(host_, kLeft, kTop, kTextureSize, kTextureSize);
  }

  // Draw color swatches with fixed alpha.
  {
    RenderToTextureStart(1, kColorSwatchTexturePitch);

    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kColorSwatchSize,
                                    kColorSwatchTextureHeight, true);

    PrepareBlendBackground(host_, kColorSwatchSize, kColorSwatchTextureHeight, kColorSwatchTexturePitch);

    DrawColorStack(blend_function, src_factor, dst_factor);

    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                                    host_.GetFramebufferHeight());

    RenderToTextureEnd();

    RenderTexturedQuad(host_, 16.0f, (host_.GetFramebufferHeightF() - kColorSwatchTextureHeight) * 0.5f,
                       kColorSwatchSize, kColorSwatchTextureHeight);
  }

  // Draw fully blended swatches.
  {
    RenderToTextureStart(1, kColorSwatchTexturePitch);

    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kColorSwatchSize,
                                    kColorSwatchTextureHeight, true);

    PrepareBlendBackground(host_, kColorSwatchSize, kColorSwatchTextureHeight, kColorSwatchTexturePitch);

    DrawColorAndAlphaStack(blend_function, src_factor, dst_factor);

    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                                    host_.GetFramebufferHeight());

    RenderToTextureEnd();

    RenderTexturedQuad(host_, host_.GetFramebufferWidthF() - (16.0f + kColorSwatchSize),
                       (host_.GetFramebufferHeightF() - kColorSwatchTextureHeight) * 0.5f, kColorSwatchSize,
                       kColorSwatchTextureHeight);
  }

  pb_printat(0, 0, (char *)"%s\n", name.c_str());
  pb_printat(1, 0, (char *)"Bg: 0x%X|Black        Constant color: 0x%X\n", kColorSwatchBackground, kBlendColorConstant);

  pb_printat(16, 9, (char *)"Center alphas: G: 0x7F R: 0xFF B: 0x80 W: 0x00\n");
  pb_draw_text_screen();

  FinishDraw(name);
}

void BlendTests::DrawAlphaStack(uint32_t blend_function, uint32_t src_factor, uint32_t dst_factor, float left,
                                float top, float quad_size, float increment) {
  float right = left + quad_size;
  float bottom = top + quad_size;
  DrawQuad(left, top, right, bottom, 0x7F00CC00, blend_function, src_factor, dst_factor, false, true);

  left += increment;
  right -= increment;
  top += increment;
  bottom -= increment;
  DrawQuad(left, top, right, bottom, 0xFFCC0000, blend_function, src_factor, dst_factor, false, true);

  left += increment;
  right -= increment;
  top += increment;
  bottom -= increment;
  DrawQuad(left, top, right, bottom, 0x800000FF, blend_function, src_factor, dst_factor, false, true);

  left += increment;
  right -= increment;
  top += increment;
  bottom -= increment;
  DrawQuad(left, top, right, bottom, 0x00FFFFFF, blend_function, src_factor, dst_factor, false, true);
}

void BlendTests::DrawColorStack(uint32_t blend_function, uint32_t src_factor, uint32_t dst_factor, float left,
                                float top, float color_swatch_size) {
  float right = left + color_swatch_size;
  float bottom = top + color_swatch_size;

  DrawQuad(left, top, right, bottom, 0xDD00DD00, blend_function, src_factor, dst_factor, true, false);

  top += color_swatch_size;
  bottom += color_swatch_size;
  DrawQuad(left, top, right, bottom, 0xDDDD0000, blend_function, src_factor, dst_factor, true, false);

  top += color_swatch_size;
  bottom += color_swatch_size;
  DrawQuad(left, top, right, bottom, 0xDD0000DD, blend_function, src_factor, dst_factor, true, false);

  top += color_swatch_size;
  bottom += color_swatch_size;
  DrawQuad(left, top, right, bottom, 0xDDFFFFFF, blend_function, src_factor, dst_factor, true, false);
}

void BlendTests::DrawColorAndAlphaStack(uint32_t blend_function, uint32_t src_factor, uint32_t dst_factor, float left,
                                        float top, float color_swatch_size) {
  float right = left + color_swatch_size;
  float bottom = top + color_swatch_size;

  auto draw_quad = [this](float left, float top, float right, float bottom, uint32_t color, uint32_t func,
                          uint32_t sfactor, uint32_t dfactor) {
    host_.SetBlend(true, func, sfactor, dfactor);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(color);
    host_.SetVertex(left, top, 0.1f, 1.0f);
    host_.SetVertex(right, top, 0.1f, 1.0f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();
  };

  draw_quad(left, top, right, bottom, 0xDDFFFFFF, blend_function, src_factor, dst_factor);

  top += color_swatch_size;
  bottom += color_swatch_size;
  draw_quad(left, top, right, bottom, 0xDD0000DD, blend_function, src_factor, dst_factor);

  top += color_swatch_size;
  bottom += color_swatch_size;
  draw_quad(left, top, right, bottom, 0xDDDD0000, blend_function, src_factor, dst_factor);

  top += color_swatch_size;
  bottom += color_swatch_size;
  draw_quad(left, top, right, bottom, 0xDD00DD00, blend_function, src_factor, dst_factor);
}

void BlendTests::DrawCheckerboardBackground(bool use_small_checkers) const {
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);

  constexpr uint32_t kCheckerSize = 24;
  constexpr uint32_t kSmallCheckerSize = 16;

  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  host_.SetupTextureStages();

  auto texture_memory = host_.GetTextureMemoryForStage(0);
  GenerateSwizzledRGBACheckerboard(texture_memory, 0, 0, kTextureSize, kTextureSize, kTextureSize * 4, kCheckerboardA,
                                   kCheckerboardB, use_small_checkers ? kSmallCheckerSize : kCheckerSize);

  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetTexCoord0(0.0f, 0.0f);
  host_.SetVertex(0.0f, 0.0f, 0.1f, 1.0f);
  host_.SetTexCoord0(1.0f, 0.0f);
  host_.SetVertex(host_.GetFramebufferWidthF(), 0.0f, 0.1f, 1.0f);
  host_.SetTexCoord0(1.0f, 1.0f);
  host_.SetVertex(host_.GetFramebufferWidthF(), host_.GetFramebufferHeightF(), 0.1f, 1.0f);
  host_.SetTexCoord0(0.0f, 1.0f);
  host_.SetVertex(0.0f, host_.GetFramebufferHeightF(), 0.1f, 1.0f);
  host_.End();

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
}

void BlendTests::RenderToTextureStart(uint32_t stage, uint32_t texture_pitch) const {
  const auto kTextureMemory = reinterpret_cast<uint32_t>(host_.GetTextureMemoryForStage(stage));
  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAChannelA);
  Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, texture_pitch) |
                                                SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
  Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, VRAM_ADDR(kTextureMemory));
  Pushbuffer::End();
}

void BlendTests::RenderToTextureEnd() const {
  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAColorChannel);
  Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, 0);
  Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kFramebufferPitch) |
                                                SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
  Pushbuffer::End();
}

void BlendTests::DrawQuad(float left, float top, float right, float bottom, uint32_t color, uint32_t func,
                          uint32_t sfactor, uint32_t dfactor, bool blend_rgb, bool blend_alpha) const {
  host_.SetColorMask(NV097_SET_COLOR_MASK_BLUE_WRITE_ENABLE | NV097_SET_COLOR_MASK_GREEN_WRITE_ENABLE |
                     NV097_SET_COLOR_MASK_RED_WRITE_ENABLE);
  if (blend_rgb) {
    host_.SetBlend(true, func, sfactor, dfactor);
  } else {
    host_.SetBlend(false);
  }
  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetDiffuse(color);
  host_.SetVertex(left, top, 0.1f, 1.0f);
  host_.SetVertex(right, top, 0.1f, 1.0f);
  host_.SetVertex(right, bottom, 0.1f, 1.0f);
  host_.SetVertex(left, bottom, 0.1f, 1.0f);
  host_.End();

  // Set the alpha following the given blend mode.
  host_.SetColorMask(NV097_SET_COLOR_MASK_ALPHA_WRITE_ENABLE);
  if (blend_alpha) {
    host_.SetBlend(true, func, sfactor, dfactor);
  } else {
    host_.SetBlend(false);
  }
  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetDiffuse(color);
  host_.SetVertex(left, top, 0.1f, 1.0f);
  host_.SetVertex(right, top, 0.1f, 1.0f);
  host_.SetVertex(right, bottom, 0.1f, 1.0f);
  host_.SetVertex(left, bottom, 0.1f, 1.0f);
  host_.End();

  host_.SetColorMask();
  host_.SetBlend(false);
}
