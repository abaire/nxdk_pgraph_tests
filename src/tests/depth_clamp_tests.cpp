#include "depth_clamp_tests.h"

#include <pbkit/pbkit.h>

#include <cmath>

#include "../test_host.h"
#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "shaders/perspective_vertex_shader.h"
#include "texture_generator.h"
#include "third_party/gpu_m2m.h"

static constexpr char kTestDepthClamp[] = "depth_clamp";
static constexpr char kTestEqualDepth[] = "depth_equal";
static constexpr char kTestHugeZVertex[] = "huge_z_vertex";
static constexpr float kZBias = -500000.0f;
static constexpr float kWBufferZBias = -5.0f;

static std::string MakeTestName(bool w_buffered, bool clamp, bool zbias, bool full_range, bool vsh) {
  return std::string(kTestDepthClamp) + "_W" + (w_buffered ? "1" : "0") + "_C" + (clamp ? "1" : "0") + "_ZB" +
         (zbias ? "1" : "0") + "_FR" + (full_range ? "1" : "0") + "_VSH" + (vsh ? "1" : "0");
}

static std::string MakeEqualDepthTestName(bool w_buffered, float ofs) {
  char ofs_buf[32] = {0};
  snprintf(ofs_buf, sizeof(ofs_buf), "_Ofs%.03f", ofs);
  return std::string(kTestEqualDepth) + (w_buffered ? "_WBuf" : "") + ofs_buf;
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc huge_z_vertex
 *   Triangles with two vertices inside the depth clip range and the third at z = 2^k, for k = 24, 32, 48, 64, 96 and
 *   120 in the columns. Passthrough vertex program (screen space, w = 1), Z24S8 fixed point z-buffer, clip range 0 to
 *   16777215, no polygon offset, culling off. Every cell's top edge runs from (x0, y0) at z = 100 to (x0 + 64, y0) at
 *   z = 200 (x0 = 70 + 95 * column), and the third vertex is at (x0 + 32, y0 + D). Each row is drawn after clearing
 *   the zeta buffer to 0xFFFFFF and read back before the next row; then everything below the row is cleared, so each
 *   band keeps its own result. Rows (y0 = 45 + 40 * row):
 *   cull: D = 32, ZMIN_MAX_CONTROL = ZCLAMP_EN_CULL (no other bits), depth LEQUAL with writes, cyan.
 *   clamp: as cull with ZCLAMP_EN_CLAMP, yellow.
 *   equal: as clamp drawn in grey, then the same triangle again with ZCLAMP_EN_CLAMP and depth EQUAL in red, both with
 *     the clip maximum lowered to 8388608 (0x800000). The clamped depth then differs from the cleared value 0xFFFFFF,
 *     so a pixel is red only if the second pass reproduces the depth the first pass wrote.
 *   strip: as cull with D = 16 * 2^(k - 24), limited to 2^30, so with exact arithmetic the in-range part is the top
 *     16 rows of the cell for k = 24, 32 and 48 (a 16 row tall triangle for k = 24) and less than one row for k = 64,
 *     96 and 120.
 *   With exact plane arithmetic, z at a pixel centre is 150 + (x - x0 - 32) * 100 / 64 + 2^k * (y - y0) / D, i.e.
 *   040096 at the top centre pixel for k = 24 in the cull row and 080096 for k <= 48 in the strip row.
 *   The readout lines print, per cell: the number of pixels of the row's colour in the 64 x 32 box below the top edge
 *   (#, a full cell triangle is 1024), and Z24 at the top centre pixel (x0 + 32, y0) in hex (Z); FFFFFF is both the
 *   clear value and the clip maximum. Expected readout (k = 24, 32, 48, 64, 96, 120):
 *   cull#: 1024 0 0 0 0 0. Only the k = 24 triangle is drawn, in full.
 *   cullZ: 040094 FFFFFF FFFFFF FFFFFF FFFFFF FFFFFF (k = 24 is 2 below the exact value).
 *   clamp#: 1024 in every cell; every triangle is drawn in full.
 *   clampZ: 040094 FFFFFF FFFFFF FFFFFF FFFFFF FFFFFF (clamped to the clip maximum for k >= 32).
 *   equal#: 1024 in every cell; the whole triangle is red, so the clamped second pass reproduces the first pass depth
 *     exactly, both where it is interpolated and where it is clamped (for every k, the far part of the triangle).
 *   equalZ: 040094 800000 800000 800000 800000 800000 (clamped to the lowered clip maximum for k >= 32).
 *   strip#: 512 1024 1024 0 0 0. k = 24 shows the full 16 row triangle, k = 32 and 48 a 64 x 16 cyan bar, and
 *     nothing is drawn for k >= 64.
 *   stripZ: 080092 080096 080096 FFFFFF FFFFFF FFFFFF (k = 24 is 4 below the exact value, k = 32 and 48 are exact).
 */
DepthClampTests::DepthClampTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Depth Clamp", config) {
  for (auto w_buffered : {false, true}) {
    for (auto clamp : {false, true}) {
      for (auto zbias : {false, true}) {
        for (auto full_range : {false, true}) {
          for (auto vsh : {false, true}) {
            tests_[MakeTestName(w_buffered, clamp, zbias, full_range, vsh)] = [this, w_buffered, clamp, zbias,
                                                                               full_range, vsh]() {
              this->Test(w_buffered, clamp, zbias, full_range, vsh);
            };
          }
        }
      }
    }
  }

  for (auto w_buffered : {false, true}) {
    for (auto ofs : {0.685f, 0.822f, 3.015f, 3.216f}) {
      tests_[MakeEqualDepthTestName(w_buffered, ofs)] = [this, w_buffered, ofs]() {
        this->TestEqualDepth(w_buffered, ofs);
      };
    }
  }
  tests_[kTestHugeZVertex] = [this]() { this->TestHugeZVertex(); };
}

void DepthClampTests::Initialize() { TestSuite::Initialize(); }

void DepthClampTests::Deinitialize() { TestSuite::Deinitialize(); }

void DepthClampTests::Test(bool w_buffered, bool clamp, bool zbias, bool full_range, bool vsh) {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());

  if (vsh) {
    float depth_buffer_max_value = host_.GetMaxDepthBufferValue();
    auto shader = std::make_shared<PerspectiveVertexShader>(host_.GetFramebufferWidth(), host_.GetFramebufferHeight(),
                                                            0.0f, depth_buffer_max_value, M_PI * 0.25f, 1.0f, 200.0f);
    shader->SetUseD3DStyleViewport();
    vector_t camera_position = {0.0f, 0.0f, -7.0f, 1.0f};
    vector_t camera_look_at = {0.0f, 0.0f, 0.0f, 1.0f};
    shader->LookAt(camera_position, camera_look_at);

    host_.SetVertexShaderProgram(shader);
  } else {
    host_.SetVertexShaderProgram(nullptr);
  }

  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.PrepareDraw(0xFE251135);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL);
  Pushbuffer::PushF(NV097_SET_CLIP_MIN, 0.0f);
  Pushbuffer::PushF(NV097_SET_CLIP_MAX, 16777215.0f);
  Pushbuffer::Push(NV097_SET_CONTROL0, 0x100000 | (w_buffered ? NV097_SET_CONTROL0_Z_PERSPECTIVE_ENABLE : 0));
  Pushbuffer::Push(NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, 0);
  Pushbuffer::End();

  // Generate a distinct texture.
  constexpr uint32_t kTextureSize = 256;
  {
    memset(host_.GetTextureMemory(), 0, host_.GetTextureMemorySize());
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  }

  {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(-2.0f, 2.0f, 2.0f, 1.0f);

    host_.SetTexCoord0(kTextureSize, 0.0f);
    host_.SetVertex(-1.0f, 2.0f, 2.0f, 1.0f);

    host_.SetTexCoord0(kTextureSize, kTextureSize);
    host_.SetVertex(-1.0f, -6.5f, 2.0f, 1.0f);

    host_.SetTexCoord0(0.0f, kTextureSize);
    host_.SetVertex(-2.0f, -6.5f, 2.0f, 1.0f);
    host_.End();
  }

  {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(1.0f, 2.0f, 10.0f, 1.0f);

    host_.SetTexCoord0(kTextureSize, 0.0f);
    host_.SetVertex(2.0f, 2.0f, 10.0f, 1.0f);

    host_.SetTexCoord0(kTextureSize, kTextureSize);
    host_.SetVertex(2.0f, -6.5f, 10.0f, 1.0f);

    host_.SetTexCoord0(0.0f, kTextureSize);
    host_.SetVertex(1.0f, -6.5f, 10.0f, 1.0f);
    host_.End();
  }

  while (pb_busy()) {
    /* Wait for completion... */
  }

  float zbias_value = zbias ? (w_buffered ? kWBufferZBias : kZBias) : 0.0f;

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL,
                     clamp ? NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP : NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL);
    auto clip_min = full_range ? 0.0f : (w_buffered ? 9.01f : 14988020.0f);
    Pushbuffer::PushF(NV097_SET_CLIP_MIN, clip_min);
    auto clip_max = full_range ? 16777215.0f : (w_buffered ? 16.49f : 15869663.0f);
    Pushbuffer::PushF(NV097_SET_CLIP_MAX, clip_max);
    if (zbias) {
      Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, zbias_value);
      Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, 1);
    }
    Pushbuffer::End();
  }

  {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(-10.0f, -2.5f, 20.0f, 1.0f);

    host_.SetTexCoord0(kTextureSize, 0.0f);
    host_.SetVertex(10.0f, -2.5f, 20.0f, 1.0f);

    host_.SetTexCoord0(kTextureSize, kTextureSize);
    host_.SetVertex(10.0f, -2.5f, 0.0f, 1.0f);

    host_.SetTexCoord0(0.0f, kTextureSize);
    host_.SetVertex(-10.0f, -2.5f, 0.0f, 1.0f);
    host_.End();
  }

  pb_print("Wbuf: %d\n", w_buffered);
  pb_print("Clamp: %d\n", clamp);
  pb_print("ZBias: %.1f\n", zbias_value);
  pb_print("FullR: %d\n", full_range);
  pb_print("VSH: %d\n", vsh);
  pb_draw_text_screen();

  FinishDraw(MakeTestName(w_buffered, clamp, zbias, full_range, vsh));

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  {
    Pushbuffer::Begin();
    Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
    Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, 0);
    Pushbuffer::End();
  }
}

void DepthClampTests::TestEqualDepth(bool w_buffered, float ofs) {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.PrepareDraw(0xFE251135);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL);
  Pushbuffer::PushF(NV097_SET_CLIP_MIN, 0.0f);
  Pushbuffer::PushF(NV097_SET_CLIP_MAX, 16777215.0f);
  Pushbuffer::Push(NV097_SET_CONTROL0, 0x100000 | (w_buffered ? NV097_SET_CONTROL0_Z_PERSPECTIVE_ENABLE : 0));
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, 0);
  Pushbuffer::End();

  // Generate a distinct texture.
  constexpr uint32_t kTextureSize = 256;
  {
    memset(host_.GetTextureMemory(), 0, host_.GetTextureMemorySize());
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  }

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL);
    Pushbuffer::PushF(NV097_SET_CLIP_MIN, w_buffered ? 255.99f : 14988020.0f);
    Pushbuffer::End();
  }

  float sc = w_buffered ? 100.0f : 1.0f;

  {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(-10.0f * sc, -2.5f * sc, 200.0f * sc - ofs, 1.0f);

    host_.SetTexCoord0(kTextureSize, 0.0f);
    host_.SetVertex(10.0f * sc, -2.5f * sc, 200.0f * sc - ofs, 1.0f);

    host_.SetTexCoord0(kTextureSize, kTextureSize);
    host_.SetVertex(10.0f * sc, -2.5f * sc, -20.0f + ofs, 1.0f);

    host_.SetTexCoord0(0.0f, kTextureSize);
    host_.SetVertex(-10.0f * sc, -2.5f * sc, -20.0f + ofs, 1.0f);
    host_.End();
  }

  while (pb_busy()) {
    /* Wait for completion... */
  }

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_EQUAL);
    Pushbuffer::End();
  }

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(1.0f, 0.0f, 0.0f);
    host_.SetVertex(-10.0f * sc, -2.5f * sc, 200.0f * sc - ofs, 1.0f);

    host_.SetDiffuse(1.0f, 0.0f, 0.0f);
    host_.SetVertex(10.0f * sc, -2.5f * sc, 200.0f * sc - ofs, 1.0f);

    host_.SetDiffuse(1.0f, 0.0f, 0.0f);
    host_.SetVertex(10.0f * sc, -2.5f * sc, -20.0f + ofs, 1.0f);

    host_.SetDiffuse(1.0f, 0.0f, 0.0f);
    host_.SetVertex(-10.0f * sc, -2.5f * sc, -20.0f + ofs, 1.0f);
    host_.End();
  }

  pb_print("Equal Depth Test\n");
  pb_print("Wbuf: %d\n", w_buffered);
  pb_print("Ofs: %f\n", ofs);
  pb_draw_text_screen();

  FinishDraw(MakeEqualDepthTestName(w_buffered, ofs));
}

void DepthClampTests::TestHugeZVertex() {
  static constexpr int kExponents[] = {24, 32, 48, 64, 96, 120};
  static constexpr int kNumColumns = sizeof(kExponents) / sizeof(kExponents[0]);
  static constexpr int kCellLeft = 70;
  static constexpr int kCellPitchX = 95;
  static constexpr int kCellWidth = 64;
  static constexpr int kCellHeight = 32;
  static constexpr int kBandTop = 45;
  static constexpr int kBandPitch = 40;
  static constexpr int kFirstReadoutTextRow = 7;
  // Clip maximum of the equal row, below the cleared value so that a pixel the first pass did not write fails EQUAL.
  static constexpr float kEqualClipMax = 8388608.0f;
  static constexpr uint32_t kCyan = 0xFF00FFFF;
  static constexpr uint32_t kYellow = 0xFFFFFF00;
  static constexpr uint32_t kGrey = 0xFF808080;
  static constexpr uint32_t kRed = 0xFFFF0000;
  enum Row { ROW_CULL, ROW_CLAMP, ROW_EQUAL, ROW_STRIP, NUM_ROWS };
  static constexpr const char *kRowLabels[] = {"cull", "clamp", "equal", "strip"};

  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.PrepareDraw(0xFF000000, 0xFFFFFF);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetBlend(false);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0);
  Pushbuffer::PushF(NV097_SET_CLIP_MIN, 0.0f);
  Pushbuffer::PushF(NV097_SET_CLIP_MAX, 16777215.0f);
  Pushbuffer::Push(NV097_SET_CONTROL0, 0x100000);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.0f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, false);
  Pushbuffer::End();

  auto cell_left = [](int column) { return kCellLeft + kCellPitchX * column; };
  auto band_top = [](int row) { return kBandTop + kBandPitch * row; };

  auto set_mode = [](bool clamp, uint32_t depth_func) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL,
                     clamp ? NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP : NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL);
    Pushbuffer::Push(NV097_SET_DEPTH_FUNC, depth_func);
    Pushbuffer::End();
  };

  auto draw_row = [this, &cell_left, &band_top](int row, uint32_t color, bool strip) {
    const auto top = static_cast<float>(band_top(row));
    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    host_.SetDiffuse(static_cast<float>((color >> 16) & 0xFF) / 255.0f,
                     static_cast<float>((color >> 8) & 0xFF) / 255.0f, static_cast<float>(color & 0xFF) / 255.0f);
    for (int column = 0; column < kNumColumns; ++column) {
      const auto left = static_cast<float>(cell_left(column));
      const int k = kExponents[column];
      const float depth = strip ? std::fmin(ldexpf(16.0f, k - 24), 0x1p30f) : static_cast<float>(kCellHeight);
      host_.SetVertex(left, top, 100.0f, 1.0f);
      host_.SetVertex(left + static_cast<float>(kCellWidth), top, 200.0f, 1.0f);
      host_.SetVertex(left + static_cast<float>(kCellWidth / 2), top + depth, ldexpf(1.0f, k), 1.0f);
    }
    host_.End();
  };

  struct Readout {
    uint32_t count;
    uint32_t zeta;
  };
  Readout readouts[NUM_ROWS][kNumColumns];

  const uint32_t depth_pitch = pb_depth_stencil_pitch();
  const uint32_t band_size = depth_pitch * kCellHeight;
  auto depth_rows = static_cast<uint32_t *>(MmAllocateContiguousMemoryEx(band_size, 0, MAXRAM, 0, PAGE_READWRITE));
  ASSERT(depth_rows && "Failed to allocate contiguous buffer for depth readback");

  for (int row = 0; row < NUM_ROWS; ++row) {
    uint32_t color = kCyan;
    // LEQUAL, so that a depth clamped to the clip maximum still passes against the cleared buffer.
    switch (row) {
      case ROW_CULL:
      case ROW_STRIP:
        set_mode(false, NV097_SET_DEPTH_FUNC_V_LEQUAL);
        draw_row(row, kCyan, row == ROW_STRIP);
        break;
      case ROW_CLAMP:
        color = kYellow;
        set_mode(true, NV097_SET_DEPTH_FUNC_V_LEQUAL);
        draw_row(row, kYellow, false);
        break;
      case ROW_EQUAL:
        color = kRed;
        Pushbuffer::Begin();
        Pushbuffer::PushF(NV097_SET_CLIP_MAX, kEqualClipMax);
        Pushbuffer::End();
        set_mode(true, NV097_SET_DEPTH_FUNC_V_LEQUAL);
        draw_row(row, kGrey, false);
        set_mode(true, NV097_SET_DEPTH_FUNC_V_EQUAL);
        draw_row(row, kRed, false);
        Pushbuffer::Begin();
        Pushbuffer::PushF(NV097_SET_CLIP_MAX, 16777215.0f);
        Pushbuffer::End();
        break;
    }
    host_.PBKitBusyWait();

    const int top = band_top(row);
    ASSERT(
        gpum_copy(depth_rows, static_cast<const uint8_t *>(pb_depth_stencil_buffer()) + top * depth_pitch, band_size) &&
        "Failed to copy depth buffer with M2M");
    auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    for (int column = 0; column < kNumColumns; ++column) {
      const int left = cell_left(column);
      uint32_t count = 0;
      for (int y = top; y < top + kCellHeight; ++y) {
        for (int x = left; x < left + kCellWidth; ++x) {
          count += (fb[y * pitch_pixels + x] & 0x00FFFFFF) == (color & 0x00FFFFFF);
        }
      }
      readouts[row][column] = {count, depth_rows[left + kCellWidth / 2] >> 8};
    }

    // Clears everything below the band so the next row starts from a clean buffer.
    const uint32_t below = top + kCellHeight;
    host_.ClearColorRegion(0xFF000000, 0, below, host_.GetFramebufferWidth(), host_.GetFramebufferHeight() - below);
    host_.ClearDepthStencilRegion(0xFFFFFF, 0, 0, below, host_.GetFramebufferWidth(),
                                  host_.GetFramebufferHeight() - below);
  }
  MmFreeContiguousMemory(depth_rows);

  pb_printat(0, 0, "%s", kTestHugeZVertex);
  for (int row = 0; row < NUM_ROWS; ++row) {
    pb_printat((band_top(row) - 5) / 25, 0, "%s", kRowLabels[row]);
  }
  pb_printat(kFirstReadoutTextRow, 0, "k");
  for (int column = 0; column < kNumColumns; ++column) {
    pb_printat(kFirstReadoutTextRow, 7 + 8 * column, "%d", kExponents[column]);
  }
  int text_row = kFirstReadoutTextRow + 1;
  for (int row = 0; row < NUM_ROWS; ++row) {
    pb_printat(text_row, 0, "%s#", kRowLabels[row]);
    pb_printat(text_row + 1, 0, "%sZ", kRowLabels[row]);
    for (int column = 0; column < kNumColumns; ++column) {
      const auto &r = readouts[row][column];
      pb_printat(text_row, 7 + 8 * column, "%u", r.count);
      pb_printat(text_row + 1, 7 + 8 * column, "%06X", r.zeta);
    }
    text_row += 2;
  }
  pb_draw_text_screen();

  FinishDraw(kTestHugeZVertex);

  host_.SetBlend();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                   NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                   NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
  Pushbuffer::End();
  host_.SetupControl0();
  host_.SetDepthClip(0.0f, host_.GetMaxDepthBufferValue());
}
