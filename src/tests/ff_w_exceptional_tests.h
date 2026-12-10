#ifndef NXDK_PGRAPH_TESTS_FF_W_EXCEPTIONAL_TESTS_H
#define NXDK_PGRAPH_TESTS_FF_W_EXCEPTIONAL_TESTS_H

#include <cstdint>
#include <string>
#include <vector>

#include "test_suite.h"

class TestHost;

/**
 * Tests how the fixed function pipeline treats unusual vertex w values (denormal, NaN, near the clamp thresholds and
 * large but finite) in the perspective divide of a flat quad.
 */
class FFWExceptionalTests : public TestSuite {
 public:
  struct Cell {
    uint32_t bits;
    const char* label;
  };

  FFWExceptionalTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  void Test(const std::string& name, const std::vector<Cell>& cells, bool scale_xy_by_w);
};

#endif  // NXDK_PGRAPH_TESTS_FF_W_EXCEPTIONAL_TESTS_H
