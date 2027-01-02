#ifndef NXDK_PGRAPH_TESTS_COLOR_INTERPOLATION_TESTS_H
#define NXDK_PGRAPH_TESTS_COLOR_INTERPOLATION_TESTS_H

#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests the precision of Gouraud colour interpolation.
 */
class ColorInterpolationTests : public TestSuite {
 public:
  ColorInterpolationTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  void TestQuantizationPoint(const std::string& name);
  void TestPerspectiveOffW(const std::string& name);
  void TestVertexOrder(const std::string& name);
};

#endif  // NXDK_PGRAPH_TESTS_COLOR_INTERPOLATION_TESTS_H
