#ifndef NXDK_PGRAPH_TESTS_COLOR_SPACE_CONVERT_TESTS_H
#define NXDK_PGRAPH_TESTS_COLOR_SPACE_CONVERT_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests handling of NV097_SET_CONTROL0_COLOR_SPACE_CONVERT (bits 31:28) and raw YUV 4:2:2 texture sampling.
 */
class ColorSpaceConvertTests : public TestSuite {
 public:
  ColorSpaceConvertTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void Deinitialize() override;
  void TearDownTest() override;

 private:
  void TestDiffuseOffVsOn();
  void TestYUVFormatOffVsOn(const std::string& name, uint32_t xbox_format);
  void TestBreakdownCombiner(const std::string& name, uint32_t xbox_format);
  void TestStage1YUVWithStage0RGB();
  void TestYUY2FilterPreConvert();
  void TestYUVMacropixelLuma();
  void TestPipelineOrderFogBlendAlpha();
  void TestFullRangeCrYCb();

  void ResetState();
  void DrawDiffuseQuad(float left, float top, float right, float bottom, uint8_t r, uint8_t g, uint8_t b,
                       uint8_t a = 0xFF) const;
  void DrawTexturedQuad(float left, float top, float right, float bottom, float u0, float v0, float u1, float v1) const;
};

#endif  // NXDK_PGRAPH_TESTS_COLOR_SPACE_CONVERT_TESTS_H
