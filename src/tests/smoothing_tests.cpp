#include "smoothing_tests.h"

#include <pbkit/pbkit.h>

#include "debug_output.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "vertex_buffer.h"

static constexpr bool kMultisampleValues[] = {false, true};

// Logical (pre-antialiasing) dimensions of each surface rendered by the smoothing control tests.
static constexpr uint32_t kSmoothingCellWidth = 64;
static constexpr uint32_t kSmoothingCellHeight = 32;
static constexpr uint32_t kSmoothingCellInset = 4;
static constexpr uint32_t kSmoothingCellColumns = 4;
static constexpr uint32_t kSmoothingCellRows = 4;
static constexpr uint32_t kSmoothingNumCells = kSmoothingCellColumns * kSmoothingCellRows;
// Maximum SmoothingCell::surface_row_offset.
static constexpr uint32_t kSmoothingMaxSurfaceRowOffset = 1;
// Each cell's backing surface is displayed in a region of this size, regardless of the antialiasing mode.
static constexpr uint32_t kSmoothingCellDisplayWidth = kSmoothingCellWidth * 2;
static constexpr uint32_t kSmoothingCellDisplayHeight = kSmoothingCellHeight * 2;
// Text grid placement of each cell label. The cell is displayed in the text row immediately below the label.
static constexpr uint32_t kSmoothingLabelFirstRow = 1;
static constexpr uint32_t kSmoothingLabelRowStride = 4;
static constexpr uint32_t kSmoothingLabelFirstCol = 2;
static constexpr uint32_t kSmoothingLabelColStride = 15;
// SetDiffuse(uint32_t) takes ABGR. These render as blue (RGB 0x2040A0) and yellow (RGB 0xF0E040) respectively.
static constexpr uint32_t kSmoothingBackgroundColor = 0xFFA04020;
static constexpr uint32_t kSmoothingForegroundBGR = 0x0040E0F0;

static void GetAAScale(TestHost::AntiAliasingSetting aa, uint32_t &scale_x, uint32_t &scale_y) {
  switch (aa) {
    case TestHost::AA_CENTER_CORNER_2:
      scale_x = 2;
      scale_y = 1;
      break;

    case TestHost::AA_SQUARE_OFFSET_4:
      scale_x = 2;
      scale_y = 2;
      break;

    default:
      scale_x = 1;
      scale_y = 1;
      break;
  }
}

static constexpr SmoothingTests::PixelSampleMasks kAllSamples = {0xF, 0xF, 0xF, 0xF};

//! Formats pixel masks as "<top left> <top right> <bottom left> <bottom right>".
static void FormatPixelMasks(char *buf, size_t size, const char *prefix,
                             const SmoothingTests::PixelSampleMasks &masks) {
  snprintf(buf, size, "%s%X %X %X %X", prefix, masks.top_left, masks.top_right, masks.bottom_left, masks.bottom_right);
}

static std::vector<SmoothingTests::SmoothingCell> SampleMaskCells(bool multisample,
                                                                  const SmoothingTests::PixelSampleMasks *masks) {
  std::vector<SmoothingTests::SmoothingCell> ret;
  char label[16];
  for (uint32_t i = 0; i < kSmoothingNumCells; ++i) {
    FormatPixelMasks(label, sizeof(label), "", masks[i]);
    ret.push_back({label, multisample, false, false, masks[i], 0xFF, false, false});
  }
  return ret;
}

static std::vector<SmoothingTests::SmoothingCell> SampleMaskBitCells(bool multisample) {
  // Each row enables a single bit of one pixel's mask: top left, top right, bottom left, bottom right pixel.
  static constexpr SmoothingTests::PixelSampleMasks kMasks[kSmoothingNumCells] = {
      {0x1, 0, 0, 0}, {0x2, 0, 0, 0}, {0x4, 0, 0, 0}, {0x8, 0, 0, 0}, {0, 0x1, 0, 0}, {0, 0x2, 0, 0},
      {0, 0x4, 0, 0}, {0, 0x8, 0, 0}, {0, 0, 0x1, 0}, {0, 0, 0x2, 0}, {0, 0, 0x4, 0}, {0, 0, 0x8, 0},
      {0, 0, 0, 0x1}, {0, 0, 0, 0x2}, {0, 0, 0, 0x4}, {0, 0, 0, 0x8},
  };
  return SampleMaskCells(multisample, kMasks);
}

static std::vector<SmoothingTests::SmoothingCell> SampleMaskComboCells() {
  static constexpr SmoothingTests::PixelSampleMasks kMasks[kSmoothingNumCells] = {
      {0x0, 0x0, 0x0, 0x0}, {0x3, 0x0, 0x0, 0x0}, {0x5, 0x0, 0x0, 0x0}, {0x9, 0x0, 0x0, 0x0},
      {0x6, 0x0, 0x0, 0x0}, {0xA, 0x0, 0x0, 0x0}, {0xC, 0x0, 0x0, 0x0}, {0xF, 0x0, 0x0, 0x0},
      {0x0, 0xF, 0x0, 0x0}, {0x0, 0x0, 0xF, 0x0}, {0x0, 0x0, 0x0, 0xF}, {0x0, 0xF, 0xF, 0xF},
      {0x1, 0x1, 0x1, 0x1}, {0x2, 0x2, 0x2, 0x2}, {0x4, 0x4, 0x4, 0x4}, {0x8, 0x8, 0x8, 0x8},
  };
  return SampleMaskCells(true, kMasks);
}

static std::vector<SmoothingTests::SmoothingCell> AlphaToCoverageCells(bool multisample, bool alpha_opaque) {
  std::vector<SmoothingTests::SmoothingCell> ret;
  char label[16];
  for (uint32_t i = 0; i < kSmoothingNumCells; ++i) {
    const uint32_t alpha = i * 0x11;
    snprintf(label, sizeof(label), "a=0x%02X", alpha);
    ret.push_back({label, multisample, true, alpha_opaque, kAllSamples, alpha, alpha_opaque, false});
  }
  return ret;
}

static std::vector<SmoothingTests::SmoothingCell> AlphaOpaqueCells(bool multisample) {
  static constexpr uint32_t kAlphas[kSmoothingCellColumns] = {0x00, 0x40, 0x80, 0xC0};
  struct RowConfig {
    bool alpha_opaque;
    bool blend;
    bool show_alpha;
  };
  static constexpr RowConfig kRows[kSmoothingCellRows] = {
      {false, false, true},
      {true, false, true},
      {false, true, false},
      {true, true, false},
  };

  std::vector<SmoothingTests::SmoothingCell> ret;
  char label[16];
  for (auto &row : kRows) {
    for (auto alpha : kAlphas) {
      snprintf(label, sizeof(label), "%s %s 0x%02X", row.show_alpha ? "A" : "RGB", row.alpha_opaque ? "On" : "Off",
               alpha);
      ret.push_back({label, multisample, false, row.alpha_opaque, kAllSamples, alpha, row.blend, row.show_alpha});
    }
  }
  return ret;
}

static std::string MakeTestName(bool multisample) {
  char buf[64] = {0};
  snprintf(buf, sizeof(buf), "0x%08X", TestHost::MakeSmoothingControl(multisample));
  return buf;
}

static std::vector<SmoothingTests::SmoothingCell> SampleMaskOriginCells() {
  // Bit 0 of a single pixel's mask: top left, top right, bottom left, bottom right pixel of each 2x2 block.
  static constexpr SmoothingTests::PixelSampleMasks kMasks[kSmoothingCellColumns] = {
      {0x1, 0, 0, 0},
      {0, 0x1, 0, 0},
      {0, 0, 0x1, 0},
      {0, 0, 0, 0x1},
  };
  struct RowConfig {
    const char *label;
    uint32_t foreground_offset;
    uint32_t clip_origin;
    uint32_t surface_row_offset;
  };
  static constexpr RowConfig kRows[kSmoothingCellRows] = {
      {"Base", 0, 0, 0},
      {"Geom", 1, 0, 0},
      {"Clip", 0, 1, 0},
      {"Addr", 0, 0, 1},
  };

  std::vector<SmoothingTests::SmoothingCell> ret;
  char label[16];
  for (auto &row : kRows) {
    for (auto &masks : kMasks) {
      char prefix[8];
      snprintf(prefix, sizeof(prefix), "%s ", row.label);
      FormatPixelMasks(label, sizeof(label), prefix, masks);
      SmoothingTests::SmoothingCell cell{label, true, false, false, masks, 0xFF, false, false};
      cell.foreground_offset = row.foreground_offset;
      cell.clip_origin = row.clip_origin;
      cell.surface_row_offset = row.surface_row_offset;
      ret.push_back(cell);
    }
  }
  return ret;
}

static std::vector<SmoothingTests::SmoothingCell> MultisampleEdgeCells() {
  static constexpr SmoothingTests::CellShape kShapes[kSmoothingCellColumns] = {
      SmoothingTests::SHAPE_SHALLOW_TRIANGLE,
      SmoothingTests::SHAPE_DIAGONAL_TRIANGLE,
      SmoothingTests::SHAPE_STEEP_TRIANGLE,
      SmoothingTests::SHAPE_SLIVER_TRIANGLE,
  };
  struct RowConfig {
    const char *label;
    bool multisample;
    bool poly_smooth;
  };
  static constexpr RowConfig kRows[kSmoothingCellRows] = {
      {"MS", true, false},
      {"NoMS", false, false},
      {"MS PS", true, true},
      {"NoMS PS", false, true},
  };

  std::vector<SmoothingTests::SmoothingCell> ret;
  for (auto &row : kRows) {
    for (auto shape : kShapes) {
      ret.push_back({row.label, row.multisample, false, false, kAllSamples, 0xFF, true, false, shape, row.poly_smooth});
    }
  }
  return ret;
}

/**
 * Initializes the test suite and creates test cases.
 *
 * The 0x* tests set NV097_SET_SMOOTHING_CONTROL to the value in the test name, enable SRC_ALPHA, ONE_MINUS_SRC_ALPHA
 * blending, then draw the same set of primitives (points, a line loop, triangles, a quad strip, a triangle fan, and a
 * polygon, with per-vertex colors from a fixed palette) into each quadrant of the framebuffer:
 *  - Top left: NV097_SET_LINE_SMOOTH_ENABLE and NV097_SET_POLY_SMOOTH_ENABLE both disabled.
 *  - Top right ("LS"): NV097_SET_LINE_SMOOTH_ENABLE enabled.
 *  - Bottom left ("PS"): NV097_SET_POLY_SMOOTH_ENABLE enabled.
 *  - Bottom right ("LSPS"): both enabled.
 *
 * @tc 0xFFFF0000
 *  Smoothing control with the multisample enable bit cleared and a full sample mask. Line smoothing antialiases the
 *  lines in the LS and LSPS quadrants, and polygon smoothing antialiases polygon edges in the PS and LSPS quadrants,
 *  leaving visible seams along edges shared by adjacent triangles.
 *
 * @tc 0xFFFF0001
 *  Smoothing control with the multisample enable bit set and a full sample mask (the pbkit initialization value). The
 *  LS, PS, and LSPS quadrants are nearly identical to the unsmoothed quadrant; NV097_SET_LINE_SMOOTH_ENABLE and
 *  NV097_SET_POLY_SMOOTH_ENABLE have no visible effect. Unsmoothed lines cover slightly more pixels than in
 *  0xFFFF0000, see UnsmoothedLineCoverage.
 *
 * @tc AlphaOpaqueCenter1
 *  Renders a 4x4 grid of 64x32 surfaces using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_1. Each surface is filled
 *  with an opaque blue quad using the default smoothing control (0xFFFF0001), then a yellow quad inset by 4 pixels is
 *  drawn with NV097_SET_SMOOTHING_CONTROL set to multisample enable and a full sample mask. The diffuse alpha of the
 *  yellow quad is 0x00, 0x40, 0x80, and 0xC0 from left to right. Rows 1 and 3 leave
 *  NV097_SET_SMOOTHING_CONTROL_ALPHA_OPAQUE_ENABLE cleared ("Off"), rows 2 and 4 set it ("On"). Rows 1 and 2 are
 *  drawn with blending disabled and display the alpha channel of the backing surface as greyscale ("A"). Rows 3 and 4
 *  are drawn with SRC_ALPHA, ONE_MINUS_SRC_ALPHA blending and display the color channels ("RGB").
 *
 *  With alpha opaque off, the stored alpha matches the diffuse alpha and the blended color is a mix of yellow and blue.
 *  With alpha opaque on, the stored alpha is 0xFF and the blended result is opaque yellow for every input alpha, so
 *  alpha is replaced before blending.
 *
 * @tc AlphaOpaqueCenterCorner2
 *  As AlphaOpaqueCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_CORNER_2 (128x32 backing surfaces). The
 *  output is identical to AlphaOpaqueCenter1.
 *
 * @tc AlphaOpaqueNoMSSquareOffset4
 *  As AlphaOpaqueSquareOffset4, but with the multisample enable bit of NV097_SET_SMOOTHING_CONTROL cleared. The output
 *  is identical to AlphaOpaqueSquareOffset4; alpha opaque does not depend on the multisample enable bit.
 *
 * @tc AlphaOpaqueSquareOffset4
 *  As AlphaOpaqueCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_SQUARE_OFFSET_4 (128x64 backing surfaces). The
 *  output is identical to AlphaOpaqueCenter1.
 *
 * @tc AlphaToCoverageAndOpaqueSquareOffset4
 *  As AlphaToCoverageSquareOffset4, but NV097_SET_SMOOTHING_CONTROL_ALPHA_OPAQUE_ENABLE is also set and the foreground
 *  quad is blended with SRC_ALPHA, ONE_MINUS_SRC_ALPHA. The coverage pattern is identical to
 *  AlphaToCoverageSquareOffset4 and every covered sample is fully yellow, so alpha is forced to 1.0 after coverage is
 *  derived from it and before blending.
 *
 * @tc AlphaToCoverageCenter1
 *  Renders a 4x4 grid of 64x32 surfaces using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_1. Each surface is filled
 *  with an opaque blue quad using the default smoothing control (0xFFFF0001), then a yellow quad inset by 4 pixels is
 *  drawn with blending disabled and NV097_SET_SMOOTHING_CONTROL set to multisample enable, alpha to coverage enable,
 *  and a full sample mask. The diffuse alpha of the yellow quad increases from 0x00 (top left) to 0xFF (bottom right)
 *  in steps of 0x11, as given by each label. The raw backing memory of each surface is displayed with point sampling
 *  in a 128x64 region, so each sample of the antialiased surface is visible.
 *
 *  Alpha to coverage produces an ordered dither over each 2x2 block of pixels. Of the N samples in a block (4 for
 *  CENTER_1, 8 for CENTER_CORNER_2, 16 for SQUARE_OFFSET_4), round(alpha * N / 255) are written. In CENTER_1 pixels
 *  are added in the order top left, bottom right, top right, bottom left within the block, so a=0x22 through 0x55
 *  write one pixel per block, 0x66 through 0x99 two, 0xAA through 0xDD three, and 0xEE and 0xFF all four.
 *
 * @tc AlphaToCoverageCenterCorner2
 *  As AlphaToCoverageCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_CORNER_2 (128x32 backing surfaces).
 *  The right sample of each pixel is filled in the order top left, bottom right, top right, bottom left pixel of the
 *  block before any left samples, so a=0x11 writes one of the 8 samples per block and a=0x77 and 0x88 write all four
 *  right samples.
 *
 * @tc AlphaToCoverageNoMSSquareOffset4
 *  As AlphaToCoverageSquareOffset4, but with the multisample enable bit of NV097_SET_SMOOTHING_CONTROL cleared. The
 *  output is identical to AlphaToCoverageSquareOffset4; alpha to coverage does not depend on the multisample enable
 *  bit.
 *
 * @tc AlphaToCoverageSquareOffset4
 *  As AlphaToCoverageCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_SQUARE_OFFSET_4 (128x64 backing surfaces).
 *  The bottom right sample of each pixel is filled first, in the order top left, bottom right, top right, bottom left
 *  pixel of the block, followed by the bottom left samples, so a=0x44 writes the bottom right sample of every pixel.
 *
 * @tc MultisampleEdgesCenter1
 *  Renders a 4x4 grid of 64x32 surfaces using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_1. Each surface is filled
 *  with an opaque blue quad using the default smoothing control (0xFFFF0001), then an opaque yellow triangle is drawn
 *  with SRC_ALPHA, ONE_MINUS_SRC_ALPHA blending. Vertices are placed at fractional coordinates. The columns contain,
 *  from left to right, a triangle with shallow edges, a right triangle with a roughly 45 degree hypotenuse, a triangle
 *  with steep edges, and a long thin sliver. Rows 1 and 3 set the multisample enable bit of
 *  NV097_SET_SMOOTHING_CONTROL ("MS"), rows 2 and 4 clear it ("NoMS"). Rows 3 and 4 also enable
 *  NV097_SET_POLY_SMOOTH_ENABLE ("PS"). All rows use a full sample mask. The raw backing memory of each surface is
 *  displayed with point sampling in a 128x64 region, so each sample of the antialiased surface is visible.
 *
 *  With one sample per pixel, the "MS", "NoMS", and "MS PS" rows are identical. In "NoMS PS", polygon smoothing blends
 *  the yellow along the edges of each triangle into the blue background.
 *
 * @tc MultisampleEdgesCenterCorner2
 *  As MultisampleEdgesCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_CORNER_2 (128x32 backing surfaces).
 *  In "MS", some edge pixels have one sample yellow and the other blue. In "NoMS", both samples of every pixel are
 *  always the same, so edges step at pixel rather than sample resolution. "MS PS" is identical to "MS", and in
 *  "NoMS PS" polygon smoothing blends the edges, with both samples of each pixel identical.
 *
 * @tc MultisampleEdgesSquareOffset4
 *  As MultisampleEdgesCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_SQUARE_OFFSET_4 (128x64 backing surfaces).
 *  In "MS", some edge pixels have only some of their four samples yellow. In "NoMS", all four samples of every pixel
 *  are always the same, so edges step at pixel rather than sample resolution. "MS PS" is identical to "MS", and in
 *  "NoMS PS" polygon smoothing blends the edges, with all four samples of each pixel identical.
 *
 * @tc SampleMaskBitsCenter1
 *  Renders a 4x4 grid of 64x32 surfaces using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_1. Each surface is filled
 *  with an opaque blue quad using the default smoothing control (0xFFFF0001), then an opaque yellow quad inset by 4
 *  pixels is drawn with blending disabled and NV097_SET_SMOOTHING_CONTROL set to multisample enable. Each label gives
 *  the four NV097_SET_SMOOTHING_CONTROL_SAMPLE_WRITE_MASK_* values in the order top left, top right, bottom left,
 *  bottom right pixel. Each row enables a single pixel's mask (top left pixel in row 1 through bottom right pixel in
 *  row 4) and each column a single bit of it (0x1, 0x2, 0x4, 0x8 from left to right). The raw backing memory of each
 *  surface is displayed with point sampling in a 128x64 region, so each sample of the antialiased surface is visible.
 *
 *  With one sample per pixel, only 0x1 has an effect: the first column writes the top left, top right, bottom left,
 *  and bottom right pixel of every 2x2 block in rows 1 through 4 respectively. All other cells write nothing.
 *
 * @tc SampleMaskBitsCenterCorner2
 *  As SampleMaskBitsCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_CORNER_2 (128x32 backing surfaces).
 *  0x1 and 0x2 write the left and right sample, respectively, of the pixel whose mask they are in. 0x4 and 0x8 write
 *  nothing.
 *
 * @tc SampleMaskBitsNoMSSquareOffset4
 *  As SampleMaskBitsSquareOffset4, but with the multisample enable bit of NV097_SET_SMOOTHING_CONTROL cleared. The
 *  output is identical to SampleMaskBitsSquareOffset4; the sample mask is applied regardless of the multisample enable
 *  bit.
 *
 * @tc SampleMaskBitsSquareOffset4
 *  As SampleMaskBitsCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_SQUARE_OFFSET_4 (128x64 backing surfaces).
 *  Each cell writes exactly one sample in every 2x2 block: 0x1, 0x2, 0x4, and 0x8 write the top left, top right,
 *  bottom left, and bottom right sample of the pixel whose mask they are in.
 *
 * @tc SampleMaskCombosSquareOffset4
 *  As SampleMaskBitsSquareOffset4, but each cell uses the combination of pixel masks given by its label. Each cell
 *  writes the union of the samples written by its individual bits in SampleMaskBitsSquareOffset4; e.g., "F 0 0 0"
 *  writes every sample of the top left pixel of each block, "1 1 1 1" writes the top left sample of every pixel, and
 *  "0 0 0 0" writes nothing.
 *
 * @tc SampleMaskOriginCenter1
 *  Determines what the 2x2 blocks of pixels used by the sample write masks are aligned to. Renders a 4x4 grid of 64x32
 *  surfaces using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_1. Each surface is filled with an opaque blue quad
 *  using the default smoothing control (0xFFFF0001), then an opaque yellow quad inset by 4 pixels is drawn with
 *  blending disabled and only 0x1 set in a single pixel's sample write mask: the top left, top right, bottom left, and
 *  bottom right pixel from left to right. Labels give the four masks as in SampleMaskBitsCenter1. The rows vary one
 *  thing each:
 *   - "Base": nothing; matches the corresponding cells of SampleMaskBitsCenter1.
 *   - "Geom": the yellow quad is moved by one pixel in x and y.
 *   - "Clip": the yellow quad is drawn with the surface clip rect origin at (1,1).
 *   - "Addr": the surface (and the displayed region) begins one pixel row further into memory.
 *  The raw backing memory of each surface is displayed with point sampling in a 128x64 region, so each sample of the
 *  antialiased surface is visible.
 *
 *  "Clip" and "Addr" are identical to "Base". "Geom" differs only at the edges of the yellow quad, which covers
 *  [5,61)x[5,29) instead of [4,60)x[4,28); within the covered region each column writes the same pixel of every 2x2
 *  block as in "Base". The blocks are aligned to the surface's own pixel coordinates and are not moved by the geometry
 *  position, the surface clip origin, or the surface's start address.
 *
 * @tc SampleMaskOriginCenterCorner2
 *  As SampleMaskOriginCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_CORNER_2 (128x32 backing surfaces).
 *  The rows compare as in SampleMaskOriginCenter1.
 *
 * @tc SampleMaskOriginSquareOffset4
 *  As SampleMaskOriginCenter1, using NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_SQUARE_OFFSET_4 (128x64 backing surfaces).
 *  The rows compare as in SampleMaskOriginCenter1.
 *
 * @tc UnsmoothedLineCoverage
 *  Shows which pixels an unsmoothed line covers on a non-antialiased surface with the multisample enable bit of
 *  NV097_SET_SMOOTHING_CONTROL cleared ("off") and set ("on"). Each row uses the given NV097_SET_LINE_WIDTH in pixels
 *  and each column draws a line with the given extent. The lines are read back and displayed at 6x. White pixels have
 *  their center on the line, green ones to the right of it, and red ones to the left (above and below for the
 *  horizontal line). The sloped lines start at a pixel center. The horizontal and vertical lines lie on the boundary
 *  between two pixels.
 *
 *  In both modes, vertices are first rounded down to a multiple of 1/16 pixel, and a pixel is covered if its center
 *  is inside the area described below. A center exactly on the edge of the area is covered only if the area is to its
 *  left, or directly below it. A horizontal width 1 line that passes exactly between two pixels therefore covers the
 *  upper one, and a vertical one covers the right one. With multisample off, this also applies to sloped lines, which
 *  cover the pixel to their right.
 *
 *  off: Each step along the major axis (the longer one, x if equal) covers the pixels whose centers are within half
 *  the line width of the line, measured along the minor axis. The pixel containing the start of the line is covered
 *  and the one containing the end is not. Lines with a width below 1 can have gaps; at 1/8 only the white pixels remain
 *  and the horizontal and vertical lines are empty.
 *
 *  on: The area is a rectangle with ends perpendicular to the line at its start and end. Its thickness is width *
 *  (major + minor / 2) / length, where major and minor are the larger and smaller of |dx| and |dy|. Sloped lines are
 *  thus thicker than the line width, by up to 12% (at a slope of 1/2), and cover red pixels even at width 1.
 */
SmoothingTests::SmoothingTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Smoothing control", config) {
  for (auto multisample : kMultisampleValues) {
    const std::string test_name = MakeTestName(multisample);
    tests_[test_name] = [this, test_name, multisample]() { Test(test_name, multisample); };
  }

  struct AAMode {
    const char *suffix;
    TestHost::AntiAliasingSetting aa;
  };
  static constexpr AAMode kAAModes[] = {
      {"Center1", TestHost::AA_CENTER_1},
      {"CenterCorner2", TestHost::AA_CENTER_CORNER_2},
      {"SquareOffset4", TestHost::AA_SQUARE_OFFSET_4},
  };
  auto add_smoothing_test = [this](const std::string &name, TestHost::AntiAliasingSetting aa,
                                   std::vector<SmoothingCell> cells) {
    tests_[name] = [this, name, aa, cells = std::move(cells)]() { TestSmoothingControl(name, aa, cells); };
  };
  for (auto &mode : kAAModes) {
    add_smoothing_test(std::string("SampleMaskBits") + mode.suffix, mode.aa, SampleMaskBitCells(true));
    add_smoothing_test(std::string("AlphaToCoverage") + mode.suffix, mode.aa, AlphaToCoverageCells(true, false));
    add_smoothing_test(std::string("AlphaOpaque") + mode.suffix, mode.aa, AlphaOpaqueCells(true));
    add_smoothing_test(std::string("MultisampleEdges") + mode.suffix, mode.aa, MultisampleEdgeCells());
    add_smoothing_test(std::string("SampleMaskOrigin") + mode.suffix, mode.aa, SampleMaskOriginCells());
  }
  add_smoothing_test("SampleMaskBitsNoMSSquareOffset4", TestHost::AA_SQUARE_OFFSET_4, SampleMaskBitCells(false));
  add_smoothing_test("SampleMaskCombosSquareOffset4", TestHost::AA_SQUARE_OFFSET_4, SampleMaskComboCells());
  add_smoothing_test("AlphaToCoverageNoMSSquareOffset4", TestHost::AA_SQUARE_OFFSET_4,
                     AlphaToCoverageCells(false, false));
  add_smoothing_test("AlphaToCoverageAndOpaqueSquareOffset4", TestHost::AA_SQUARE_OFFSET_4,
                     AlphaToCoverageCells(true, true));
  add_smoothing_test("AlphaOpaqueNoMSSquareOffset4", TestHost::AA_SQUARE_OFFSET_4, AlphaOpaqueCells(false));
  tests_["UnsmoothedLineCoverage"] = [this]() { TestUnsmoothedLineCoverage(); };
}

void SmoothingTests::Initialize() {
  TestSuite::Initialize();

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();
}

static constexpr uint32_t kPalette[] = {
    0xFFFF3333, 0xFF33FF33, 0xFF3333FF, 0xFFFFFF33, 0xFF33FFFF, 0xFFFF33FF, 0xFF808080, 0xFFFFFFFF,
};
static constexpr uint32_t kNumPaletteEntries = sizeof(kPalette) / sizeof(kPalette[0]);

static void Draw(TestHost &host, float x, float y) {
  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {19.000000f, 15.000000f},
        {56.000000f, 29.000000f},
        {74.000000f, 77.000000f},
        {45.694406f, 101.330152f},
        {36.000000f, 38.369815f},
        {14.000000f, 23.000000f},
        {85.000000f, 98.000000f},
        {31.000000f, 40.000000f},
        {98.000000f, 38.000000f},
        {17.000000f, 104.000000f},
        {78.000000f, 65.000000f},
        {31.644774f, 49.000000f},
        {105.000000f, 11.968842f},
        {9.000000f, 40.000000f},
        {105.962647f, 76.068491f},
        {80.000000f, 87.000000f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_POINTS);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {196.000000f, 47.000000f},
        {194.000000f, 19.000000f},
        {182.000000f, 97.000000f},
        {106.186250f, 80.000000f},
        {127.000000f, 94.581630f},
        {133.597443f, 13.763389f},
        {205.000000f, 62.000000f},
        {115.543920f, 16.000000f},
        {122.000000f, 3.000000f},
        {117.062706f, 87.735558f},
        {201.000000f, 28.664894f},
        {146.114091f, 10.000000f},
        {205.356591f, 88.000000f},
        {125.000000f, 107.000000f},
        {190.828953f, 35.510304f},
        {163.000000f, 105.956814f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_LINE_LOOP);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {265.185925f, 35.000000f},
        {249.778838f, 22.523717f},
        {310.000000f, 19.000000f},
        {243.978231f, 47.650185f},
        {304.000000f, 37.000000f},
        {232.000000f, 102.522615f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_TRIANGLES);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {0.000000f, 239.000000f},
        {0.000000f, 120.000000f},
        {52.500000f, 225.400000f},
        {54.750000f, 175.500000f},
        {105.000000f, 239.000000f},
        {105.000000f, 120.000000f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_QUAD_STRIP);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {158.500000f, 205.000000f},
        {115.545455f, 239.000000f},
        {120.318182f, 120.000000f},
        {147.045455f, 157.400000f},
        {158.500000f, 128.500000f},
        {166.136364f, 145.500000f},
        {204.318182f, 159.100000f},
        {209.750000f, 239.000000f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_TRIANGLE_FAN);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {218.000000f, 232.000000f},
        {237.772727f, 142.100000f},
        {258.772727f, 120.000000f},
        {302.681818f, 169.300000f},
        {317.000000f, 230.500000f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_POLYGON);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }
}

void SmoothingTests::Test(const std::string &name, bool multisample) {
  host_.PrepareDraw(0xFF32343A);

  host_.SetSmoothingControl(multisample);
  host_.SetBlend(true);

  auto draw = [this](float x, float y, bool line_smooth, bool poly_smooth) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LINE_SMOOTH_ENABLE, line_smooth);
    Pushbuffer::Push(NV097_SET_POLY_SMOOTH_ENABLE, poly_smooth);
    Pushbuffer::End();

    Draw(host_, x, y);
  };

  const float mid_x = host_.GetFramebufferWidthF() * 0.5f;
  const float mid_y = host_.GetFramebufferHeightF() * 0.5f;
  draw(0.0f, 0.0f, false, false);
  draw(mid_x, 0.0f, true, false);
  draw(0.0f, mid_y, false, true);
  draw(mid_x, mid_y, true, true);

  // From Tenchu: Return from Darkness, this disables poly smoothing regardless of whether the individual flags are
  // enabled.
  host_.SetSmoothingControl(true);
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LINE_SMOOTH_ENABLE, false);
    Pushbuffer::Push(NV097_SET_POLY_SMOOTH_ENABLE, false);
    Pushbuffer::End();
  }

  pb_print("%s\n", name.c_str());
  pb_printat(0, 32, (char *)"LS");
  pb_printat(10, 0, (char *)"PS");
  pb_printat(10, 32, (char *)"LSPS");
  pb_draw_text_screen();

  FinishDraw(name);
}

/**
 * Renders each cell into its own antialiased surface, then displays the raw backing memory of each surface.
 */
void SmoothingTests::TestSmoothingControl(const std::string &name, TestHost::AntiAliasingSetting aa,
                                          const std::vector<SmoothingCell> &cells) {
  ASSERT(cells.size() <= kSmoothingNumCells && "Too many cells");
  uint32_t aa_scale_x;
  uint32_t aa_scale_y;
  GetAAScale(aa, aa_scale_x, aa_scale_y);
  const uint32_t backing_width = kSmoothingCellWidth * aa_scale_x;
  const uint32_t backing_height = kSmoothingCellHeight * aa_scale_y;
  const uint32_t backing_pitch = backing_width * 4;
  const uint32_t cell_bytes = backing_pitch * backing_height;

  const uint32_t pixel_row_bytes = backing_pitch * aa_scale_y;
  const uint32_t cell_stride = cell_bytes + pixel_row_bytes * kSmoothingMaxSurfaceRowOffset;

  auto cell_surface = [this, &cells, cell_stride, pixel_row_bytes](uint32_t index) {
    return host_.GetTextureMemory() + index * cell_stride + cells[index].surface_row_offset * pixel_row_bytes;
  };
  auto zeta_surface = host_.GetTextureMemory() + kSmoothingNumCells * cell_stride;

  host_.PrepareDraw(0xFF050505);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_ALPHA_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LINE_SMOOTH_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POLY_SMOOTH_ENABLE, false);
  Pushbuffer::End();

  const auto saved_final_combiner_state = host_.GetFinalCombinerState();
  host_.DisableTextureStages();
  host_.SetupTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  auto draw_quad = [this](float left, float top, float right, float bottom, uint32_t color) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(color);
    host_.SetVertex(left, top, 0.1f, 1.0f);
    host_.SetVertex(right, top, 0.1f, 1.0f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();
  };

  static constexpr auto kCellWidthF = static_cast<float>(kSmoothingCellWidth);
  static constexpr auto kCellHeightF = static_cast<float>(kSmoothingCellHeight);
  static constexpr auto kInsetF = static_cast<float>(kSmoothingCellInset);

  for (auto &cell : cells) {
    ASSERT(cell.surface_row_offset <= kSmoothingMaxSurfaceRowOffset && "surface_row_offset too large");
  }

  for (uint32_t i = 0; i < cells.size(); ++i) {
    const auto &cell = cells[i];

    host_.RenderToSurfaceStart(cell_surface(i), TestHost::SCF_A8R8G8B8, zeta_surface, TestHost::SZF_Z24S8,
                               kSmoothingCellWidth, kSmoothingCellHeight, false, 0, 0, 0, 0, aa);

    // RenderToSurfaceStart over-allocates the pitch for SQUARE_OFFSET_4, use the minimum pitch as a title would.
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, backing_pitch) |
                                                  SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, backing_pitch));
    Pushbuffer::End();
    host_.SetSmoothingControl(true);

    host_.SetBlend(false);
    draw_quad(0.f, 0.f, kCellWidthF, kCellHeightF, kSmoothingBackgroundColor);

    host_.SetSmoothingControl(cell.multisample, cell.alpha_to_coverage, cell.alpha_opaque, cell.pixel_masks.top_left,
                              cell.pixel_masks.top_right, cell.pixel_masks.bottom_left, cell.pixel_masks.bottom_right);

    host_.SetBlend(cell.blend);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POLY_SMOOTH_ENABLE, cell.poly_smooth);
    Pushbuffer::End();

    if (cell.clip_origin) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_SURFACE_CLIP_HORIZONTAL,
                       SET_MASK(NV097_SET_SURFACE_CLIP_HORIZONTAL_X, cell.clip_origin) |
                           SET_MASK(NV097_SET_SURFACE_CLIP_HORIZONTAL_WIDTH, kSmoothingCellWidth - cell.clip_origin));
      Pushbuffer::Push(NV097_SET_SURFACE_CLIP_VERTICAL,
                       SET_MASK(NV097_SET_SURFACE_CLIP_VERTICAL_Y, cell.clip_origin) |
                           SET_MASK(NV097_SET_SURFACE_CLIP_VERTICAL_HEIGHT, kSmoothingCellHeight - cell.clip_origin));
      Pushbuffer::End();
    }

    const uint32_t foreground = (cell.alpha << 24) | kSmoothingForegroundBGR;
    if (cell.shape == SHAPE_INSET_QUAD) {
      const auto offset = static_cast<float>(cell.foreground_offset);
      draw_quad(kInsetF + offset, kInsetF + offset, kCellWidthF - kInsetF + offset, kCellHeightF - kInsetF + offset,
                foreground);
    } else {
      // Vertices are offset from pixel centers so that edges cross pixels at varying sample positions.
      static constexpr float kTriangles[][3][2] = {
          {{2.3f, 3.6f}, {61.7f, 11.2f}, {2.3f, 28.4f}},    // SHAPE_SHALLOW_TRIANGLE
          {{4.2f, 2.3f}, {33.6f, 2.3f}, {4.2f, 29.7f}},     // SHAPE_DIAGONAL_TRIANGLE
          {{20.4f, 1.8f}, {43.3f, 30.2f}, {11.6f, 30.2f}},  // SHAPE_STEEP_TRIANGLE
          {{1.7f, 29.6f}, {62.3f, 2.4f}, {62.3f, 6.8f}},    // SHAPE_SLIVER_TRIANGLE
      };
      const auto &triangle = kTriangles[cell.shape - SHAPE_SHALLOW_TRIANGLE];
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetDiffuse(foreground);
      for (auto &vertex : triangle) {
        host_.SetVertex(vertex[0], vertex[1], 0.1f, 1.0f);
      }
      host_.End();
    }

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POLY_SMOOTH_ENABLE, false);
    if (cell.clip_origin) {
      Pushbuffer::Push(NV097_SET_SURFACE_CLIP_HORIZONTAL,
                       SET_MASK(NV097_SET_SURFACE_CLIP_HORIZONTAL_WIDTH, kSmoothingCellWidth));
      Pushbuffer::Push(NV097_SET_SURFACE_CLIP_VERTICAL,
                       SET_MASK(NV097_SET_SURFACE_CLIP_VERTICAL_HEIGHT, kSmoothingCellHeight));
    }
    Pushbuffer::End();
    host_.SetSmoothingControl(true);

    host_.RenderToSurfaceEnd();
  }

  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  texture_stage.SetImageDimensions(backing_width, backing_height);
  texture_stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0);
  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetupTextureStages();
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  host_.SetBlend(false);

  const auto backing_width_f = static_cast<float>(backing_width);
  const auto backing_height_f = static_cast<float>(backing_height);

  pb_print("%s\n", name.c_str());
  for (uint32_t i = 0; i < cells.size(); ++i) {
    const auto &cell = cells[i];
    const uint32_t label_row = kSmoothingLabelFirstRow + (i / kSmoothingCellColumns) * kSmoothingLabelRowStride;
    const uint32_t label_col = kSmoothingLabelFirstCol + (i % kSmoothingCellColumns) * kSmoothingLabelColStride;
    const auto left = static_cast<float>(20 + 10 * label_col);
    const auto top = static_cast<float>(25 + 25 * (label_row + 1));
    const float right = left + static_cast<float>(kSmoothingCellDisplayWidth);
    const float bottom = top + static_cast<float>(kSmoothingCellDisplayHeight);

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0, cell.show_alpha);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_TEXTURE_OFFSET, VRAM_ADDR(cell_surface(i)));
    Pushbuffer::End();

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.f, 0.f);
    host_.SetVertex(left, top, 0.1f, 1.0f);
    host_.SetTexCoord0(backing_width_f, 0.f);
    host_.SetVertex(right, top, 0.1f, 1.0f);
    host_.SetTexCoord0(backing_width_f, backing_height_f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);
    host_.SetTexCoord0(0.f, backing_height_f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();

    pb_printat(label_row, label_col, "%s", cell.label.c_str());
  }

  host_.SetDefaultTextureParams(0);
  host_.DisableTextureStages();
  host_.SetupTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.RestoreFinalCombinerState(saved_final_combiner_state);
  host_.SetBlend();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::End();

  pb_draw_text_screen();
  FinishDraw(name);
}

void SmoothingTests::TestUnsmoothedLineCoverage() {
  static constexpr uint32_t kBackgroundColor = 0xFF202224;
  static constexpr uint32_t kCellColor = 0xFF000000;
  // Diffuse colors are ABGR.
  static constexpr uint32_t kOnLineColor = 0xFFFFFFFF;
  static constexpr uint32_t kRightColor = 0xFF33CC33;
  static constexpr uint32_t kLeftColor = 0xFF6666FF;

  struct Line {
    const char *label;
    float dx;
    float dy;
    // Fraction of a pixel added to the start position.
    float offset;
  };
  // The offsets are chosen such that some pixel centers lie exactly halfway between two rows or columns.
  static constexpr Line kLines[] = {
      {"6,0", 6.f, 0.f, 0.f},    {"0,6", 0.f, 6.f, 0.f},      {"6,3", 6.f, 3.f, 0.5f}, {"-6,3", -6.f, 3.f, 0.5f},
      {"6,-3", 6.f, -3.f, 0.5f}, {"-6,-3", -6.f, -3.f, 0.5f}, {"3,6", 3.f, 6.f, 0.5f}, {"-3,6", -3.f, 6.f, 0.5f},
  };
  static constexpr uint32_t kNumLines = std::size(kLines);

  struct Row {
    const char *label;
    bool multisample;
    // Line width in 1/8 pixels.
    uint32_t width;
  };
  static constexpr Row kRows[] = {
      {"off 1/8", false, 1}, {"off 1", false, 8}, {"off 1.5", false, 12},
      {"off 2", false, 16},  {"on 1", true, 8},   {"on 2", true, 16},
  };
  static constexpr uint32_t kNumRows = std::size(kRows);

  // Size in pixels of the area captured for each line.
  static constexpr int kCellWidth = 9;
  static constexpr int kCellHeight = 8;
  static constexpr int kSourcePitch = 24;
  static constexpr int kSourceOrigin = 40;

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.PrepareDraw(0xFF000000);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LINE_SMOOTH_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POLY_SMOOTH_ENABLE, false);
  Pushbuffer::End();
  host_.SetBlend(false);

  auto start_x = [](const Line &line) { return static_cast<float>(-static_cast<int>(line.dx / 2.f)) + line.offset; };
  auto start_y = [](const Line &line) { return static_cast<float>(-static_cast<int>(line.dy / 2.f)) + line.offset; };

  for (uint32_t r = 0; r < kNumRows; ++r) {
    host_.SetSmoothingControl(kRows[r].multisample);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LINE_WIDTH, kRows[r].width);
    Pushbuffer::End();
    host_.Begin(TestHost::PRIMITIVE_LINES);
    host_.SetDiffuse(0xFFFFFFFF);
    for (uint32_t c = 0; c < kNumLines; ++c) {
      const auto &line = kLines[c];
      const float x = static_cast<float>(kSourceOrigin + static_cast<int>(c) * kSourcePitch) + start_x(line);
      const float y = static_cast<float>(kSourceOrigin + static_cast<int>(r) * kSourcePitch) + start_y(line);
      host_.SetVertex(x, y, 1.f, 1.f);
      host_.SetVertex(x + line.dx, y + line.dy, 1.f, 1.f);
    }
    host_.End();
  }
  host_.SetSmoothingControl(true);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LINE_WIDTH, 8);
  Pushbuffer::End();
  host_.PBKitBusyWait();

  bool covered[kNumRows][kNumLines][kCellHeight][kCellWidth];
  {
    auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    for (uint32_t r = 0; r < kNumRows; ++r) {
      for (uint32_t c = 0; c < kNumLines; ++c) {
        const uint32_t left = kSourceOrigin + c * kSourcePitch - kCellWidth / 2;
        const uint32_t top = kSourceOrigin + r * kSourcePitch - kCellHeight / 2;
        for (uint32_t y = 0; y < kCellHeight; ++y) {
          for (uint32_t x = 0; x < kCellWidth; ++x) {
            covered[r][c][y][x] = (fb[(top + y) * pitch_pixels + left + x] & 0x00FFFFFF) != 0;
          }
        }
      }
    }
  }

  // Display the captured areas magnified.
  static constexpr float kScale = 6.f;
  static constexpr float kLeft = 120.f;
  static constexpr float kTop = 74.f;
  static constexpr float kColumnPitch = 60.f;
  static constexpr float kRowPitch = 50.f;

  host_.PrepareDraw(kBackgroundColor);
  auto draw_rect = [this](float left, float top, float width, float height, uint32_t color) {
    host_.SetDiffuse(color);
    host_.SetVertex(left, top, 1.f, 1.f);
    host_.SetVertex(left + width, top, 1.f, 1.f);
    host_.SetVertex(left + width, top + height, 1.f, 1.f);
    host_.SetVertex(left, top + height, 1.f, 1.f);
  };

  for (uint32_t r = 0; r < kNumRows; ++r) {
    for (uint32_t c = 0; c < kNumLines; ++c) {
      const auto &line = kLines[c];
      const float left = kLeft + static_cast<float>(c) * kColumnPitch;
      const float top = kTop + static_cast<float>(r) * kRowPitch;
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      draw_rect(left, top, kCellWidth * kScale, kCellHeight * kScale, kCellColor);
      for (int y = 0; y < kCellHeight; ++y) {
        for (int x = 0; x < kCellWidth; ++x) {
          if (!covered[r][c][y][x]) {
            continue;
          }
          // Position of the pixel center relative to the start of the line.
          const float px = static_cast<float>(x - kCellWidth / 2) + 0.5f - start_x(line);
          const float py = static_cast<float>(y - kCellHeight / 2) + 0.5f - start_y(line);
          // Positive to the right of the line, or above it if it is horizontal.
          float side = px * line.dy - py * line.dx;
          if (line.dy < 0.f) {
            side = -side;
          }
          const uint32_t color = side > 0.f ? kRightColor : (side < 0.f ? kLeftColor : kOnLineColor);
          draw_rect(left + static_cast<float>(x) * kScale, top + static_cast<float>(y) * kScale, kScale - 1.f,
                    kScale - 1.f, color);
        }
      }
      host_.End();
    }
  }

  pb_printat(0, 0, "UnsmoothedLineCoverage: multisample, width / dx,dy");
  for (uint32_t c = 0; c < kNumLines; ++c) {
    pb_printat(1, 10 + 6 * static_cast<int>(c), "%s", kLines[c].label);
  }
  for (uint32_t r = 0; r < kNumRows; ++r) {
    pb_printat(2 + 2 * static_cast<int>(r), 0, "%s", kRows[r].label);
  }
  pb_draw_text_screen();
  FinishDraw("UnsmoothedLineCoverage");
}
