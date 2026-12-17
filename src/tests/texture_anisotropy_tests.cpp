#include "texture_anisotropy_tests.h"

#include <memory>
#include <vector>

#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_generator.h"
#include "xbox-swizzle/swizzle.h"

static constexpr char kAnisotropyTest[] = "Anisotropy";
static constexpr char kTapsTest[] = "AnisoTaps";

static std::string MakeTestName(uint32_t anisotropy_shift) {
  char buf[64];
  snprintf(buf, sizeof(buf), "%s-%d", kAnisotropyTest, (1 << anisotropy_shift));
  return buf;
}

static std::string MakeTapsTestName(uint32_t anisotropy_shift) {
  char buf[64];
  snprintf(buf, sizeof(buf), "%s-%d", kTapsTest, (1 << anisotropy_shift));
  return buf;
}

/**
 * Constructs the test suite and creates test cases.
 *
 * @tc Anisotropy-1
 *   Renders a flat, checkerboard-textured quad with perspective and anisotropic filtering set to off.
 *
 * @tc Anisotropy-2
 *   Renders a flat, checkerboard-textured quad with perspective and anisotropic filtering set to 2x.
 *
 * @tc Anisotropy-4
 *   Renders a flat, checkerboard-textured quad with perspective and anisotropic filtering set to 4x.
 *
 * @tc Anisotropy-8
 *   Renders a flat, checkerboard-textured quad with perspective and anisotropic filtering set to 8x.
 *
 * @tc AnisoTaps-1
 *   Asks which texels anisotropic filtering reads, and with which weights, when the footprint's major axis is
 *   between 1 and 8 texels. In Anisotropy-4 and Anisotropy-8 the rows where the major axis spans 2 .. 2^N texels are
 *   identical and have continuous weights, but the floor plane mixes the major axis length, its direction and the
 *   texel phase in every pixel, so the tap positions and weights can't be read from them.
 *   A passthrough vertex program draws 13 screen aligned 256 x 24 pixel bands (x = 192 to 448, w = 1). Every band is
 *   textured with a 64 x 64 swizzled A8R8G8B8 texture (point sampled: MIN_BOX_LOD0, MAG_BOX_LOD0, one mipmap level,
 *   wrap) that is black (0xFF000000) except for one white (0xFFFFFFFF) texel column out of every 16 (u = 0, 16, 32,
 *   48). Every row of a band is its own one pixel high quad; within a row u advances by the label's number of texels
 *   per pixel to the right and v by 1 texel per row down, so the footprint's major axis lies along u with the
 *   label's length and its minor axis is 1 texel. Row k starts at u = 17 k / 24 texels, so the 24 rows of a band
 *   sample the white column at 24 different sub-texel phases and at every whole texel offset. With point
 *   sampling every pixel's red value is 255 times the sum of the weights of the taps that land on the white column,
 *   so along a row the pattern around each white column is the tap layout, and its grey levels are the weights.
 *   This page has anisotropy off: every band is a single point sample per pixel, so every pixel is 0 or 255 and each
 *   white column shows up as one white pixel per row.
 *
 * @tc AnisoTaps-2
 *   As AnisoTaps-1 with anisotropic filtering set to 2x. The 1.00 band is identical to AnisoTaps-1 (single 255 taps).
 *   Bands 1.25 to 1.75 are a mix of 128 and 255 pixels: 2 taps of weight 1/2 that are less than a texel apart, so both
 *   often land on the same white texel (255); the share of 255 pixels drops as the major axis grows. From 2.00 up every
 *   lit pixel is 128: 2 taps of 1/2, never on the same texel.
 *
 * @tc AnisoTaps-4
 *   As AnisoTaps-1 with anisotropic filtering set to 4x. Bands 1.00 to 2.00 are identical to AnisoTaps-2. Between 2
 *   and 4 texels per pixel the taps are not equally weighted: the 2.50 band has lit pixels of 26 and 102 (1/10 and
 *   4/10, with a few 128), the 3.00 band 43 and 85 (1/6 and 1/3, with a few 169), and the 3.50 band 55 and 73 (3/14 and
 *   2/7, with a few 145). The light end taps show up as pairs of adjacent pixels. From 4.00 up every lit pixel is 64:
 *   4 equal taps of 1/4.
 *
 * @tc AnisoTaps-8
 *   As AnisoTaps-1 with anisotropic filtering set to 8x. Bands 1.00 to 4.00 are identical to AnisoTaps-4. Between 4
 *   and 8 texels per pixel the taps are again unequally weighted: the 5.00 band has lit pixels of 26, 51, 77 and 102
 *   (1/10 to 4/10), the 6.00 band 42 and 43 (1/6), and the 7.00 band mostly 17 and 37 with a few 54 and 74. The 8.00
 *   band is all 0 or 32: 8 equal taps of 1/8.
 *
 */
TextureAnisotropyTests::TextureAnisotropyTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Texture anisotropy", config) {
  for (uint32_t i = 0; i < 4; ++i) {
    tests_[MakeTestName(i)] = [this, i]() { Test(i); };
    auto name = MakeTapsTestName(i);
    tests_[name] = [this, name, i]() { TestTaps(name, i); };
  }
}

void TextureAnisotropyTests::Initialize() {
  TestSuite::Initialize();
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

void TextureAnisotropyTests::Test(uint32_t anisotropy_shift) {
  static constexpr uint32_t kTextureSize = 128;
  static constexpr float kCheckerboardBoxSize = 4.f;

  static constexpr float kQuadYPosition = -1.5f;
  static constexpr float kQuadNearZ = 200.f;
  static constexpr float kQuadFarZ = 0.f;

  // The texture is repeated a number of times to guarantee that anisotropy will have a visible effect.
  static constexpr float kTextureVRepeat = 32.0f;

  static constexpr float kQuadWidth = 8.0f;

  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);

  PBKitPlusPlus::GenerateSwizzledRGBACheckerboard(host_.GetTextureMemoryForStage(0), 0, 0, kTextureSize, kTextureSize,
                                                  kTextureSize * 4, 0xFFFFFF00, 0xFF663333, kCheckerboardBoxSize);

  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  texture_stage.SetUWrap(TextureStage::WRAP_REPEAT);
  texture_stage.SetVWrap(TextureStage::WRAP_REPEAT);
  texture_stage.SetAnisotropy(1 << anisotropy_shift);
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  host_.PrepareDraw(0xFE202020);

  const float left = -kQuadWidth * 0.5f;
  const float right = -left;

  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetTexCoord0(0.0f, 0.0f);
  host_.SetVertex(left, kQuadYPosition, kQuadNearZ);

  host_.SetTexCoord0(1.0f, 0.0f);
  host_.SetVertex(right, kQuadYPosition, kQuadNearZ);

  host_.SetTexCoord0(1.0f, kTextureVRepeat);
  host_.SetVertex(right, kQuadYPosition, kQuadFarZ);

  host_.SetTexCoord0(0.0f, kTextureVRepeat);
  host_.SetVertex(left, kQuadYPosition, kQuadFarZ);

  host_.End();

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  auto test_name = MakeTestName(anisotropy_shift);
  pb_print("%s\n", test_name.c_str());
  pb_draw_text_screen();

  FinishDraw(test_name);
}

void TextureAnisotropyTests::TestTaps(const std::string &name, uint32_t anisotropy_shift) {
  static constexpr uint32_t kTextureSize = 64;
  static constexpr uint32_t kStripePeriod = 16;
  static constexpr float kTexelsPerPixel[] = {1.f, 1.25f, 1.5f, 1.75f, 2.f, 2.5f, 3.f, 3.5f, 4.f, 5.f, 6.f, 7.f, 8.f};
  static constexpr int kFirstBandTextRow = 2;
  static constexpr uint32_t kBandLeft = 192;
  static constexpr uint32_t kBandWidth = 256;
  static constexpr uint32_t kBandHeight = 24;

  {
    std::vector<uint32_t> linear(kTextureSize * kTextureSize);
    for (uint32_t y = 0; y < kTextureSize; ++y) {
      for (uint32_t x = 0; x < kTextureSize; ++x) {
        linear[y * kTextureSize + x] = (x % kStripePeriod) ? 0xFF000000 : 0xFFFFFFFF;
      }
    }
    swizzle_rect(reinterpret_cast<const uint8_t *>(linear.data()), kTextureSize, kTextureSize,
                 host_.GetTextureMemoryForStage(0), kTextureSize * 4, 4);
  }

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  texture_stage.SetMipMapLevels(1);
  texture_stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0);
  texture_stage.SetUWrap(TextureStage::WRAP_REPEAT);
  texture_stage.SetVWrap(TextureStage::WRAP_REPEAT);
  texture_stage.SetAnisotropy(1 << anisotropy_shift);
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  host_.PrepareDraw(0xFE202020);

  static constexpr float kTexel = 1.f / kTextureSize;
  int text_row = kFirstBandTextRow;
  for (auto texels_per_pixel : kTexelsPerPixel) {
    // Text row r is at Y = 25 + 25r.
    const auto top = static_cast<float>(25 + 25 * text_row);
    const auto left = static_cast<float>(kBandLeft);
    const auto right = static_cast<float>(kBandLeft + kBandWidth);
    const float u_width = kBandWidth * texels_per_pixel * kTexel;
    static constexpr float kRowPhase = 17.f / 24.f * kTexel;

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    for (uint32_t row = 0; row < kBandHeight; ++row) {
      const float y0 = top + static_cast<float>(row);
      const float y1 = y0 + 1.f;
      const float u0 = kRowPhase * static_cast<float>(row);
      const float v0 = kTexel * static_cast<float>(row);
      const float v1 = v0 + kTexel;
      host_.SetTexCoord0(u0, v0);
      host_.SetVertex(left, y0, 0.1f, 1.f);
      host_.SetTexCoord0(u0 + u_width, v0);
      host_.SetVertex(right, y0, 0.1f, 1.f);
      host_.SetTexCoord0(u0 + u_width, v1);
      host_.SetVertex(right, y1, 0.1f, 1.f);
      host_.SetTexCoord0(u0, v1);
      host_.SetVertex(left, y1, 0.1f, 1.f);
    }
    host_.End();

    char label[16];
    snprintf(label, sizeof(label), "%5.2f", texels_per_pixel);
    pb_printat(text_row, 12, "%s", label);
    ++text_row;
  }

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetupTextureStages();
  texture_stage.SetAnisotropy(1);
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Texels per pixel along u; white texel column every 16");
  pb_printat(15, 0, "Row k: u starts at 17k/24 texel; v +1 texel per row");
  pb_draw_text_screen();

  FinishDraw(name);
}
