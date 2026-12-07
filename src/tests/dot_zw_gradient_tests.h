#ifndef NXDK_PGRAPH_TESTS_DOT_ZW_GRADIENT_TESTS_H
#define NXDK_PGRAPH_TESTS_DOT_ZW_GRADIENT_TESTS_H

#include <cstdint>
#include <string>
#include <vector>

#include "test_suite.h"

class TestHost;

/**
 * Tests PS_TEXTUREMODES_DOT_ZW when the z and w dot products vary across a primitive, so the depth written for each
 * pixel depends on how the two dot products are interpolated and divided.
 */
class DotZWGradientTests : public TestSuite {
 public:
  //! Per-corner values of the two dot products, in the order upper left, upper right, lower right, lower left.
  struct Strip {
    const char* label;
    float z[4];
    float w[4];
  };

  DotZWGradientTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  void Test(const std::string& name, const char* description, const std::vector<Strip>& strips);
};

#endif  // NXDK_PGRAPH_TESTS_DOT_ZW_GRADIENT_TESTS_H
