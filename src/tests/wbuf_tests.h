#ifndef NXDK_PGRAPH_TESTS_WBUF_TESTS_H
#define NXDK_PGRAPH_TESTS_WBUF_TESTS_H

#include <string>
#include <utility>
#include <vector>

#include "test_suite.h"

class TestHost;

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
  void EndOffsetSetup(const char *name);
  //! Clears the zeta buffer, runs draw with the given polygon offset factor and returns Z24 at (x, y), or 0xFFFFFFFF
  //! if the pixel still holds the clear value.
  template <typename Func>
  uint32_t DrawAndReadZeta(float slope, int x, int y, Func draw);
  //! Draws with factor 65536 and 0 and prints Z24(ZS1) - Z24(ZS0) at (x, y) to the given text cell. If flagged is
  //! given, ZS0 is expected to be 0x145: otherwise the value is followed by ! and (label, ZS0) is appended to
  //! flagged.
  template <typename Func>
  void PrintOffset(int text_row, int text_column, int x, int y, Func draw,
                   std::vector<std::pair<std::string, uint32_t>> *flagged = nullptr, const std::string &label = {});

  void TestOffsetSetupShape();
  void TestOffsetSetupSubpixel();
  void TestOffsetSetupRoofSplit();
  void TestWInterpLargeW();
  void TestWInterpLargeWOffset();
  void TestOffsetSetupHugeW();
};

#endif  // NXDK_PGRAPH_TESTS_WBUF_TESTS_H
