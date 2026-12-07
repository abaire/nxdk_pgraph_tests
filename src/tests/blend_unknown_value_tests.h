#ifndef NXDK_PGRAPH_TESTS_BLEND_UNKNOWN_VALUE_TESTS_H
#define NXDK_PGRAPH_TESTS_BLEND_UNKNOWN_VALUE_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests the effect of writing values that are not defined blend factors or blend equations to
 * NV097_SET_BLEND_FUNC_SFACTOR, NV097_SET_BLEND_FUNC_DFACTOR and NV097_SET_BLEND_EQUATION.
 */
class BlendUnknownValueTests : public TestSuite {
 public:
  BlendUnknownValueTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void TearDownTest() override;

 private:
  enum class Target { SFACTOR, DFACTOR, EQUATION };

  void Test(const std::string& name, Target target);
};

#endif  // NXDK_PGRAPH_TESTS_BLEND_UNKNOWN_VALUE_TESTS_H
