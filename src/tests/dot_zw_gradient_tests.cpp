#include "dot_zw_gradient_tests.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <windows.h>
#pragma clang diagnostic pop

#include <xboxkrnl/xboxkrnl.h>

#include <memory>
#include <utility>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_format.h"
#include "third_party/gpu_m2m.h"

namespace {

constexpr float kStripLeft = 20.f;
constexpr float kStripWidth = 256.f;
constexpr float kStripHeight = 40.f;
constexpr float kStripTop = 100.f;
constexpr float kStripPitch = 50.f;
constexpr uint32_t kHeaderTextRow = 11;
constexpr uint32_t kFirstValueTextRow = 12;
constexpr uint32_t kValuesTextColumn = 24;
constexpr uint32_t kValuesTextPitch = 7;
// Samples step along the strip diagonal so that horizontal, vertical and diagonal gradients all vary across them.
constexpr struct {
  uint32_t x;
  uint32_t y;
  const char* label;
} kSamples[] = {
    {2, 2, "2,2"},
    {85, 13, "85,13"},
    {170, 26, "170,26"},
    {253, 37, "253,37"},
};
// Distinct from every value the strips can write.
constexpr uint32_t kDepthClearValue = 0x0ABCDE00;

constexpr uint32_t kTextureSize = 4;
// With the default NV097_SET_DOT_RGBMAPPING, a texel of (1, 0, 0) makes z = tex1.s and w = tex2.s.
constexpr uint32_t kTexel = 0xFFFF0000;

const std::vector<DotZWGradientTests::Strip> kZRamps = {
    {"z 0 -> 256, w 1", {0.f, 256.f, 256.f, 0.f}, {1.f, 1.f, 1.f, 1.f}},
    {"z 0 -> 4096, w 1", {0.f, 4096.f, 4096.f, 0.f}, {1.f, 1.f, 1.f, 1.f}},
    {"z 0 -> 65536, w 1", {0.f, 65536.f, 65536.f, 0.f}, {1.f, 1.f, 1.f, 1.f}},
    {"z 0 -> 2^24, w 1", {0.f, 16777216.f, 16777216.f, 0.f}, {1.f, 1.f, 1.f, 1.f}},
};

const std::vector<DotZWGradientTests::Strip> kWRamps = {
    {"z 4096, w 1 -> 2", {4096.f, 4096.f, 4096.f, 4096.f}, {1.f, 2.f, 2.f, 1.f}},
    {"z 4096, w 1 -> 4", {4096.f, 4096.f, 4096.f, 4096.f}, {1.f, 4.f, 4.f, 1.f}},
    {"z 4096, w 1 -> 16", {4096.f, 4096.f, 4096.f, 4096.f}, {1.f, 16.f, 16.f, 1.f}},
    {"z 65536, w 2 -> 1", {65536.f, 65536.f, 65536.f, 65536.f}, {2.f, 1.f, 1.f, 2.f}},
};

const std::vector<DotZWGradientTests::Strip> kBothRamps = {
    {"z 0 -> 4096, w 1 -> 2", {0.f, 4096.f, 4096.f, 0.f}, {1.f, 2.f, 2.f, 1.f}},
    {"z 0 -> 65536, w 1 -> 4", {0.f, 65536.f, 65536.f, 0.f}, {1.f, 4.f, 4.f, 1.f}},
    {"z 4096 -> 0, w 1 -> 4", {4096.f, 0.f, 0.f, 4096.f}, {1.f, 4.f, 4.f, 1.f}},
    {"z 0 -> 4096, w 4 -> 1", {0.f, 4096.f, 4096.f, 0.f}, {4.f, 1.f, 1.f, 4.f}},
};

// Gradients that vary along the diagonal, or only along the vertical axis, rather than along the horizontal axis.
const std::vector<DotZWGradientTests::Strip> kDiagonalRamps = {
    {"z diag 0 .. 8192, w 1", {0.f, 4096.f, 8192.f, 4096.f}, {1.f, 1.f, 1.f, 1.f}},
    {"z 4096, w diag 1 .. 4", {4096.f, 4096.f, 4096.f, 4096.f}, {1.f, 2.5f, 4.f, 2.5f}},
    {"z vert 0 -> 4096, w 1", {0.f, 0.f, 4096.f, 4096.f}, {1.f, 1.f, 1.f, 1.f}},
    {"z 4096, w vert 1 -> 4", {4096.f, 4096.f, 4096.f, 4096.f}, {1.f, 1.f, 4.f, 4.f}},
};

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * Each page draws four 256x40 pixel strips (white, at x 20..275) on a 24-bit fixed point zeta surface cleared to
 * 0x0ABCDE (vertex z = 0, depth test ALWAYS, depth clip 0..16777216). Stage 0 is a texture whose every texel is
 * 0xFFFF0000 so that, with the default dot product mapping, z = tex1.s and w = tex2.s. Each strip programs its own
 * corner values for z and w. Below the strips, each row prints the strip's label and the 24-bit depth (stencil
 * removed) at four (x, y) offsets within the strip, stepping along its diagonal: (2,2), (85,13), (170,26), (253,37).
 * The whole depth buffer is saved with the screenshot. On hardware z and w are each interpolated linearly to the pixel
 * center, divided per pixel, and the quotient truncated, so with t = (x + 0.5) / 256 the depth is floor(z(t) / w(t)).
 *
 * @tc DotZW_Gradient_Z
 *   z ramps horizontally from 0 to 256, 4096, 65536 and 2^24 with w = 1. The rows print 000002 000055 0000AA 0000FD;
 *   000028 000558 000AA8 000FD8; 000280 005580 00AA80 00FD80; and 028002 558000 AA8002 FD8002 (the 2^24 ramp carries
 *   an error of +2 in the low bits at three of the four samples).
 *
 * @tc DotZW_Gradient_W
 *   z is constant (4096, 4096, 4096 and 65536) while w ramps horizontally (1 to 2, 1 to 4, 1 to 16 and 2 to 1). The
 *   depth follows z / w(t), not a straight line between the end quotients: the rows print 000FD8 000BFE 00099A 00080A;
 *   000F8B 0007FE 000556 000407; 000DF4 0002A9 000174 000102; and 0080A0 0099A8 00BFE8 00FD86.
 *
 * @tc DotZW_Gradient_ZW
 *   Both ramp horizontally: z 0 to 4096 with w 1 to 2, z 0 to 65536 with w 1 to 4, z 4096 to 0 with w 1 to 4, and z 0
 *   to 4096 with w 4 to 1. The rows print 000027 000401 000665 0007F5; 00026D 002AB5 0038DE 003FD7; 000F64 000552
 *   0001C8 00000A; and 00000A 0001C8 000552 000F64 (the last two strips are mirror images).
 *
 * @tc DotZW_Gradient_Diagonal
 *   Gradients that are not horizontal: z varying along the diagonal (0 at the upper left corner, 8192 at the lower
 *   right) with w = 1, w varying along the diagonal (1 to 4) with z = 4096, z varying only vertically (0 to 4096) with
 *   w = 1, and w varying only vertically (1 to 4) with z = 4096. The values follow the same per-pixel division at the
 *   pixel center along both axes: the rows print 000128 000ABE 001541 001ED8; 000E6F 0007F8 000558 00041C; 000100
 *   000566 000A99 000F00; and 000D79 0007F3 00055B 000432.
 */
DotZWGradientTests::DotZWGradientTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "DotZW gradient", config) {
  tests_["DotZW_Gradient_Z"] = [this]() { Test("DotZW_Gradient_Z", "tex1.s ramps across each strip, w = 1", kZRamps); };
  tests_["DotZW_Gradient_W"] = [this]() {
    Test("DotZW_Gradient_W", "tex2.s ramps across each strip, z constant", kWRamps);
  };
  tests_["DotZW_Gradient_ZW"] = [this]() {
    Test("DotZW_Gradient_ZW", "tex1.s and tex2.s both ramp across each strip", kBothRamps);
  };
  tests_["DotZW_Gradient_Diagonal"] = [this]() {
    Test("DotZW_Gradient_Diagonal", "Diagonal and vertical gradients", kDiagonalRamps);
  };
}

void DotZWGradientTests::Test(const std::string& name, const char* description, const std::vector<Strip>& strips) {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(false);
  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.PrepareDraw(0xFF222222, kDepthClearValue);
  host_.SetupControl0();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, 0);
  Pushbuffer::End();
  host_.SetDepthClip(0.0f, 16777216);

  {
    auto texels = reinterpret_cast<uint32_t*>(host_.GetTextureMemoryForStage(0));
    for (uint32_t i = 0; i < kTextureSize * kTextureSize; ++i) {
      texels[i] = kTexel;
    }
    auto& texture_stage = host_.GetTextureStage(0);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  }
  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, true);
  host_.SetTextureStageEnabled(2, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_DOT_PRODUCT, TestHost::STAGE_DOT_ZW);
  host_.SetShaderStageInput(0);
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  auto strip_top = [](uint32_t index) { return kStripTop + kStripPitch * static_cast<float>(index); };

  for (uint32_t i = 0; i < strips.size(); ++i) {
    const Strip& strip = strips[i];
    const float top = strip_top(i);

    static constexpr float kCornerX[] = {0.f, kStripWidth, kStripWidth, 0.f};
    static constexpr float kCornerY[] = {0.f, 0.f, kStripHeight, kStripHeight};
    static constexpr float kCornerU[] = {0.f, 1.f, 1.f, 0.f};
    static constexpr float kCornerV[] = {0.f, 0.f, 1.f, 1.f};

    host_.SetDiffuse(0xFFFFFFFF);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    for (uint32_t corner = 0; corner < 4; ++corner) {
      host_.SetTexCoord0(kCornerU[corner], kCornerV[corner]);
      host_.SetTexCoord1(strip.z[corner], 0.f, 0.f, 1.f);
      host_.SetTexCoord2(strip.w[corner], 0.f, 0.f, 1.f);
      host_.SetVertex(kStripLeft + kCornerX[corner], top + kCornerY[corner], 0.f, 1.f);
    }
    host_.End();
  }

  host_.PBKitBusyWait();

  {
    const uint32_t depth_pitch = pb_depth_stencil_pitch();
    const uint32_t depth_size = depth_pitch * host_.GetFramebufferHeight();
    auto depth_buf = static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
    ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
    ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");

    uint32_t column = kValuesTextColumn;
    for (const auto& sample : kSamples) {
      pb_printat(kHeaderTextRow, column, "%s", sample.label);
      column += kValuesTextPitch;
    }
    for (uint32_t i = 0; i < strips.size(); ++i) {
      const uint32_t text_row = kFirstValueTextRow + i;
      pb_printat(text_row, 0, "%s", strips[i].label);
      column = kValuesTextColumn;
      for (const auto& sample : kSamples) {
        const uint32_t x = static_cast<uint32_t>(kStripLeft) + sample.x;
        const uint32_t y = static_cast<uint32_t>(strip_top(i)) + sample.y;
        const uint32_t value = *reinterpret_cast<const uint32_t*>(depth_buf + y * depth_pitch + x * 4);
        pb_printat(text_row, column, "%06X", value >> 8);
        column += kValuesTextPitch;
      }
    }
    MmFreeContiguousMemory(depth_buf);
  }

  host_.SetTextureStageEnabled(0, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, 0);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "%s", description);
  pb_draw_text_screen();

  FinishDraw(name, true);

  host_.SetDepthBufferFloatMode(false);
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z16, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetupControl0();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}
