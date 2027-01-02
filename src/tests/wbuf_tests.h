#ifndef NXDK_PGRAPH_TESTS_WBUF_TESTS_H
#define NXDK_PGRAPH_TESTS_WBUF_TESTS_H

#include <string>
#include <utility>
#include <vector>

#include "test_suite.h"

class TestHost;

struct OffsetSetupRow;

class WBufTests : public TestSuite {
 public:
  WBufTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;
  void Deinitialize() override;

 private:
  template <typename Func>
  void Test(int depthf, bool zbias, bool zslope, bool vsh, const char *prim_name, Func draw_prim,
            uint32_t clip_left = 150, uint32_t clip_top = 0);

  //! Edge of the window clip that the OffsetRef triangles' near edges lie outside of.
  enum OffsetRefLayout {
    OFFSET_REF_CLIP_TOP,
    OFFSET_REF_CLIP_LEFT,
  };

  void TestOffsetReference(const std::string &name, OffsetRefLayout layout, uint32_t clip_phase);

  //! Sets up the OffsetSetup_* state: WBuf24D, passthrough program, depth LEQUAL, colour writes off.
  void BeginOffsetSetup(uint32_t clip_left);
  //! Restores the state changed by BeginOffsetSetup and prints the page.
  void EndOffsetSetup(const char *name, bool save_zbuffer = false);
  void SetPolygonOffset(float factor, float bias);
  void SetDepthWriteAndFunc(bool write, uint32_t func);
  enum BarDirection { BAR_RIGHT, BAR_DOWN };
  //! Draws the polygon offset of the geometry in the zeta buffer as a bar, by running draw, which must emit the same
  //! geometry, once per pixel line across the bar with a bias in place of the offset. Line n, counted from start, is
  //! painted if the offset is at least first + n * step. The color alternates every 20 lines.
  template <typename Func>
  void DrawOffsetBars(BarDirection direction, int start, int length, float first, float step, Func draw);

  template <typename Func>
  void DrawOffsetSetupPage(BarDirection direction, int start, Func draw_phase);
  void TestOffsetSetupRows(const char *name, const OffsetSetupRow (&rows)[8]);
  void TestOffsetSetupShape();
  void TestOffsetSetupShapeY();
  void TestOffsetSetupSubpixel();

  //! The roof quad, or the two triangles it has if it is split on the given diagonal.
  enum RoofShape { ROOF_QUAD, ROOF_TRIANGLES_V0V2, ROOF_TRIANGLES_V1V3 };
  void TestOffsetSetupRoofSplit(const char *name, RoofShape shape, uint32_t clip_left);
  void TestWInterpLargeW();
  void TestWInterpLargeWOffset();
  void TestOffsetSetupHugeW();
};

#endif  // NXDK_PGRAPH_TESTS_WBUF_TESTS_H
