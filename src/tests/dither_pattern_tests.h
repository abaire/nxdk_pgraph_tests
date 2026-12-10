#ifndef NXDK_PGRAPH_TESTS_DITHER_PATTERN_TESTS_H
#define NXDK_PGRAPH_TESTS_DITHER_PATTERN_TESTS_H

#include <cstdint>
#include <string>

#include "test_host.h"
#include "test_suite.h"

/**
 * Maps the spatial pattern of NV097_SET_DITHER_ENABLE on R5G6B5 render targets. Each page renders flat grey 32x32
 * blocks, decodes the stored words back to the framebuffer, and prints per-block pixel counts read from the stored
 * words, so that the pattern can be compared across grey levels, blend factors, destination values and surface
 * offsets.
 */
class DitherPatternTests : public TestSuite {
 public:
  //! One row of kNumBlocks blocks. Block i covers grey `grey_base + i * grey_step`, drawn at its nominal position plus
  //! `offsets[i]`.
  struct BlockOffset {
    int32_t dx;
    int32_t dy;
  };

  struct Section {
    //! Nominal top edge of the blocks. Must be a multiple of 16 so the surface origin is a block origin.
    uint32_t top;
    //! Text row of the left margin label. The row below it holds `dst_label`, and the two rows below that hold the
    //! per-block counts.
    uint32_t label_row;
    const char *label;
    const char *dst_label;
    bool blend;
    //! Vertex alpha of the blocks. With blending off it is 0xFF.
    uint32_t alpha;
    uint32_t sfactor;
    uint32_t dfactor;
    //! Grey level of the destination surface under each block (R5G6B5 word derived from it) when blending.
    uint32_t dst_grey;
    uint32_t grey_base;
    uint32_t grey_step;
    const BlockOffset *offsets;
  };

  struct Page {
    const char *name;
    const char *header;
    //! True to print pixel match counts against block 0 (block-relative and surface-anchored) instead of +1 counts.
    bool anchor;
    const Section *sections;
    uint32_t num_sections;
  };

 public:
  DitherPatternTests(TestHost &host, std::string output_dir, const Config &config);

 private:
  void TestPage(const Page &page);

  //! Points color rendering at the R5G6B5 texture memory of stage 0 and clears it.
  void RenderToTextureStart() const;
  void RenderToTextureEnd() const;
};

#endif  // NXDK_PGRAPH_TESTS_DITHER_PATTERN_TESTS_H
