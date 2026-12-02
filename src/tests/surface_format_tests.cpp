#include "surface_format_tests.h"

#include <shaders/passthrough_vertex_shader.h>
#include <texture_generator.h>

#define SET_MASK(mask, val) (((val) << (__builtin_ffs(mask) - 1)) & (mask))

// From pbkit.c, DMA_A is set to channel 3 by default
// NV097_SET_CONTEXT_DMA_A == NV20_TCL_PRIMITIVE_3D_SET_OBJECT1
static constexpr uint32_t kDefaultDMAChannelA = 3;

// From pbkit.c, DMA_COLOR is set to channel 9 by default
static constexpr uint32_t kDefaultDMAColorChannel = 9;

static constexpr uint32_t kTextureSize = 128;
static constexpr uint32_t kTestTextureFormat = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8;

static constexpr uint32_t kCheckerboardA = 0xFF202020;
static constexpr uint32_t kCheckerboardB = 0xFF000000;

struct NamedSurfaceFormat {
  const char *name;
  TestHost::SurfaceColorFormat format;
};

static constexpr NamedSurfaceFormat kSurfaceFormats[]{
    {"Fmt_X1R5G5B5_Z1R5G5B5", TestHost::SCF_X1R5G5B5_Z1R5G5B5},
    {"Fmt_X1R5G5B5_O1R5G5B5", TestHost::SCF_X1R5G5B5_O1R5G5B5},
    {"Fmt_R5G6B5", TestHost::SCF_R5G6B5},
    {"Fmt_X8R8G8B8_Z8R8G8B8", TestHost::SCF_X8R8G8B8_Z8R8G8B8},
    {"Fmt_X8R8G8B8_O8R8G8B8", TestHost::SCF_X8R8G8B8_O8R8G8B8},
    {"Fmt_X1A7R8G8B8_Z1A7R8G8B8", TestHost::SCF_X1A7R8G8B8_Z1A7R8G8B8},
    {"Fmt_X1A7R8G8B8_O1A7R8G8B8", TestHost::SCF_X1A7R8G8B8_O1A7R8G8B8},
    {"Fmt_A8R8G8B8", TestHost::SCF_A8R8G8B8},
    {"Fmt_B8", TestHost::SCF_B8},
    {"Fmt_G8B8", TestHost::SCF_G8B8},
};

// Layout of the Dither_* pages: 8 ramp rows per section, each of the 128 values per row filling a 4x8 block.
static constexpr uint32_t kDitherLeft = 64;
static constexpr uint32_t kDitherBlockWidth = 4;
static constexpr uint32_t kDitherRowHeight = 8;
static constexpr uint32_t kDitherBlocksPerRow = 128;
static constexpr uint32_t kDitherSectionHeight = 8 * kDitherRowHeight;
static constexpr uint32_t kDitherOpaqueTop = 100;
static constexpr uint32_t kDitherBlendedTop = 225;

struct NamedDitherTest {
  const char *name;
  TestHost::SurfaceColorFormat format;
  bool dither;
};

static constexpr NamedDitherTest kDitherTests[]{
    {"Dither_R5G6B5_Off", TestHost::SCF_R5G6B5, false},
    {"Dither_R5G6B5_On", TestHost::SCF_R5G6B5, true},
    {"Dither_X1R5G5B5_Off", TestHost::SCF_X1R5G5B5_O1R5G5B5, false},
    {"Dither_X1R5G5B5_On", TestHost::SCF_X1R5G5B5_O1R5G5B5, true},
};

// Layout of the DstExpand_* pages: one row of cells per blend configuration, one column per destination word.
static constexpr uint32_t kDstExpandFirstTextRow = 2;
static constexpr uint32_t kDstExpandCellLeft = 200;
static constexpr uint32_t kDstExpandCellPitch = 80;
static constexpr uint32_t kDstExpandCellWidth = 64;
static constexpr uint32_t kDstExpandCellHeight = 16;
static constexpr uint32_t kDstExpandNumColumns = 5;

// Destination grey levels 15, 16, 7, 1 and 31 (5-bit fields; the R5G6B5 green field is twice the value).
static constexpr uint16_t kDstExpandR5G6B5Words[kDstExpandNumColumns] = {0x7BEF, 0x8410, 0x39E7, 0x0841, 0xFFFF};
static constexpr uint16_t kDstExpandX1R5G5B5Words[kDstExpandNumColumns] = {0xBDEF, 0xC210, 0x9CE7, 0x8421, 0xFFFF};

struct DstExpandRow {
  const char *label;
  uint32_t sfactor;
  uint32_t dfactor;
  //! Source grey level (0-255) of the blended quad.
  uint32_t source;
};

static constexpr DstExpandRow kDstExpandRows[] = {
    {"ZERO,ONE s=00", NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE, 0x00},
    {"ONE,ONE s=00", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE, 0x00},
    {"ONE,ONE s=01", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE, 0x01},
    {"ONE,ONE s=02", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE, 0x02},
    {"ONE,ONE s=03", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE, 0x03},
    {"ONE,ONE s=04", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE, 0x04},
    {"ONE,ONE s=05", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE, 0x05},
    {"ONE,ONE s=06", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE, 0x06},
    {"ONE,ONE s=07", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE, 0x07},
    {"DSTC,ZERO s=FF", NV097_SET_BLEND_FUNC_SFACTOR_V_DST_COLOR, NV097_SET_BLEND_FUNC_DFACTOR_V_ZERO, 0xFF},
    {"DSTC,ZERO s=80", NV097_SET_BLEND_FUNC_SFACTOR_V_DST_COLOR, NV097_SET_BLEND_FUNC_DFACTOR_V_ZERO, 0x80},
};

static void DisableDepthAndStencil() {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::End();
}

//! Draws a screen space rectangle with a constant diffuse color (ABGR) through the passthrough vertex shader.
static void DrawSolidRect(TestHost &host, uint32_t abgr, float left, float top, float right, float bottom) {
  host.Begin(TestHost::PRIMITIVE_QUADS);
  host.SetDiffuse(abgr);
  host.SetVertex(left, top, 0.1f, 1.f);
  host.SetVertex(right, top, 0.1f, 1.f);
  host.SetVertex(right, bottom, 0.1f, 1.f);
  host.SetVertex(left, bottom, 0.1f, 1.f);
  host.End();
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc Fmt_A8R8G8B8
 *   Tests the A8R8G8B8 surface format.
 *   Quads appear the same as if they were rendered directly into the framebuffer.
 *
 * @tc Fmt_B8
 *   Tests the B8 surface format.
 *   Quads appear as alpha+luma ramps and are distorted and repeated due to the difference in bytes per pixel.
 *
 * @tc Fmt_G8B8
 *   Tests the G8B8 surface format.
 *   Quads set the red channel equal to the blue channel and alpha equal to the green channel. Quads are once again
 *   repeated due to the difference in bytes per pixel.
 *
 * @tc Fmt_R5G6B5
 *   Tests the R5G6B5 surface format.
 *
 * @tc Fmt_X1A7R8G8B8_O1A7R8G8B8
 *   Tests the X1A7R8G8B8_O1A7R8G8B8 surface format.
 *   Quads appear similar to A8R8G8B8, but the high bit of the alpha is set to 1, causing all quads to be less
 *   translucent.
 *
 * @tc Fmt_X1A7R8G8B8_Z1A7R8G8B8
 *   Tests the X1A7R8G8B8_Z1A7R8G8B8 surface format.
 *   Quads appear similar to A8R8G8B8, but the high bit of the alpha is set to 0, causing all quads to be translucent.
 *
 * @tc Fmt_X1R5G5B5_O1R5G5B5
 *   Tests the X1R5G5B5_O1R5G5B5 surface format.
 *
 * @tc Fmt_X1R5G5B5_Z1R5G5B5
 *   Tests the X1R5G5B5_Z1R5G5B5 surface format.
 *
 * @tc Fmt_X8R8G8B8_O8R8G8B8
 *   Tests the X8R8G8B8_O8R8G8B8 surface format.
 *   Quads appear similar to A8R8G8B8, but the alpha is set to fully opaque.
 *
 * @tc Fmt_X8R8G8B8_Z8R8G8B8
 *   Tests the X8R8G8B8_Z8R8G8B8 surface format.
 *   Quads appear similar to A8R8G8B8, but the alpha is set to fully transparent (no quads should appear in the top
 *   half of the image).
 *
 * @tc Dither_R5G6B5_Off
 *   Control for Dither_R5G6B5_On with NV097_SET_DITHER_ENABLE off. Eight rows of ramps (red, green, blue and grey,
 *   values 0-127 and 128-255) are rendered into an R5G6B5 surface, opaque in the upper section and blended
 *   (SRC_ALPHA, ONE_MINUS_SRC_ALPHA with alpha 0x80 over a zeroed surface) in the lower one. Each value fills a 4x8
 *   pixel block. The stored words are then decoded by the CPU into the framebuffer 1:1 with each 5-bit field written as
 *   value << 3 and each 6-bit field as value << 2, so the stored value is the output byte divided by 8 (green: by 4).
 *
 * @tc Dither_R5G6B5_On
 *   As Dither_R5G6B5_Off with NV097_SET_DITHER_ENABLE on. Tests whether and how the hardware dithers 16-bit writes.
 *   Uniform blocks mean no dithering. Variation by one step within a block shows the dither pattern; its period in x
 *   and y gives the matrix size, and comparing the opaque and blended sections shows whether blended results are
 *   dithered as well.
 *
 * @tc Dither_X1R5G5B5_Off
 *   As Dither_R5G6B5_Off on an X1R5G5B5_O1R5G5B5 surface.
 *
 * @tc Dither_X1R5G5B5_On
 *   As Dither_R5G6B5_On on an X1R5G5B5_O1R5G5B5 surface.
 *
 * @tc DstExpand_R5G6B5
 *   Tests how a stored 5- or 6-bit destination value is expanded to the blender's precision. Each column of cells is
 *   pre-filled by the CPU with the 16-bit word printed above it (grey levels 15, 16, 7, 1 and 31), then quads with the
 *   labelled blend factors and source grey level are blended over them; the stored words are decoded as in the Dither
 *   pages. In the ONE,ONE rows, the first source level that increments a stored value v identifies the expansion of
 *   v: with bit replication (v << 3 | v >> 2) it is 8 - (v >> 2), with zero low bits (v << 3) it is 8 (assuming the
 *   store truncates). ZERO,ONE shows the round trip of the destination alone and the DST_COLOR rows show the
 *   destination used as a factor.
 *
 * @tc DstExpand_X1R5G5B5
 *   As DstExpand_R5G6B5 on an X1R5G5B5_O1R5G5B5 surface.
 *
 */
SurfaceFormatTests::SurfaceFormatTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Surface format", config) {
  for (auto &format : kSurfaceFormats) {
    std::string name = format.name;
    tests_[name] = [this, name, &format]() { Test(name, format.format); };
  }

  for (auto &test : kDitherTests) {
    std::string name = test.name;
    tests_[name] = [this, name, &test]() { TestDither(name, test.format, test.dither); };
  }

  tests_["DstExpand_R5G6B5"] = [this]() { TestDestinationExpansion("DstExpand_R5G6B5", TestHost::SCF_R5G6B5); };
  tests_["DstExpand_X1R5G5B5"] = [this]() {
    TestDestinationExpansion("DstExpand_X1R5G5B5", TestHost::SCF_X1R5G5B5_O1R5G5B5);
  };
}

void SurfaceFormatTests::Initialize() {
  TestSuite::Initialize();

  // Place the test pattern into tex3.
  auto texture_memory = host_.GetTextureMemoryForStage(3);
  GenerateRGBRadialATestPattern(texture_memory, kTextureSize, kTextureSize);
}

static void DrawQuads(TestHost &host) {
  host.SetTextureStageEnabled(3, true);
  host.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_NONE, TestHost::STAGE_NONE,
                             TestHost::STAGE_2D_PROJECTIVE);
  auto &texture_stage = host.GetTextureStage(3);
  texture_stage.SetFormat(GetTextureFormatInfo(kTestTextureFormat));
  texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
  host.SetupTextureStages();

  static constexpr float kTop = 96.f;
  static constexpr float kSpacing = 16.f;
  const auto left = (host.GetFramebufferWidthF() - (kTextureSize * 2.f + kSpacing)) * 0.5f;

  auto draw_quad = [&host](float left, float top) {
    host.Begin(TestHost::PRIMITIVE_QUADS);

    host.SetTexCoord3(0.f, 0.f);
    host.SetVertex(left, top, 10.f);

    host.SetTexCoord3(kTextureSize, 0.f);
    host.SetVertex(left + kTextureSize, top, 10.f);

    host.SetTexCoord3(kTextureSize, kTextureSize);
    host.SetVertex(left + kTextureSize, top + kTextureSize, 10.f);

    host.SetTexCoord3(0.f, kTextureSize);
    host.SetVertex(left, top + kTextureSize, 10.f);

    host.End();
  };

  host.SetFinalCombiner0Just(TestHost::SRC_TEX3);
  host.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  draw_quad(left, kTop);

  host.SetFinalCombiner1Just(TestHost::SRC_TEX3, true);
  draw_quad(left + kSpacing + kTextureSize, kTop);

  host.SetTextureStageEnabled(3, false);
  host.SetShaderStageProgram(TestHost::STAGE_NONE);
}

void SurfaceFormatTests::Test(const std::string &name, TestHost::SurfaceColorFormat color_format) {
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  host_.PrepareDraw(0xFF111111);

  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;
  GenerateRGBACheckerboard(pb_back_buffer(), 0, 0, host_.GetFramebufferWidth(), host_.GetFramebufferHeight(),
                           kFramebufferPitch, kCheckerboardA, kCheckerboardB);

  // TODO: Verify that this is true for HW and not just a pbkit limitation.
  // Certain color formats are not allowed as framebuffers, so the test image is first rendered to a non-fb surface.
  RenderToTextureStart(color_format);
  DrawQuads(host_);
  RenderToTextureEnd();

  // Render the top half of the resulting surface to the framebuffer as RGBA8 data, then a second time below with alpha
  // forced to opaque.
  {
    host_.SetTextureFormat(GetTextureFormatInfo(kTestTextureFormat));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetImageDimensions(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetupTextureStages();

    const auto framebuffer_half_height = host_.GetFramebufferHeightF() * 0.5f;

    auto render_result = [this, framebuffer_half_height](float top) {
      const auto framebuffer_width = host_.GetFramebufferWidthF();

      host_.Begin(TestHost::PRIMITIVE_QUADS);

      host_.SetTexCoord0(0.f, 0.f);
      host_.SetVertex(0.f, top, 10.f);

      host_.SetTexCoord0(framebuffer_width, 0.f);
      host_.SetVertex(framebuffer_width, top, 10.f);

      host_.SetTexCoord0(framebuffer_width, framebuffer_half_height);
      host_.SetVertex(framebuffer_width, top + framebuffer_half_height, 10.f);

      host_.SetTexCoord0(0.f, framebuffer_half_height);
      host_.SetVertex(0.f, top + framebuffer_half_height, 10.f);

      host_.End();
    };

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
    render_result(0.f);

    host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
    render_result(framebuffer_half_height);

    host_.SetTextureStageEnabled(0, false);
    host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  }

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  pb_print("%s", name.c_str());
  pb_printat(8, 0, "With alpha");
  pb_printat(12, 0, "Opaque");
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceFormatTests::RenderToTextureStart(TestHost::SurfaceColorFormat color_format) const {
  const auto kTextureMemory = reinterpret_cast<uint32_t>(host_.GetTextureMemoryForStage(0));
  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;

  // Forcibly clear all texture memory so that formats that do not use it all won't leave garbage.
  memset(host_.GetTextureMemoryForStage(0), 0, host_.GetFramebufferWidth() * host_.GetFramebufferHeight() * 4);

  const uint32_t texture_pitch = TestHost::GetSurfaceColorPitch(color_format, host_.GetFramebufferWidth());

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAChannelA);
  Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, texture_pitch) |
                                                SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
  Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, VRAM_ADDR(kTextureMemory));
  Pushbuffer::End();

  // Failing to disable alpha blending on B8 and G8B8 will trigger a hardware exception.
  host_.SetBlend(TestHost::SurfaceSupportsAlpha(color_format));

  host_.SetSurfaceFormat(color_format, TestHost::SZF_Z16, host_.GetFramebufferWidth(), host_.GetFramebufferHeight(),
                         false);
  host_.CommitSurfaceFormat();
}

void SurfaceFormatTests::RenderToTextureEnd() const {
  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAColorChannel);
  Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, 0);
  Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kFramebufferPitch) |
                                                SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
  Pushbuffer::End();

  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight(), false);
  host_.CommitSurfaceFormat();

  host_.SetBlend(true);
}

void SurfaceFormatTests::CopyRaw16BitSurfaceToFramebuffer(TestHost::SurfaceColorFormat color_format, uint32_t left,
                                                          uint32_t top, uint32_t right, uint32_t bottom) const {
  const uint32_t surface_pitch = TestHost::GetSurfaceColorPitch(color_format, host_.GetFramebufferWidth());
  const uint32_t framebuffer_pitch = host_.GetFramebufferWidth() * 4;
  const auto *surface = host_.GetTextureMemoryForStage(0);
  auto *framebuffer = reinterpret_cast<uint8_t *>(pb_back_buffer());

  for (uint32_t y = top; y < bottom; ++y) {
    auto src = reinterpret_cast<const uint16_t *>(surface + y * surface_pitch);
    auto dst = reinterpret_cast<uint32_t *>(framebuffer + y * framebuffer_pitch);
    for (uint32_t x = left; x < right; ++x) {
      const uint32_t word = src[x];
      uint32_t r, g, b;
      if (color_format == TestHost::SCF_R5G6B5) {
        r = ((word >> 11) & 0x1F) << 3;
        g = ((word >> 5) & 0x3F) << 2;
        b = (word & 0x1F) << 3;
      } else {
        r = ((word >> 10) & 0x1F) << 3;
        g = ((word >> 5) & 0x1F) << 3;
        b = (word & 0x1F) << 3;
      }
      dst[x] = 0xFF000000 | (r << 16) | (g << 8) | b;
    }
  }
}

void SurfaceFormatTests::TestDither(const std::string &name, TestHost::SurfaceColorFormat color_format, bool dither) {
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.PrepareDraw(0xFF000000);
  DisableDepthAndStencil();

  RenderToTextureStart(color_format);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DITHER_ENABLE, dither);
  Pushbuffer::End();

  // Each entry is the ABGR mask selecting the channels that carry the ramp value.
  static constexpr uint32_t kChannelMasks[] = {0x000000FF, 0x0000FF00, 0x00FF0000, 0x00FFFFFF};

  auto draw_ramps = [this](uint32_t section_top, uint32_t alpha) {
    uint32_t row = 0;
    for (auto mask : kChannelMasks) {
      for (uint32_t half = 0; half < 2; ++half, ++row) {
        const float top = static_cast<float>(section_top + row * kDitherRowHeight);
        for (uint32_t i = 0; i < kDitherBlocksPerRow; ++i) {
          const uint32_t value = half * kDitherBlocksPerRow + i;
          const uint32_t abgr = (alpha << 24) | ((value | (value << 8) | (value << 16)) & mask);
          const float left = static_cast<float>(kDitherLeft + i * kDitherBlockWidth);
          DrawSolidRect(host_, abgr, left, top, left + kDitherBlockWidth, top + kDitherRowHeight);
        }
      }
    }
  };

  host_.SetBlend(false);
  draw_ramps(kDitherOpaqueTop, 0xFF);

  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
                 NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_SRC_ALPHA);
  draw_ramps(kDitherBlendedTop, 0x80);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DITHER_ENABLE, false);
  Pushbuffer::End();

  RenderToTextureEnd();
  host_.WaitForGPU();
  host_.PBKitBusyWait();

  const uint32_t right = kDitherLeft + kDitherBlocksPerRow * kDitherBlockWidth;
  CopyRaw16BitSurfaceToFramebuffer(color_format, kDitherLeft, kDitherOpaqueTop, right,
                                   kDitherOpaqueTop + kDitherSectionHeight);
  CopyRaw16BitSurfaceToFramebuffer(color_format, kDitherLeft, kDitherBlendedTop, right,
                                   kDitherBlendedTop + kDitherSectionHeight);

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Stored words decoded 1:1, 5 bit = v<<3, 6 bit = v<<2");
  pb_printat(2, 0, "Opaque, blend off");
  pb_printat(7, 0, "Blended SRC_ALPHA a=0x80 over 0");
  pb_printat(12, 0, "Rows: R 0-127, R 128-255, G.., B.., grey..");
  pb_printat(13, 0, "Each value fills a 4x8 block");
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceFormatTests::TestDestinationExpansion(const std::string &name, TestHost::SurfaceColorFormat color_format) {
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.PrepareDraw(0xFF000000);
  DisableDepthAndStencil();

  const uint16_t *dst_words = color_format == TestHost::SCF_R5G6B5 ? kDstExpandR5G6B5Words : kDstExpandX1R5G5B5Words;
  static constexpr uint32_t kNumRows = sizeof(kDstExpandRows) / sizeof(kDstExpandRows[0]);

  auto cell_top = [](uint32_t row) { return 25 + 25 * (kDstExpandFirstTextRow + row); };
  auto cell_left = [](uint32_t column) { return kDstExpandCellLeft + column * kDstExpandCellPitch; };

  RenderToTextureStart(color_format);
  host_.PBKitBusyWait();

  // Fill each cell with its destination word.
  {
    const uint32_t surface_pitch = TestHost::GetSurfaceColorPitch(color_format, host_.GetFramebufferWidth());
    auto *surface = host_.GetTextureMemoryForStage(0);
    for (uint32_t row = 0; row < kNumRows; ++row) {
      for (uint32_t column = 0; column < kDstExpandNumColumns; ++column) {
        for (uint32_t y = cell_top(row); y < cell_top(row) + kDstExpandCellHeight; ++y) {
          auto line = reinterpret_cast<uint16_t *>(surface + y * surface_pitch);
          for (uint32_t x = cell_left(column); x < cell_left(column) + kDstExpandCellWidth; ++x) {
            line[x] = dst_words[column];
          }
        }
      }
    }
  }

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  for (uint32_t row = 0; row < kNumRows; ++row) {
    const auto &config = kDstExpandRows[row];
    host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, config.sfactor, config.dfactor);
    const uint32_t s = config.source;
    const uint32_t abgr = 0xFF000000 | s | (s << 8) | (s << 16);
    for (uint32_t column = 0; column < kDstExpandNumColumns; ++column) {
      const auto left = static_cast<float>(cell_left(column));
      const auto top = static_cast<float>(cell_top(row));
      DrawSolidRect(host_, abgr, left, top, left + kDstExpandCellWidth, top + kDstExpandCellHeight);
    }
  }

  RenderToTextureEnd();
  host_.WaitForGPU();
  host_.PBKitBusyWait();

  CopyRaw16BitSurfaceToFramebuffer(color_format, kDstExpandCellLeft, cell_top(0),
                                   cell_left(kDstExpandNumColumns - 1) + kDstExpandCellWidth,
                                   cell_top(kNumRows - 1) + kDstExpandCellHeight);

  pb_printat(0, 0, "%s", name.c_str());
  for (uint32_t column = 0; column < kDstExpandNumColumns; ++column) {
    pb_printat(1, 18 + column * 8, "%04X", dst_words[column]);
  }
  for (uint32_t row = 0; row < kNumRows; ++row) {
    pb_printat(kDstExpandFirstTextRow + row, 0, "%s", kDstExpandRows[row].label);
  }
  pb_printat(14, 0, "Stored words decoded 1:1, 5 bit = v<<3, 6 bit = v<<2");
  pb_draw_text_screen();

  FinishDraw(name);
}
