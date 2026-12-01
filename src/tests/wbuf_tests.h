#ifndef NXDK_PGRAPH_TESTS_WBUF_TESTS_H
#define NXDK_PGRAPH_TESTS_WBUF_TESTS_H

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

  //! Kinds of polygon offset reference point test.
  enum OffsetRefLayout {
    //! Triangles with a horizontal top edge whose top vertex steps through the 16 positions of a 4x4 pixel tile.
    OFFSET_REF_TRI_H,
    //! Triangles with a vertical left edge whose top vertex steps through the 16 positions of a 4x4 pixel tile.
    OFFSET_REF_TRI_V,
    //! TRI_H triangles whose top lies above the window clip top edge, which steps through a tile row.
    OFFSET_REF_CLIP_TOP,
    //! TRI_V triangles whose left lies left of the window clip left edge, which steps through a tile column.
    OFFSET_REF_CLIP_LEFT,
  };

  void TestOffsetReference(const std::string &name, OffsetRefLayout layout, uint32_t clip_phase);
};

#endif  // NXDK_PGRAPH_TESTS_WBUF_TESTS_H
