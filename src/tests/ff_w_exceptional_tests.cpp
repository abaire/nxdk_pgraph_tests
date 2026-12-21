#include "ff_w_exceptional_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <utility>

#include "test_host.h"
#include "xbox_math_matrix.h"

namespace {

constexpr uint32_t kCellsPerRow = 4;
constexpr float kCellCenterX[kCellsPerRow] = {100.f, 240.f, 380.f, 520.f};
constexpr float kCellCenterY[2] = {120.f, 285.f};
constexpr uint32_t kLabelTextRows[2] = {6, 13};
constexpr float kHalfSize = 36.f;
constexpr float kViewportOffsetX = 320.f;
constexpr float kViewportOffsetY = 240.f;

uint32_t FloatToBits(float value) {
  uint32_t ret;
  memcpy(&ret, &value, sizeof(ret));
  return ret;
}

float BitsToFloat(uint32_t bits) {
  float ret;
  memcpy(&ret, &bits, sizeof(ret));
  return ret;
}

using Cell = FFWExceptionalTests::Cell;

// Each page lists four positive values in the first row and the same values with the sign bit set in the second row.
// The labels are 2^k for the normal values.
const std::vector<Cell> kDenormalCells = {
    {0x00400000, "2^-127"},  {0x00000400, "2^-139"},  {0x00000001, "2^-149"},  {0x007FFFFF, "max denorm"},
    {0x80400000, "-2^-127"}, {0x80000400, "-2^-139"}, {0x80000001, "-2^-149"}, {0x807FFFFF, "-max denorm"},
};

const std::vector<Cell> kNaNCells = {
    {0x7FC00000, "qNaN"},  {0x7F800001, "sNaN"},  {0x7FFFFFFF, "qNaN all"},  {0x7FA00000, "sNaN hi"},
    {0xFFC00000, "-qNaN"}, {0xFF800001, "-sNaN"}, {0xFFFFFFFF, "-qNaN all"}, {0xFFA00000, "-sNaN hi"},
};

const std::vector<Cell> kThresholdCells = {
    {0x1F000000, "2^-65"},  {0x1F800000, "2^-64"},  {0x20000000, "2^-63"},  {0x20800000, "2^-62"},
    {0x9F000000, "-2^-65"}, {0x9F800000, "-2^-64"}, {0xA0000000, "-2^-63"}, {0xA0800000, "-2^-62"},
};

const std::vector<Cell> kLargeCells = {
    {0x5F000000, "2^63"},  {0x5F800000, "2^64"},  {0x60000000, "2^65"},  {0x71800000, "2^100"},
    {0xDF000000, "-2^63"}, {0xDF800000, "-2^64"}, {0xE0000000, "-2^65"}, {0xF1800000, "-2^100"},
};

void PushVertexRaw(uint32_t x_bits, uint32_t y_bits, uint32_t z_bits, uint32_t w_bits) {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_VERTEX4F, x_bits, y_bits, z_bits, w_bits);
  Pushbuffer::End();
}

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * Every page uses the fixed function pipeline with identity model view and projection matrices, viewport offset
 * (320, 240), viewport scale 0, texture perspective enabled and no texture. Eight flat quads are drawn in a 4x2 grid,
 * one per w value, each centered at the cell center c with a half size of 36 pixels. Unless noted otherwise, the clip
 * space corner is ((c + o) * w, (c + o) * w, 0, w) so that a plain division yields c + o. All corners share one w,
 * which is pushed as a raw dword. Before each cyan test quad, a dark gray reference square is drawn at the same place
 * with w = 1. The top row uses four positive w values and the bottom row the same values with the sign bit set. Under
 * each cell are the label, the raw w bits and three flags that are "1" if the center pixel, a pixel 4 pixels inside the
 * right edge of the reference square and a pixel 4 pixels outside it are cyan (a matching quad reads 110).
 *
 * @tc FF_W_Denormal
 *   w = 2^-127, 2^-139, 2^-149 (smallest denormal) and 0x007FFFFF (largest denormal), positive and negative. The x and
 *   y clip coordinates are (c + o) * 2^-64 rather than scaled by w. All eight quads, including those with a negative
 *   w, exactly cover their reference squares and read 110, as if w were replaced by +2^-64.
 *
 * @tc FF_W_NaN
 *   w = NaN with bit patterns 0x7FC00000, 0x7F800001, 0x7FFFFFFF and 0x7FA00000, positive and negative. The x and y
 *   clip coordinates are the plain offsets (not scaled by w). No cyan is drawn anywhere: all eight cells show only the
 *   gray reference square and read 000.
 *
 * @tc FF_W_Threshold
 *   w = 2^-65, 2^-64, 2^-63 and 2^-62, positive and negative. The 2^-64, 2^-63 and 2^-62 quads exactly cover their
 *   reference squares and read 110. The 2^-65 quad is drawn as if w were clamped to 2^-64: it is half the size of the
 *   reference (36x36) and centered at half the offset of its cell from the viewport center, at (210, 180), overlapping
 *   the 2^-64 label; its own cell reads 000. None of the negative w quads are drawn.
 *
 * @tc FF_W_Large
 *   w = 2^63, 2^64, 2^65 and 2^100, positive and negative. The 2^63 and 2^64 quads exactly cover their reference
 *   squares and read 110. The 2^65 quad is drawn as if w were clamped to 2^64: it is twice the size of the reference
 *   (144x144) and centered at twice the offset of its cell from the viewport center, at (440, 0), so only its lower
 *   half is visible at the top of the screen; its own cell reads 000. The 2^100 quad is entirely off screen. None of
 *   the negative w quads are drawn.
 *
 * @tc FF_UserRange
 *   The fixed function in the user transform range (SET_TRANSFORM_EXECUTION_MODE mode FIXED, range USER) instead of the
 *   privileged range (0x4) it is normally run in. With the default fixed function matrices, the top band is a control
 *   drawn in the privileged range (green); the large quad covering everything below y = 160 (red) is drawn in the user
 *   range. The number of pixels below y = 160 that are not the background colour is printed at the bottom. The green
 *   band is drawn, but the user range draws nothing: no red appears anywhere and the count reads 0.
 */
FFWExceptionalTests::FFWExceptionalTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "FF w exceptional", config) {
  tests_["FF_W_Denormal"] = [this]() { Test("FF_W_Denormal", kDenormalCells, XYScale::BY_2_POW_NEG_64); };
  tests_["FF_W_NaN"] = [this]() { Test("FF_W_NaN", kNaNCells, XYScale::UNSCALED); };
  tests_["FF_W_Threshold"] = [this]() { Test("FF_W_Threshold", kThresholdCells, XYScale::BY_W); };
  tests_["FF_W_Large"] = [this]() { Test("FF_W_Large", kLargeCells, XYScale::BY_W); };
  tests_["FF_UserRange"] = [this]() { TestUserRange(); };
}

void FFWExceptionalTests::Test(const std::string& name, const std::vector<Cell>& cells, XYScale xy_scale) {
  host_.SetVertexShaderProgram(nullptr);
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetViewportOffset(kViewportOffsetX, kViewportOffsetY, 0, 0);
  host_.SetViewportScale(0, 0, 0, 0);

  {
    matrix4_t matrix;
    MatrixSetIdentity(matrix);
    host_.SetFixedFunctionModelViewMatrix(matrix);
    host_.SetFixedFunctionProjectionMatrix(matrix);
  }
  host_.PrepareDraw(0xFF251135);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100001);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
    Pushbuffer::End();
  }

  host_.SetBlend(false);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  auto draw_square = [this](float ox, float oy, uint32_t w_bits, XYScale mode) {
    float scale = 1.f;
    if (mode == XYScale::BY_W) {
      scale = BitsToFloat(w_bits);
    } else if (mode == XYScale::BY_2_POW_NEG_64) {
      scale = 0x1p-64f;
    }
    const float left = ox - kHalfSize;
    const float right = ox + kHalfSize;
    const float top = oy - kHalfSize;
    const float bottom = oy + kHalfSize;
    const float xs[4] = {left, right, right, left};
    const float ys[4] = {top, top, bottom, bottom};
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    for (uint32_t i = 0; i < 4; ++i) {
      PushVertexRaw(FloatToBits(xs[i] * scale), FloatToBits(ys[i] * scale), 0, w_bits);
    }
    host_.End();
  };

  for (uint32_t i = 0; i < cells.size(); ++i) {
    const uint32_t col = i % kCellsPerRow;
    const uint32_t row = i / kCellsPerRow;
    const float ox = kCellCenterX[col] - kViewportOffsetX;
    const float oy = kCellCenterY[row] - kViewportOffsetY;

    host_.SetDiffuse(0.25f, 0.25f, 0.25f, 1.f);
    draw_square(ox, oy, 0x3F800000, XYScale::UNSCALED);
    host_.SetDiffuse(0.f, 1.f, 1.f, 1.f);
    draw_square(ox, oy, cells[i].bits, xy_scale);

    const uint32_t text_col = static_cast<uint32_t>((kCellCenterX[col] - 60.f) / 10.f);
    pb_printat(kLabelTextRows[row], text_col, "%s", cells[i].label);
    pb_printat(kLabelTextRows[row] + 1, text_col, "0x%08X", static_cast<unsigned>(cells[i].bits));
  }

  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    auto is_cyan = [fb, pitch_pixels](float x, float y) {
      return (fb[static_cast<uint32_t>(y) * pitch_pixels + static_cast<uint32_t>(x)] & 0xFFFFFF) == 0x00FFFF;
    };
    for (uint32_t i = 0; i < cells.size(); ++i) {
      const uint32_t col = i % kCellsPerRow;
      const uint32_t row = i / kCellsPerRow;
      const float cx = kCellCenterX[col];
      const float cy = kCellCenterY[row];
      const uint32_t text_col = static_cast<uint32_t>((cx - 60.f) / 10.f);
      pb_printat(kLabelTextRows[row] + 2, text_col, "%d%d%d", is_cyan(cx, cy), is_cyan(cx + kHalfSize - 4.f, cy),
                 is_cyan(cx + kHalfSize + 4.f, cy));
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Cyan: test w, gray: w=1. Flags: center, inside, outside");
  pb_draw_text_screen();

  FinishDraw(name);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                   NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                   NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
  Pushbuffer::End();
  host_.SetupControl0();
  host_.SetBlend();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetDefaultViewportAndFixedFunctionMatrices();
}

void FFWExceptionalTests::TestUserRange() {
  static constexpr uint32_t kBackground = 0xFF251135;
  host_.SetVertexShaderProgram(nullptr);
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetViewportOffset(kViewportOffsetX, kViewportOffsetY, 0, 0);
  host_.SetViewportScale(0, 0, 0, 0);
  {
    matrix4_t matrix;
    MatrixSetIdentity(matrix);
    host_.SetFixedFunctionModelViewMatrix(matrix);
    host_.SetFixedFunctionProjectionMatrix(matrix);
  }
  host_.PrepareDraw(kBackground);

  host_.SetBlend(false);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();

  const float kWidth = host_.GetFramebufferWidthF();
  const float kHeight = host_.GetFramebufferHeightF();
  const float kSplit = 160.f;

  // Identity matrices and the viewport offset: a vertex at (x, y) lands at (x + 320, y + 240).
  auto draw_rect = [this](float left, float top, float right, float bottom) {
    const float xs[4] = {left, right, right, left};
    const float ys[4] = {top, top, bottom, bottom};
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    for (uint32_t i = 0; i < 4; ++i) {
      host_.SetVertex(xs[i] - kViewportOffsetX, ys[i] - kViewportOffsetY, 0.f, 1.f);
    }
    host_.End();
  };
  host_.SetDiffuse(0.f, 1.f, 0.f, 1.f);
  draw_rect(40.f, 80.f, kWidth - 40.f, kSplit - 20.f);

  Pushbuffer::Begin();
  Pushbuffer::Push(
      NV097_SET_TRANSFORM_EXECUTION_MODE,
      MASK(NV097_SET_TRANSFORM_EXECUTION_MODE_MODE, NV097_SET_TRANSFORM_EXECUTION_MODE_MODE_FIXED) |
          MASK(NV097_SET_TRANSFORM_EXECUTION_MODE_RANGE_MODE, NV097_SET_TRANSFORM_EXECUTION_MODE_RANGE_MODE_USER));
  Pushbuffer::End();
  host_.SetDiffuse(1.f, 0.f, 0.f, 1.f);
  draw_rect(0.f, kSplit, kWidth, kHeight);
  host_.SetVertexShaderProgram(nullptr);

  host_.PBKitBusyWait();
  uint32_t changed = 0;
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    for (uint32_t y = static_cast<uint32_t>(kSplit); y < static_cast<uint32_t>(kHeight); ++y) {
      for (uint32_t x = 0; x < static_cast<uint32_t>(kWidth); ++x) {
        changed += (fb[y * pitch_pixels + x] & 0xFFFFFF) != (kBackground & 0xFFFFFF);
      }
    }
  }

  pb_printat(0, 0, "FF_UserRange");
  pb_printat(1, 0, "Green: privileged range. Below: user range (red)");
  pb_printat(14, 0, "Pixels drawn below the band: %u", static_cast<unsigned>(changed));
  pb_draw_text_screen();
  FinishDraw("FF_UserRange");

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::End();
  host_.SetBlend();
  host_.SetDefaultViewportAndFixedFunctionMatrices();
}
