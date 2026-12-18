#include "texture_projective_2d_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <vector>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_format.h"
#include "xbox-swizzle/swizzle.h"

static constexpr char kTestMixedCornersQuad[] = "ExplicitQ_MixedCorners_Quad";
static constexpr char kTestMixedCornersBitri[] = "ExplicitQ_MixedCorners_Bitri";
static constexpr char kTestHorizontalCrossQuad[] = "ExplicitQ_HorizontalCross_Quad";
static constexpr char kTestHorizontalCrossBitri[] = "ExplicitQ_HorizontalCross_Bitri";
static constexpr char kTestVerticalCrossQuad[] = "ExplicitQ_VerticalCross_Quad";
static constexpr char kTestVerticalCrossBitri[] = "ExplicitQ_VerticalCross_Bitri";
static constexpr char kTestOpposingCornersQuad[] = "ExplicitQ_OpposingCorners_Quad";
static constexpr char kTestOpposingCornersBitri[] = "ExplicitQ_OpposingCorners_Bitri";
static constexpr char kTestPositiveGradientQuad[] = "ExplicitQ_PositiveGradient_Quad";
static constexpr char kTestPositiveGradientBitri[] = "ExplicitQ_PositiveGradient_Bitri";
static constexpr char kTestNegativeGradientQuad[] = "ExplicitQ_NegativeGradient_Quad";
static constexpr char kTestNegativeGradientBitri[] = "ExplicitQ_NegativeGradient_Bitri";
static constexpr char kTestZeroCornerQuad[] = "ExplicitQ_ZeroCorner_Quad";
static constexpr char kTestZeroCornerBitri[] = "ExplicitQ_ZeroCorner_Bitri";
static constexpr char kTestUniformSigns[] = "ExplicitQ_UniformSigns";
static constexpr char kTestUnitRatio[] = "ExplicitQ_UnitRatio";

static constexpr uint32_t kBorderColor = 0xFFFF00FF;

static constexpr TextureProjective2DTests::TestConfig kExplicitQTests[] = {
    {
        kTestMixedCornersQuad,
        "Mixed positive, negative, fraction, and zero Q corners",
        {
            {-1.0f, 0.0f, 0.0f, -1.0f},
            {1.0f, 0.0f, 0.0f, 1.0f},
            {1.0f, 1.0f, 0.0f, -0.25f},
            {-1.0f, 1.0f, 0.0f, 0.0f},
        },
        true,
        "TL(q=-1), TR(q=1), BR(q=-0.25), BL(q=0)",
    },
    {
        kTestMixedCornersBitri,
        "Mixed corner Q values (triangles)",
        {
            {-1.0f, 0.0f, 0.0f, -1.0f},
            {1.0f, 0.0f, 0.0f, 1.0f},
            {1.0f, 1.0f, 0.0f, -0.25f},
            {-1.0f, 1.0f, 0.0f, 0.0f},
        },
        false,
        "TL(q=-1), TR(q=1), BR(q=-0.25), BL(q=0)",
    },
    {
        kTestHorizontalCrossQuad,
        "Horizontal Q gradient crossing zero (+1.0 -> -1.0)",
        {
            {0.0f, 0.0f, 0.0f, 1.0f},
            {-1.0f, 0.0f, 0.0f, -1.0f},
            {-1.0f, -1.0f, 0.0f, -1.0f},
            {0.0f, 1.0f, 0.0f, 1.0f},
        },
        true,
        "Left edge q=+1.0, Right edge q=-1.0 (crossing q=0)",
    },
    {
        kTestHorizontalCrossBitri,
        "Horizontal Q crossing zero (triangles)",
        {
            {0.0f, 0.0f, 0.0f, 1.0f},
            {-1.0f, 0.0f, 0.0f, -1.0f},
            {-1.0f, -1.0f, 0.0f, -1.0f},
            {0.0f, 1.0f, 0.0f, 1.0f},
        },
        false,
        "Left edge q=+1.0, Right edge q=-1.0 (crossing q=0)",
    },
    {
        kTestVerticalCrossQuad,
        "Vertical Q gradient crossing zero (+1.0 -> -1.0)",
        {
            {0.0f, 0.0f, 0.0f, 1.0f},
            {1.0f, 0.0f, 0.0f, 1.0f},
            {-1.0f, -1.0f, 0.0f, -1.0f},
            {0.0f, -1.0f, 0.0f, -1.0f},
        },
        true,
        "Top edge q=+1.0, Bottom edge q=-1.0 (crossing q=0)",
    },
    {
        kTestVerticalCrossBitri,
        "Vertical Q crossing zero (triangles)",
        {
            {0.0f, 0.0f, 0.0f, 1.0f},
            {1.0f, 0.0f, 0.0f, 1.0f},
            {-1.0f, -1.0f, 0.0f, -1.0f},
            {0.0f, -1.0f, 0.0f, -1.0f},
        },
        false,
        "Top edge q=+1.0, Bottom edge q=-1.0 (crossing q=0)",
    },
    {
        kTestOpposingCornersQuad,
        "Alternating signs at corners (TL=+1, TR=-1, BR=+1, BL=-1)",
        {
            {0.0f, 0.0f, 0.0f, 1.0f},
            {-1.0f, 0.0f, 0.0f, -1.0f},
            {1.0f, 1.0f, 0.0f, 1.0f},
            {0.0f, -1.0f, 0.0f, -1.0f},
        },
        true,
        "Saddle Q surface crossing zero along diagonals",
    },
    {
        kTestOpposingCornersBitri,
        "Alternating corner signs (triangles)",
        {
            {0.0f, 0.0f, 0.0f, 1.0f},
            {-1.0f, 0.0f, 0.0f, -1.0f},
            {1.0f, 1.0f, 0.0f, 1.0f},
            {0.0f, -1.0f, 0.0f, -1.0f},
        },
        false,
        "Saddle Q surface crossing zero along diagonals",
    },
    {
        kTestPositiveGradientQuad,
        "Positive Q gradient (+0.25 -> +2.0)",
        {
            {0.0f, 0.0f, 0.0f, 0.25f},
            {2.0f, 0.0f, 0.0f, 2.0f},
            {2.0f, 2.0f, 0.0f, 2.0f},
            {0.0f, 0.25f, 0.0f, 0.25f},
        },
        true,
        "Left edge q=+0.25, Right edge q=+2.0",
    },
    {
        kTestPositiveGradientBitri,
        "Positive Q gradient (triangles)",
        {
            {0.0f, 0.0f, 0.0f, 0.25f},
            {2.0f, 0.0f, 0.0f, 2.0f},
            {2.0f, 2.0f, 0.0f, 2.0f},
            {0.0f, 0.25f, 0.0f, 0.25f},
        },
        false,
        "Left edge q=+0.25, Right edge q=+2.0",
    },
    {
        kTestNegativeGradientQuad,
        "Negative Q gradient (-0.25 -> -2.0)",
        {
            {0.0f, 0.0f, 0.0f, -0.25f},
            {-2.0f, 0.0f, 0.0f, -2.0f},
            {-2.0f, -2.0f, 0.0f, -2.0f},
            {0.0f, -0.25f, 0.0f, -0.25f},
        },
        true,
        "Left edge q=-0.25, Right edge q=-2.0",
    },
    {
        kTestNegativeGradientBitri,
        "Negative Q gradient (triangles)",
        {
            {0.0f, 0.0f, 0.0f, -0.25f},
            {-2.0f, 0.0f, 0.0f, -2.0f},
            {-2.0f, -2.0f, 0.0f, -2.0f},
            {0.0f, -0.25f, 0.0f, -0.25f},
        },
        false,
        "Left edge q=-0.25, Right edge q=-2.0",
    },
    {
        kTestZeroCornerQuad,
        "Single zero corner (BL q=0.0, others q=1.0)",
        {
            {0.0f, 0.0f, 0.0f, 1.0f},
            {1.0f, 0.0f, 0.0f, 1.0f},
            {1.0f, 1.0f, 0.0f, 1.0f},
            {0.0f, 1.0f, 0.0f, 0.0f},
        },
        true,
        "BL vertex is (q=0.0)",
    },
    {
        kTestZeroCornerBitri,
        "Single zero corner (triangles)",
        {
            {0.0f, 0.0f, 0.0f, 1.0f},
            {1.0f, 0.0f, 0.0f, 1.0f},
            {1.0f, 1.0f, 0.0f, 1.0f},
            {0.0f, 1.0f, 0.0f, 0.0f},
        },
        false,
        "BL vertex is (q=0.0)",
    },
};

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc ExplicitQ_MixedCorners_Quad
 *   Evaluates projective coordinate division on a quad with mixed corner Q values:
 *     - TL: s=-1, t=0, q=-1   -> s/q = 1.0,  t/q = 0.0
 *     - TR: s=1,  t=0, q=1    -> s/q = 1.0,  t/q = 0.0
 *     - BR: s=1,  t=1, q=-0.25 -> s/q = -4.0, t/q = -4.0
 *     - BL: s=-1, t=1, q=0    -> s/q = -inf, t/q = inf
 *   Tests hardware division across negative, positive, fractional, and zero Q values.
 *
 * @tc ExplicitQ_MixedCorners_Bitri
 *   Evaluates the mixed corner Q configuration triangulated as two triangles.
 *
 * @tc ExplicitQ_HorizontalCross_Quad
 *   Evaluates projective coordinate division across a horizontal zero-crossing on a quad:
 *     - Left: q = +1.0, Right: q = -1.0.
 *     - Coordinates: TL(0,0,q=1), TR(-1,0,q=-1), BR(-1,-1,q=-1), BL(0,1,q=1).
 *   Tests continuous interpolation and sign preservation across the q = 0 singularity.
 *
 * @tc ExplicitQ_HorizontalCross_Bitri
 *   Evaluates the horizontal zero-crossing test triangulated as two triangles.
 *
 * @tc ExplicitQ_VerticalCross_Quad
 *   Evaluates projective coordinate division across a vertical zero-crossing on a quad:
 *     - Top: q = +1.0, Bottom: q = -1.0.
 *     - Coordinates: TL(0,0,q=1), TR(1,0,q=1), BR(-1,-1,q=-1), BL(0,-1,q=-1).
 *   Tests vertical interpolation across the q = 0 singularity.
 *
 * @tc ExplicitQ_VerticalCross_Bitri
 *   Evaluates the vertical zero-crossing test triangulated as two triangles.
 *
 * @tc ExplicitQ_OpposingCorners_Quad
 *   Evaluates projective coordinate division on a saddle-shaped Q surface:
 *     - TL(0,0,q=1), TR(-1,0,q=-1), BR(1,1,q=1), BL(0,-1,q=-1).
 *   Tests zero-crossings along both diagonals of the quad.
 *
 * @tc ExplicitQ_OpposingCorners_Bitri
 *   Evaluates the saddle-shaped Q surface triangulated as two triangles.
 *
 * @tc ExplicitQ_PositiveGradient_Quad
 *   Evaluates projective division with all-positive Q gradient (q in [0.25, 2.0]):
 *     - TL(0,0,q=0.25), TR(2,0,q=2.0), BR(2,2,q=2.0), BL(0,0.25,q=0.25).
 *   Tests non-linear perspective warping purely in the positive Q domain.
 *
 * @tc ExplicitQ_PositiveGradient_Bitri
 *   Evaluates the all-positive Q gradient triangulated as two triangles.
 *
 * @tc ExplicitQ_NegativeGradient_Quad
 *   Evaluates projective division with all-negative Q gradient (q in [-0.25, -2.0]):
 *     - TL(0,0,q=-0.25), TR(-2,0,q=-2.0), BR(-2,-2,q=-2.0), BL(0,-0.25,q=-0.25).
 *   Tests projective interpolation purely in the negative Q domain.
 *
 * @tc ExplicitQ_NegativeGradient_Bitri
 *   Evaluates the all-negative Q gradient triangulated as two triangles.
 *
 * @tc ExplicitQ_ZeroCorner_Quad
 *   Evaluates projective division with three corners at q = 1.0 and BL corner at q = 0.0:
 *     - TL(0,0,q=1), TR(1,0,q=1), BR(1,1,q=1), BL(0,1,q=0).
 *   Tests interpolation behavior when a single corner is at the singularity.
 *
 * @tc ExplicitQ_ZeroCorner_Bitri
 *   Evaluates the single zero corner configuration triangulated as two triangles.
 *
 * @tc ExplicitQ_UniformSigns
 *   Evaluates constant Q values across 5 quads per wrap mode:
 *     - q = +1.0, q = -1.0, q = +0.5, q = -0.5, q = 0.0.
 *   Compares algebraic sign preservation (-s/-q == s/q) and zero divisor handling.
 *
 * @tc ExplicitQ_UnitRatio
 *   Tests how the texture unit rounds s / q and t / q when the ratio is a whole number or within a few ulps of one.
 *   A passthrough vertex program writes oT0 = (c, c, 0, q) unchanged into a point sampled 256 x 128 A8R8G8B8 texture
 *   with REPEAT wrapping; every cell is a 46 x 24 pixel quad whose four vertices carry the same c and q, so nothing
 *   varies across a cell. The texture's green channel marks the s texel (0x00 at x 0, 0x80 at x 255, 0x40 elsewhere)
 *   and its blue channel the t texel (0x00 at y 0, 0x80 at y 127, 0x40 elsewhere). Near a whole number N, a ratio
 *   >= N reads texel 0 and a ratio < N the last texel (255 or 127); for negative N, "past" N means below it.
 *   Each cell prints two characters, for s and t: 0 if every pixel read texel 0, 1 if every pixel read the last
 *   texel, M if both occur, ? for any other texel. The codes and the per-axis texel-0 pixel counts also go to the debug
 *   output.
 *   Rows 1 - 7 (s = t = q + k, ratio about 1): q bits 3E800000, 3E800001, 3EEDB6DB, 3EFFFFFF, 432AAAAB and BEAAAAAB,
 *   and a row labelled G whose q varies across the cell from 3E800000 to 3F000000. Each column adds k (-1, 0, 1, 2, 3,
 *   4, 8, 32, 256) to the bits of q to form c.
 *   On hardware every cell of rows 1 - 6 reads 11 at k = -1. Row 3E800000 reads 00 from k = 0 on; rows 3E800001,
 *   3EFFFFFF, 432AAAAB and BEAAAAAB read 11 at k = 0 and 00 from k = 1 on; row 3EEDB6DB reads 11 up to k = 1 and 00
 *   from k = 2 on. Row G reads MM from k = -1 to k = 3 and 00 from k = 4 on.
 *   Rows 8 - 12 (labelled with q's bits and V or H) keep q fixed and pick the coordinate so that c / q lies just around
 *   a whole number N: -31 (q 3C64703D), +31 (q BC64703D), -6 (q BD89FF6B), -7 (q 3D649DCC) and -18 (q BC981F1E). The
 *   columns are about 64, 16, 4 and 1 ulps of N before N (closer to zero) and 1, 4, 16 and 64 ulps past it; the exact
 *   offsets are listed with kFaceRows. The "ex" column is a coordinate taken from an emulator's render of
 *   Texgen_normal_map ShiftVMinus (V) and ShiftHMinus (H); it is not between the -1 and +1 columns: it lies about 12
 *   ulps past N in rows 3C64703D and BC64703D, is the +1 coordinate in row BD89FF6B (1.4 ulps), 1.7 ulps past N in row
 *   3D649DCC, and is the +4 coordinate in row BC981F1E.
 *   On hardware row 3C64703D reads 00 in the columns before N and 11 from "ex" on, and row BC64703D 11 before N and 00
 *   from "ex" on. Rows BD89FF6B and 3D649DCC read 00 up to the +1 column, including "ex", and 11 from +4 on. Row
 *   BC981F1E reads 00 up to -1 and at +1, and 11 at "ex" and from +4 on.
 */
TextureProjective2DTests::TextureProjective2DTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Texture projective 2D", config) {
  for (const auto &test_config : kExplicitQTests) {
    tests_[test_config.test_name] = [this, &test_config]() { TestExplicitQ(test_config); };
  }
  tests_[kTestUniformSigns] = [this]() { TestUniformSigns(); };
  tests_[kTestUnitRatio] = [this]() { TestUnitRatio(); };
}

void TextureProjective2DTests::Initialize() {
  TestSuite::Initialize();
  GenerateTestTexture();
}

void TextureProjective2DTests::GenerateTestTexture() {
  std::vector<uint32_t> linear_texture(kTextureSize * kTextureSize);

  static constexpr uint32_t kColorFrame = 0xFFFFFFFF;
  static constexpr uint32_t kColorNotch = 0xFF00FFFF;
  static constexpr uint32_t kColorA = 0xFFFFFF00;
  static constexpr uint32_t kColorB = 0xFF0000FF;

  for (uint32_t y = 0; y < kTextureSize; ++y) {
    for (uint32_t x = 0; x < kTextureSize; ++x) {
      uint32_t color;
      if (x < 2 || x >= kTextureSize - 2 || y < 2 || y >= kTextureSize - 2) {
        color = kColorFrame;
      } else if (x < 16 && y < 16) {
        color = kColorNotch;
      } else {
        bool checker = ((x / 16) + (y / 16)) % 2 == 0;
        color = checker ? kColorA : kColorB;
      }
      linear_texture[y * kTextureSize + x] = color;
    }
  }

  swizzle_rect(reinterpret_cast<const uint8_t *>(linear_texture.data()), kTextureSize, kTextureSize,
               host_.GetTextureMemoryForStage(0), kTextureSize * sizeof(uint32_t), 4);
}

void TextureProjective2DTests::TestExplicitQ(const TestConfig &config) {
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  host_.PrepareDraw(0xFF181818);

  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  texture_stage.SetBorderColor(kBorderColor);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

  static constexpr float kStripWidth = 480.f;
  static constexpr float kStripHeight = 32.f;
  static constexpr float kStartX = 110.f;

  struct WrapModeConfig {
    TextureStage::WrapMode mode;
    const char *name;
    int text_row;
    float strip_y;
  };
  static constexpr WrapModeConfig kWrapModes[] = {
      {TextureStage::WRAP_BORDER, "BORDER", 3, 92.f},
      {TextureStage::WRAP_CLAMP_TO_EDGE, "CLAMP", 5, 142.f},
      {TextureStage::WRAP_REPEAT, "REPEAT", 7, 192.f},
      {TextureStage::WRAP_MIRROR, "MIRROR", 9, 242.f},
  };

  auto draw_strip = [this, &config](float left, float top, float width, float height) {
    const float right = left + width;
    const float bottom = top + height;

    if (config.draw_quad) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetTexCoord0(config.corners[0].s, config.corners[0].t, config.corners[0].r, config.corners[0].q);
      host_.SetVertex(left, top, 1.f);

      host_.SetTexCoord0(config.corners[1].s, config.corners[1].t, config.corners[1].r, config.corners[1].q);
      host_.SetVertex(right, top, 1.f);

      host_.SetTexCoord0(config.corners[2].s, config.corners[2].t, config.corners[2].r, config.corners[2].q);
      host_.SetVertex(right, bottom, 1.f);

      host_.SetTexCoord0(config.corners[3].s, config.corners[3].t, config.corners[3].r, config.corners[3].q);
      host_.SetVertex(left, bottom, 1.f);
      host_.End();
    } else {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetTexCoord0(config.corners[0].s, config.corners[0].t, config.corners[0].r, config.corners[0].q);
      host_.SetVertex(left, top, 1.f);

      host_.SetTexCoord0(config.corners[1].s, config.corners[1].t, config.corners[1].r, config.corners[1].q);
      host_.SetVertex(right, top, 1.f);

      host_.SetTexCoord0(config.corners[3].s, config.corners[3].t, config.corners[3].r, config.corners[3].q);
      host_.SetVertex(left, bottom, 1.f);

      host_.SetTexCoord0(config.corners[1].s, config.corners[1].t, config.corners[1].r, config.corners[1].q);
      host_.SetVertex(right, top, 1.f);

      host_.SetTexCoord0(config.corners[2].s, config.corners[2].t, config.corners[2].r, config.corners[2].q);
      host_.SetVertex(right, bottom, 1.f);

      host_.SetTexCoord0(config.corners[3].s, config.corners[3].t, config.corners[3].r, config.corners[3].q);
      host_.SetVertex(left, bottom, 1.f);
      host_.End();
    }
  };

  for (const auto &wrap_mode : kWrapModes) {
    texture_stage.SetUWrap(wrap_mode.mode, false);
    texture_stage.SetVWrap(wrap_mode.mode, false);
    host_.SetupTextureStages();

    draw_strip(kStartX, wrap_mode.strip_y, kStripWidth, kStripHeight);
  }

  pb_printat(0, 0, "%s", config.test_name);
  if (config.description) {
    pb_printat(1, 1, "%s", config.description);
  }
  for (const auto &wrap_mode : kWrapModes) {
    pb_printat(wrap_mode.text_row, 1, "%s", wrap_mode.name);
  }
  if (config.notes_line1) {
    pb_printat(11, 1, "%s", config.notes_line1);
  }
  pb_draw_text_screen();

  FinishDraw(config.test_name);

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void TextureProjective2DTests::TestUniformSigns() {
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  host_.PrepareDraw(0xFF181818);

  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  texture_stage.SetBorderColor(kBorderColor);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

  struct WrapModeConfig {
    TextureStage::WrapMode mode;
    const char *name;
    int text_row;
    float strip_y;
  };
  static constexpr WrapModeConfig kWrapModes[] = {
      {TextureStage::WRAP_BORDER, "BORDER", 3, 92.f},
      {TextureStage::WRAP_CLAMP_TO_EDGE, "CLAMP", 5, 142.f},
      {TextureStage::WRAP_REPEAT, "REPEAT", 7, 192.f},
      {TextureStage::WRAP_MIRROR, "MIRROR", 9, 242.f},
  };

  struct QuadCase {
    float x;
    TexCoord4 corners[4];
  };

  static constexpr float kQuadWidth = 80.f;
  static constexpr float kQuadHeight = 32.f;

  const QuadCase quad_cases[] = {
      {110.f, {{0.f, 0.f, 0.f, 1.f}, {1.f, 0.f, 0.f, 1.f}, {1.f, 1.f, 0.f, 1.f}, {0.f, 1.f, 0.f, 1.f}}},
      {205.f, {{0.f, 0.f, 0.f, -1.f}, {-1.f, 0.f, 0.f, -1.f}, {-1.f, -1.f, 0.f, -1.f}, {0.f, -1.f, 0.f, -1.f}}},
      {300.f, {{0.f, 0.f, 0.f, 0.5f}, {0.5f, 0.f, 0.f, 0.5f}, {0.5f, 0.5f, 0.f, 0.5f}, {0.f, 0.5f, 0.f, 0.5f}}},
      {395.f, {{0.f, 0.f, 0.f, -0.5f}, {-0.5f, 0.f, 0.f, -0.5f}, {-0.5f, -0.5f, 0.f, -0.5f}, {0.f, -0.5f, 0.f, -0.5f}}},
      {490.f, {{0.f, 0.f, 0.f, 0.f}, {1.f, 0.f, 0.f, 0.f}, {1.f, 1.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}}},
  };

  auto draw_quad = [this](float left, float top, const TexCoord4 c[4]) {
    const float right = left + kQuadWidth;
    const float bottom = top + kQuadHeight;

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(c[0].s, c[0].t, c[0].r, c[0].q);
    host_.SetVertex(left, top, 1.f);

    host_.SetTexCoord0(c[1].s, c[1].t, c[1].r, c[1].q);
    host_.SetVertex(right, top, 1.f);

    host_.SetTexCoord0(c[2].s, c[2].t, c[2].r, c[2].q);
    host_.SetVertex(right, bottom, 1.f);

    host_.SetTexCoord0(c[3].s, c[3].t, c[3].r, c[3].q);
    host_.SetVertex(left, bottom, 1.f);
    host_.End();
  };

  for (const auto &wrap_mode : kWrapModes) {
    texture_stage.SetUWrap(wrap_mode.mode, false);
    texture_stage.SetVWrap(wrap_mode.mode, false);
    host_.SetupTextureStages();

    for (const auto &qc : quad_cases) {
      draw_quad(qc.x, wrap_mode.strip_y, qc.corners);
    }
  }

  pb_printat(0, 0, "%s", kTestUniformSigns);
  pb_printat(1, 1, "Uniform constant Q per quad");
  pb_printat(2, 11, "q=+1.0");
  pb_printat(2, 20, "q=-1.0");
  pb_printat(2, 30, "q=+0.5");
  pb_printat(2, 39, "q=-0.5");
  pb_printat(2, 49, "q=0.0");

  for (const auto &wrap_mode : kWrapModes) {
    pb_printat(wrap_mode.text_row, 1, "%s", wrap_mode.name);
  }
  pb_printat(11, 1, "Cols 0-3 evaluate to in-bounds [0, 1] texture coordinates.");
  pb_printat(12, 1, "Col 4 divides by zero (q=0.0).");
  pb_draw_text_screen();

  FinishDraw(kTestUniformSigns);

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void TextureProjective2DTests::TestUnitRatio() {
  //! Ratio-about-1 rows: q bits at the left and right vertices of a cell; equal except in the gradient row.
  struct Row {
    uint32_t q_left;
    uint32_t q_right;
  };
  static constexpr Row kRows[] = {
      {0x3E800000, 0x3E800000}, {0x3E800001, 0x3E800001}, {0x3EEDB6DB, 0x3EEDB6DB}, {0x3EFFFFFF, 0x3EFFFFFF},
      {0x432AAAAB, 0x432AAAAB}, {0xBEAAAAAB, 0xBEAAAAAB}, {0x3E800000, 0x3F000000},
  };
  //! Added to the bits of q to form the coordinate.
  static constexpr int32_t kOffsets[] = {-1, 0, 1, 2, 3, 4, 8, 32, 256};

  //! Whole-number rows: q bits and the coordinate per column (64, 16, 4, 1 ulps of the ratio before the integer,
  //! the exact pair, 1, 4, 16, 64 ulps past it). Achieved offsets, in ulps of the ratio, are in the comments.
  struct FaceRow {
    uint32_t q;
    char page;
    uint32_t coordinate[9];
  };
  static constexpr FaceRow kFaceRows[] = {
      // N -31: -63.98 -15.79 -3.47 -1.23 +12.22 (exact) +1.02 +4.38 +15.58 +63.77
      {0x3C64703D,
       'V',
       {0xBEDD4C82, 0xBEDD4CAD, 0xBEDD4CB8, 0xBEDD4CBA, 0xBEDD4CC6, 0xBEDD4CBC, 0xBEDD4CBF, 0xBEDD4CC9, 0xBEDD4CF4}},
      // N 31: as N -31.
      {0xBC64703D,
       'V',
       {0xBEDD4C82, 0xBEDD4CAD, 0xBEDD4CB8, 0xBEDD4CBA, 0xBEDD4CC6, 0xBEDD4CBC, 0xBEDD4CBF, 0xBEDD4CC9, 0xBEDD4CF4}},
      // N -6: -63.54 -16.23 -4.17 -1.39 +1.39 (exact) +1.39 +4.17 +16.23 +63.54
      {0xBD89FF6B,
       'V',
       {0x3ECEFEDC, 0x3ECEFF0F, 0x3ECEFF1C, 0x3ECEFF1F, 0x3ECEFF22, 0x3ECEFF22, 0x3ECEFF25, 0x3ECEFF32, 0x3ECEFF65}},
      // N -7: -64.39 -16.24 -3.92 -0.56 +1.68 (exact) +0.56 +3.92 +16.24 +64.39
      {0x3D649DCC,
       'H',
       {0xBEC809D9, 0xBEC80A04, 0xBEC80A0F, 0xBEC80A12, 0xBEC80A14, 0xBEC80A13, 0xBEC80A16, 0xBEC80A21, 0xBEC80A4C}},
      // N -18: -63.74 -15.78 -4.00 -0.63 +4.42 (exact) +1.05 +4.42 +16.20 +64.16
      {0xBC981F1E,
       'V',
       {0x3EAB22B6, 0x3EAB22EF, 0x3EAB22FD, 0x3EAB2301, 0x3EAB2307, 0x3EAB2303, 0x3EAB2307, 0x3EAB2315, 0x3EAB234E}},
  };
  static constexpr const char *kFaceColumnLabels[] = {"-64", "-16", "-4", "-1", "ex", "+1", "+4", "+16", "+64"};

  static constexpr int kNumColumns = 9;
  static constexpr int kNumRows = sizeof(kRows) / sizeof(kRows[0]);
  static constexpr int kNumFaceRows = sizeof(kFaceRows) / sizeof(kFaceRows[0]);
  static constexpr int kFirstRowTextRow = 2;
  // One header text row between the two blocks.
  static constexpr int kFirstFaceRowTextRow = kFirstRowTextRow + kNumRows + 1;
  static constexpr int kFirstCellTextColumn = 10;
  static constexpr int kTextColumnsPerCell = 5;
  static constexpr uint32_t kCellWidth = 46;
  static constexpr uint32_t kCellHeight = 24;
  static constexpr uint32_t kTextureWidth = 256;
  static constexpr uint32_t kTextureHeight = 128;

  auto as_float = [](uint32_t bits) {
    float ret;
    memcpy(&ret, &bits, sizeof(ret));
    return ret;
  };
  // Text row r is at Y = 25 + 25r and text column c at X = 20 + 10c; a cell surrounds its two code characters.
  auto cell_left = [](int column) -> uint32_t {
    return 10 * (kFirstCellTextColumn + kTextColumnsPerCell * column) + 16;
  };
  auto cell_top = [](int text_row) -> uint32_t { return 21 + 25 * text_row; };

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  {
    auto marker = [](uint32_t index, uint32_t size) -> uint32_t {
      return index == 0 ? 0x00 : (index == size - 1 ? 0x80 : 0x40);
    };
    std::vector<uint32_t> linear(kTextureWidth * kTextureHeight);
    for (uint32_t y = 0; y < kTextureHeight; ++y) {
      for (uint32_t x = 0; x < kTextureWidth; ++x) {
        linear[y * kTextureWidth + x] = 0xFF600000 | (marker(x, kTextureWidth) << 8) | marker(y, kTextureHeight);
      }
    }
    swizzle_rect(reinterpret_cast<const uint8_t *>(linear.data()), kTextureWidth, kTextureHeight,
                 host_.GetTextureMemoryForStage(0), kTextureWidth * sizeof(uint32_t), 4);
  }

  host_.PrepareDraw(0xFF181818);
  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  texture_stage.SetTextureDimensions(kTextureWidth, kTextureHeight);
  texture_stage.SetMipMapLevels(1);
  texture_stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0);
  texture_stage.SetUWrap(TextureStage::WRAP_REPEAT, false);
  texture_stage.SetVWrap(TextureStage::WRAP_REPEAT, false);
  host_.SetupTextureStages();
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  auto draw_cell = [this, &cell_left, &cell_top](int text_row, int column, float c_left, float q_left, float c_right,
                                                 float q_right) {
    const auto left = static_cast<float>(cell_left(column));
    const auto right = left + static_cast<float>(kCellWidth);
    const auto top = static_cast<float>(cell_top(text_row));
    const auto bottom = top + static_cast<float>(kCellHeight);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(c_left, c_left, 0.f, q_left);
    host_.SetVertex(left, top, 1.f);
    host_.SetTexCoord0(c_right, c_right, 0.f, q_right);
    host_.SetVertex(right, top, 1.f);
    host_.SetVertex(right, bottom, 1.f);
    host_.SetTexCoord0(c_left, c_left, 0.f, q_left);
    host_.SetVertex(left, bottom, 1.f);
    host_.End();
  };

  for (int row = 0; row < kNumRows; ++row) {
    const auto &r = kRows[row];
    for (int column = 0; column < kNumColumns; ++column) {
      draw_cell(kFirstRowTextRow + row, column, as_float(r.q_left + kOffsets[column]), as_float(r.q_left),
                as_float(r.q_right + kOffsets[column]), as_float(r.q_right));
    }
  }
  for (int row = 0; row < kNumFaceRows; ++row) {
    const auto &r = kFaceRows[row];
    for (int column = 0; column < kNumColumns; ++column) {
      const float c = as_float(r.coordinate[column]);
      draw_cell(kFirstFaceRowTextRow + row, column, c, as_float(r.q), c, as_float(r.q));
    }
  }

  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;

    // Prints the s and t codes of a cell and logs them with the texel-0 pixel counts.
    auto read_cell = [fb, pitch_pixels, &cell_left, &cell_top](int text_row, int column) {
      uint32_t pixels = 0;
      uint32_t first[2] = {0, 0};
      uint32_t last[2] = {0, 0};
      // Pixels on the cell's edges are skipped.
      for (uint32_t y = cell_top(text_row) + 1; y < cell_top(text_row) + kCellHeight - 1; ++y) {
        for (uint32_t x = cell_left(column) + 1; x < cell_left(column) + kCellWidth - 1; ++x) {
          const uint32_t pixel = fb[y * pitch_pixels + x];
          ++pixels;
          for (uint32_t axis = 0; axis < 2; ++axis) {
            const uint32_t marker = (pixel >> (axis ? 0 : 8)) & 0xFF;
            first[axis] += marker < 0x20;
            last[axis] += marker > 0x60;
          }
        }
      }
      char codes[3] = {0, 0, 0};
      for (uint32_t axis = 0; axis < 2; ++axis) {
        if (first[axis] + last[axis] != pixels) {
          codes[axis] = '?';
        } else if (first[axis] == pixels) {
          codes[axis] = '0';
        } else if (last[axis] == pixels) {
          codes[axis] = '1';
        } else {
          codes[axis] = 'M';
        }
      }
      pb_printat(text_row, kFirstCellTextColumn + kTextColumnsPerCell * column + 1, "%s", codes);
      PrintMsg(" %s(%u,%u/%u)", codes, first[0], first[1], pixels);
    };

    for (int row = 0; row < kNumRows; ++row) {
      const auto &r = kRows[row];
      const int text_row = kFirstRowTextRow + row;
      pb_printat(text_row, 0, "%08X%s", r.q_left, r.q_left == r.q_right ? "" : "G");
      PrintMsg("q %08X -> %08X, k -1 0 1 2 3 4 8 32 256:", r.q_left, r.q_right);
      for (int column = 0; column < kNumColumns; ++column) {
        read_cell(text_row, column);
      }
      PrintMsg("\n");
    }
    for (int row = 0; row < kNumFaceRows; ++row) {
      const auto &r = kFaceRows[row];
      const int text_row = kFirstFaceRowTextRow + row;
      pb_printat(text_row, 0, "%08X%c", r.q, r.page);
      PrintMsg("q %08X %c, coordinate %08X..%08X:", r.q, r.page, r.coordinate[0], r.coordinate[kNumColumns - 1]);
      for (int column = 0; column < kNumColumns; ++column) {
        read_cell(text_row, column);
      }
      PrintMsg("\n");
    }
  }

  pb_printat(0, 0, "%s", kTestUnitRatio);
  pb_printat(0, 22, "s and t: coordinate c over q");
  pb_printat(1, 0, "c: q + k");
  pb_printat(kFirstFaceRowTextRow - 1, 0, "c/q ulps");
  for (int column = 0; column < kNumColumns; ++column) {
    const int text_column = kFirstCellTextColumn + kTextColumnsPerCell * column;
    pb_printat(1, text_column, "%+4d", kOffsets[column]);
    pb_printat(kFirstFaceRowTextRow - 1, text_column, "%4s", kFaceColumnLabels[column]);
  }
  pb_printat(15, 0, "st: 0 texel 0, 1 last texel, M mixed; G: q grad; V/H pages");
  pb_draw_text_screen();

  FinishDraw(kTestUnitRatio);

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  GenerateTestTexture();
}
