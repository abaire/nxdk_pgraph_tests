#include "texture_perspective_enable_tests.h"

#include <pbkit/pbkit.h>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_generator.h"

static constexpr char kColorWTest[] = "ColorInterp_W";

static constexpr auto kWUpperLeft = INFINITY;
static constexpr auto kWUpperRight = 1.f;
static constexpr auto kWLowerRight = 0.980578f;
static constexpr auto kWLowerLeft = 0.f;

static constexpr auto kWUpperLeftTwo = INFINITY;
static constexpr auto kWUpperRightTwo = 1.f;
static constexpr auto kWLowerRightTwo = 2.980578f;
static constexpr auto kWLowerLeftTwo = -0.5f;

static constexpr uint32_t kTieTextureSize = 64;
// Texture coordinates of the quads' first texel, chosen so that no tie involves the texture edge.
static constexpr uint32_t kTieTexelOrigin = 16;
// Width and height of each tie quad, in both pixels and texels.
static constexpr uint32_t kTieQuadSize = 32;

// W values for the tie quads. 3 is not a power of two, so 1/w is not exactly representable.
static constexpr float kTieWValues[] = {1.f, 3.f};

static std::string MakeTieTestName(bool texture_perspective_enable, float w) {
  std::string ret = std::string("TexelTies_") + (texture_perspective_enable ? "PerspOn" : "PerspOff");
  if (w != 1.f) {
    char buf[16];
    snprintf(buf, sizeof(buf), "_W%d", static_cast<int>(w));
    ret += buf;
  }
  return ret;
}

//! Fills a swizzled A8R8G8B8 texture in which each texel encodes its own position: red = 4 * s + 2,
//! green = 4 * t + 2, and blue alternates between 0x40 and 0xC0 in a 1 texel checkerboard.
static void GenerateTexelIndexTexture(uint8_t* target) {
  auto texels = reinterpret_cast<uint32_t*>(target);
  for (uint32_t t = 0; t < kTieTextureSize; ++t) {
    for (uint32_t s = 0; s < kTieTextureSize; ++s) {
      uint32_t offset = 0;
      for (uint32_t bit = 0; (1u << bit) < kTieTextureSize; ++bit) {
        offset |= ((s >> bit) & 1) << (2 * bit);
        offset |= ((t >> bit) & 1) << (2 * bit + 1);
      }
      const uint32_t blue = ((s + t) & 1) ? 0xC0 : 0x40;
      texels[offset] = 0xFF000000 | ((4 * s + 2) << 16) | ((4 * t + 2) << 8) | blue;
    }
  }
}

static std::string MakeTestName(bool texture_enabled) {
  std::string ret = "TexPerspective_";
  if (texture_enabled) {
    ret += "Textured";
  } else {
    ret += "Untextured";
  }
  return ret;
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc TexPerspective_Untextured
 *   Renders two pairs of quads, each of which have interesting W parameters.
 *   The quads are not textured.
 *   The left quads have bit 20 unset. The right have it set.
 *
 * @tc TexPerspective_Textured
 *   Renders two pairs of quads, each of which have interesting W parameters.
 *   The quads are textured with a checkerboard pattern.
 *   The left quads have bit 20 unset. The right have it set.
 *
 * @tc TexelTies_PerspOff
 *   NV097_SET_CONTROL0 bit 20 (texture perspective) is cleared. A passthrough program draws 32x32 pixel quads with
 *   w = 1 whose vertices are at pixel centres (integer + 0.5), point sampling a 64x64 swizzled A8R8G8B8 texture
 *   mapped 1:1 (texels 16 to 48 in s and t), so every pixel centre falls exactly on a texel boundary in s and t. Each
 *   texel encodes its position: red = 4 * s + 2, green = 4 * t + 2, blue a 1 texel checkerboard.
 *   Top row: each quad is drawn as triangles (v0, v1, v2) and (v0, v2, v3), starting at the upper left (UL), upper
 *   right (UR), lower right (LR) or lower left (LL) vertex, in clockwise ("cw") or counterclockwise ("cc") order, so
 *   UL/LR quads split along one diagonal and UR/LL quads along the other. Bottom row: s decreasing to the right
 *   ("s-"), t decreasing downwards ("t-"), or both ("st-"), each split along the UR-LL ("/") and UL-LR ("\") diagonal.
 *   On hardware every pixel of every quad samples the higher-indexed of the two texels meeting at its centre, in both
 *   s and t, regardless of diagonal, starting vertex, winding or coordinate direction. Each quad covers exactly 32x32
 *   pixels: the row and column through the top and left vertices are drawn, those through the bottom and right
 *   vertices are not.
 *
 * @tc TexelTies_PerspOn
 *   As TexelTies_PerspOff with NV097_SET_CONTROL0 bit 20 (texture perspective) set.
 *   On hardware the result is identical to TexelTies_PerspOff.
 *
 * @tc TexelTies_PerspOff_W3
 *   As TexelTies_PerspOff with w = 3 at every vertex.
 *   On hardware the result is identical to TexelTies_PerspOff.
 *
 * @tc TexelTies_PerspOn_W3
 *   As TexelTies_PerspOff with NV097_SET_CONTROL0 bit 20 (texture perspective) set and w = 3 at every vertex.
 *   On hardware the result is identical to TexelTies_PerspOff.
 *
 * @tc ColorInterp_W
 *   Asks whether vertex w changes Gouraud colour interpolation when NV097_SET_CONTROL0 bit 20 (texture perspective) is
 *   cleared, and how far the interpolated colour is from screen-linear when every w is 1. TexPerspective_Untextured
 *   (four colours, w = inf / 1 / 0.980578 / 0) differs from a screen-linear colour by -1 .. +2 per channel without a
 *   pattern; it can't tell an effect of w from the interpolator's own rounding.
 *   An untextured passthrough vertex program draws seven 256 x 20 pixel quads (x = 192 to 448) whose left vertices
 *   are red 0, green 1 and whose right vertices are red 1, green 0 (blue 0), so red rises by 255/256 per column.
 *   The label gives the left and right vertex w and whether bit 20 is set; screen x, y do not depend on w. On the
 *   right the page prints the red byte read back at columns 64, 128 and 192 of each quad's middle row (a screen-linear
 *   colour that is rounded gives 64, 128, 192; truncated 64, 127, 191).
 *   Expected outcomes:
 *   - "1/1 off" and "1/1 on" are the interpolator's precision without any effect of w; ideally red =
 *     round(255 (x + 0.5) / 256) at column x.
 *   - Rows with unequal w and bit 20 cleared identical to "1/1 off": colour ignores w when bit 20 is cleared, and the
 *     TexPerspective_Untextured differences come from the interpolator. Different from "1/1 off": w enters colour
 *     interpolation even with bit 20 cleared (the size and direction of the change in the 1/4, 0/1, inf/1 and
 *     1/0.98 rows shows how).
 *   - "1/4 on" against "1/4 off": whether bit 20 also makes colour perspective correct (perspective correct gives
 *     red 51 at the middle column instead of 128).
 */
TexturePerspectiveEnableTests::TexturePerspectiveEnableTests(TestHost& host, std::string output_dir,
                                                             const Config& config)
    : TestSuite(host, std::move(output_dir), "Texture perspective enable", config) {
  for (auto texture_enabled : {false, true}) {
    auto name = MakeTestName(texture_enabled);
    tests_[name] = [this, name, texture_enabled]() { Test(name, texture_enabled); };
  }

  tests_[kColorWTest] = [this]() { TestColorW(kColorWTest); };

  for (auto w : kTieWValues) {
    for (auto texture_perspective_enable : {false, true}) {
      auto name = MakeTieTestName(texture_perspective_enable, w);
      tests_[name] = [this, name, texture_perspective_enable, w]() { TestTies(name, texture_perspective_enable, w); };
    }
  }
}

void TexturePerspectiveEnableTests::Initialize() {
  TestSuite::Initialize();

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
}

void TexturePerspectiveEnableTests::Test(const std::string& name, bool texture_enabled) {
  host_.PrepareDraw(0xFE323232);

  const auto fb_width = host_.GetFramebufferWidthF();
  const auto fb_height = host_.GetFramebufferHeightF();

  const auto quad_width = fb_width / 5.f;
  const auto quad_height = fb_height / 5.f;
  const auto quad_top = quad_height;

  auto draw_bitri = [this, quad_width, quad_height](float left, float top, float wUL, float wUR, float wLR, float wLL) {
    const auto right = left + quad_width;
    const auto bottom = top + quad_height;
    const auto quad_z = 1.f;

    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);

    host_.SetDiffuse(1.f, 0.f, 0.f, 1.f);
    host_.SetTexCoord0(0.f, 0.f);
    host_.SetVertex(left, top, quad_z, wUL);

    host_.SetDiffuse(0.f, 0.f, 1.f, 1.f);
    host_.SetTexCoord0(1.f, 1.f);
    host_.SetVertex(right, bottom, quad_z, wLR);

    host_.SetDiffuse(0.f, 1.f, 0.f, 1.f);
    host_.SetTexCoord0(0.f, 1.f);
    host_.SetVertex(left, bottom, quad_z, wLL);

    host_.SetDiffuse(1.f, 0.f, 0.f, 1.f);
    host_.SetTexCoord0(0.f, 0.f);
    host_.SetVertex(left, top, quad_z, wUL);

    host_.SetDiffuse(0.5f, 0.5f, 0.5f, 1.f);
    host_.SetTexCoord0(1.f, 0.f);
    host_.SetVertex(right, top, quad_z, wUR);

    host_.SetDiffuse(0.f, 0.f, 1.f, 1.f);
    host_.SetTexCoord0(1.f, 1.f);
    host_.SetVertex(right, bottom, quad_z, wLR);

    host_.End();
  };

  if (texture_enabled) {
    constexpr auto kStage = 0;
    constexpr uint32_t kTextureSize = 256;
    GenerateSwizzledRGBACheckerboard(host_.GetTextureMemoryForStage(kStage), 0, 0, kTextureSize, kTextureSize,
                                     kTextureSize * 4);

    host_.SetTextureStageEnabled(kStage, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
    auto& texture_stage = host_.GetTextureStage(kStage);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  }

  // Disable texture perspective.
  host_.SetupControl0(false, false, false);

  draw_bitri(quad_width, quad_top, kWUpperLeft, kWUpperRight, kWLowerRight, kWLowerLeft);
  draw_bitri(quad_width, quad_top * 3.f, kWUpperLeftTwo, kWUpperRightTwo, kWLowerRightTwo, kWLowerLeftTwo);

  // Enable texture perspective.
  host_.SetupControl0(false, false, true);

  draw_bitri(quad_width * 3.f, quad_top, kWUpperLeft, kWUpperRight, kWLowerRight, kWLowerLeft);
  draw_bitri(quad_width * 3.f, quad_top * 3.f, kWUpperLeftTwo, kWUpperRightTwo, kWLowerRightTwo, kWLowerLeftTwo);

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  pb_print("%s\n", name.c_str());
  pb_printat(2, 12, "Disabled");
  pb_printat(2, 40, "Enabled");

  char buf[64];
  snprintf(buf, sizeof(buf), "%f", kWUpperLeft);
  pb_printat(3, 7, "%s", buf);

  snprintf(buf, sizeof(buf), "%f", kWUpperRight);
  pb_printat(3, 25, "%s", buf);

  snprintf(buf, sizeof(buf), "%f", kWLowerLeft);
  pb_printat(6, 3, "%s", buf);

  snprintf(buf, sizeof(buf), "%f", kWLowerRight);
  pb_printat(6, 25, "%s", buf);

  snprintf(buf, sizeof(buf), "%f", kWUpperLeftTwo);
  pb_printat(10, 7, "%s", buf);

  snprintf(buf, sizeof(buf), "%f", kWUpperRightTwo);
  pb_printat(10, 25, "%s", buf);

  snprintf(buf, sizeof(buf), "%f", kWLowerLeftTwo);
  pb_printat(14, 2, "%s", buf);

  snprintf(buf, sizeof(buf), "%f", kWLowerRightTwo);
  pb_printat(14, 25, "%s", buf);

  pb_draw_text_screen();

  FinishDraw(name);
}

void TexturePerspectiveEnableTests::TestColorW(const std::string& name) {
  struct Band {
    const char* label;
    float left_w;
    float right_w;
    bool perspective;
  };
  static constexpr Band kBands[] = {
      {"1/1 off", 1.f, 1.f, false}, {"1/4 off", 1.f, 4.f, false},        {"1/4 on", 1.f, 4.f, true},
      {"0/1 off", 0.f, 1.f, false}, {"inf/1 off", INFINITY, 1.f, false}, {"1/0.98 off", 1.f, kWLowerRight, false},
      {"1/1 on", 1.f, 1.f, true},
  };
  static constexpr int kFirstBandTextRow = 3;
  static constexpr uint32_t kLeft = 192;
  static constexpr uint32_t kWidth = 256;
  static constexpr uint32_t kHeight = 20;
  static constexpr uint32_t kProbeColumns[] = {64, 128, 192};

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetupTextureStages();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  host_.PrepareDraw(0xFE323232);

  int text_row = kFirstBandTextRow;
  for (const auto& band : kBands) {
    // Text row r is at Y = 25 + 25r.
    const auto top = static_cast<float>(25 + 25 * text_row);
    const auto bottom = top + static_cast<float>(kHeight);
    const auto left = static_cast<float>(kLeft);
    const auto right = static_cast<float>(kLeft + kWidth);

    host_.SetupControl0(false, false, band.perspective);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0.f, 1.f, 0.f, 1.f);
    host_.SetVertex(left, top, 1.f, band.left_w);
    host_.SetDiffuse(1.f, 0.f, 0.f, 1.f);
    host_.SetVertex(right, top, 1.f, band.right_w);
    host_.SetVertex(right, bottom, 1.f, band.right_w);
    host_.SetDiffuse(0.f, 1.f, 0.f, 1.f);
    host_.SetVertex(left, bottom, 1.f, band.left_w);
    host_.End();

    pb_printat(text_row, 0, "%s", band.label);
    ++text_row;
  }
  host_.SetupControl0();

  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    for (text_row = kFirstBandTextRow;
         text_row < kFirstBandTextRow + static_cast<int>(sizeof(kBands) / sizeof(kBands[0])); ++text_row) {
      const uint32_t y = 25 + 25 * text_row + kHeight / 2;
      const uint32_t* line = fb + y * pitch_pixels + kLeft;
      pb_printat(text_row, 45, "%3u %3u %3u", (line[kProbeColumns[0]] >> 16) & 0xFF,
                 (line[kProbeColumns[1]] >> 16) & 0xFF, (line[kProbeColumns[2]] >> 16) & 0xFF);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Red 0 -> 1, green 1 -> 0 over x 192..448; w left/right");
  pb_printat(2, 0, "w L/R, bit 20");
  pb_printat(2, 45, "red @64 128 192");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TexturePerspectiveEnableTests::TestTies(const std::string& name, bool texture_perspective_enable, float w) {
  host_.PrepareDraw(0xFE202020);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
    Pushbuffer::End();
  }

  constexpr auto kStage = 0;
  GenerateTexelIndexTexture(host_.GetTextureMemoryForStage(kStage));
  host_.SetTextureStageEnabled(kStage, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  auto& texture_stage = host_.GetTextureStage(kStage);
  texture_stage.SetTextureDimensions(kTieTextureSize, kTieTextureSize);
  host_.SetupTextureStages();
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  host_.SetupControl0(false, false, texture_perspective_enable);

  struct Corner {
    float x;
    float y;
    float s;
    float t;
  };

  static constexpr float kTexelScale = 1.0f / static_cast<float>(kTieTextureSize);
  static constexpr float kLow = static_cast<float>(kTieTexelOrigin) * kTexelScale;
  static constexpr float kHigh = static_cast<float>(kTieTexelOrigin + kTieQuadSize) * kTexelScale;

  // Draws a quad whose upper left vertex is at the center of pixel (left, top). Corners are listed clockwise from the
  // upper left; the quad is drawn as (v0, v1, v2), (v0, v2, v3) starting at corner `first`, in clockwise order or in
  // counterclockwise order.
  auto draw_quad = [this, w](int left, int top, uint32_t first, bool clockwise, bool mirror_s, bool mirror_t) {
    const auto l = static_cast<float>(left) + 0.5f;
    const auto t = static_cast<float>(top) + 0.5f;
    const auto r = l + static_cast<float>(kTieQuadSize);
    const auto b = t + static_cast<float>(kTieQuadSize);
    const float s0 = mirror_s ? kHigh : kLow;
    const float s1 = mirror_s ? kLow : kHigh;
    const float t0 = mirror_t ? kHigh : kLow;
    const float t1 = mirror_t ? kLow : kHigh;
    const Corner corners[4] = {{l, t, s0, t0}, {r, t, s1, t0}, {r, b, s1, t1}, {l, b, s0, t1}};

    uint32_t order[4];
    for (uint32_t i = 0; i < 4; ++i) {
      order[i] = clockwise ? (first + i) % 4 : (first + 4 - i) % 4;
    }

    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    for (auto index : {order[0], order[1], order[2], order[0], order[2], order[3]}) {
      const auto& corner = corners[index];
      host_.SetTexCoord0(corner.s, corner.t);
      host_.SetVertex(corner.x, corner.y, 1.0f, w);
    }
    host_.End();
  };

  static constexpr const char* kCornerNames[] = {"UL", "UR", "LR", "LL"};
  static constexpr int kSpacing = 64;
  static constexpr int kFirstLeft = 64;
  static constexpr int kTopRow = 100;
  static constexpr int kBottomRow = 250;

  // Top row: four starting corners x two windings.
  for (uint32_t i = 0; i < 8; ++i) {
    const uint32_t first = i / 2;
    const bool clockwise = !(i & 1);
    const int left = kFirstLeft + kSpacing * static_cast<int>(i);
    draw_quad(left, kTopRow, first, clockwise, false, false);
    pb_printat(2, (left - 20) / 10, "%s%s", kCornerNames[first], clockwise ? "cw" : "cc");
  }

  // Bottom row: mirrored coordinates, split along both diagonals.
  struct Mirror {
    const char* label;
    bool s;
    bool t;
  };
  static constexpr Mirror kMirrors[] = {{"s-", true, false}, {"t-", false, true}, {"st-", true, true}};
  for (uint32_t i = 0; i < 6; ++i) {
    const auto& mirror = kMirrors[i / 2];
    // Starting at UL splits along UL-LR, starting at UR along UR-LL.
    const uint32_t first = (i & 1) ? 1 : 0;
    const int left = kFirstLeft + kSpacing * static_cast<int>(i);
    draw_quad(left, kBottomRow, first, true, mirror.s, mirror.t);
    pb_printat(8, (left - 20) / 10, "%s%s", mirror.label, first ? "/" : "\\");
  }

  host_.SetTextureStageEnabled(kStage, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetupControl0();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Pixel centres on texel edges; R = 4s+2, G = 4t+2");
  pb_printat(13, 0, "Quad: texels 16..48 over 32 px, vertices at px + 0.5");
  pb_printat(14, 0, "First vertex, winding / mirrored coord, diagonal");
  pb_draw_text_screen();

  FinishDraw(name);
}
