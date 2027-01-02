#ifndef NXDK_PGRAPH_TESTS_INF_TESTS_H
#define NXDK_PGRAPH_TESTS_INF_TESTS_H

#include "test_suite.h"

class TestHost;
namespace PBKitPlusPlus {
class VertexBuffer;
}

/**
 * Tests how vertices whose w is zero, infinite, negative, or extremely small or large are rasterized and interpolated,
 * with the fixed function pipeline and with vertex programs.
 */
class WParamTests : public TestSuite {
 public:
  WParamTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void Deinitialize() override;

 private:
  //! How the far corner of the corner_w triangles is specified.
  enum class CornerWMode {
    //! Fixed function, clip (x, y) = (100, 100) * w, so x / w is always (100, 100).
    FF_SCALED,
    //! Fixed function, clip (x, y) = (100, 100) regardless of w, so x / w grows as w shrinks.
    FF_FIXED,
    //! Passthrough program, screen position (420, 340) regardless of w.
    PROG,
  };

  //! A w value for the far corner of a corner_w triangle and the label used in the test name.
  struct CornerW {
    float w;
    const char* label;
  };

  //! Primitive topology used by the negative-w degenerate join tests.
  enum class NegJoinPrimitive {
    TSTRIP,
    TLIST,
    TFAN,
  };
  enum class NegJoinMode {
    ALL_NEGATIVE,
    MIXED_SIGN,
  };

  static std::string MakeCornerWTestName(CornerWMode mode, const CornerW& corner);
  static std::string MakeNegJoinTestName(NegJoinPrimitive prim, NegJoinMode mode);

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
  void TestCornerW(CornerWMode mode, const CornerW& corner, bool far_vertex_first = false);
  void TestNegativeWJoin(NegJoinPrimitive prim, NegJoinMode mode);
  void TestZeroLenLineList();
  void TestZeroLenPolyLine();
  void TestZeroLenLineStrip();
  void TestFarVertexFirstProg();
  void TestTinyWReadout();
  void BeginTinyW();
  void EndTinyW();
  void TestTinyWConstantS();

 private:
  std::shared_ptr<PBKitPlusPlus::VertexBuffer> triangle_strip_;
  std::shared_ptr<PBKitPlusPlus::VertexBuffer> triangles_;
};

#endif  // NXDK_PGRAPH_TESTS_INF_TESTS_H
