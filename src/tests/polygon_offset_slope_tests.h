#ifndef NXDK_PGRAPH_TESTS_POLYGON_OFFSET_SLOPE_TESTS_H
#define NXDK_PGRAPH_TESTS_POLYGON_OFFSET_SLOPE_TESTS_H

#include <cstdint>
#include <functional>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests the slope term (NV097_SET_POLYGON_OFFSET_SCALE_FACTOR) of the polygon offset on 24-bit fixed point depth for
 * a sweep of small depth gradients and a sweep of factors, with a constant bias of 0.
 */
class PolygonOffsetSlopeTests : public TestSuite {
 public:
  PolygonOffsetSlopeTests(TestHost& host, std::string output_dir, const Config& config);

 private:
  void TestSlopeSweep(const std::string& name);
  void TestFactorSweep(const std::string& name);

  void DrawAndPrintSweep(const std::function<float(uint32_t)>& factor_for_step,
                         const std::function<float(uint32_t)>& dz_for_step);

  //! Prepares a Z24 surface with depth writes enabled and polygon offset fill enabled with bias 0.
  void BeginPage();
  void EndPage(const std::string& name);
};

#endif  // NXDK_PGRAPH_TESTS_POLYGON_OFFSET_SLOPE_TESTS_H
