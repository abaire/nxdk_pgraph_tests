#ifndef NXDK_PGRAPH_TESTS_ZPASS_CLIP_COUNT_TESTS_H
#define NXDK_PGRAPH_TESTS_ZPASS_CLIP_COUNT_TESTS_H

#include <pbkit/pbkit.h>

#include <cstdint>
#include <string>

#include "test_host.h"
#include "test_suite.h"

class TestHost;

/**
 * Tests which pixels NV097_SET_ZPASS_PIXEL_COUNT includes when the surface clip, the window clip or the depth test
 * removes part of a quad.
 */
class ZPassClipCountTests : public TestSuite {
  // From xemu
  // https://github.com/xemu-project/xemu/blob/c67843384031e0edaab3db91ec496464b931789b/hw/xbox/nv2a/pgraph/pgraph.c#L3128
  struct ZPassReport {
    uint64_t timestamp;
    uint32_t report;
    uint32_t reserved;
  };

  enum class ClipKind {
    kNone,
    kSurface,
    kWindowInclusive,
    kWindowExclusive,
    kDepthFail,
  };

 public:
  ZPassClipCountTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;
  void Deinitialize() override;

 private:
  void TestClipCount(const std::string &name, ClipKind kind);

 private:
  struct s_CtxDma report_dma_ctx_ {};

  ZPassReport *report_context_object_{nullptr};
};

#endif  // NXDK_PGRAPH_TESTS_ZPASS_CLIP_COUNT_TESTS_H
