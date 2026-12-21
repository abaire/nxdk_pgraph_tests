#include "surface_pitch_tests.h"

#include "shaders/passthrough_vertex_shader.h"
#include "texture_generator.h"

#define SET_MASK(mask, val) (((val) << (__builtin_ffs(mask) - 1)) & (mask))

// From pbkit.c, DMA_A is set to channel 3 by default
// NV097_SET_CONTEXT_DMA_A == NV20_TCL_PRIMITIVE_3D_SET_OBJECT1
static constexpr uint32_t kDefaultDMAChannelA = 3;

// From pbkit.c, DMA_COLOR is set to channel 9 by default
static constexpr uint32_t kDefaultDMAColorChannel = 9;

// NV097_SET_CONTEXT_DMA_ZETA is set to channel 10 by default.
static constexpr uint32_t kDefaultDMAZetaChannel = 10;

static constexpr uint32_t kTextureSize = 128;
static constexpr uint32_t kTexturePitch = kTextureSize * 4;
static constexpr uint32_t kSmallTextureSize = kTextureSize / 2;
static constexpr uint32_t kSmallTexturePitch = kSmallTextureSize * 4;

static constexpr const char kSwizzlePitchTest[] = "Swizzle";
static constexpr const char kSwizzledColorZetaTest[] = "SwizzledColorZeta";
static constexpr const char kSwizzledColorZetaOffset0Test[] = "SwizzledColorZetaOffset0";

SurfacePitchTests::SurfacePitchTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Surface pitch", config) {
  tests_[kSwizzlePitchTest] = [this]() { TestSwizzle(); };
  tests_[kSwizzledColorZetaTest] = [this]() { TestSwizzledColorZeta(kSwizzledColorZetaTest, false); };
  tests_[kSwizzledColorZetaOffset0Test] = [this]() { TestSwizzledColorZeta(kSwizzledColorZetaOffset0Test, true); };
}

void SurfacePitchTests::Initialize() {
  TestSuite::Initialize();
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  pb_create_dma_ctx(kNextContextChannel, DMA_CLASS_3D, 0, MAXRAM, &zeta_dma_ctx_);
  pb_bind_channel(&zeta_dma_ctx_);
}

void SurfacePitchTests::TestSwizzle() {
  host_.PrepareDraw(0xFC212111);

  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;
  const auto kTextureMemory = reinterpret_cast<uint32_t>(host_.GetTextureMemory());
  const uint32_t kTextureTargets[] = {
      kTextureMemory,
      kTextureMemory + kTexturePitch * kTextureSize,
      kTextureMemory + kTexturePitch * kTextureSize * 2,
      kTextureMemory + kTexturePitch * kTextureSize * 3,
  };
  const uint32_t kInnerTextureMemory = kTextureTargets[3] + kTexturePitch * kTextureSize;

  // Set up linear surface render targets with the full texture size, filling each with a solid colored quad.
  {
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kTextureSize, kTextureSize, false);

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kTexturePitch) |
                                                  SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
    Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAChannelA);
    Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, VRAM_ADDR(kTextureMemory));
    Pushbuffer::End();

    for (auto addr : kTextureTargets) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, VRAM_ADDR(addr));
      Pushbuffer::End();

      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetDiffuse(0xFF00AA00);
      host_.SetVertex(0.0f, 0.0f, 0.1f, 1.0f);
      host_.SetVertex(kTextureSize, 0.0f, 0.1f, 1.0f);
      host_.SetVertex(kTextureSize, kTextureSize, 0.1f, 1.0f);
      host_.SetVertex(0.0f, kTextureSize, 0.1f, 1.0f);
      host_.End();
    }
  }

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  texture_stage.SetImageDimensions(kSmallTextureSize, kSmallTextureSize);
  host_.SetupTextureStages();

  auto draw_inner_quad = [this, kInnerTextureMemory](uint32_t color, uint32_t color_surface_addr) {
    GenerateSwizzledRGBACheckerboard((void *)kInnerTextureMemory, 0, 0, kSmallTextureSize, kSmallTextureSize,
                                     kSmallTexturePitch, color, 0x00000000, 4);

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_TEXTURE_OFFSET, VRAM_ADDR(kInnerTextureMemory));
    Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, VRAM_ADDR(color_surface_addr));
    Pushbuffer::End();

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(0.0f, 0.0f, 0.1f, 1.0f);

    host_.SetTexCoord0(kSmallTextureSize, 0.0f);
    host_.SetVertex(kSmallTextureSize, 0.0f, 0.1f, 1.0f);

    host_.SetTexCoord0(kSmallTextureSize, kSmallTextureSize);
    host_.SetVertex(kSmallTextureSize, kSmallTextureSize, 0.1f, 1.0f);

    host_.SetTexCoord0(0.0f, kSmallTextureSize);
    host_.SetVertex(0.0f, kSmallTextureSize, 0.1f, 1.0f);
    host_.End();
  };

  // Swizzled surface smaller than the original with pitch matching the outer surface.
  {
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kSmallTextureSize, kSmallTextureSize,
                                    true);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kTexturePitch) |
                                                  SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
    Pushbuffer::End();

    draw_inner_quad(0xFFFF2222, kTextureTargets[0]);
  }

  // Swizzled surface smaller than the original with pitch matching the smaller surface.
  {
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kSmallTextureSize, kSmallTextureSize,
                                    true);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kSmallTexturePitch) |
                                                  SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
    Pushbuffer::End();

    draw_inner_quad(0xFFFF2277, kTextureTargets[1]);
  }

  // Swizzled surface matching the original with pitch matching the outer surface.
  {
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kTextureSize, kTextureSize, true);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kTexturePitch) |
                                                  SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
    Pushbuffer::End();

    draw_inner_quad(0xFF2222FF, kTextureTargets[2]);
  }

  // Swizzled surface matching the original with pitch matching the smaller surface.
  {
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kTextureSize, kTextureSize, true);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kSmallTexturePitch) |
                                                  SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
    Pushbuffer::End();

    draw_inner_quad(0xFF7722FF, kTextureTargets[3]);
  }

  DrawResults(kTextureTargets, kInnerTextureMemory);

  pb_draw_text_screen();
  FinishDraw(kSwizzlePitchTest);
}

/**
 * @tc SwizzledColorZeta
 *   Whether the zeta surface is read or written while the colour surface is swizzled. A 128 x 128 Z24S8 zeta buffer
 *   (pitch 512) is filled by the CPU with depth 0 in its left half (x < 64 in linear order) and 0xFFFFFF in its right
 *   half, stencil 0. A green quad over the whole 128 x 128 target at depth z = 0x800000 is then drawn with the depth
 *   test on (LESS) and depth writes on, twice: on the left into a linear A8R8G8B8 colour surface (the control: its
 *   left half is rejected, its right half drawn and its depth written), on the right into a swizzled one, with the same
 *   zeta offset, pitch and pattern. Each colour surface is shown sampled as a texture of its own layout; below each the
 *   page prints how many colour pixels are green and how many zeta words changed. The colour surfaces are filled with
 *   opaque black by the CPU.
 *
 *   Left (linear): black left half, green right half; "green 8192", "zeta changed 8192".
 *
 *   Right (swizzled): the zeta buffer is used, and it is addressed swizzled like the colour surface, so a pixel is
 *   tested against the zeta word at its own swizzled offset. The CPU's left/right zeta split lands as 16 vertical
 *   stripes, 8 texels wide, alternating black (first) and green; "green 8192", "zeta changed 8192".
 *
 * @tc SwizzledColorZetaOffset0
 *   As SwizzledColorZeta with NV097_SET_SURFACE_ZETA_OFFSET 0: the zeta surface is reached through its own DMA object
 *   whose base is the zeta buffer, so the buffer, its pattern and the colour surfaces are the same as in
 *   SwizzledColorZeta and only the offset differs. A bottom line reads "Zeta offset 0, zeta DMA base at the zeta
 *   buffer". A zeta offset of 0 is an address like any other, with either colour layout: the page matches
 *   SwizzledColorZeta. Left: black left half, green right half. Right: 16 vertical stripes, 8 texels wide, black first.
 *   Both read "green 8192", "zeta changed 8192". A zeta surface turned off by offset 0 would read "green 16384",
 *   "zeta changed 0" with an all-green panel.
 */
void SurfacePitchTests::TestSwizzledColorZeta(const char *name, bool zeta_offset_zero) {
  host_.PrepareDraw(0xFC212111);

  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;
  const auto kColor = reinterpret_cast<uint32_t>(host_.GetTextureMemory());
  const uint32_t kColorTargets[] = {kColor, kColor + kTexturePitch * kTextureSize};
  const uint32_t kZeta = kColorTargets[1] + kTexturePitch * kTextureSize;
  static constexpr float kZ = 8388608.f;

  // The colour surface is filled by the CPU: a colour CLEAR_SURFACE on a swizzled A8R8G8B8 surface traps on hardware.
  auto fill = [this, kZeta](uint32_t color_addr) {
    host_.PBKitBusyWait();
    auto color = reinterpret_cast<uint32_t *>(color_addr);
    auto zeta = reinterpret_cast<uint32_t *>(kZeta);
    for (uint32_t y = 0; y < kTextureSize; ++y) {
      for (uint32_t x = 0; x < kTextureSize; ++x) {
        color[y * kTextureSize + x] = 0xFF000000;
        zeta[y * kTextureSize + x] = x < kTextureSize / 2 ? 0x00000000 : 0xFFFFFF00;
      }
    }
  };
  auto count = [this, kZeta](uint32_t color_addr, uint32_t *green, uint32_t *changed) {
    host_.PBKitBusyWait();
    auto color = reinterpret_cast<const uint32_t *>(color_addr);
    auto zeta = reinterpret_cast<const uint32_t *>(kZeta);
    *green = 0;
    *changed = 0;
    for (uint32_t y = 0; y < kTextureSize; ++y) {
      for (uint32_t x = 0; x < kTextureSize; ++x) {
        const uint32_t i = y * kTextureSize + x;
        *green += (color[i] & 0x00FFFFFF) == 0x0000FF00;
        *changed += zeta[i] != (x < kTextureSize / 2 ? 0x00000000u : 0xFFFFFF00u);
      }
    }
  };

  uint32_t green[2];
  uint32_t changed[2];
  if (zeta_offset_zero) {
    pb_set_dma_address(&zeta_dma_ctx_, reinterpret_cast<void *>(kZeta), kTexturePitch * kTextureSize - 1);
  }
  for (uint32_t i = 0; i < 2; ++i) {
    fill(kColorTargets[i]);
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kTextureSize, kTextureSize, i == 1);
    host_.SetDepthClip(0.0f, host_.GetMaxDepthBufferValue());
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kTexturePitch) |
                                                  SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kTexturePitch));
    Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAChannelA);
    Pushbuffer::Push(NV097_SET_CONTEXT_DMA_ZETA, zeta_offset_zero ? zeta_dma_ctx_.ChannelID : kDefaultDMAChannelA);
    Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, VRAM_ADDR(kColorTargets[i]));
    Pushbuffer::Push(NV097_SET_SURFACE_ZETA_OFFSET, zeta_offset_zero ? 0 : VRAM_ADDR(kZeta));
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
    Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
    Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
    Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
    Pushbuffer::End();

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0xFF00FF00);
    host_.SetVertex(0.0f, 0.0f, kZ, 1.0f);
    host_.SetVertex(kTextureSize, 0.0f, kZ, 1.0f);
    host_.SetVertex(kTextureSize, kTextureSize, kZ, 1.0f);
    host_.SetVertex(0.0f, kTextureSize, kZ, 1.0f);
    host_.End();

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
    Pushbuffer::End();
    count(kColorTargets[i], &green[i], &changed[i]);
  }

  host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                                  host_.GetFramebufferHeight());
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAColorChannel);
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_ZETA, kDefaultDMAZetaChannel);
  Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, 0);
  Pushbuffer::Push(NV097_SET_SURFACE_ZETA_OFFSET, 0);
  Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kFramebufferPitch) |
                                                SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
  Pushbuffer::End();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  auto &texture_stage = host_.GetTextureStage(0);
  static constexpr float kScale = 2.0f;
  const float kSide = kTextureSize * kScale;
  const float kGap = (host_.GetFramebufferWidthF() - kSide * 2.0f) / 3.0f;
  const float kTop = 80.f;
  auto draw_quad = [this, kSide, kTop](float left, float max_uv, uint32_t addr) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_TEXTURE_OFFSET, VRAM_ADDR(addr));
    Pushbuffer::End();
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(left, kTop, 0.1f, 1.0f);
    host_.SetTexCoord0(max_uv, 0.0f);
    host_.SetVertex(left + kSide, kTop, 0.1f, 1.0f);
    host_.SetTexCoord0(max_uv, max_uv);
    host_.SetVertex(left + kSide, kTop + kSide, 0.1f, 1.0f);
    host_.SetTexCoord0(0.0f, max_uv);
    host_.SetVertex(left, kTop + kSide, 0.1f, 1.0f);
    host_.End();
  };
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
  host_.SetupTextureStages();
  draw_quad(kGap, static_cast<float>(kTextureSize), kColorTargets[0]);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  host_.SetupTextureStages();
  draw_quad(kGap * 2.0f + kSide, 1.0f, kColorTargets[1]);

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  pb_printat(1, 7, (char *)"Linear colour");
  pb_printat(1, 34, (char *)"Swizzled colour");
  for (uint32_t i = 0; i < 2; ++i) {
    const int col = i == 0 ? 7 : 34;
    pb_printat(13, col, (char *)"green %u", static_cast<unsigned>(green[i]));
    pb_printat(14, col, (char *)"zeta changed %u", static_cast<unsigned>(changed[i]));
  }
  if (zeta_offset_zero) {
    pb_printat(15, 7, (char *)"Zeta offset 0, zeta DMA base at the zeta buffer");
  }
  pb_draw_text_screen();
  FinishDraw(name);
}

void SurfacePitchTests::DrawResults(const uint32_t *result_textures, const uint32_t demo_memory) const {
  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;
  host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                                  host_.GetFramebufferHeight());

  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
  host_.SetupTextureStages();

  // Draw textured quads containing each of the results.
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAColorChannel);
    Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, 0);
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kFramebufferPitch) |
                                                  SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
    Pushbuffer::End();

    auto draw_quad = [this](float left, float right, float top, float bottom, uint32_t texture_addr) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_TEXTURE_OFFSET, VRAM_ADDR(texture_addr));
      Pushbuffer::End();

      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetTexCoord0(0.0f, 0.0f);
      host_.SetVertex(left, top, 0.1f, 1.0f);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, 0.1f, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      host_.SetVertex(right, bottom, 0.1f, 1.0f);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, 0.1f, 1.0f);
      host_.End();
    };

    const float start = (host_.GetFramebufferWidthF() - (kTextureSize * 2)) / 3;
    float left = start;
    float right = left + kTextureSize;
    float top = (host_.GetFramebufferHeightF() - (kTextureSize * 2)) / 3;
    float bottom = top + kTextureSize;

    draw_quad(left, right, top, bottom, result_textures[0]);

    left = (left * 2) + kTextureSize;
    right = left + kTextureSize;
    draw_quad(left, right, top, bottom, result_textures[1]);

    top = (top * 2) + kTextureSize;
    bottom = top + kTextureSize;
    left = start;
    right = left + kTextureSize;
    draw_quad(left, right, top, bottom, result_textures[2]);

    left = (left * 2) + kTextureSize;
    right = left + kTextureSize;
    draw_quad(left, right, top, bottom, result_textures[3]);
  }

  // Draw a final demo quad of the checkerboard swizzled texture in the center.
  {
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
    texture_stage.SetTextureDimensions(kSmallTextureSize, kSmallTextureSize);
    host_.SetupTextureStages();

    GenerateSwizzledRGBACheckerboard((void *)demo_memory, 0, 0, kSmallTextureSize, kSmallTextureSize,
                                     kSmallTexturePitch, 0xFFFFFFFF, 0xFF000000, 4);

    const float left = (host_.GetFramebufferWidthF() - kSmallTextureSize) * 0.5f;
    const float right = left + kSmallTextureSize;
    const float top = (host_.GetFramebufferHeightF() - kSmallTextureSize) * 0.5f;
    const float bottom = top + kSmallTextureSize;
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_TEXTURE_OFFSET, VRAM_ADDR(demo_memory));
    Pushbuffer::End();

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(left, top, 0.1f, 1.0f);

    host_.SetTexCoord0(1.0f, 0.0f);
    host_.SetVertex(right, top, 0.1f, 1.0f);

    host_.SetTexCoord0(1.0f, 1.0f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);

    host_.SetTexCoord0(0.0f, 1.0f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();

    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetTextureStageEnabled(0, false);
    host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  }

  pb_printat(0, 22, (char *)"Pitch");
  pb_printat(1, 15, (char *)"P%d*4", kTextureSize);
  pb_printat(1, 40, (char *)"P%d*4", kSmallTextureSize);
  pb_printat(3, 0, (char *)"Size");
  pb_printat(4, 0, (char *)"%dx%d", kSmallTextureSize, kSmallTextureSize);
  pb_printat(9, 15, (char *)"P%d*4", kTextureSize);
  pb_printat(9, 40, (char *)"P%d*4", kSmallTextureSize);
  pb_printat(12, 0, (char *)"%dx%d", kTextureSize, kTextureSize);
}
