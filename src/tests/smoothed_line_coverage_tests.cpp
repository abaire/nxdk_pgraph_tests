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

namespace {

// Logical (pre-antialiasing) surface size in pixels. Vertical lines occupy the top band and horizontal lines the bottom
// band, so each line's read-back window is disjoint from every other line's window. The width keeps the surface pitch a
// multiple of 64 bytes at every antialiasing scale; a 416-byte pitch froze the hardware.
constexpr uint32_t kSurfaceWidth = 112;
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
 * width 2 line in the same way (two offsets per text row). On antialiased surfaces each cell lists every sample of the
 * 3 pixel window along the axis across the line: V cells have 6 bytes on both AA pages, H cells have 3 bytes on the
 * 2x1 page and 6 on the 2x2 page.
 *
 * Coverage is computed per pixel, and every sample of a pixel stores the same byte. A pixel with n/8 coverage stores
 * 32n - 1 (00 for no coverage, FF for full). Horizontal lines behave as a one-pixel box centred on y, with pixel y
 * covering [y, y+1). Vertical lines behave as the same box centred on x + 1/8, so a vertical line at offset k stores
 * what a horizontal line stores at offset k + 1.
 *
 * @tc SmoothedLine_NonAA
 *   Non-antialiased (AA_CENTER_1) surface. Bytes for pixels x0-1, x0, x0+1 (V) or y0-1, y0, y0+1 (H) at k = 0..7:
 *     V w1: 5F 9F 00, 3F BF 00, 1F DF 00, 00 FF 00, 00 DF 1F, 00 BF 3F, 00 9F 5F, 00 7F 7F.
 *     H w1: 7F 7F 00, 5F 9F 00, 3F BF 00, 1F DF 00, 00 FF 00, 00 DF 1F, 00 BF 3F, 00 9F 5F.
 *     V w2: DF FF 1F, BF FF 3F, 9F FF 5F, 7F FF 7F, 5F FF 9F, 3F FF BF, 1F FF DF, 00 FF FF.
 *
 * @tc SmoothedLine_AA2x1
 *   CenterCorner2 surface (2 samples across each pixel, 1 down). Both samples of each pixel store the NonAA byte of
 *   that pixel, e.g. V w1 at k = 0 reads 5F 5F 9F 9F 00 00 and V w2 at k = 0 reads DF DF FF FF 1F 1F. H w1 cells match
 *   the NonAA page exactly.
 *
 * @tc SmoothedLine_AA2x2
 *   SquareOffset4 surface (2 samples across and 2 down each pixel). V cells match the 2x1 page. Both sample rows of
 *   each pixel of a horizontal line store the NonAA byte of that pixel, e.g. H w1 at k = 0 reads 7F 7F 7F 7F 00 00.
 *
 * Each page clears colour and depth itself and sets every state it depends on. It restores the line width, line
 * smoothing and smoothing control; depth test stays disabled and blending is left to RenderToSurfaceEnd.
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
