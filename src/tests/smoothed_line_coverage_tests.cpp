#include "smoothed_line_coverage_tests.h"

#include <pbkit/pbkit.h>
#include <xboxkrnl/xboxkrnl.h>

#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "debug_output.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "third_party/gpu_m2m.h"
#include "vertex_buffer.h"

namespace {

// Logical (pre-antialiasing) surface size in pixels. Vertical lines occupy the top band and horizontal lines the bottom
// band, so each line's read-back window is disjoint from every other line's window.
constexpr uint32_t kSurfaceWidth = 104;
constexpr uint32_t kSurfaceHeight = 76;
// Vertical lines span these pixel rows, horizontal lines these pixel columns.
constexpr uint32_t kLineFirstRow = 2;
constexpr uint32_t kLineLastRow = 30;
constexpr uint32_t kLineFirstCol = 2;
constexpr uint32_t kLineLastCol = 101;
// Pixel row read across the vertical lines, pixel column read across the horizontal lines.
constexpr uint32_t kReadRow = 16;
constexpr uint32_t kReadCol = 24;
// NV097_SET_LINE_WIDTH is 6.3 fixed point: 1 pixel is 0x08.
constexpr uint32_t kLineWidth1 = 1 << 3;
constexpr uint32_t kLineWidth2 = 2 << 3;
constexpr uint32_t kDefaultLineWidth = 1 << 3;
constexpr uint32_t kNumOffsets = 8;

// Width 1 vertical lines: pixel column 3 + 6k, drawn at x = column + k/8.
constexpr uint32_t Vertical1Column(uint32_t k) { return 3 + 6 * k; }
// Width 2 vertical lines: pixel column 55 + 6k, drawn at x = column + k/8.
constexpr uint32_t Vertical2Column(uint32_t k) { return 55 + 6 * k; }
// Width 1 horizontal lines: pixel row 36 + 5k, drawn at y = row + k/8.
constexpr uint32_t Horizontal1Row(uint32_t k) { return 36 + 5 * k; }
constexpr float SubPixel(uint32_t k) { return static_cast<float>(k) / 8.f; }

void AppendByte(std::string &out, uint8_t value) {
  char buf[4];
  snprintf(buf, sizeof(buf), "%02X ", value);
  out += buf;
}

void AppendOffsetLabel(std::string &out, uint32_t k) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%u/8 ", k);
  out += buf;
}

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * Every page renders into an A8R8G8B8 surface with NV097_SET_LINE_SMOOTH_ENABLE set, NV097_SET_SMOOTHING_CONTROL
 * multisample enable clear (so SMOOTHING_CONTROL[3:0] = 0), and SRC_ALPHA / ONE_MINUS_SRC_ALPHA blending over a black
 * clear. White lines therefore store their coverage as the colour, so the stored byte is the coverage of the line
 * (the blue byte is read; all three colour channels are equal). The surface is read back with M2M before any
 * downsample, so each byte is one raw sample. The line layout is:
 *   - width 1 vertical lines at x = 3 + 6k + k/8 (k = 0..7), covering pixel columns x0-1 .. x0+1,
 *   - width 1 horizontal lines at y = 36 + 5k + k/8, covering pixel rows y0-1 .. y0+1,
 *   - one row of width 2 vertical lines at x = 55 + 6k + k/8, covering pixel columns x0-1 .. x0+1.
 * Vertical lines run over rows 2..30 and horizontal lines over columns 2..101, so no two lines' read-back windows
 * touch. Each page prints, per offset k/8: the stored bytes of the vertical width 1 line across pixel row 16 (V), the
 * stored bytes of the horizontal width 1 line down pixel column 24 (H), and then, in the lower block, the vertical
 * width 2 line in the same way (two offsets per text row). On antialiased surfaces the cells contain every sample of
 * the pixel window, so a 2x1 cell has 6 bytes (2 per pixel across), a 2x2 cell has 6 bytes too, and a 2x2 H cell has 6
 * bytes (2 per pixel down).
 *
 * Prediction of a one-sample box filter. Sample i of a surface covers [i, i+1) in sample units, and s samples span one
 * pixel along the axis across the line (s = 1 on the non-AA surface and along y on the 2x1 surface; s = 2 along x on
 * the 2x1 surface and along x and y on the 2x2 surface). The line occupies [s(c - w/2), s(c + w/2)] in sample units,
 * with c = x0 + f its centre (f = k/8) and w its width in pixels, assuming pixel x covers [x, x+1). The predicted
 * stored byte of a sample is 255 times the length of the overlap of that interval with the sample's [i, i+1), before
 * rounding.
 *
 * @tc SmoothedLine_NonAA
 *   Non-antialiased (AA_CENTER_1) surface. In pixel units, the one-sample box predicts a width 1 vertical line at
 *   offset f = k/8 covers pixel columns x0-1, x0, x0+1 with coverage (0.5-f, 0.5+f, 0) for k <= 4 and
 *   (0, 1.5-f, f-0.5) for k >= 4. The stored bytes are therefore about 80 80 00 at k = 0, 60 9F 00 at k = 1,
 *   40 BF 00 at k = 2, 20 DF 00 at k = 3, 00 FF 00 at k = 4, 00 DF 20 at k = 5, 00 BF 40 at k = 6, and 00 9F 60 at
 *   k = 7. Width 2 vertical lines cover (1-f, 1, f): FF FF 00 at k = 0, DF FF 20 at k = 1, and so on. Horizontal
 *   width 1 lines have the same bytes down pixel rows y0-1 .. y0+1. If the hardware stores a different coverage
 *   function (for example one that is sharper, wider, or split between pixels in another proportion), the printed
 *   bytes show which.
 *
 * @tc SmoothedLine_AA2x1
 *   CenterCorner2 surface (2 samples across each pixel, 1 down). AntiAliasedSurfaceLS_0001.0 (line_width_tests.cpp)
 *   shows smoothed lines identical on all three surfaces after the downsample, which points to per-pixel coverage. If
 *   so, both samples of a pixel store the NonAA byte of that pixel: 80 80 80 80 00 00 for a width 1 vertical line at
 *   k = 0. A per-sample box (the prediction above with s = 2) would give 00 FF FF 00 00 00 instead, with partial
 *   samples at the edges of the footprint at other offsets. Horizontal width 1 lines have s = 1 down the surface, so
 *   their 3 bytes match the NonAA prediction either way.
 *
 * @tc SmoothedLine_AA2x2
 *   SquareOffset4 surface (2 samples across and 2 down each pixel). Under per-pixel coverage, vertical lines read as on
 *   the 2x1 page, and both sample rows of each pixel of a horizontal line store the NonAA byte of that pixel: at
 *   k = 0, the 6 bytes are 80 80 80 80 00 00. Under a per-sample box, horizontal lines also follow the s = 2 rule
 *   down the surface, so their 6 bytes differ between the two sample rows of one pixel.
 *
 * Each page clears colour and depth itself, sets every state it depends on, and restores what it changed.
 */
SmoothedLineCoverageTests::SmoothedLineCoverageTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Smoothed line coverage", config) {
  tests_["SmoothedLine_NonAA"] = [this]() { Test("SmoothedLine_NonAA", TestHost::AA_CENTER_1); };
  tests_["SmoothedLine_AA2x1"] = [this]() { Test("SmoothedLine_AA2x1", TestHost::AA_CENTER_CORNER_2); };
  tests_["SmoothedLine_AA2x2"] = [this]() { Test("SmoothedLine_AA2x2", TestHost::AA_SQUARE_OFFSET_4); };
}

void SmoothedLineCoverageTests::Test(const std::string &name, TestHost::AntiAliasingSetting aa) {
  uint32_t sx = 1;
  uint32_t sy = 1;
  switch (aa) {
    case TestHost::AA_CENTER_CORNER_2:
      sx = 2;
      break;

    case TestHost::AA_SQUARE_OFFSET_4:
      sx = 2;
      sy = 2;
      break;

    default:
      break;
  }

  const uint32_t pitch = kSurfaceWidth * sx * 4;
  const uint32_t rows = kSurfaceHeight * sy;
  const uint32_t size = pitch * rows;
  uint8_t *color = host_.GetTextureMemoryForStage(0);
  uint8_t *zeta = host_.GetTextureMemoryForStage(1);

  // Fill every sample with opaque black from the CPU too, so the read-back does not depend on how the clear rectangle
  // is scaled on antialiased surfaces.
  auto color_words = reinterpret_cast<uint32_t *>(color);
  for (uint32_t i = 0; i < size / 4; ++i) {
    color_words[i] = 0xFF000000;
  }

  host_.PrepareDraw(0xFF202224);

  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.DisableTextureStages();
  host_.SetupTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  host_.RenderToSurfaceStart(color, TestHost::SCF_A8R8G8B8, zeta, TestHost::SZF_Z24S8, kSurfaceWidth, kSurfaceHeight,
                             false, 0, 0, 0, 0, aa);
  // RenderToSurfaceStart over-allocates the pitch for SQUARE_OFFSET_4, use the minimum pitch as a title would.
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_SURFACE_PITCH,
                   SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, pitch) | SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, pitch));
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LINE_SMOOTH_ENABLE, true);
  Pushbuffer::End();
  host_.SetSmoothingControl(false);
  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
                 NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_SRC_ALPHA);
  host_.ClearColorRegion(0xFF000000, 0, 0, kSurfaceWidth, kSurfaceHeight);
  host_.ClearDepthStencilRegion(0xFFFFFFFF, 0, 0, 0, kSurfaceWidth, kSurfaceHeight);

  host_.SetDiffuse(0xFFFFFFFF);
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LINE_WIDTH, kLineWidth1);
    Pushbuffer::End();

    host_.Begin(TestHost::PRIMITIVE_LINES);
    for (uint32_t k = 0; k < kNumOffsets; ++k) {
      const float x = static_cast<float>(Vertical1Column(k)) + SubPixel(k);
      host_.SetVertex(x, static_cast<float>(kLineFirstRow), 0.1f, 1.f);
      host_.SetVertex(x, static_cast<float>(kLineLastRow), 0.1f, 1.f);
    }
    for (uint32_t k = 0; k < kNumOffsets; ++k) {
      const float y = static_cast<float>(Horizontal1Row(k)) + SubPixel(k);
      host_.SetVertex(static_cast<float>(kLineFirstCol), y, 0.1f, 1.f);
      host_.SetVertex(static_cast<float>(kLineLastCol), y, 0.1f, 1.f);
    }
    host_.End();
  }
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LINE_WIDTH, kLineWidth2);
    Pushbuffer::End();

    host_.Begin(TestHost::PRIMITIVE_LINES);
    for (uint32_t k = 0; k < kNumOffsets; ++k) {
      const float x = static_cast<float>(Vertical2Column(k)) + SubPixel(k);
      host_.SetVertex(x, static_cast<float>(kLineFirstRow), 0.1f, 1.f);
      host_.SetVertex(x, static_cast<float>(kLineLastRow), 0.1f, 1.f);
    }
    host_.End();
  }

  host_.RenderToSurfaceEnd();
  host_.PBKitBusyWait();

  // Restore the line state that this page changed.
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LINE_WIDTH, kDefaultLineWidth);
  Pushbuffer::Push(NV097_SET_LINE_SMOOTH_ENABLE, false);
  Pushbuffer::End();
  host_.SetSmoothingControl(true);

  // Read the raw samples before any downsample, using M2M as the other readback tests do.
  auto buf = static_cast<uint8_t *>(MmAllocateContiguousMemoryEx(size, 0, MAXRAM, 0, PAGE_READWRITE));
  ASSERT(buf && "Failed to allocate contiguous buffer for color readback");
  ASSERT(gpum_copy(buf, color, size) && "Failed to copy color buffer with M2M");

  // Blue byte of the stored colour for the sample at (column, row) in sample units.
  auto stored = [buf, pitch](uint32_t column, uint32_t row) -> uint8_t { return buf[row * pitch + column * 4]; };
  // Bytes across a vertical line at pixel column x0 (pixels x0-1 .. x0+1, every sample) on sample row kReadRow * sy.
  auto vertical_cell = [&](uint32_t x0) {
    std::string cell;
    for (uint32_t column = (x0 - 1) * sx; column < (x0 + 2) * sx; ++column) {
      AppendByte(cell, stored(column, kReadRow * sy));
    }
    return cell;
  };
  // Bytes down a horizontal line at pixel row y0 (pixels y0-1 .. y0+1, every sample) on sample column kReadCol * sx.
  auto horizontal_cell = [&](uint32_t y0) {
    std::string cell;
    for (uint32_t row = (y0 - 1) * sy; row < (y0 + 2) * sy; ++row) {
      AppendByte(cell, stored(kReadCol * sx, row));
    }
    return cell;
  };

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "%s", "off  V w1 (cols x0-1..x0+1)  H w1 (rows y0-1..y0+1)");
  for (uint32_t k = 0; k < kNumOffsets; ++k) {
    std::string line;
    AppendOffsetLabel(line, k);
    line += vertical_cell(Vertical1Column(k));
    line += " ";
    line += horizontal_cell(Horizontal1Row(k));
    pb_printat(2 + k, 0, "%s", line.c_str());
  }

  pb_printat(10, 0, "%s", "off  V w2 (cols x0-1..x0+1), two offsets per row");
  for (uint32_t k = 0; k < kNumOffsets; k += 2) {
    std::string line;
    AppendOffsetLabel(line, k);
    line += vertical_cell(Vertical2Column(k));
    line += "  ";
    AppendOffsetLabel(line, k + 1);
    line += vertical_cell(Vertical2Column(k + 1));
    pb_printat(11 + k / 2, 0, "%s", line.c_str());
  }
  pb_printat(15, 0, "%ux%u samples per pixel, bytes in hex, B channel", sx, sy);

  MmFreeContiguousMemory(buf);

  pb_draw_text_screen();
  FinishDraw(name);
}
