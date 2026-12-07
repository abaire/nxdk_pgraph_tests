#ifndef NXDK_PGRAPH_TESTS_CONSTANT_DIFFUSE_SPECULAR_TESTS_H
#define NXDK_PGRAPH_TESTS_CONSTANT_DIFFUSE_SPECULAR_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests the colors that reach the combiners when a vertex program writes constants to oDiffuse and oSpecular, for
 * lighting enabled and disabled, SET_SPECULAR_ENABLE and each SET_LIGHT_CONTROL flag combination.
 */
class ConstantDiffuseSpecularTests : public TestSuite {
 public:
  ConstantDiffuseSpecularTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void TearDownTest() override;

 private:
  void Test(const std::string& name, bool lighting_enabled);
};

#endif  // NXDK_PGRAPH_TESTS_CONSTANT_DIFFUSE_SPECULAR_TESTS_H
