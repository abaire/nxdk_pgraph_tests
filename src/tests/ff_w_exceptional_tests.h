#ifndef NXDK_PGRAPH_TESTS_FF_W_EXCEPTIONAL_TESTS_H
#define NXDK_PGRAPH_TESTS_FF_W_EXCEPTIONAL_TESTS_H

#include <cstdint>
#include <string>
#include <vector>

#include "test_suite.h"

class TestHost;

/**
 * Tests how the fixed function pipeline treats unusual vertex w values (denormal, NaN, near the clamp thresholds and
 * large but finite) in the perspective divide of a flat quad. Also tests the fixed function pipeline run in the user
 * transform range instead of the privileged one.
 */
class FFWExceptionalTests : public TestSuite {
 public:
  struct Cell {
    uint32_t bits;
    const char* label;
  };

  //! Factor applied to the x and y clip coordinates of the test quad.
  enum class XYScale {
    BY_W,
    UNSCALED,
    BY_2_POW_NEG_64,
  };

  FFWExceptionalTests(TestHost& host, std::string output_dir, const Config& config);

 private:
  void Test(const std::string& name, const std::vector<Cell>& cells, XYScale xy_scale);
  void TestUserRange();
};

#endif  // NXDK_PGRAPH_TESTS_FF_W_EXCEPTIONAL_TESTS_H
