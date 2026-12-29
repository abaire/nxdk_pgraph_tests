#ifndef NXDK_PGRAPH_TESTS_ZPASS_PIXEL_COUNT_TESTS_H
#define NXDK_PGRAPH_TESTS_ZPASS_PIXEL_COUNT_TESTS_H

#include <pbkit/pbkit.h>

#include <cstdint>
#include <memory>
#include <string>

#include "test_host.h"
#include "test_suite.h"

class TestHost;

/**
 * Tests behavior of NV097_GET_REPORT.
 */
class ZPassPixelCountTests : public TestSuite {
  // From xemu
  // https://github.com/xemu-project/xemu/blob/c67843384031e0edaab3db91ec496464b931789b/hw/xbox/nv2a/pgraph/pgraph.c#L3128
  struct ZPassReport {
    uint64_t timestamp;
    uint32_t report;
    uint32_t reserved;  // xemu calls this "done" but always sets it to zero. HW also seems to always set this to zero.
  };

  enum class ClipKind {
    kNone,
    kSurface,
    kWindowInclusive,
    kWindowExclusive,
  };

 public:
  ZPassPixelCountTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;
  void Deinitialize() override;

 private:
  void Test();

  void TestSignedBlend(const char *name, uint32_t blend_equation, const char *equation_name, bool depth_test);

  void TestFixedAlphaSurface(const std::string &name, TestHost::SurfaceColorFormat surface_format,
                             const char *format_name, bool logic_op);

  void TestPointSize(uint32_t point_size);
  void TestPointSizeProgrammable(uint32_t point_size);

  void TestLineWidth(uint32_t line_width);
  //! Draws lines of various directions and sub-pixel positions and prints the ZPASS_PIXEL_COUNT of each one.
  void DrawSubpixelLines(uint32_t line_width);

  void TestPointSprite(const char *name, bool alpha_test);

  void TestClipCount(const char *name, ClipKind kind);

 private:
  struct s_CtxDma report_dma_ctx_{};

  ZPassReport *report_context_object_{nullptr};
};

#endif  // NXDK_PGRAPH_TESTS_ZPASS_PIXEL_COUNT_TESTS_H
