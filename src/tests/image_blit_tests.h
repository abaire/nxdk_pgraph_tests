#ifndef NXDK_PGRAPH_TESTS_IMAGE_BLIT_TESTS_H
#define NXDK_PGRAPH_TESTS_IMAGE_BLIT_TESTS_H

#include <pbkit/pbkit.h>

#include "test_suite.h"

class TestHost;

/**
 * Tests behavior of the 2D blitting commands.
 *
 * NV09F, NV012, NV019, NV072
 */
class ImageBlitTests : public TestSuite {
 public:
  struct BlitTest {
    uint32_t blit_operation;
    uint32_t buffer_color_format;
    uint32_t beta;
  };

 public:
  ImageBlitTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void Deinitialize() override;

 private:
  void TestClipRegions(const std::string& name);
  void TestBlendAndBetas(const std::string& name, uint32_t surface_format, const uint32_t* betas, uint32_t num_betas);
  void TestOperation(const std::string& name, uint32_t operation);
  void TestPremultChannels(const std::string& name);
  void TestBlitOverPushbuffer(const std::string& name, const BlitTest& test);
  void TestBlitPastWidth(const std::string& name);
  enum class OverlapCorner { TopLeft, TopRight, BottomLeft, BottomRight };
  void TestOverlapBarelyInclusive(const std::string& name, OverlapCorner corner, bool overlap);

  //! Blits the test image into the framebuffer at the given cell, converting positions and sizes from framebuffer
  //! pixels to pixels of the given surface format. `clip` is relative to the cell; nullptr clips to the framebuffer.
  void BlitTestImageToCell(uint32_t operation, uint32_t beta, const struct SurfaceFormat& format,
                           const struct Cell& cell, uint32_t height, const struct ClipRegion* clip = nullptr) const;

  void ImageBlit(uint32_t operation, uint32_t beta, uint32_t source_channel, uint32_t destination_channel,
                 uint32_t surface_format, uint32_t source_pitch, uint32_t destination_pitch, uint32_t source_offset,
                 uint32_t source_x, uint32_t source_y, uint32_t destination_offset, uint32_t destination_x,
                 uint32_t destination_y, uint32_t width, uint32_t height, uint32_t clip_x = 0, uint32_t clip_y = 0,
                 int32_t clip_width = -1, int32_t clip_height = -1) const;

  void ImageBlitWithinPushBlock(uint32_t operation, uint32_t beta, uint32_t source_channel,
                                uint32_t destination_channel, uint32_t surface_format, uint32_t source_pitch,
                                uint32_t destination_pitch, uint32_t source_offset, uint32_t source_x,
                                uint32_t source_y, uint32_t destination_offset, uint32_t destination_x,
                                uint32_t destination_y, uint32_t width, uint32_t height, uint32_t clip_x,
                                uint32_t clip_y, int32_t clip_width, int32_t clip_height) const;

  void TestDirtyOverlappedDestinationSurface();

  //! Reproduces an issue where blitting, rendering, then blitting again causes corruption.
  //! https://github.com/xemu-project/xemu/issues/2199
  void TestBlitRenderBlit();

  uint32_t image_pitch_{0};
  uint32_t image_width_{0};
  uint32_t image_height_{0};
  uint8_t* source_image_{nullptr};

  struct s_CtxDma null_ctx_{};
  struct s_CtxDma image_src_dma_ctx_{};
  struct s_CtxDma clip_rect_ctx_{};
  struct s_CtxDma beta_ctx_{};
  struct s_CtxDma beta4_ctx_{};
  struct s_CtxDma render_target_dma_ctx_{};
};

#endif  // NXDK_PGRAPH_TESTS_IMAGE_BLIT_TESTS_H
