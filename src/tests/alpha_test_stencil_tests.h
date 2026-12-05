#ifndef NXDK_PGRAPH_TESTS_ALPHA_TEST_STENCIL_TESTS_H
#define NXDK_PGRAPH_TESTS_ALPHA_TEST_STENCIL_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests whether fragments rejected by the alpha test still apply stencil operations.
 *
 * Each test clears the color buffer to dark blue and the stencil buffer to 0, then draws five red patches with
 * NV097_SET_STENCIL_FUNC ALWAYS and an INCR stencil operation, using a different alpha test configuration for each
 * patch. A green quad is then drawn across all patches with the stencil function EQUAL 1, so green marks pixels whose
 * stencil value was incremented, red marks pixels whose color was written without a stencil change, and blue marks
 * pixels where neither changed.
 */
class AlphaTestStencilTests : public TestSuite {
 public:
  enum class DepthMode {
    //! Depth test disabled, stencil ZPASS operation is INCR.
    kOff,
    //! Depth test LEQUAL against a depth buffer cleared to the maximum value, stencil ZPASS operation is INCR.
    kPass,
    //! Depth test LEQUAL against a depth buffer cleared to 0, stencil ZFAIL operation is INCR.
    kFail,
  };

  AlphaTestStencilTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;
  void Deinitialize() override;

 private:
  void Test(const std::string &name, DepthMode depth_mode);
};

#endif  // NXDK_PGRAPH_TESTS_ALPHA_TEST_STENCIL_TESTS_H
