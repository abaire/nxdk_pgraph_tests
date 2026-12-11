#ifndef NXDK_PGRAPH_TESTS_SMOOTHED_LINE_COVERAGE_TESTS_H
#define NXDK_PGRAPH_TESTS_SMOOTHED_LINE_COVERAGE_TESTS_H

#include <memory>
#include <string>

#include "test_host.h"
#include "test_suite.h"

/**
 * Reads back the raw sample coverage that smoothed (NV097_SET_LINE_SMOOTH_ENABLE) 1 and 2 pixel wide lines leave in
 * an A8R8G8B8 surface, before any downsample, at sub-pixel offsets of 0 .. 7/8 pixel, on a non-antialiased surface and
 * on the 2x1 and 2x2 antialiased surfaces.
 */
class SmoothedLineCoverageTests : public TestSuite {
 public:
  SmoothedLineCoverageTests(TestHost& host, std::string output_dir, const Config& config);

 private:
  void Test(const std::string& name, TestHost::AntiAliasingSetting aa);
};

#endif  // NXDK_PGRAPH_TESTS_SMOOTHED_LINE_COVERAGE_TESTS_H
