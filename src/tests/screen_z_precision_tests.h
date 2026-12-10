#ifndef NXDK_PGRAPH_TESTS_SCREEN_Z_PRECISION_TESTS_H
#define NXDK_PGRAPH_TESTS_SCREEN_Z_PRECISION_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests which 24-bit fixed point depth words result from screen space vertex z values that are one unit apart around
 * 2^23 and 2^24, from values that are not integers, and from values at and above 2^24, on both the fixed function and
 * the programmable vertex pipeline, and which float zeta words result when the screen z of a primitive spans several
 * exponents.
 */
class ScreenZPrecisionTests : public TestSuite {
 public:
  ScreenZPrecisionTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  void Test(const std::string& name, bool fixed_function);
  void TestFixedFunctionAssumptions(const std::string& name);
  void TestFloatZetaRamps(const std::string& name);
};

#endif  // NXDK_PGRAPH_TESTS_SCREEN_Z_PRECISION_TESTS_H
