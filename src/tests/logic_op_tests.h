#ifndef NXDK_PGRAPH_TESTS_LOGIC_OP_TESTS_H
#define NXDK_PGRAPH_TESTS_LOGIC_OP_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests NV097_SET_LOGIC_OP_ENABLE and NV097_SET_LOGIC_OP.
 *
 * Alpha writes are disabled while drawing with a logic op, so the stored images show only the RGB results.
 */
class LogicOpTests : public TestSuite {
 public:
  LogicOpTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;
  void Deinitialize() override;

 private:
  //! Draws a source color with the given logic op over a set of destination colors.
  void TestOp(const std::string &name, uint32_t op);

  //! Draws a source color with a logic op, with blending using the given equation, and with both enabled at once.
  void TestBlendPrecedence(const std::string &name, uint32_t equation, uint32_t source);

  //! Draws with the NOOP logic op while stencil and depth writes are enabled.
  void TestNoopDepthStencil(const std::string &name);
};

#endif  // NXDK_PGRAPH_TESTS_LOGIC_OP_TESTS_H
