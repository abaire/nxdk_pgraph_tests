#include "surface_pitch_tests.h"

#include "shaders/passthrough_vertex_shader.h"
#include "texture_generator.h"

#define SET_MASK(mask, val) (((val) << (__builtin_ffs(mask) - 1)) & (mask))

// From pbkit.c, DMA_A is set to channel 3 by default
// NV097_SET_CONTEXT_DMA_A == NV20_TCL_PRIMITIVE_3D_SET_OBJECT1
static constexpr uint32_t kDefaultDMAChannelA = 3;

// From pbkit.c, DMA_COLOR is set to channel 9 by default
static constexpr uint32_t kDefaultDMAColorChannel = 9;

static constexpr uint32_t kTextureSize = 128;
static constexpr uint32_t kTexturePitch = kTextureSize * 4;
static constexpr uint32_t kSmallTextureSize = kTextureSize / 2;
static constexpr uint32_t kSmallTexturePitch = kSmallTextureSize * 4;

static constexpr const char kSwizzlePitchTest[] = "Swizzle";
static constexpr const char kSwizzledPartialClearTest[] = "SwizzledPartialClear";

SurfacePitchTests::SurfacePitchTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Surface pitch", config) {
  tests_[kSwizzlePitchTest] = [this]() { TestSwizzle(); };
  tests_[kSwizzledPartialClearTest] = [this]() { TestSwizzledPartialClear(); };
}

void SurfacePitchTests::Initialize() {
  TestSuite::Initialize();
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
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
 * @tc SwizzledPartialClear
 *   Clears part of a swizzled 128 x 128 A8R8G8B8 color surface with CLEAR_SURFACE: the whole surface to blue, then the
 *   rectangle (32, 16) to (95, 47) (CLEAR_RECT) to yellow and the rectangle (8, 72) to (23, 119) to red. The surface
 *   memory is then shown twice: on the left read as a swizzled 128 x 128 texture, on the right read as a linear
 *   128 x 128 texture of pitch 512. A clear that follows the surface's swizzle shows the two rectangles on the left; a
 *   clear that writes the rectangles as if the surface were linear shows them on the right (and scattered on the left).
 */
void SurfacePitchTests::TestSwizzledPartialClear() {
  host_.PrepareDraw(0xFC212111);

  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;
  const auto kTarget = reinterpret_cast<uint32_t>(host_.GetTextureMemory());

  host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, kTextureSize, kTextureSize, true);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kTexturePitch) |
                                                SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAChannelA);
  Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, VRAM_ADDR(kTarget));
  Pushbuffer::End();

  auto clear_rect = [](uint32_t left, uint32_t top, uint32_t right, uint32_t bottom, uint32_t argb) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CLEAR_RECT_HORIZONTAL, (right << 16) | left, (bottom << 16) | top);
    Pushbuffer::Push(NV097_SET_ZSTENCIL_CLEAR_VALUE, 0, argb, NV097_CLEAR_SURFACE_COLOR);
    Pushbuffer::End();
  };
  clear_rect(0, 0, kTextureSize - 1, kTextureSize - 1, 0xFF2020C0);
  clear_rect(32, 16, 95, 47, 0xFFE0E020);
  clear_rect(8, 72, 23, 119, 0xFFE02020);

  host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                                  host_.GetFramebufferHeight());
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAColorChannel);
  Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, 0);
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
  const float kTop = (host_.GetFramebufferHeightF() - kSide) * 0.5f;
  auto draw_quad = [this, kSide, kTop](float left, float max_uv) {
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

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_TEXTURE_OFFSET, VRAM_ADDR(kTarget));
  Pushbuffer::End();

  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  host_.SetupTextureStages();
  draw_quad(kGap, 1.0f);

  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
  host_.SetupTextureStages();
  draw_quad(kGap * 2.0f + kSide, static_cast<float>(kTextureSize));

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  pb_printat(1, 8, (char *)"Read swizzled");
  pb_printat(1, 36, (char *)"Read linear");
  pb_draw_text_screen();
  FinishDraw(kSwizzledPartialClearTest);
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
