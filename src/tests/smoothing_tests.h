#pragma once

#include <memory>
#include <string>
#include <vector>

#include "test_host.h"
#include "test_suite.h"
#include "vertex_buffer.h"

/**
 * Tests the effects of NV097_SET_SMOOTHING_CONTROL.
 *
 * The 0x* tests exercise the interaction of the multisample enable bit with NV097_SET_LINE_SMOOTH_ENABLE and
 * NV097_SET_POLY_SMOOTH_ENABLE.
 *
 * The SampleMask*, AlphaToCoverage*, AlphaOpaque*, and MultisampleEdges* tests exercise the multisample enable, alpha
 * to coverage, alpha opaque, and sample mask fields. Each renders a grid of small antialiased surfaces and displays the
 * raw backing memory of each so that individual samples are visible.
 *
 * Observations from HW:
 *  - With the multisample enable bit set, primitive edge coverage is evaluated per sample. With it cleared, coverage is
 *    evaluated once per pixel and applies to all of the pixel's samples.
 *  - Line and polygon smoothing only take effect when the multisample enable bit is cleared.
 *  - The surface is divided into 2x2 blocks of pixels, and there is a separate 4-bit sample write mask for each pixel
 *    position in the block (see the NV097_SET_SMOOTHING_CONTROL_SAMPLE_WRITE_MASK_* defines). Within a pixel's mask,
 *    0x1, 0x2, 0x4, and 0x8 enable the top left, top right, bottom left, and bottom right sample. CENTER_CORNER_2 only
 *    uses 0x1 (left) and 0x2 (right); CENTER_1 only uses 0x1. The blocks are aligned to the surface's pixel
 *    coordinates, starting at the surface's first pixel, regardless of the geometry position, surface clip origin, or
 *    surface memory address.
 *  - Alpha to coverage writes round(alpha * N / 255) of the N samples in each 2x2 block of pixels, using a fixed
 *    dither.
 *  - Alpha opaque replaces the fragment alpha with 1.0 after alpha to coverage and before blending.
 *  - The sample mask, alpha to coverage, and alpha opaque fields behave identically whether or not the multisample
 *    enable bit is set.
 */
class SmoothingTests : public TestSuite {
 public:
  enum DrawMode {
    DRAW_ARRAYS,
    DRAW_INLINE_BUFFERS,
    DRAW_INLINE_ARRAYS,
    DRAW_INLINE_ELEMENTS,
  };

  //! Foreground geometry drawn into a SmoothingCell.
  enum CellShape {
    SHAPE_INSET_QUAD,
    SHAPE_SHALLOW_TRIANGLE,
    SHAPE_DIAGONAL_TRIANGLE,
    SHAPE_STEEP_TRIANGLE,
    SHAPE_SLIVER_TRIANGLE,
  };

  //! 4-bit sample write masks for each pixel position within every 2x2 block of pixels.
  struct PixelSampleMasks {
    uint32_t top_left;
    uint32_t top_right;
    uint32_t bottom_left;
    uint32_t bottom_right;
  };

  struct SmoothingCell {
    std::string label;
    bool multisample;
    bool alpha_to_coverage;
    bool alpha_opaque;
    PixelSampleMasks pixel_masks;
    uint32_t alpha;
    bool blend;
    bool show_alpha;
    CellShape shape{SHAPE_INSET_QUAD};
    bool poly_smooth{false};
    //! Offset, in pixels, applied to both coordinates of the foreground geometry.
    uint32_t foreground_offset{0};
    //! Origin, in pixels, of the surface clip rect used when drawing the foreground geometry.
    uint32_t clip_origin{0};
    //! Number of pixel rows by which the surface base address is advanced.
    uint32_t surface_row_offset{0};
  };

 public:
  SmoothingTests(TestHost& host, std::string output_dir, const Config& config);
  void Initialize() override;

 private:
  void Test(const std::string& name, bool multisample);
  void TestSmoothingControl(const std::string& name, TestHost::AntiAliasingSetting aa,
                            const std::vector<SmoothingCell>& cells);

  //! Displays the pixels covered by unsmoothed lines of various directions and widths with multisample off and on.
  void TestUnsmoothedLineCoverage();
};
