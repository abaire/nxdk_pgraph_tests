#ifndef NXDK_PGRAPH_TESTS_UB_ATTRIBUTE_FILL_TESTS_H
#define NXDK_PGRAPH_TESTS_UB_ATTRIBUTE_FILL_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests the values the hardware supplies for the components that an unsigned byte vertex attribute does not provide
 * when it is declared with fewer than 4 components.
 */
class UBAttributeFillTests : public TestSuite {
 public:
  UBAttributeFillTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void TearDownTest() override;

 private:
  void Test(const std::string& name);
};

#endif  // NXDK_PGRAPH_TESTS_UB_ATTRIBUTE_FILL_TESTS_H
