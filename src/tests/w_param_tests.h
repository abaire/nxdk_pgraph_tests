#ifndef NXDK_PGRAPH_TESTS_INF_TESTS_H
#define NXDK_PGRAPH_TESTS_INF_TESTS_H

#include "test_suite.h"

class TestHost;
namespace PBKitPlusPlus {
class VertexBuffer;
}

class WParamTests : public TestSuite {
 public:
  WParamTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void Deinitialize() override;

 private:
  void CreateGeometryWGaps();
  void TestWGaps(bool texture_perspective_enable);

  void CreateGeometryPositiveWTriangleStrip();
  void TestPositiveWTriangleStrip(bool texture_perspective_enable);

  void CreateGeometryNegativeWTriangleStrip();
  void TestNegativeWTriangleStrip(bool texture_perspective_enable);

  void TestFixedFunctionZeroW(bool draw_quad, bool texture_perspective_enable);
  void TestFixedFunctionZeroInfW(bool draw_quad, float w_multiplier);
  void TestProgZeroInfW(bool draw_quad, float w_multiplier);
  void TestRccZeroInfW(float w_multiplier);
  void TestCornerW(int mode, float w);

 private:
  std::shared_ptr<PBKitPlusPlus::VertexBuffer> triangle_strip_;
  std::shared_ptr<PBKitPlusPlus::VertexBuffer> triangles_;
};

#endif  // NXDK_PGRAPH_TESTS_INF_TESTS_H
