#ifndef NXDK_PGRAPH_TESTS_FF_COMPOSITE_ROUNDING_TESTS_H
#define NXDK_PGRAPH_TESTS_FF_COMPOSITE_ROUNDING_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests the rounding of the fixed function composite matrix transform. The same operands as the
 * VertexShaderRoundingTests OpRounding_DP4 / OpRounding_DP4SumAB / OpRounding_ADDWindow pages are fed through the
 * fixed function path instead of a vertex program, and the resulting screen z is read back.
 */
class FFCompositeRoundingTests : public TestSuite {
 public:
  struct Case {
    const char* label;
    uint32_t a;
    uint32_t b;
    uint32_t c;
  };

  FFCompositeRoundingTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  enum class Mode { PRODUCT, SUM };

  void Test(const std::string& name, Mode mode, const Case* cases, uint32_t num_cases);
};

#endif  // NXDK_PGRAPH_TESTS_FF_COMPOSITE_ROUNDING_TESTS_H
