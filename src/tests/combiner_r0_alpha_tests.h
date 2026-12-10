#ifndef NXDK_PGRAPH_TESTS_COMBINER_R0_ALPHA_TESTS_H
#define NXDK_PGRAPH_TESTS_COMBINER_R0_ALPHA_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests which value ends up in r0.a when both the RGB portion ("blue to alpha") and the alpha portion of the same
 * combiner stage write it.
 */
class CombinerR0AlphaTests : public TestSuite {
 public:
  CombinerR0AlphaTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void TearDownTest() override;

 private:
  void Test(const std::string& name);
};

#endif  // NXDK_PGRAPH_TESTS_COMBINER_R0_ALPHA_TESTS_H
