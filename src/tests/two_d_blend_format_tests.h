#ifndef NXDK_PGRAPH_TESTS_2D_BLEND_FORMAT_TESTS_H
#define NXDK_PGRAPH_TESTS_2D_BLEND_FORMAT_TESTS_H

#include <pbkit/pbkit.h>

#include "test_suite.h"

class TestHost;

/**
 * Tests BLEND_AND image blits on 16 bit destinations and 2D solid line colour packing on 16 bit surfaces.
 *
 * NV09F, NV012, NV042, NV05C
 */
class TwoDBlendFormatTests : public TestSuite {
 public:
  TwoDBlendFormatTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  void TestBlend16BitAndLine(const std::string& name);
  void TestBlend16BitDitherTile(const std::string& name, uint32_t surface_format, uint16_t white);

  //! Queues one BLEND_AND image blit from the source surface to the destination surface, using the DMA contexts
  //! src_ctx_ and dst_ctx_ with the given pitch for both.
  void BlendAndBlit(uint32_t surface_format, uint32_t beta, uint32_t source_x, uint32_t source_y,
                    uint32_t destination_x, uint32_t destination_y, uint32_t width, uint32_t height,
                    uint32_t pitch) const;

  struct s_CtxDma src_ctx_{};
  struct s_CtxDma dst_ctx_{};
  struct s_CtxDma null_ctx_{};
  struct s_CtxDma beta_ctx_{};
  struct s_CtxDma surface_ctx_{};
  struct s_CtxDma line_ctx_{};

  static constexpr const char* kSuiteName = "2D Blend Formats";
};

#endif  // NXDK_PGRAPH_TESTS_2D_BLEND_FORMAT_TESTS_H
