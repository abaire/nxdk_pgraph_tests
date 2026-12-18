#ifndef NXDK_PGRAPH_TESTS_FOG_EXCEPTIONAL_VALUE_TESTS_H
#define NXDK_PGRAPH_TESTS_FOG_EXCEPTIONAL_VALUE_TESTS_H

#include <memory>
#include <vector>

#include "test_suite.h"

class TestHost;

/**
 * Tests the effects of exceptional values (e.g., inf, nan) on the vertex fog
 * coordinate. Fog is set to bright red.
 *
 * Each test renders a series of blueish quads with their fog coordinate set to
 * interesting test values to observe the resulting behavior.
 */
class FogExceptionalValueTests : public TestSuite {
 public:
  FogExceptionalValueTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  void Test(const std::string& name, uint32_t fog_mode, uint32_t fog_gen_mode, bool use_rcp);
  void TestParams(const std::string& name, uint32_t fog_mode, uint32_t fog_gen_mode, uint32_t fog_test_value);
  void TestFactorQuantization(const std::string& name);
  void TestSpecialValueMultiplier(const std::string& name);
  //! Draws quads with a finite fog value on the left edge and an exceptional value on the right edge.
  void TestVshFogMixed(const std::string& name, uint32_t fog_mode, bool zero_multiplier);
  //! Draws triangles with one vertex that has a very large fog value and a possibly small w.
  void TestVshFogLargeSmallW(const std::string& name, uint32_t fog_mode);
};

#endif  // NXDK_PGRAPH_TESTS_FOG_EXCEPTIONAL_VALUE_TESTS_H
