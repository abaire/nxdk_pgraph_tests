#include "ff_w_exceptional_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <memory>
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

// Pushes NV097_SET_VERTEX4F with raw dwords and compares the words that were written to the pushbuffer with the
// intended ones. Returns false if any differs.
bool PushVertexRaw(uint32_t x_bits, uint32_t y_bits, uint32_t z_bits, uint32_t w_bits) {
  uint32_t* start = pb_begin();
  uint32_t* p = pb_push4(start, NV097_SET_VERTEX4F, x_bits, y_bits, z_bits, w_bits);
  const volatile uint32_t* written = start + 1;
  const bool intact = written[0] == x_bits && written[1] == y_bits && written[2] == z_bits && written[3] == w_bits;
  pb_end(p);
  return intact;
}

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc FF_W_Denormal
 *   Fixed function pipeline with identity model view and projection matrices, viewport offset (320, 240), texture
 *   perspective enabled and no texture. Eight flat quads are drawn in a 4x2 grid, one per w value, each centered at the
 *   cell center c and with half size 36 pixels. The clip space corner is (c + o) * w, so for any w the x / w and y / w
 *   of a correctly divided corner is c + o. Every corner of a quad has the same w. Before each quad, a dark gray
 *   reference square of the same size is drawn with w = 1, so the cyan quad covers it exactly if the divide behaves as
 *   a plain division. The top row uses the positive w values 2^-127, 2^-139, 2^-149 (smallest denormal) and 0x007FFFFF
 *   (largest denormal); the bottom row uses the same values with the sign bit set. Labels give the w value, and the
 *   raw bits are printed below. The size of each cyan quad relative to the gray square shows what scale the
 *   hardware divided by.
 *
 * @tc FF_W_NaN
 *   As FF_W_Denormal, but w is NaN. The x and y clip coordinates are the plain offsets from the cell center (not scaled
 *   by w) so that only w is a NaN. The top row uses the NaN bit patterns 0x7FC00000, 0x7F800001, 0x7FFFFFFF and
 *   0x7FA00000; the bottom row uses the same patterns with the sign bit set.
 *
 * @tc FF_W_Threshold
 *   As FF_W_Denormal with w = 2^-65, 2^-64, 2^-63 and 2^-62 in the top row and their negatives in the bottom row. The
 *   gray reference square is drawn with w = 1 and is covered exactly only if the divide uses the unclamped w.
 *
 * @tc FF_W_Large
 *   As FF_W_Denormal with w = 2^63, 2^64, 2^65 and 2^100 in the top row and their negatives in the bottom row (the
 *   clip coordinates stay finite: (c + o) * 2^100 < 2^128).
 *
 * The w value is pushed as a raw dword (NV097_SET_VERTEX4F written directly), so no host float operation can change the
 * bit pattern. The test reads the dwords back from the pushbuffer memory right after writing them and prints "pb!" next
 * to a cell if any differs from the intended bits. It also reads the framebuffer and prints three flags per cell:
 * whether the center pixel, a pixel 4 pixels inside the right edge of the reference square and a pixel 4 pixels outside
 * it are the cyan of the test quad ("1" if cyan). A correctly divided quad reads 1 1 0.
 *
 * Each page starts from a cleared framebuffer and sets the viewport offset, matrices, control flags and combiner
 * itself.
 */
FFWExceptionalTests::FFWExceptionalTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "FF w exceptional", config) {
  tests_["FF_W_Denormal"] = [this]() { Test("FF_W_Denormal", kDenormalCells, true); };
  tests_["FF_W_NaN"] = [this]() { Test("FF_W_NaN", kNaNCells, false); };
  tests_["FF_W_Threshold"] = [this]() { Test("FF_W_Threshold", kThresholdCells, true); };
  tests_["FF_W_Large"] = [this]() { Test("FF_W_Large", kLargeCells, true); };
}

void FFWExceptionalTests::Initialize() { TestSuite::Initialize(); }

void FFWExceptionalTests::Test(const std::string& name, const std::vector<Cell>& cells, bool scale_xy_by_w) {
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

  bool bits_intact = true;
  auto draw_square = [this, &bits_intact](float ox, float oy, uint32_t w_bits, bool scale) {
    const float w = BitsToFloat(w_bits);
    const float left = ox - kHalfSize;
    const float right = ox + kHalfSize;
    const float top = oy - kHalfSize;
    const float bottom = oy + kHalfSize;
    const float xs[4] = {left, right, right, left};
    const float ys[4] = {top, top, bottom, bottom};
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    for (uint32_t i = 0; i < 4; ++i) {
      bits_intact &=
          PushVertexRaw(FloatToBits(scale ? xs[i] * w : xs[i]), FloatToBits(scale ? ys[i] * w : ys[i]), 0, w_bits);
    }
    host_.End();
  };

  bool intact[8] = {};
  for (uint32_t i = 0; i < cells.size(); ++i) {
    const uint32_t col = i % kCellsPerRow;
    const uint32_t row = i / kCellsPerRow;
    const float ox = kCellCenterX[col] - kViewportOffsetX;
    const float oy = kCellCenterY[row] - kViewportOffsetY;

    host_.SetDiffuse(0.25f, 0.25f, 0.25f, 1.f);
    draw_square(ox, oy, 0x3F800000, false);
    host_.SetDiffuse(0.f, 1.f, 1.f, 1.f);
    bits_intact = true;
    draw_square(ox, oy, cells[i].bits, scale_xy_by_w);
    intact[i] = bits_intact;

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
      pb_printat(kLabelTextRows[row] + 2, text_col, "%d%d%d%s", is_cyan(cx, cy), is_cyan(cx + kHalfSize - 4.f, cy),
                 is_cyan(cx + kHalfSize + 4.f, cy), intact[i] ? "" : " pb!");
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Cyan = test w, gray = w 1 reference. Flags: center, inside, outside");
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
