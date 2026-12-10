#ifndef NXDK_PGRAPH_TESTS_HUGE_SCREEN_XY_TESTS_H
#define NXDK_PGRAPH_TESTS_HUGE_SCREEN_XY_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests the rasterization of triangles that have a vertex with a huge but finite (or infinite) screen space x and y.
 */
class HugeScreenXYTests : public TestSuite {
 public:
  HugeScreenXYTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void TearDownTest() override;

 private:
  void Test(const std::string& name, bool fixed_function);
};

#endif  // NXDK_PGRAPH_TESTS_HUGE_SCREEN_XY_TESTS_H
