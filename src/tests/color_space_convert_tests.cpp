#include "color_space_convert_tests.h"

#include <pbkit/pbkit.h>

#include <cstddef>
#include <utility>
#include <vector>

#include "debug_output.h"
#include "pushbuffer.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_format.h"
#include "xbox-swizzle/swizzle.h"

namespace {

constexpr uint32_t kTexWidth = 128;
constexpr uint32_t kTexHeight = 64;

struct YCbCrSwatch {
  const char* label;
  uint8_t y;
  uint8_t cb;
  uint8_t cr;
};

constexpr YCbCrSwatch kSwatches[] = {
    {"Blk", 16, 128, 128}, {"Wht", 235, 128, 128}, {"Gry", 126, 128, 128}, {"Red", 81, 90, 240},
    {"Grn", 145, 54, 34},  {"Blu", 41, 240, 110},  {"Y0", 0, 128, 128},    {"YFF", 255, 0, 255},
};
constexpr size_t kNumSwatches = sizeof(kSwatches) / sizeof(kSwatches[0]);

constexpr uint32_t kClearColor = 0xFF202020;

void SetColorSpaceConvert(uint32_t csc_mode) {
  uint32_t control0 = NV097_SET_CONTROL0_STENCIL_WRITE_ENABLE | NV097_SET_CONTROL0_Z_FORMAT_FIXED |
                      NV097_SET_CONTROL0_TEXTURE_PERSPECTIVE_ENABLE |
                      (csc_mode & NV097_SET_CONTROL0_COLOR_SPACE_CONVERT);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTROL0, control0);
  Pushbuffer::End();
}

void FillYUVStripeTexture(uint8_t* dest, uint32_t width, uint32_t height, bool is_yuy2, const YCbCrSwatch* swatches,
                          size_t count) {
  const uint32_t stripe_width = width / static_cast<uint32_t>(count);
  for (uint32_t y = 0; y < height; ++y) {
    uint8_t* row = dest + y * width * 2;
    for (uint32_t x = 0; x < width; x += 2) {
      const size_t idx = x / stripe_width;
      const auto& s = swatches[idx < count ? idx : count - 1];
      uint8_t* pair = row + x * 2;
      if (is_yuy2) {
        pair[0] = s.y;
        pair[1] = s.cb;
        pair[2] = s.y;
        pair[3] = s.cr;
      } else {
        pair[0] = s.cb;
        pair[1] = s.y;
        pair[2] = s.cr;
        pair[3] = s.y;
      }
    }
  }
}

struct YUVMacropixel {
  uint8_t y0;
  uint8_t y1;
  uint8_t cb;
  uint8_t cr;
};

void FillYUVMacropixelTexture(uint8_t* dest, uint32_t width, uint32_t height, bool is_yuy2,
                              const YUVMacropixel& left_pair, const YUVMacropixel& right_pair) {
  ASSERT(width >= 2 && (width % 2) == 0);
  const uint32_t half_width = width / 2;
  for (uint32_t y = 0; y < height; ++y) {
    uint8_t* row = dest + y * width * 2;
    for (uint32_t x = 0; x < width; x += 2) {
      const auto& mp = (x < half_width) ? left_pair : right_pair;
      uint8_t* pair = row + x * 2;
      if (is_yuy2) {
        pair[0] = mp.y0;
        pair[1] = mp.cb;
        pair[2] = mp.y1;
        pair[3] = mp.cr;
      } else {
        pair[0] = mp.cb;
        pair[1] = mp.y0;
        pair[2] = mp.cr;
        pair[3] = mp.y1;
      }
    }
  }
}

void FillSwizzledYCbCrRGBATexture(uint8_t* dest, uint32_t width, uint32_t height, const YCbCrSwatch* swatches,
                                  size_t count) {
  std::vector<uint32_t> linear(width * height);
  const uint32_t stripe_width = width / static_cast<uint32_t>(count);
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      const size_t idx = x / stripe_width;
      const auto& s = swatches[idx < count ? idx : count - 1];
      linear[y * width + x] = 0xFF000000u | (static_cast<uint32_t>(s.y) << 16) | (static_cast<uint32_t>(s.cb) << 8) |
                              static_cast<uint32_t>(s.cr);
    }
  }
  swizzle_rect(reinterpret_cast<const uint8_t*>(linear.data()), width, height, dest, width * 4, 4);
}

void ConfigureLinearYUVStage(TextureStage& stage, const TextureFormatInfo& format,
                             TextureStage::MinFilter min_filter = TextureStage::MIN_BOX_LOD0,
                             TextureStage::MagFilter mag_filter = TextureStage::MAG_BOX_LOD0) {
  stage.SetEnabled(true);
  stage.SetFormat(format);
  stage.SetImageDimensions(kTexWidth, kTexHeight);
  stage.SetTextureDimensions(kTexWidth, kTexHeight);
  stage.SetFilter(0, TextureStage::K_QUINCUNX, min_filter, mag_filter);
  stage.SetUWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
  stage.SetVWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
}

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc Diffuse_OffVsOn
 *  Draws 8 untextured swatches of raw (Y, Cb, Cr) values via vertex diffuse with COLOR_SPACE_CONVERT disabled (top
 *  row) and enabled as CRYCB_TO_RGB (bottom row). Top row displays raw (R=Y, G=Cb, B=Cr); bottom row converts them
 *  to BT.601 studio-swing RGB (studio black/white, primaries, sub-black clamp, and super-white chroma extremes).
 *
 * @tc YUY2_OffVsOn
 *  Samples a linear YUY2 (LC_IMAGE_CR8YB8CB8YA8) 8-swatch texture through a passthrough combiner with
 *  COLOR_SPACE_CONVERT disabled (top row) and enabled (bottom row). Top row displays raw (R=Y, G=Cb, B=Cr),
 *  confirming YUV texels are not converted on fetch; bottom row converts them to RGB.
 *
 * @tc UYVY_OffVsOn
 *  Samples a linear UYVY (LC_IMAGE_YB8CR8YA8CB8) 8-swatch texture through a passthrough combiner with
 *  COLOR_SPACE_CONVERT disabled (top row) and enabled (bottom row). Top row displays raw (R=Y, G=Cb, B=Cr),
 *  confirming UYVY texels are not converted on fetch; bottom row converts them to RGB.
 *
 * @tc BreakdownCombiner_YUY2
 *  Reproduces the Breakdown FMV combiner chain on a linear YUY2 8-swatch texture with COLOR_SPACE_CONVERT enabled:
 *  scales Cb by 0.80 and Cr by 0.647 around 0.5 (top row) and by 0.00 to desaturate (bottom row). Neutral swatches
 *  (Blk, Wht, Gry, Y0) remain untinted gray/black/white and the bottom row renders pure grayscale.
 *
 * @tc BreakdownCombiner_UYVY
 *  Reproduces the Breakdown FMV combiner chain on a linear UYVY 8-swatch texture with COLOR_SPACE_CONVERT enabled:
 *  scales Cb by 0.80 and Cr by 0.647 around 0.5 (top row) and by 0.00 to desaturate (bottom row). Neutral swatches
 *  remain untinted and the bottom row renders pure grayscale.
 *
 * @tc Stage1_YUV_WithStage0_RGB
 *  Binds an A8R8G8B8 swizzled texture on stage 0 and a linear YUY2 texture on stage 1 (both encoding the same 8 raw
 *  Y, Cb, Cr swatches), testing each stage individually with COLOR_SPACE_CONVERT disabled (left) and enabled (right).
 *  Both stages produce identical raw output when CSC=0 and identical RGB output when CSC=1.
 *
 * @tc YUY2_FilterPreConvert
 *  Bilinearly filters across a sharp step in a linear YUY2 texture from (255, 128, 255) to (16, 128, 128) with
 *  COLOR_SPACE_CONVERT disabled (top row) and enabled (bottom row). At the midpoint, YCbCr filtering yields
 *  (136, 128, 192), which converts to saturated red-pink (241, 88, 139).
 *
 * @tc YUV_MacropixelLuma
 *  Samples 4 texels (2 macropixels, u = 62..66) with distinct even/odd luma (Y0 != Y1) in both linear YUY2 (top row)
 *  and linear UYVY (bottom row) under nearest (left) and tent (right) filtering with COLOR_SPACE_CONVERT enabled. The
 *  left macropixel holds neutral chroma (Cb=128, Cr=128) with Y0=235 and Y1=16; the right macropixel holds blue chroma
 *  (Cb=240, Cr=110) with Y0=41 and Y1=200. Both formats produce identical output: nearest shows four vertical bands
 *  (254, 255, 254), (0, 0, 0), (0, 3, 253), and (183, 188, 255), confirming YA8/YB8 ordering; tent ramps smoothly
 *  across intra-macropixel luma ((125, 126, 125) at u=63, (93, 98, 255) at u=65) and cross-macropixel chroma
 *  ((0, 1, 128) at u=64).
 *
 * @tc PipelineOrder_FogBlendAlpha
 *  Tests pipeline stage ordering relative to COLOR_SPACE_CONVERT:
 *  Top band: fog blends studio white diffuse toward studio black fog color (f=0, 0.5, 1) with CSC=0 and CSC=1,
 *  producing (0, 0, 0), (126, 127, 126), and (254, 255, 254) when CSC=1 (conversion occurs after fog).
 *  Middle band: 50% alpha-blended YCbCr red over an opaque blue (0, 0, 255) backdrop with CSC=0 and CSC=1, producing
 *  purple (127, 1, 127) over blue when CSC=1 (conversion occurs before framebuffer blending).
 *  Bottom band: alpha test > 0x80 with CSC=1 on alpha 0x40, 0x80, 0xC0, discarding the first two and keeping 0xC0
 *  (confirming alpha is preserved unmodified through CSC).
 *
 * @tc FullRangeCrYCb
 *  Draws 8 swatches comparing CRYCB_TO_RGB (mode 1, studio swing) and FULL_RANGE_CRYCB_TO_RGB (mode 2, full-range
 *  BT.601 with unsigned chroma centered at 128). Top row: mode 1 on studio swatches. Middle row: mode 2 on studio
 *  swatches (Blk=(16,16,16), Wht=(235,235,235)). Bottom row: mode 2 on full-range swatches, producing (0,0,0) black,
 *  (255,255,255) white, (128,128,128) gray, and full primaries.
 */
ColorSpaceConvertTests::ColorSpaceConvertTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Color space convert", config) {
  tests_["Diffuse_OffVsOn"] = [this]() { TestDiffuseOffVsOn(); };
  tests_["YUY2_OffVsOn"] = [this]() {
    TestYUVFormatOffVsOn("YUY2_OffVsOn", NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8);
  };
  tests_["UYVY_OffVsOn"] = [this]() {
    TestYUVFormatOffVsOn("UYVY_OffVsOn", NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_YB8CR8YA8CB8);
  };
  tests_["BreakdownCombiner_YUY2"] = [this]() {
    TestBreakdownCombiner("BreakdownCombiner_YUY2", NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8);
  };
  tests_["BreakdownCombiner_UYVY"] = [this]() {
    TestBreakdownCombiner("BreakdownCombiner_UYVY", NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_YB8CR8YA8CB8);
  };
  tests_["Stage1_YUV_WithStage0_RGB"] = [this]() { TestStage1YUVWithStage0RGB(); };
  tests_["YUY2_FilterPreConvert"] = [this]() { TestYUY2FilterPreConvert(); };
  tests_["YUV_MacropixelLuma"] = [this]() { TestYUVMacropixelLuma(); };
  tests_["PipelineOrder_FogBlendAlpha"] = [this]() { TestPipelineOrderFogBlendAlpha(); };
  tests_["FullRangeCrYCb"] = [this]() { TestFullRangeCrYCb(); };
}

void ColorSpaceConvertTests::Initialize() {
  TestSuite::Initialize();

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  ResetState();
}

void ColorSpaceConvertTests::Deinitialize() {
  ResetState();
  host_.SetVertexShaderProgram(nullptr);
  TestSuite::Deinitialize();
}

void ColorSpaceConvertTests::TearDownTest() {
  ResetState();
  TestSuite::TearDownTest();
}

void ColorSpaceConvertTests::ResetState() {
  host_.SetTextureStageEnabled(0, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  SetDefaultTextureFormat();

  host_.ClearInputColorCombiners();
  host_.ClearInputAlphaCombiners();
  host_.ClearOutputColorCombiners();
  host_.ClearOutputAlphaCombiners();
  host_.SetCombinerFactorC0(2, 0);
  host_.SetCombinerFactorC0(3, 0);
  host_.SetCombinerControl(1);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  host_.SetBlend(false);
  host_.SetAlphaReference(0);
  host_.SetAlphaFunc(false);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, false);
  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, NV097_SET_FOG_GEN_MODE_V_PLANAR);
  Pushbuffer::Push(NV097_SET_FOG_MODE, NV097_SET_FOG_MODE_V_LINEAR);
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, 0.0f, 0.0f, 0.0f);
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0xFFFFFFFF);
  Pushbuffer::End();

  SetColorSpaceConvert(0);
}

void ColorSpaceConvertTests::DrawDiffuseQuad(float left, float top, float right, float bottom, uint8_t r, uint8_t g,
                                             uint8_t b, uint8_t a) const {
  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetDiffuse(static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f,
                   static_cast<float>(a) / 255.0f);
  host_.SetVertex(left, top, 0.1f, 1.0f);
  host_.SetVertex(right, top, 0.1f, 1.0f);
  host_.SetVertex(right, bottom, 0.1f, 1.0f);
  host_.SetVertex(left, bottom, 0.1f, 1.0f);
  host_.End();
}

void ColorSpaceConvertTests::DrawTexturedQuad(float left, float top, float right, float bottom, float u0, float v0,
                                              float u1, float v1) const {
  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetDiffuse(1.0f, 1.0f, 1.0f, 1.0f);
  host_.SetTexCoord0(u0, v0);
  host_.SetVertex(left, top, 0.1f, 1.0f);
  host_.SetTexCoord0(u1, v0);
  host_.SetVertex(right, top, 0.1f, 1.0f);
  host_.SetTexCoord0(u1, v1);
  host_.SetVertex(right, bottom, 0.1f, 1.0f);
  host_.SetTexCoord0(u0, v1);
  host_.SetVertex(left, bottom, 0.1f, 1.0f);
  host_.End();
}

void ColorSpaceConvertTests::TestDiffuseOffVsOn() {
  host_.PrepareDraw(kClearColor);

  SetColorSpaceConvert(0);
  for (size_t i = 0; i < kNumSwatches; ++i) {
    const float left = 40.0f + static_cast<float>(i) * 70.0f;
    DrawDiffuseQuad(left, 100.0f, left + 60.0f, 210.0f, kSwatches[i].y, kSwatches[i].cb, kSwatches[i].cr);
  }

  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);
  for (size_t i = 0; i < kNumSwatches; ++i) {
    const float left = 40.0f + static_cast<float>(i) * 70.0f;
    DrawDiffuseQuad(left, 250.0f, left + 60.0f, 360.0f, kSwatches[i].y, kSwatches[i].cb, kSwatches[i].cr);
  }

  pb_printat(0, 0, "Diffuse_OffVsOn");
  for (size_t i = 0; i < kNumSwatches; ++i) {
    pb_printat(1, 2 + static_cast<int>(i) * 7, "%s", kSwatches[i].label);
  }
  pb_printat(2, 2, "CSC=0 (Raw Y,Cb,Cr)");
  pb_printat(8, 2, "CSC=1 (CRYCB_TO_RGB)");
  pb_draw_text_screen();

  FinishDraw("Diffuse_OffVsOn");
}

void ColorSpaceConvertTests::TestYUVFormatOffVsOn(const std::string& name, uint32_t xbox_format) {
  const bool is_yuy2 = (xbox_format == NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8);
  FillYUVStripeTexture(host_.GetTextureMemoryForStage(0), kTexWidth, kTexHeight, is_yuy2, kSwatches, kNumSwatches);

  ConfigureLinearYUVStage(host_.GetTextureStage(0), GetTextureFormatInfo(xbox_format));
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

  host_.PrepareDraw(kClearColor);

  SetColorSpaceConvert(0);
  DrawTexturedQuad(40.0f, 100.0f, 600.0f, 210.0f, 0.0f, 0.0f, static_cast<float>(kTexWidth),
                   static_cast<float>(kTexHeight));

  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);
  DrawTexturedQuad(40.0f, 250.0f, 600.0f, 360.0f, 0.0f, 0.0f, static_cast<float>(kTexWidth),
                   static_cast<float>(kTexHeight));

  pb_printat(0, 0, "%s", name.c_str());
  for (size_t i = 0; i < kNumSwatches; ++i) {
    pb_printat(1, 2 + static_cast<int>(i) * 7, "%s", kSwatches[i].label);
  }
  pb_printat(2, 2, "CSC=0 (Raw Y,Cb,Cr)");
  pb_printat(8, 2, "CSC=1 (CRYCB_TO_RGB)");
  pb_draw_text_screen();

  FinishDraw(name);
}

void ColorSpaceConvertTests::TestBreakdownCombiner(const std::string& name, uint32_t xbox_format) {
  const bool is_yuy2 = (xbox_format == NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8);
  FillYUVStripeTexture(host_.GetTextureMemoryForStage(0), kTexWidth, kTexHeight, is_yuy2, kSwatches, kNumSwatches);

  ConfigureLinearYUVStage(host_.GetTextureStage(0), GetTextureFormatInfo(xbox_format));
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);

  host_.SetCombinerControl(4, false, false);

  // Stage 0: r0 = t0 * v0
  host_.SetInputColorCombiner(0, TestHost::ColorInput(TestHost::SRC_TEX0), TestHost::ColorInput(TestHost::SRC_DIFFUSE));
  host_.SetOutputColorCombiner(0, TestHost::DST_R0);
  host_.SetInputAlphaCombiner(0, TestHost::AlphaInput(TestHost::SRC_TEX0), TestHost::AlphaInput(TestHost::SRC_DIFFUSE));
  host_.SetOutputAlphaCombiner(0, TestHost::DST_R0);

  // Stage 1: r1.rgb = (2*t0 - 1) * v0
  host_.SetInputColorCombiner(1, TestHost::ColorInput(TestHost::SRC_TEX0, TestHost::MAP_EXPAND_NORMAL),
                              TestHost::ColorInput(TestHost::SRC_DIFFUSE));
  host_.SetOutputColorCombiner(1, TestHost::DST_R1);

  // Stage 2: r1.rgb = r1 * 0.5 + 0.5
  host_.SetCombinerFactorC0(2, 0xFF808080);
  host_.SetInputColorCombiner(2, TestHost::ColorInput(TestHost::SRC_R1, TestHost::MAP_SIGNED_IDENTITY),
                              TestHost::ColorInput(TestHost::SRC_C0), TestHost::ColorInput(TestHost::SRC_C0),
                              TestHost::OneInput());
  host_.SetOutputColorCombiner(2, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R1);

  // Stage 3: r0.rgb = (r0.r, r1.g, r1.b)
  host_.SetCombinerFactorC0(3, 0x00FF0000);
  host_.SetInputColorCombiner(3, TestHost::ColorInput(TestHost::SRC_R0), TestHost::ColorInput(TestHost::SRC_C0),
                              TestHost::ColorInput(TestHost::SRC_R1),
                              TestHost::ColorInput(TestHost::SRC_C0, TestHost::MAP_UNSIGNED_INVERT));
  host_.SetOutputColorCombiner(3, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);

  host_.SetFinalCombiner0Just(TestHost::SRC_R0);
  host_.SetFinalCombiner1Just(TestHost::SRC_R0, true);

  host_.PrepareDraw(kClearColor);
  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);

  auto draw_row = [this](float top, float bottom, float cb_scale, float cr_scale) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(1.0f, cb_scale, cr_scale, 1.0f);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(40.0f, top, 0.1f, 1.0f);
    host_.SetTexCoord0(static_cast<float>(kTexWidth), 0.0f);
    host_.SetVertex(600.0f, top, 0.1f, 1.0f);
    host_.SetTexCoord0(static_cast<float>(kTexWidth), static_cast<float>(kTexHeight));
    host_.SetVertex(600.0f, bottom, 0.1f, 1.0f);
    host_.SetTexCoord0(0.0f, static_cast<float>(kTexHeight));
    host_.SetVertex(40.0f, bottom, 0.1f, 1.0f);
    host_.End();
  };

  draw_row(100.0f, 210.0f, 0.8f, 0.647f);
  draw_row(250.0f, 360.0f, 0.0f, 0.0f);

  pb_printat(0, 0, "%s", name.c_str());
  for (size_t i = 0; i < kNumSwatches; ++i) {
    pb_printat(1, 2 + static_cast<int>(i) * 7, "%s", kSwatches[i].label);
  }
  pb_printat(2, 2, "CSC=1 Chroma scale (0.80, 0.65)");
  pb_printat(8, 2, "CSC=1 Desaturate (0.00, 0.00)");
  pb_draw_text_screen();

  FinishDraw(name);
}

void ColorSpaceConvertTests::TestStage1YUVWithStage0RGB() {
  FillSwizzledYCbCrRGBATexture(host_.GetTextureMemoryForStage(0), kTexWidth, kTexHeight, kSwatches, kNumSwatches);
  FillYUVStripeTexture(host_.GetTextureMemoryForStage(1), kTexWidth, kTexHeight, true, kSwatches, kNumSwatches);

  auto& stage0 = host_.GetTextureStage(0);
  stage0.SetEnabled(true);
  stage0.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  stage0.SetImageDimensions(kTexWidth, kTexHeight);
  stage0.SetTextureDimensions(kTexWidth, kTexHeight);
  stage0.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0);
  stage0.SetUWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
  stage0.SetVWrap(TextureStage::WRAP_CLAMP_TO_EDGE);

  ConfigureLinearYUVStage(host_.GetTextureStage(1),
                          GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8));

  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_2D_PROJECTIVE);
  host_.PrepareDraw(kClearColor);

  auto draw_dual_quad = [this](float left, float top, float right, float bottom) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(1.0f, 1.0f, 1.0f, 1.0f);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetTexCoord1(0.0f, 0.0f);
    host_.SetVertex(left, top, 0.1f, 1.0f);
    host_.SetTexCoord0(1.0f, 0.0f);
    host_.SetTexCoord1(static_cast<float>(kTexWidth), 0.0f);
    host_.SetVertex(right, top, 0.1f, 1.0f);
    host_.SetTexCoord0(1.0f, 1.0f);
    host_.SetTexCoord1(static_cast<float>(kTexWidth), static_cast<float>(kTexHeight));
    host_.SetVertex(right, bottom, 0.1f, 1.0f);
    host_.SetTexCoord0(0.0f, 1.0f);
    host_.SetTexCoord1(0.0f, static_cast<float>(kTexHeight));
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();
  };

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX1);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX1, true);
  SetColorSpaceConvert(0);
  draw_dual_quad(40.0f, 100.0f, 296.0f, 210.0f);
  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);
  draw_dual_quad(340.0f, 100.0f, 596.0f, 210.0f);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  SetColorSpaceConvert(0);
  draw_dual_quad(40.0f, 250.0f, 296.0f, 360.0f);
  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);
  draw_dual_quad(340.0f, 250.0f, 596.0f, 360.0f);

  pb_printat(0, 0, "Stage1_YUV_WithStage0_RGB");
  pb_printat(2, 2, "Stage1 YUY2 CSC=0");
  pb_printat(2, 32, "Stage1 YUY2 CSC=1");
  pb_printat(8, 2, "Stage0 A8R8G8B8 CSC=0");
  pb_printat(8, 32, "Stage0 A8R8G8B8 CSC=1");
  pb_draw_text_screen();

  FinishDraw("Stage1_YUV_WithStage0_RGB");
}

void ColorSpaceConvertTests::TestYUY2FilterPreConvert() {
  static constexpr YCbCrSwatch kStepSwatches[] = {
      {"L", 255, 128, 255},
      {"R", 16, 128, 128},
  };
  FillYUVStripeTexture(host_.GetTextureMemoryForStage(0), kTexWidth, kTexHeight, true, kStepSwatches, 2);

  ConfigureLinearYUVStage(host_.GetTextureStage(0),
                          GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8),
                          TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

  host_.PrepareDraw(kClearColor);

  SetColorSpaceConvert(0);
  DrawTexturedQuad(40.0f, 100.0f, 600.0f, 210.0f, 62.0f, 16.0f, 66.0f, 48.0f);

  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);
  DrawTexturedQuad(40.0f, 250.0f, 600.0f, 360.0f, 62.0f, 16.0f, 66.0f, 48.0f);

  pb_printat(0, 0, "YUY2_FilterPreConvert");
  pb_printat(2, 2, "CSC=0 (YCbCr linear interp)");
  pb_printat(8, 2, "CSC=1 (Pre-convert filter -> R=241 mid)");
  pb_draw_text_screen();

  FinishDraw("YUY2_FilterPreConvert");
}

void ColorSpaceConvertTests::TestYUVMacropixelLuma() {
  static constexpr YUVMacropixel kLeftPair{235, 16, 128, 128};
  static constexpr YUVMacropixel kRightPair{41, 200, 240, 110};
  FillYUVMacropixelTexture(host_.GetTextureMemoryForStage(0), kTexWidth, kTexHeight, true, kLeftPair, kRightPair);
  FillYUVMacropixelTexture(host_.GetTextureMemoryForStage(1), kTexWidth, kTexHeight, false, kLeftPair, kRightPair);

  ConfigureLinearYUVStage(host_.GetTextureStage(0),
                          GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8),
                          TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0);
  ConfigureLinearYUVStage(host_.GetTextureStage(1),
                          GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_YB8CR8YA8CB8),
                          TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0);

  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_2D_PROJECTIVE);
  host_.PrepareDraw(kClearColor);
  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);

  auto draw_zoom_quad = [this](float left, float top, float right, float bottom) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(1.0f, 1.0f, 1.0f, 1.0f);
    host_.SetTexCoord0(62.0f, 16.0f);
    host_.SetTexCoord1(62.0f, 16.0f);
    host_.SetVertex(left, top, 0.1f, 1.0f);
    host_.SetTexCoord0(66.0f, 16.0f);
    host_.SetTexCoord1(66.0f, 16.0f);
    host_.SetVertex(right, top, 0.1f, 1.0f);
    host_.SetTexCoord0(66.0f, 48.0f);
    host_.SetTexCoord1(66.0f, 48.0f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);
    host_.SetTexCoord0(62.0f, 48.0f);
    host_.SetTexCoord1(62.0f, 48.0f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();
  };

  // Nearest-filtered YUY2 (top-left) and UYVY (bottom-left)
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  draw_zoom_quad(40.0f, 100.0f, 296.0f, 210.0f);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX1);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX1, true);
  draw_zoom_quad(40.0f, 250.0f, 296.0f, 360.0f);

  // Switch both stages to tent filtering for top-right (YUY2) and bottom-right (UYVY)
  host_.GetTextureStage(0).SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_TENT_LOD0,
                                     TextureStage::MAG_TENT_LOD0);
  host_.GetTextureStage(1).SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_TENT_LOD0,
                                     TextureStage::MAG_TENT_LOD0);
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  draw_zoom_quad(340.0f, 100.0f, 596.0f, 210.0f);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX1);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX1, true);
  draw_zoom_quad(340.0f, 250.0f, 596.0f, 360.0f);

  pb_printat(0, 0, "YUV_MacropixelLuma");
  pb_printat(2, 2, "YUY2 Nearest (Y0!=Y1)");
  pb_printat(2, 32, "YUY2 Tent (Y0!=Y1)");
  pb_printat(8, 2, "UYVY Nearest (Y0!=Y1)");
  pb_printat(8, 32, "UYVY Tent (Y0!=Y1)");
  pb_draw_text_screen();

  FinishDraw("YUV_MacropixelLuma");
}

void ColorSpaceConvertTests::TestPipelineOrderFogBlendAlpha() {
  host_.PrepareDraw(kClearColor);

  // Band 1: Fog ordering
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, true);
  Pushbuffer::Push(NV097_SET_FOG_MODE, NV097_SET_FOG_MODE_V_LINEAR);
  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, NV097_SET_FOG_GEN_MODE_V_FOG_X);
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, 1.0f, 1.0f, 0.0f);
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0xFF808010);  // ABGR: (Y=16, Cb=128, Cr=128, A=255)
  Pushbuffer::End();

  host_.SetFinalCombiner0(TestHost::SRC_FOG, true, false, TestHost::SRC_DIFFUSE, false, false, TestHost::SRC_FOG, false,
                          false);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  auto draw_fog_quad = [this](float left, float top, float right, float bottom, float fog_coord) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(235.0f / 255.0f, 128.0f / 255.0f, 128.0f / 255.0f, 1.0f);
    host_.SetFogCoord(fog_coord);
    host_.SetVertex(left, top, 0.1f, 1.0f);
    host_.SetVertex(right, top, 0.1f, 1.0f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();
  };

  constexpr float kFogCoords[] = {0.0f, 0.5f, 1.0f};
  SetColorSpaceConvert(0);
  for (size_t i = 0; i < 3; ++i) {
    const float left = 40.0f + static_cast<float>(i) * 85.0f;
    draw_fog_quad(left, 75.0f, left + 75.0f, 145.0f, kFogCoords[i]);
  }
  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);
  for (size_t i = 0; i < 3; ++i) {
    const float left = 340.0f + static_cast<float>(i) * 85.0f;
    draw_fog_quad(left, 75.0f, left + 75.0f, 145.0f, kFogCoords[i]);
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, false);
  Pushbuffer::End();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);

  // Band 2: Framebuffer alpha blending ordering
  SetColorSpaceConvert(0);
  host_.SetBlend(false);
  DrawDiffuseQuad(40.0f, 200.0f, 285.0f, 270.0f, 0, 0, 255, 255);
  DrawDiffuseQuad(340.0f, 200.0f, 585.0f, 270.0f, 0, 0, 255, 255);

  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
                 NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_SRC_ALPHA);
  DrawDiffuseQuad(60.0f, 210.0f, 265.0f, 260.0f, 81, 90, 240, 128);
  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);
  DrawDiffuseQuad(360.0f, 210.0f, 565.0f, 260.0f, 81, 90, 240, 128);
  host_.SetBlend(false);

  // Band 3: Alpha preservation through alpha test
  host_.SetAlphaReference(0x80);
  host_.SetAlphaFunc(true, NV097_SET_ALPHA_FUNC_V_GREATER);
  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);
  constexpr uint8_t kAlphas[] = {0x40, 0x80, 0xC0};
  for (size_t i = 0; i < 3; ++i) {
    const float left = 40.0f + static_cast<float>(i) * 180.0f;
    DrawDiffuseQuad(left, 325.0f, left + 140.0f, 390.0f, 235, 128, 128, kAlphas[i]);
  }
  host_.SetAlphaFunc(false);

  pb_printat(0, 0, "PipelineOrder_FogBlendAlpha");
  pb_printat(1, 2, "Fog CSC=0 (f=0,0.5,1)");
  pb_printat(1, 32, "Fog CSC=1 (f=0,0.5,1)");
  pb_printat(6, 2, "Blend CSC=0 (50%% over blue)");
  pb_printat(6, 32, "Blend CSC=1 (50%% over blue)");
  pb_printat(11, 2, "AlphaTest >0x80 CSC=1 (a=0x40, 0x80, 0xC0)");
  pb_printat(15, 2, "a=0x40");
  pb_printat(15, 20, "a=0x80");
  pb_printat(15, 38, "a=0xC0");
  pb_draw_text_screen();

  FinishDraw("PipelineOrder_FogBlendAlpha");
}

void ColorSpaceConvertTests::TestFullRangeCrYCb() {
  static constexpr YCbCrSwatch kFullRangeSwatches[] = {
      {"Blk", 0, 128, 128}, {"Wht", 255, 128, 128}, {"Gry", 128, 128, 128}, {"Red", 76, 85, 255},
      {"Grn", 150, 44, 21}, {"Blu", 29, 255, 107},  {"Y0", 0, 128, 128},    {"YFF", 255, 0, 255},
  };
  static_assert(sizeof(kFullRangeSwatches) / sizeof(kFullRangeSwatches[0]) == kNumSwatches,
                "kFullRangeSwatches count must match kNumSwatches");

  host_.PrepareDraw(kClearColor);

  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB);
  for (size_t i = 0; i < kNumSwatches; ++i) {
    const float left = 40.0f + static_cast<float>(i) * 70.0f;
    DrawDiffuseQuad(left, 98.0f, left + 60.0f, 168.0f, kSwatches[i].y, kSwatches[i].cb, kSwatches[i].cr);
  }

  SetColorSpaceConvert(NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_FULL_RANGE_CRYCB_TO_RGB);
  for (size_t i = 0; i < kNumSwatches; ++i) {
    const float left = 40.0f + static_cast<float>(i) * 70.0f;
    DrawDiffuseQuad(left, 198.0f, left + 60.0f, 268.0f, kSwatches[i].y, kSwatches[i].cb, kSwatches[i].cr);
  }

  for (size_t i = 0; i < kNumSwatches; ++i) {
    const float left = 40.0f + static_cast<float>(i) * 70.0f;
    DrawDiffuseQuad(left, 298.0f, left + 60.0f, 368.0f, kFullRangeSwatches[i].y, kFullRangeSwatches[i].cb,
                    kFullRangeSwatches[i].cr);
  }

  pb_printat(0, 0, "FullRangeCrYCb");
  for (size_t i = 0; i < kNumSwatches; ++i) {
    pb_printat(1, 2 + static_cast<int>(i) * 7, "%s", kSwatches[i].label);
  }
  pb_printat(2, 2, "Mode 1 (CRYCB_TO_RGB) studio swatches");
  pb_printat(6, 2, "Mode 2 (FULL_RANGE_CRYCB) studio swatches");
  pb_printat(10, 2, "Mode 2 (FULL_RANGE_CRYCB) full-range swatches");
  pb_draw_text_screen();

  FinishDraw("FullRangeCrYCb");
}
