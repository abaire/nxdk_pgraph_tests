#include "wbuf_tests.h"

#include <pbkit/pbkit.h>

#include <algorithm>
#include <cstdlib>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <windows.h>
#pragma clang diagnostic pop

#include <xboxkrnl/xboxkrnl.h>

#include "../test_host.h"
#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "shaders/perspective_vertex_shader.h"
#include "texture_generator.h"
#include "third_party/gpu_m2m.h"

static constexpr const char kTestWBuf[] = "WBuf";
static constexpr const char kTestZBuf[] = "ZBuf";
static constexpr const char kPrimLineStrip[] = "LineStrip";
static constexpr const char kPrimFloorQuad[] = "FloorQuad";
static constexpr const char kPrimRoofQuad[] = "RoofQuad";
static constexpr const char kPrimWallQuad[] = "WallQuad";
static constexpr const char kPrimRiddick[] = "Riddick";
static constexpr const char kPrimFloorClip[] = "ClipF";
static constexpr const char kPrimWallClip[] = "ClipW";
static constexpr const char kPrimTrunc0[] = "Trunc0";
static constexpr const char kPrimTruncNeg[] = "TruncNeg";
static constexpr const char kPrimLargeZ[] = "LargeZ";
static constexpr const char kPrimHTri[] = "TriH";
static constexpr const char kPrimVTri[] = "TriV";
static constexpr float kWBufferZBias = 16.0f;
static constexpr float kWBufferZSlope = 65536.0f;
static constexpr float kZBufferZSlope = 16.0f;
static constexpr uint32_t kClipLeft = 150;
static constexpr uint32_t kClipTop = 0;

static constexpr const char kOffsetRefClipTop[] = "OffsetRef_ClipTop";
static constexpr const char kOffsetRefClipLeft[] = "OffsetRef_ClipLeft";
static constexpr float kOffsetRefSlope = 65536.0f;
static constexpr float kOffsetRefNearW = 325.0f;
static constexpr float kOffsetRefFarW = 58.0f;
static constexpr int kOffsetRefVertexTopBase = 60;
static constexpr int kOffsetRefVertexLeftBase = 400;
static constexpr uint32_t kOffsetRefClipTopBase = 100;
static constexpr uint32_t kOffsetRefClipLeftBase = 440;

static constexpr const char kOffsetSetupShape[] = "OffsetSetup_Shape";
static constexpr const char kOffsetSetupShapeY[] = "OffsetSetup_ShapeY";
static constexpr const char kOffsetSetupSubpixel[] = "OffsetSetup_Subpixel";
static constexpr const char kOffsetSetupRoofSplit[] = "OffsetSetup_RoofSplit";
static constexpr const char kOffsetSetupRoofSplitV0V2Clip[] = "OffsetSetup_RoofSplit_V0V2_Clip150";
static constexpr const char kOffsetSetupRoofSplitV1V3[] = "OffsetSetup_RoofSplit_V1V3";
static constexpr const char kOffsetSetupRoofSplitV1V3Clip[] = "OffsetSetup_RoofSplit_V1V3_Clip150";
static constexpr const char kWInterpLargeW[] = "WInterp_LargeW";
static constexpr const char kWInterpLargeWOffset[] = "WInterp_LargeW_Offset";
static constexpr const char kOffsetHugeW[] = "OffsetSetup_HugeW";

static const std::vector<int> kVertSampleCoords = {
    159, 0,   159, 32,  159, 64,  159, 96,  159, 128, 159, 160, 159, 192, 159,
    224, 159, 256, 159, 288, 159, 320, 159, 352, 159, 384, 159, 416, 159, 448,
};

static const std::vector<int> kHorizSampleCoords = {
    159, 5,   193, 5,   227, 5,   261, 5,   295, 5,   329, 5,   363, 5,   397,
    5,   431, 5,   465, 5,   499, 5,   533, 5,   567, 5,   601, 5,   635, 5,
};

static const std::vector<int> kRiddickSampleCoords = {
    316, 262, 270, 266, 184, 479, 150, 463,
};

static bool IsWBuf(int depthf) { return depthf & 4; }

static int GetDepthBits(int depthf) { return (depthf & 2) ? 24 : 16; }

static bool IsFloatDepth(int depthf) { return depthf & 1; }

static std::string MakeTestName(const char *prim_name, int depthf, bool zbias, bool zslope, bool vsh,
                                uint32_t clip_left = kClipLeft, uint32_t clip_top = kClipTop) {
  bool wbuf = IsWBuf(depthf);
  int depth_bits = GetDepthBits(depthf);
  bool float_depth = IsFloatDepth(depthf);

  char depth_buf[32] = {0};
  snprintf(depth_buf, sizeof(depth_buf), "%s%d%c", wbuf ? kTestWBuf : kTestZBuf, depth_bits, float_depth ? 'F' : 'D');

  char clip_buf[32] = {0};
  if (clip_left != kClipLeft || clip_top != kClipTop) {
    snprintf(clip_buf, sizeof(clip_buf), "-%03d-%03d", clip_left, clip_top);
  }

  return std::string(depth_buf) + "_" + prim_name + clip_buf + "_V" + (vsh ? "1" : "0") + "_ZB" + (zbias ? "1" : "0") +
         "_ZS" + (zslope ? "1" : "0");
}

/**
 * Initializes the test suite and creates test cases.
 *
 * Test names other than OffsetRef_* have the form WBuf24D_FloorQuad_V1_ZB0_ZS1, with an optional window clip suffix
 * after the primitive as in WBuf24D_ClipF-150-032_V1_ZB0_ZS1 (clip left 150, clip top 32). The prefix is WBuf or ZBuf,
 * then 16 or 24, then D or F. WBuf sets Z_PERSPECTIVE_ENABLE (w-buffering) and ZBuf clears it. 16 selects a Z16 zeta
 * surface and 24 selects Z24S8. D selects fixed point depth and F floating point depth. V1 draws screen-space vertices
 * through a passthrough program and V0 draws through the fixed-function pipeline. ZB1 sets the polygon offset bias to
 * 16. ZS1 sets the polygon offset scale factor to 65536 for WBuf and 16 for ZBuf. Polygon offset fill is enabled when
 * either is set.
 *
 * Each of these tests draws its primitive textured with a cyan and black checkerboard, with depth test LEQUAL and
 * depth writes enabled, into a zeta buffer cleared to its maximum value. The window clip left edge is at column 150
 * and its top edge at row 0 unless the name carries a clip suffix. Each "Z=" line prints the zeta value at the end of
 * its yellow line: the raw 16-bit value for Z16 and the Z24S8 value shifted right by 8 for Z24S8. For F formats this
 * is the stored bit pattern.
 *
 * The primitives are:
 *
 * FloorQuad (V1): A screen-wide quad with its top edge at row -34.3 (z 16809768, w 325.8) and its bottom edge at row
 *   453 (z 16572698, w 58.38), wider at the bottom. Samples run down column 159, rows 0 to 448 every 32.
 *
 * RoofQuad: The FloorQuad quad flipped vertically: top edge at row 0 (z 16572698, w 58.38), bottom edge at row 487.3
 *   (z 16809768, w 325.8). Samples run down column 159, rows 0 to 448 every 32.
 *
 * WallQuad: The FloorQuad quad turned on its side: right edge at column 637.3 (z 16809768, w 325.8), left edge at
 *   column 150 (z 16572698, w 58.38). Samples run along row 5, columns 159 to 635 every 34.
 *
 * LargeZ: A full-screen quad with z = w = 16777046 at the top edge and 16777047 at the bottom edge. Samples run down
 *   column 159, rows 0 to 448 every 32.
 *
 * LineStrip: A line strip from (321, 0.5) to (159.5, 0.5) to (159.5, 448.5) to (321, 448.5), with (z, w) of (16777210,
 *   58.38), (16777210, 325.8), (16572698, 58.38) and (16572698, 325.8) at those vertices. Samples run right to left
 *   along row 0 (columns 320, 267, 214, 159), down column 159 every 56 rows, then left to right along row 448 (columns
 *   214, 267, 320).
 *
 * TriH: Triangles every 20 columns from column 160, each with a 10 pixel horizontal top edge at z = w = 325 and a
 *   third vertex 200 rows below its top left vertex at z = w = 58. Each triangle is 1 row lower than the one to its
 *   left. Samples are at the top left vertex of the first 15 triangles.
 *
 * TriV: Triangles every 20 rows from row 0, each with a 10 pixel vertical left edge at z = w = 325 and a third vertex
 *   200 columns right of its top left vertex at z = w = 58. Each triangle is 1 column further right than the one above
 *   it. Samples are at the top left vertex of the first 15 triangles.
 *
 * FloorQuad (V0): A fixed-function quad 30000 units wide in the plane y = 0, from z = -10 to z = 30000, seen from (0,
 *   50, -7) looking at (0, 47, 0) through the XDK default viewport and projection. Samples run down column 159, rows 0
 *   to 448 every 32.
 *
 * @tc ZBuf16D_FloorQuad_V1_ZB0_ZS0
 *   FloorQuad (V1). On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16D_RoofQuad_V1_ZB0_ZS0
 *   RoofQuad. On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16D_WallQuad_V1_ZB0_ZS0
 *   WallQuad. On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16D_LargeZ_V1_ZB0_ZS0
 *   LargeZ. On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16D_LineStrip_V1_ZB0_ZS0
 *   LineStrip. On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16D_TriH_V1_ZB0_ZS0
 *   TriH. On hardware, every sample is 0x0145.
 *
 * @tc ZBuf16D_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0x0145.
 *
 * @tc ZBuf16D_FloorQuad_V1_ZB0_ZS1
 *   FloorQuad (V1). On hardware, the values match ZBuf16D_FloorQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_RoofQuad_V1_ZB0_ZS1
 *   RoofQuad. On hardware, the values match ZBuf16D_RoofQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_WallQuad_V1_ZB0_ZS1
 *   WallQuad. On hardware, the values match ZBuf16D_WallQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_LargeZ_V1_ZB0_ZS1
 *   LargeZ. On hardware, the values match ZBuf16D_LargeZ_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_LineStrip_V1_ZB0_ZS1
 *   LineStrip. On hardware, the values match ZBuf16D_LineStrip_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_TriH_V1_ZB0_ZS1
 *   TriH. On hardware, each sample is 0x15 more than in ZBuf16D_TriH_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_TriV_V1_ZB0_ZS1
 *   TriV. On hardware, each sample is 0x15 more than in ZBuf16D_TriV_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_FloorQuad_V1_ZB1_ZS0
 *   FloorQuad (V1). On hardware, the values match ZBuf16D_FloorQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_RoofQuad_V1_ZB1_ZS0
 *   RoofQuad. On hardware, the values match ZBuf16D_RoofQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_WallQuad_V1_ZB1_ZS0
 *   WallQuad. On hardware, the values match ZBuf16D_WallQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_LargeZ_V1_ZB1_ZS0
 *   LargeZ. On hardware, the values match ZBuf16D_LargeZ_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_LineStrip_V1_ZB1_ZS0
 *   LineStrip. On hardware, the values match ZBuf16D_LineStrip_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_TriH_V1_ZB1_ZS0
 *   TriH. On hardware, each sample is 0x10 more than in ZBuf16D_TriH_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_TriV_V1_ZB1_ZS0
 *   TriV. On hardware, each sample is 0x10 more than in ZBuf16D_TriV_V1_ZB0_ZS0.
 *
 * @tc ZBuf16D_FloorQuad_V1_ZB1_ZS1
 *   FloorQuad (V1). On hardware, the values match ZBuf16D_FloorQuad_V1_ZB0_ZS1.
 *
 * @tc ZBuf16D_RoofQuad_V1_ZB1_ZS1
 *   RoofQuad. On hardware, the values match ZBuf16D_RoofQuad_V1_ZB0_ZS1.
 *
 * @tc ZBuf16D_WallQuad_V1_ZB1_ZS1
 *   WallQuad. On hardware, the values match ZBuf16D_WallQuad_V1_ZB0_ZS1.
 *
 * @tc ZBuf16D_LargeZ_V1_ZB1_ZS1
 *   LargeZ. On hardware, the values match ZBuf16D_LargeZ_V1_ZB0_ZS1.
 *
 * @tc ZBuf16D_LineStrip_V1_ZB1_ZS1
 *   LineStrip. On hardware, the values match ZBuf16D_LineStrip_V1_ZB0_ZS1.
 *
 * @tc ZBuf16D_TriH_V1_ZB1_ZS1
 *   TriH. On hardware, each sample is 0x10 more than in ZBuf16D_TriH_V1_ZB0_ZS1.
 *
 * @tc ZBuf16D_TriV_V1_ZB1_ZS1
 *   TriV. On hardware, each sample is 0x10 more than in ZBuf16D_TriV_V1_ZB0_ZS1.
 *
 * @tc ZBuf16F_FloorQuad_V1_ZB0_ZS0
 *   FloorQuad (V1). On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16F_RoofQuad_V1_ZB0_ZS0
 *   RoofQuad. On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16F_WallQuad_V1_ZB0_ZS0
 *   WallQuad. On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16F_LargeZ_V1_ZB0_ZS0
 *   LargeZ. On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16F_LineStrip_V1_ZB0_ZS0
 *   LineStrip. On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16F_TriH_V1_ZB0_ZS0
 *   TriH. On hardware, every sample is 0xF450.
 *
 * @tc ZBuf16F_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0xF450.
 *
 * @tc ZBuf16F_FloorQuad_V1_ZB0_ZS1
 *   FloorQuad (V1). On hardware, the values match ZBuf16F_FloorQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_RoofQuad_V1_ZB0_ZS1
 *   RoofQuad. On hardware, the values match ZBuf16F_RoofQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_WallQuad_V1_ZB0_ZS1
 *   WallQuad. On hardware, the values match ZBuf16F_WallQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_LargeZ_V1_ZB0_ZS1
 *   LargeZ. On hardware, the values match ZBuf16F_LargeZ_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_LineStrip_V1_ZB0_ZS1
 *   LineStrip. On hardware, the values match ZBuf16F_LineStrip_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_TriH_V1_ZB0_ZS1
 *   TriH. On hardware, each sample is 0x156 more than in ZBuf16F_TriH_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_TriV_V1_ZB0_ZS1
 *   TriV. On hardware, each sample is 0x156 more than in ZBuf16F_TriV_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_FloorQuad_V1_ZB1_ZS0
 *   FloorQuad (V1). On hardware, the values match ZBuf16F_FloorQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_RoofQuad_V1_ZB1_ZS0
 *   RoofQuad. On hardware, the values match ZBuf16F_RoofQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_WallQuad_V1_ZB1_ZS0
 *   WallQuad. On hardware, the values match ZBuf16F_WallQuad_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_LargeZ_V1_ZB1_ZS0
 *   LargeZ. On hardware, the values match ZBuf16F_LargeZ_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_LineStrip_V1_ZB1_ZS0
 *   LineStrip. On hardware, the values match ZBuf16F_LineStrip_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_TriH_V1_ZB1_ZS0
 *   TriH. On hardware, each sample is 0x100 more than in ZBuf16F_TriH_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_TriV_V1_ZB1_ZS0
 *   TriV. On hardware, each sample is 0x100 more than in ZBuf16F_TriV_V1_ZB0_ZS0.
 *
 * @tc ZBuf16F_FloorQuad_V1_ZB1_ZS1
 *   FloorQuad (V1). On hardware, the values match ZBuf16F_FloorQuad_V1_ZB0_ZS1.
 *
 * @tc ZBuf16F_RoofQuad_V1_ZB1_ZS1
 *   RoofQuad. On hardware, the values match ZBuf16F_RoofQuad_V1_ZB0_ZS1.
 *
 * @tc ZBuf16F_WallQuad_V1_ZB1_ZS1
 *   WallQuad. On hardware, the values match ZBuf16F_WallQuad_V1_ZB0_ZS1.
 *
 * @tc ZBuf16F_LargeZ_V1_ZB1_ZS1
 *   LargeZ. On hardware, the values match ZBuf16F_LargeZ_V1_ZB0_ZS1.
 *
 * @tc ZBuf16F_LineStrip_V1_ZB1_ZS1
 *   LineStrip. On hardware, the values match ZBuf16F_LineStrip_V1_ZB0_ZS1.
 *
 * @tc ZBuf16F_TriH_V1_ZB1_ZS1
 *   TriH. On hardware, each sample is 0x100 more than in ZBuf16F_TriH_V1_ZB0_ZS1.
 *
 * @tc ZBuf16F_TriV_V1_ZB1_ZS1
 *   TriV. On hardware, each sample is 0x100 more than in ZBuf16F_TriV_V1_ZB0_ZS1.
 *
 * @tc ZBuf24D_FloorQuad_V1_ZB0_ZS0
 *   FloorQuad (V1). On hardware, the first 2 samples are 0xFFFFFF, then the samples fall from 0xFFC361 to 0xFCE9A7.
 *
 * @tc ZBuf24D_RoofQuad_V1_ZB0_ZS0
 *   RoofQuad. On hardware, the samples rise from 0xFCE20D to 0xFFF896; the last 1 is 0xFFFFFF.
 *
 * @tc ZBuf24D_WallQuad_V1_ZB0_ZS0
 *   WallQuad. On hardware, the samples rise from 0xFCF327 to 0xFFFA7D; the last 2 are 0xFFFFFF.
 *
 * @tc ZBuf24D_LargeZ_V1_ZB0_ZS0
 *   LargeZ. On hardware, every sample is 0xFFFF56.
 *
 * @tc ZBuf24D_LineStrip_V1_ZB0_ZS0
 *   LineStrip. On hardware, the samples are 0xFFFFFA, 0xFFFFFA, 0xFFFFFA, 0xFFFFFA, 0xFF9C1E, 0xFF3842, 0xFED466,
 *   0xFE708A, 0xFE0CAE, 0xFDA8D1, 0xFD44F5, 0xFFFFFF, 0xFCE11A, 0xFCE11A, 0xFCE11A.
 *
 * @tc ZBuf24D_TriH_V1_ZB0_ZS0
 *   TriH. On hardware, every sample is 0x000145.
 *
 * @tc ZBuf24D_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0x000145.
 *
 * @tc ZBuf24D_FloorQuad_V1_ZB0_ZS1
 *   FloorQuad (V1). On hardware, the first 2 samples are 0xFFFFFF, then the samples fall from 0xFFE1C8 to 0xFD080E.
 *
 * @tc ZBuf24D_RoofQuad_V1_ZB0_ZS1
 *   RoofQuad. On hardware, the samples rise from 0xFD0074 to 0xFFDA2E; the last 2 are 0xFFFFFF.
 *
 * @tc ZBuf24D_WallQuad_V1_ZB0_ZS1
 *   WallQuad. On hardware, the samples rise from 0xFD118E to 0xFFD847; the last 3 are 0xFFFFFF.
 *
 * @tc ZBuf24D_LargeZ_V1_ZB0_ZS1
 *   LargeZ. On hardware, the values match ZBuf24D_LargeZ_V1_ZB0_ZS0.
 *
 * @tc ZBuf24D_LineStrip_V1_ZB0_ZS1
 *   LineStrip. On hardware, the values match ZBuf24D_LineStrip_V1_ZB0_ZS0.
 *
 * @tc ZBuf24D_TriH_V1_ZB0_ZS1
 *   TriH. On hardware, each sample is 0x15 more than in ZBuf24D_TriH_V1_ZB0_ZS0.
 *
 * @tc ZBuf24D_TriV_V1_ZB0_ZS1
 *   TriV. On hardware, each sample is 0x15 more than in ZBuf24D_TriV_V1_ZB0_ZS0.
 *
 * @tc ZBuf24D_FloorQuad_V1_ZB1_ZS0
 *   FloorQuad (V1). On hardware, the first 2 samples are 0xFFFFFF, then the samples fall from 0xFFC371 to 0xFCE9B7.
 *
 * @tc ZBuf24D_RoofQuad_V1_ZB1_ZS0
 *   RoofQuad. On hardware, the samples rise from 0xFCE21D to 0xFFF8A6; the last 1 is 0xFFFFFF.
 *
 * @tc ZBuf24D_WallQuad_V1_ZB1_ZS0
 *   WallQuad. On hardware, the samples rise from 0xFCF337 to 0xFFFA8D; the last 2 are 0xFFFFFF.
 *
 * @tc ZBuf24D_LargeZ_V1_ZB1_ZS0
 *   LargeZ. On hardware, each sample is 0x10 more than in ZBuf24D_LargeZ_V1_ZB0_ZS0.
 *
 * @tc ZBuf24D_LineStrip_V1_ZB1_ZS0
 *   LineStrip. On hardware, the values match ZBuf24D_LineStrip_V1_ZB0_ZS0.
 *
 * @tc ZBuf24D_TriH_V1_ZB1_ZS0
 *   TriH. On hardware, each sample is 0x10 more than in ZBuf24D_TriH_V1_ZB0_ZS0.
 *
 * @tc ZBuf24D_TriV_V1_ZB1_ZS0
 *   TriV. On hardware, each sample is 0x10 more than in ZBuf24D_TriV_V1_ZB0_ZS0.
 *
 * @tc ZBuf24D_FloorQuad_V1_ZB1_ZS1
 *   FloorQuad (V1). On hardware, the first 2 samples are 0xFFFFFF, then the samples fall from 0xFFE1D8 to 0xFD081E.
 *
 * @tc ZBuf24D_RoofQuad_V1_ZB1_ZS1
 *   RoofQuad. On hardware, the samples rise from 0xFD0084 to 0xFFDA3E; the last 2 are 0xFFFFFF.
 *
 * @tc ZBuf24D_WallQuad_V1_ZB1_ZS1
 *   WallQuad. On hardware, the samples rise from 0xFD119E to 0xFFD857; the last 3 are 0xFFFFFF.
 *
 * @tc ZBuf24D_LargeZ_V1_ZB1_ZS1
 *   LargeZ. On hardware, each sample is 0x10 more than in ZBuf24D_LargeZ_V1_ZB0_ZS1.
 *
 * @tc ZBuf24D_LineStrip_V1_ZB1_ZS1
 *   LineStrip. On hardware, the values match ZBuf24D_LineStrip_V1_ZB0_ZS1.
 *
 * @tc ZBuf24D_TriH_V1_ZB1_ZS1
 *   TriH. On hardware, each sample is 0x10 more than in ZBuf24D_TriH_V1_ZB0_ZS1.
 *
 * @tc ZBuf24D_TriV_V1_ZB1_ZS1
 *   TriV. On hardware, each sample is 0x10 more than in ZBuf24D_TriV_V1_ZB0_ZS1.
 *
 * @tc ZBuf24F_FloorQuad_V1_ZB0_ZS0
 *   FloorQuad (V1). On hardware, the samples fall from 0x97003D to 0x96F9D3.
 *
 * @tc ZBuf24F_RoofQuad_V1_ZB0_ZS0
 *   RoofQuad. On hardware, the samples rise from 0x96F9C4 to 0x970035.
 *
 * @tc ZBuf24F_WallQuad_V1_ZB0_ZS0
 *   WallQuad. On hardware, the samples rise from 0x96F9E6 to 0x97007B.
 *
 * @tc ZBuf24F_LargeZ_V1_ZB0_ZS0
 *   LargeZ. On hardware, every sample is 0x96FFFE.
 *
 * @tc ZBuf24F_LineStrip_V1_ZB0_ZS0
 *   LineStrip. On hardware, the samples are 0x96FFFF, 0x96FFFF, 0x96FFFF, 0x96FFFF, 0x96FF38, 0x96FE70, 0x96FDA8,
 *   0x96FCE1, 0x96FC19, 0x96FB51, 0x96FA89, 0xFFFFFF, 0x96F9C2, 0x96F9C2, 0x96F9C2.
 *
 * @tc ZBuf24F_TriH_V1_ZB0_ZS0
 *   TriH. On hardware, every sample is 0x874500.
 *
 * @tc ZBuf24F_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0x874500.
 *
 * @tc ZBuf24F_FloorQuad_V1_ZB0_ZS1
 *   FloorQuad (V1). On hardware, the samples fall from 0x97005B to 0x96FA10.
 *
 * @tc ZBuf24F_RoofQuad_V1_ZB0_ZS1
 *   RoofQuad. On hardware, the samples rise from 0x96FA00 to 0x970053.
 *
 * @tc ZBuf24F_WallQuad_V1_ZB0_ZS1
 *   WallQuad. On hardware, the samples rise from 0x96FA23 to 0x97009A.
 *
 * @tc ZBuf24F_LargeZ_V1_ZB0_ZS1
 *   LargeZ. On hardware, the values match ZBuf24F_LargeZ_V1_ZB0_ZS0.
 *
 * @tc ZBuf24F_LineStrip_V1_ZB0_ZS1
 *   LineStrip. On hardware, the values match ZBuf24F_LineStrip_V1_ZB0_ZS0.
 *
 * @tc ZBuf24F_TriH_V1_ZB0_ZS1
 *   TriH. On hardware, each sample is 0x1569 more than in ZBuf24F_TriH_V1_ZB0_ZS0.
 *
 * @tc ZBuf24F_TriV_V1_ZB0_ZS1
 *   TriV. On hardware, each sample is 0x1569 more than in ZBuf24F_TriV_V1_ZB0_ZS0.
 *
 * @tc ZBuf24F_FloorQuad_V1_ZB1_ZS0
 *   FloorQuad (V1). On hardware, the samples fall from 0x97003D to 0x96F9D3.
 *
 * @tc ZBuf24F_RoofQuad_V1_ZB1_ZS0
 *   RoofQuad. On hardware, the samples rise from 0x96F9C4 to 0x970035.
 *
 * @tc ZBuf24F_WallQuad_V1_ZB1_ZS0
 *   WallQuad. On hardware, the samples rise from 0x96F9E6 to 0x97007B.
 *
 * @tc ZBuf24F_LargeZ_V1_ZB1_ZS0
 *   LargeZ. On hardware, the values match ZBuf24F_LargeZ_V1_ZB0_ZS0.
 *
 * @tc ZBuf24F_LineStrip_V1_ZB1_ZS0
 *   LineStrip. On hardware, the values match ZBuf24F_LineStrip_V1_ZB0_ZS0.
 *
 * @tc ZBuf24F_TriH_V1_ZB1_ZS0
 *   TriH. On hardware, each sample is 0x1000 more than in ZBuf24F_TriH_V1_ZB0_ZS0.
 *
 * @tc ZBuf24F_TriV_V1_ZB1_ZS0
 *   TriV. On hardware, each sample is 0x1000 more than in ZBuf24F_TriV_V1_ZB0_ZS0.
 *
 * @tc ZBuf24F_FloorQuad_V1_ZB1_ZS1
 *   FloorQuad (V1). On hardware, the samples fall from 0x97005B to 0x96FA10.
 *
 * @tc ZBuf24F_RoofQuad_V1_ZB1_ZS1
 *   RoofQuad. On hardware, the samples rise from 0x96FA01 to 0x970053.
 *
 * @tc ZBuf24F_WallQuad_V1_ZB1_ZS1
 *   WallQuad. On hardware, the samples rise from 0x96FA23 to 0x97009A.
 *
 * @tc ZBuf24F_LargeZ_V1_ZB1_ZS1
 *   LargeZ. On hardware, the values match ZBuf24F_LargeZ_V1_ZB0_ZS1.
 *
 * @tc ZBuf24F_LineStrip_V1_ZB1_ZS1
 *   LineStrip. On hardware, the values match ZBuf24F_LineStrip_V1_ZB0_ZS1.
 *
 * @tc ZBuf24F_TriH_V1_ZB1_ZS1
 *   TriH. On hardware, each sample is 0x1000 more than in ZBuf24F_TriH_V1_ZB0_ZS1.
 *
 * @tc ZBuf24F_TriV_V1_ZB1_ZS1
 *   TriV. On hardware, each sample is 0x1000 more than in ZBuf24F_TriV_V1_ZB0_ZS1.
 *
 * @tc WBuf16D_FloorQuad_V1_ZB0_ZS0
 *   FloorQuad (V1). On hardware, the samples fall from 0x00F5 to 0x003A.
 *
 * @tc WBuf16D_RoofQuad_V1_ZB0_ZS0
 *   RoofQuad. On hardware, the samples rise from 0x003A to 0x00EE.
 *
 * @tc WBuf16D_WallQuad_V1_ZB0_ZS0
 *   WallQuad. On hardware, the samples rise from 0x003B to 0x0140.
 *
 * @tc WBuf16D_LargeZ_V1_ZB0_ZS0
 *   LargeZ. On hardware, every sample is 0xFFFF.
 *
 * @tc WBuf16D_LineStrip_V1_ZB0_ZS0
 *   LineStrip. On hardware, the samples are 0x003A, 0x0050, 0x007F, 0x0145, 0x00CF, 0x0097, 0x0077, 0x0063, 0x0054,
 *   0x0049, 0x0041, 0xFFFF, 0x0051, 0x0081, 0x0141.
 *
 * @tc WBuf16D_TriH_V1_ZB0_ZS0
 *   TriH. On hardware, every sample is 0x0145.
 *
 * @tc WBuf16D_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0x0145.
 *
 * @tc WBuf16D_FloorQuad_V1_ZB0_ZS1
 *   FloorQuad (V1). On hardware, every sample is 0xFFFF.
 *
 * @tc WBuf16D_RoofQuad_V1_ZB0_ZS1
 *   RoofQuad. On hardware, the samples rise from 0x197C to 0xAD98.
 *
 * @tc WBuf16D_WallQuad_V1_ZB0_ZS1
 *   WallQuad. On hardware, the samples rise from 0x197D to 0x1A35; the last 1 is 0xFFFF.
 *
 * @tc WBuf16D_LargeZ_V1_ZB0_ZS1
 *   LargeZ. On hardware, the values match WBuf16D_LargeZ_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_LineStrip_V1_ZB0_ZS1
 *   LineStrip. On hardware, the values match WBuf16D_LineStrip_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_TriH_V1_ZB0_ZS1
 *   TriH. On hardware, each sample is 0xFEBA more than in WBuf16D_TriH_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_TriV_V1_ZB0_ZS1
 *   TriV. On hardware, each sample is 0xFEBA more than in WBuf16D_TriV_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_FloorQuad_V1_ZB1_ZS0
 *   FloorQuad (V1). On hardware, each sample is 0x10 more than in WBuf16D_FloorQuad_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_RoofQuad_V1_ZB1_ZS0
 *   RoofQuad. On hardware, each sample is 0x10 more than in WBuf16D_RoofQuad_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_WallQuad_V1_ZB1_ZS0
 *   WallQuad. On hardware, each sample is 0x10 more than in WBuf16D_WallQuad_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_LargeZ_V1_ZB1_ZS0
 *   LargeZ. On hardware, the values match WBuf16D_LargeZ_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_LineStrip_V1_ZB1_ZS0
 *   LineStrip. On hardware, the values match WBuf16D_LineStrip_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_TriH_V1_ZB1_ZS0
 *   TriH. On hardware, each sample is 0x10 more than in WBuf16D_TriH_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_TriV_V1_ZB1_ZS0
 *   TriV. On hardware, each sample is 0x10 more than in WBuf16D_TriV_V1_ZB0_ZS0.
 *
 * @tc WBuf16D_FloorQuad_V1_ZB1_ZS1
 *   FloorQuad (V1). On hardware, the values match WBuf16D_FloorQuad_V1_ZB0_ZS1.
 *
 * @tc WBuf16D_RoofQuad_V1_ZB1_ZS1
 *   RoofQuad. On hardware, each sample is 0x10 more than in WBuf16D_RoofQuad_V1_ZB0_ZS1.
 *
 * @tc WBuf16D_WallQuad_V1_ZB1_ZS1
 *   WallQuad. On hardware, the samples rise from 0x198D to 0x1A45; the last 1 is 0xFFFF.
 *
 * @tc WBuf16D_LargeZ_V1_ZB1_ZS1
 *   LargeZ. On hardware, the values match WBuf16D_LargeZ_V1_ZB0_ZS1.
 *
 * @tc WBuf16D_LineStrip_V1_ZB1_ZS1
 *   LineStrip. On hardware, the values match WBuf16D_LineStrip_V1_ZB0_ZS1.
 *
 * @tc WBuf16D_TriH_V1_ZB1_ZS1
 *   TriH. On hardware, the values match WBuf16D_TriH_V1_ZB0_ZS1.
 *
 * @tc WBuf16D_TriV_V1_ZB1_ZS1
 *   TriV. On hardware, the values match WBuf16D_TriV_V1_ZB0_ZS1.
 *
 * @tc WBuf16F_FloorQuad_V1_ZB0_ZS0
 *   FloorQuad (V1). On hardware, the samples fall from 0xEEAF to 0xCD69.
 *
 * @tc WBuf16F_RoofQuad_V1_ZB0_ZS0
 *   RoofQuad. On hardware, the samples rise from 0xCD36 to 0xEDD6.
 *
 * @tc WBuf16F_WallQuad_V1_ZB0_ZS0
 *   WallQuad. On hardware, the samples rise from 0xCDAA to 0xF405.
 *
 * @tc WBuf16F_LargeZ_V1_ZB0_ZS0
 *   LargeZ. On hardware, every sample is 0xFFFF.
 *
 * @tc WBuf16F_LineStrip_V1_ZB0_ZS0
 *   LineStrip. On hardware, the samples are 0xCD43, 0xD40B, 0xDFD1, 0xF45C, 0xE9E5, 0xE2FC, 0xDDF8, 0xD8C1, 0xD515,
 *   0xD25C, 0xD043, 0xFFFF, 0xD441, 0xE02D, 0xF413.
 *
 * @tc WBuf16F_TriH_V1_ZB0_ZS0
 *   TriH. On hardware, every sample is 0xF450.
 *
 * @tc WBuf16F_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0xF450.
 *
 * @tc WBuf16F_FloorQuad_V1_ZB0_ZS1
 *   FloorQuad (V1). On hardware, every sample is 0xFFFF.
 *
 * @tc WBuf16F_RoofQuad_V1_ZB0_ZS1
 *   RoofQuad. On hardware, every sample is 0xFFFF.
 *
 * @tc WBuf16F_WallQuad_V1_ZB0_ZS1
 *   WallQuad. On hardware, every sample is 0xFFFF.
 *
 * @tc WBuf16F_LargeZ_V1_ZB0_ZS1
 *   LargeZ. On hardware, the values match WBuf16F_LargeZ_V1_ZB0_ZS0.
 *
 * @tc WBuf16F_LineStrip_V1_ZB0_ZS1
 *   LineStrip. On hardware, the values match WBuf16F_LineStrip_V1_ZB0_ZS0.
 *
 * @tc WBuf16F_TriH_V1_ZB0_ZS1
 *   TriH. On hardware, each sample is 0xBAF more than in WBuf16F_TriH_V1_ZB0_ZS0.
 *
 * @tc WBuf16F_TriV_V1_ZB0_ZS1
 *   TriV. On hardware, each sample is 0xBAF more than in WBuf16F_TriV_V1_ZB0_ZS0.
 *
 * @tc WBuf16F_FloorQuad_V1_ZB1_ZS0
 *   FloorQuad (V1). On hardware, the samples fall from 0xF057 to 0xD2B4.
 *
 * @tc WBuf16F_RoofQuad_V1_ZB1_ZS0
 *   RoofQuad. On hardware, the samples rise from 0xD29B to 0xEFD6.
 *
 * @tc WBuf16F_WallQuad_V1_ZB1_ZS0
 *   WallQuad. On hardware, the samples rise from 0xD2D5 to 0xF505.
 *
 * @tc WBuf16F_LargeZ_V1_ZB1_ZS0
 *   LargeZ. On hardware, the values match WBuf16F_LargeZ_V1_ZB0_ZS0.
 *
 * @tc WBuf16F_LineStrip_V1_ZB1_ZS0
 *   LineStrip. On hardware, the values match WBuf16F_LineStrip_V1_ZB0_ZS0.
 *
 * @tc WBuf16F_TriH_V1_ZB1_ZS0
 *   TriH. On hardware, each sample is 0x100 more than in WBuf16F_TriH_V1_ZB0_ZS0.
 *
 * @tc WBuf16F_TriV_V1_ZB1_ZS0
 *   TriV. On hardware, each sample is 0x100 more than in WBuf16F_TriV_V1_ZB0_ZS0.
 *
 * @tc WBuf16F_FloorQuad_V1_ZB1_ZS1
 *   FloorQuad (V1). On hardware, the values match WBuf16F_FloorQuad_V1_ZB0_ZS1.
 *
 * @tc WBuf16F_RoofQuad_V1_ZB1_ZS1
 *   RoofQuad. On hardware, the values match WBuf16F_RoofQuad_V1_ZB0_ZS1.
 *
 * @tc WBuf16F_WallQuad_V1_ZB1_ZS1
 *   WallQuad. On hardware, the values match WBuf16F_WallQuad_V1_ZB0_ZS1.
 *
 * @tc WBuf16F_LargeZ_V1_ZB1_ZS1
 *   LargeZ. On hardware, the values match WBuf16F_LargeZ_V1_ZB0_ZS1.
 *
 * @tc WBuf16F_LineStrip_V1_ZB1_ZS1
 *   LineStrip. On hardware, the values match WBuf16F_LineStrip_V1_ZB0_ZS1.
 *
 * @tc WBuf16F_TriH_V1_ZB1_ZS1
 *   TriH. On hardware, the values match WBuf16F_TriH_V1_ZB0_ZS1.
 *
 * @tc WBuf16F_TriV_V1_ZB1_ZS1
 *   TriV. On hardware, the values match WBuf16F_TriV_V1_ZB0_ZS1.
 *
 * @tc WBuf24D_FloorQuad_V1_ZB0_ZS0
 *   FloorQuad (V1). On hardware, the samples fall from 0x0000F5 to 0x00003A.
 *
 * @tc WBuf24D_RoofQuad_V1_ZB0_ZS0
 *   RoofQuad. On hardware, the samples rise from 0x00003A to 0x0000EE.
 *
 * @tc WBuf24D_WallQuad_V1_ZB0_ZS0
 *   WallQuad. On hardware, the samples rise from 0x00003B to 0x000140.
 *
 * @tc WBuf24D_LargeZ_V1_ZB0_ZS0
 *   LargeZ. On hardware, every sample is 0xFFFF56.
 *
 * @tc WBuf24D_LineStrip_V1_ZB0_ZS0
 *   LineStrip. On hardware, the samples are 0x00003A, 0x000050, 0x00007F, 0x000145, 0x0000CF, 0x000097, 0x000077,
 *   0x000063, 0x000054, 0x000049, 0x000041, 0xFFFFFF, 0x000051, 0x000081, 0x000141.
 *
 * @tc WBuf24D_TriH_V1_ZB0_ZS0
 *   TriH. On hardware, every sample is 0x000145, and every covered pixel stores floor(exact w).
 *
 * @tc WBuf24D_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0x000145, but below it in the left edge column, where w is also 325, each
 *   triangle stores 0x000144 in 6 of its rows (1, 3, 4, 6, 7 and 9 in the first). Every other covered pixel stores
 *   floor(exact w). TriV is TriH with x and y exchanged, except that it gives the w = 58 vertex second and TriH gives
 *   it third.
 *
 * @tc WBuf24D_FloorQuad_V1_ZB0_ZS1
 *   FloorQuad (V1). On hardware, the samples fall from 0x01BAE6 to 0x01BA2B.
 *
 * @tc WBuf24D_RoofQuad_V1_ZB0_ZS1
 *   RoofQuad. On hardware, the samples rise from 0x00197C to 0x00AD98.
 *
 * @tc WBuf24D_WallQuad_V1_ZB0_ZS1
 *   WallQuad. On hardware, the samples rise from 0x00197D to 0x030CB5.
 *
 * @tc WBuf24D_LargeZ_V1_ZB0_ZS1
 *   LargeZ. On hardware, each sample is 0x88 more than in WBuf24D_LargeZ_V1_ZB0_ZS0.
 *
 * @tc WBuf24D_LineStrip_V1_ZB0_ZS1
 *   LineStrip. On hardware, the values match WBuf24D_LineStrip_V1_ZB0_ZS0.
 *
 * @tc WBuf24D_TriH_V1_ZB0_ZS1
 *   TriH. On hardware, the samples repeat every 4: 0x06B599, 0x070305, 0x0755CD, 0x07AE73.
 *
 * @tc WBuf24D_TriV_V1_ZB0_ZS1
 *   TriV. On hardware, the samples repeat every 4: 0x062898, 0x066FA8, 0x06BBA4, 0x070D00.
 *
 * @tc WBuf24D_FloorQuad_V1_ZB1_ZS0
 *   FloorQuad (V1). On hardware, each sample is 0x10 more than in WBuf24D_FloorQuad_V1_ZB0_ZS0.
 *
 * @tc WBuf24D_RoofQuad_V1_ZB1_ZS0
 *   RoofQuad. On hardware, each sample is 0x10 more than in WBuf24D_RoofQuad_V1_ZB0_ZS0.
 *
 * @tc WBuf24D_WallQuad_V1_ZB1_ZS0
 *   WallQuad. On hardware, each sample is 0x10 more than in WBuf24D_WallQuad_V1_ZB0_ZS0.
 *
 * @tc WBuf24D_LargeZ_V1_ZB1_ZS0
 *   LargeZ. On hardware, each sample is 0x10 more than in WBuf24D_LargeZ_V1_ZB0_ZS0.
 *
 * @tc WBuf24D_LineStrip_V1_ZB1_ZS0
 *   LineStrip. On hardware, the values match WBuf24D_LineStrip_V1_ZB0_ZS0.
 *
 * @tc WBuf24D_TriH_V1_ZB1_ZS0
 *   TriH. On hardware, each sample is 0x10 more than in WBuf24D_TriH_V1_ZB0_ZS0.
 *
 * @tc WBuf24D_TriV_V1_ZB1_ZS0
 *   TriV. On hardware, each sample is 0x10 more than in WBuf24D_TriV_V1_ZB0_ZS0.
 *
 * @tc WBuf24D_FloorQuad_V1_ZB1_ZS1
 *   FloorQuad (V1). On hardware, each sample is 0x10 more than in WBuf24D_FloorQuad_V1_ZB0_ZS1.
 *
 * @tc WBuf24D_RoofQuad_V1_ZB1_ZS1
 *   RoofQuad. On hardware, each sample is 0x10 more than in WBuf24D_RoofQuad_V1_ZB0_ZS1.
 *
 * @tc WBuf24D_WallQuad_V1_ZB1_ZS1
 *   WallQuad. On hardware, each sample is 0x10 more than in WBuf24D_WallQuad_V1_ZB0_ZS1.
 *
 * @tc WBuf24D_LargeZ_V1_ZB1_ZS1
 *   LargeZ. On hardware, each sample is 0x10 more than in WBuf24D_LargeZ_V1_ZB0_ZS1.
 *
 * @tc WBuf24D_LineStrip_V1_ZB1_ZS1
 *   LineStrip. On hardware, the values match WBuf24D_LineStrip_V1_ZB0_ZS1.
 *
 * @tc WBuf24D_TriH_V1_ZB1_ZS1
 *   TriH. On hardware, each sample is 0x10 more than in WBuf24D_TriH_V1_ZB0_ZS1.
 *
 * @tc WBuf24D_TriV_V1_ZB1_ZS1
 *   TriV. On hardware, each sample is 0x10 more than in WBuf24D_TriV_V1_ZB0_ZS1.
 *
 * @tc WBuf24F_FloorQuad_V1_ZB0_ZS0
 *   FloorQuad (V1). On hardware, the samples fall from 0x86EAF3 to 0x84D69B. The interpolated w has about the precision
 *   of a 32-bit float: 893 of the 221970 covered pixels store a value one step away from the exact w rounded down, 509
 *   below and 384 above.
 *
 * @tc WBuf24F_RoofQuad_V1_ZB0_ZS0
 *   RoofQuad. On hardware, the samples rise from 0x84D36F to 0x86DD6D.
 *
 * @tc WBuf24F_WallQuad_V1_ZB0_ZS0
 *   WallQuad. On hardware, the samples rise from 0x84DAA2 to 0x874059.
 *
 * @tc WBuf24F_LargeZ_V1_ZB0_ZS0
 *   LargeZ. On hardware, every sample is 0x96FFFE.
 *
 * @tc WBuf24F_LineStrip_V1_ZB0_ZS0
 *   LineStrip. On hardware, the samples are 0x84D43A, 0x8540BA, 0x85FD11, 0x8745CE, 0x869E5A, 0x862FC1, 0x85DF83,
 *   0x858C11, 0x85515C, 0x8525CF, 0x850438, 0xFFFFFF, 0x85441F, 0x8602D5, 0x87413F.
 *
 * @tc WBuf24F_TriH_V1_ZB0_ZS0
 *   TriH. On hardware, every sample is 0x874500. In each triangle all 6 covered pixels of the row 84 below the top edge
 *   store one step less than the exact w rounded down. No other pixel does.
 *
 * @tc WBuf24F_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0x874500. In each triangle 20 pixels store one step less than the exact w
 *   rounded down: 6 of 10 in the left edge column, 3 of 10 in column 7 right of it, 5 of 6 in column 84 and all 6 in
 *   column 87. w is the same along each column, so the error also changes from row to row. It does not in
 *   WBuf24F_TriH_V1_ZB0_ZS0, where the w = 58 vertex is given third instead of second.
 *
 * @tc WBuf24F_FloorQuad_V1_ZB0_ZS1
 *   FloorQuad (V1). On hardware, the samples fall from 0x8FBAE6 to 0x8FBA2B.
 *
 * @tc WBuf24F_RoofQuad_V1_ZB0_ZS1
 *   RoofQuad. On hardware, the samples rise from 0x8B97C9 to 0x8E5B30.
 *
 * @tc WBuf24F_WallQuad_V1_ZB0_ZS1
 *   WallQuad. On hardware, the samples rise from 0x8B97D7 to 0x90865A.
 *
 * @tc WBuf24F_LargeZ_V1_ZB0_ZS1
 *   LargeZ. On hardware, each sample is 0x1 more than in WBuf24F_LargeZ_V1_ZB0_ZS0.
 *
 * @tc WBuf24F_LineStrip_V1_ZB0_ZS1
 *   LineStrip. On hardware, the values match WBuf24F_LineStrip_V1_ZB0_ZS0.
 *
 * @tc WBuf24F_TriH_V1_ZB0_ZS1
 *   TriH. On hardware, the samples repeat every 4: 0x91AD66, 0x91C0C1, 0x91D573, 0x91EB9C.
 *
 * @tc WBuf24F_TriV_V1_ZB0_ZS1
 *   TriV. On hardware, the samples repeat every 4: 0x918A26, 0x919BEA, 0x91AEE9, 0x91C340.
 *
 * @tc WBuf24F_FloorQuad_V1_ZB1_ZS0
 *   FloorQuad (V1). On hardware, the samples fall from 0x870579 to 0x852B4D.
 *
 * @tc WBuf24F_RoofQuad_V1_ZB1_ZS0
 *   RoofQuad. On hardware, the samples rise from 0x8529B7 to 0x86FD6D.
 *
 * @tc WBuf24F_WallQuad_V1_ZB1_ZS0
 *   WallQuad. On hardware, the samples rise from 0x852D51 to 0x875059.
 *
 * @tc WBuf24F_LargeZ_V1_ZB1_ZS0
 *   LargeZ. On hardware, the values match WBuf24F_LargeZ_V1_ZB0_ZS0.
 *
 * @tc WBuf24F_LineStrip_V1_ZB1_ZS0
 *   LineStrip. On hardware, the values match WBuf24F_LineStrip_V1_ZB0_ZS0.
 *
 * @tc WBuf24F_TriH_V1_ZB1_ZS0
 *   TriH. On hardware, each sample is 0x1000 more than in WBuf24F_TriH_V1_ZB0_ZS0.
 *
 * @tc WBuf24F_TriV_V1_ZB1_ZS0
 *   TriV. On hardware, each sample is 0x1000 more than in WBuf24F_TriV_V1_ZB0_ZS0.
 *
 * @tc WBuf24F_FloorQuad_V1_ZB1_ZS1
 *   FloorQuad (V1). On hardware, each sample is 0x10 more than in WBuf24F_FloorQuad_V1_ZB0_ZS1.
 *
 * @tc WBuf24F_RoofQuad_V1_ZB1_ZS1
 *   RoofQuad. On hardware, the samples rise from 0x8B98C9 to 0x8E5B50.
 *
 * @tc WBuf24F_WallQuad_V1_ZB1_ZS1
 *   WallQuad. On hardware, the samples rise from 0x8B98D7 to 0x908662.
 *
 * @tc WBuf24F_LargeZ_V1_ZB1_ZS1
 *   LargeZ. On hardware, the values match WBuf24F_LargeZ_V1_ZB0_ZS1.
 *
 * @tc WBuf24F_LineStrip_V1_ZB1_ZS1
 *   LineStrip. On hardware, the values match WBuf24F_LineStrip_V1_ZB0_ZS1.
 *
 * @tc WBuf24F_TriH_V1_ZB1_ZS1
 *   TriH. On hardware, each sample is 0x4 more than in WBuf24F_TriH_V1_ZB0_ZS1.
 *
 * @tc WBuf24F_TriV_V1_ZB1_ZS1
 *   TriV. On hardware, each sample is 0x4 more than in WBuf24F_TriV_V1_ZB0_ZS1.
 *
 * @tc ZBuf16D_FloorQuad_V0_ZB0_ZS0
 *   FloorQuad (V0). On hardware, the first 5 samples are 0xFFFF, then the samples fall from 0xFFE8 to 0xFD8E.
 *
 * @tc ZBuf16D_FloorQuad_V0_ZB0_ZS1
 *   FloorQuad (V0). On hardware, the first 6 samples are 0xFFFF, then the samples fall from 0xFFC7 to 0xFDB0.
 *
 * @tc ZBuf16D_FloorQuad_V0_ZB1_ZS0
 *   FloorQuad (V0). On hardware, the first 5 samples are 0xFFFF, then the samples fall from 0xFFF8 to 0xFD9E.
 *
 * @tc ZBuf16D_FloorQuad_V0_ZB1_ZS1
 *   FloorQuad (V0). On hardware, the first 6 samples are 0xFFFF, then the samples fall from 0xFFD7 to 0xFDC0.
 *
 * @tc ZBuf16F_FloorQuad_V0_ZB0_ZS0
 *   FloorQuad (V0). On hardware, every sample is 0xFFFF.
 *
 * @tc ZBuf16F_FloorQuad_V0_ZB0_ZS1
 *   FloorQuad (V0). On hardware, the values match ZBuf16F_FloorQuad_V0_ZB0_ZS0.
 *
 * @tc ZBuf16F_FloorQuad_V0_ZB1_ZS0
 *   FloorQuad (V0). On hardware, the values match ZBuf16F_FloorQuad_V0_ZB0_ZS0.
 *
 * @tc ZBuf16F_FloorQuad_V0_ZB1_ZS1
 *   FloorQuad (V0). On hardware, the values match ZBuf16F_FloorQuad_V0_ZB0_ZS1.
 *
 * @tc ZBuf24D_FloorQuad_V0_ZB0_ZS0
 *   FloorQuad (V0). On hardware, the first 5 samples are 0xFFFFFF, then the samples fall from 0xFFE9AD to 0xFD8FD6.
 *
 * @tc ZBuf24D_FloorQuad_V0_ZB0_ZS1
 *   FloorQuad (V0). On hardware, the first 6 samples are 0xFFFFFF, then the samples fall from 0xFFC83D to 0xFDB145.
 *
 * @tc ZBuf24D_FloorQuad_V0_ZB1_ZS0
 *   FloorQuad (V0). On hardware, the first 5 samples are 0xFFFFFF, then the samples fall from 0xFFE9BD to 0xFD8FE6.
 *
 * @tc ZBuf24D_FloorQuad_V0_ZB1_ZS1
 *   FloorQuad (V0). On hardware, the first 6 samples are 0xFFFFFF, then the samples fall from 0xFFC84D to 0xFDB155.
 *
 * @tc ZBuf24F_FloorQuad_V0_ZB0_ZS0
 *   FloorQuad (V0). On hardware, the samples fall from 0x970138 to 0x96FB1F.
 *
 * @tc ZBuf24F_FloorQuad_V0_ZB0_ZS1
 *   FloorQuad (V0). On hardware, the samples fall from 0x970159 to 0x96FB62.
 *
 * @tc ZBuf24F_FloorQuad_V0_ZB1_ZS0
 *   FloorQuad (V0). On hardware, the samples fall from 0x970138 to 0x96FB1F.
 *
 * @tc ZBuf24F_FloorQuad_V0_ZB1_ZS1
 *   FloorQuad (V0). On hardware, the samples fall from 0x970159 to 0x96FB62.
 *
 * @tc WBuf16D_FloorQuad_V0_ZB0_ZS0
 *   FloorQuad (V0). On hardware, the samples fall from 0x0EE4 to 0x0045.
 *
 * @tc WBuf16D_FloorQuad_V0_ZB0_ZS1
 *   FloorQuad (V0). On hardware, every sample is 0xFFFF.
 *
 * @tc WBuf16D_FloorQuad_V0_ZB1_ZS0
 *   FloorQuad (V0). On hardware, each sample is 0x10 more than in WBuf16D_FloorQuad_V0_ZB0_ZS0.
 *
 * @tc WBuf16D_FloorQuad_V0_ZB1_ZS1
 *   FloorQuad (V0). On hardware, the values match WBuf16D_FloorQuad_V0_ZB0_ZS1.
 *
 * @tc WBuf16F_FloorQuad_V0_ZB0_ZS0
 *   FloorQuad (V0). On hardware, the first 2 samples are 0xFFFF, then the samples fall from 0xFB42 to 0xD145.
 *
 * @tc WBuf16F_FloorQuad_V0_ZB0_ZS1
 *   FloorQuad (V0). On hardware, every sample is 0xFFFF.
 *
 * @tc WBuf16F_FloorQuad_V0_ZB1_ZS0
 *   FloorQuad (V0). On hardware, the first 2 samples are 0xFFFF, then the samples fall from 0xFC42 to 0xD545.
 *
 * @tc WBuf16F_FloorQuad_V0_ZB1_ZS1
 *   FloorQuad (V0). On hardware, the values match WBuf16F_FloorQuad_V0_ZB0_ZS1.
 *
 * @tc WBuf24D_FloorQuad_V0_ZB0_ZS0
 *   FloorQuad (V0). On hardware, the samples fall from 0x000EE4 to 0x000045.
 *
 * @tc WBuf24D_FloorQuad_V0_ZB0_ZS1
 *   FloorQuad (V0). On hardware, every sample is 0xFFFFFF.
 *
 * @tc WBuf24D_FloorQuad_V0_ZB1_ZS0
 *   FloorQuad (V0). On hardware, each sample is 0x10 more than in WBuf24D_FloorQuad_V0_ZB0_ZS0.
 *
 * @tc WBuf24D_FloorQuad_V0_ZB1_ZS1
 *   FloorQuad (V0). On hardware, the values match WBuf24D_FloorQuad_V0_ZB0_ZS1.
 *
 * @tc WBuf24F_FloorQuad_V0_ZB0_ZS0
 *   FloorQuad (V0). On hardware, the samples fall from 0x8ADC93 to 0x851451.
 *
 * @tc WBuf24F_FloorQuad_V0_ZB0_ZS1
 *   FloorQuad (V0). On hardware, the samples fall from 0x979B7A to 0x979B6B.
 *
 * @tc WBuf24F_FloorQuad_V0_ZB1_ZS0
 *   FloorQuad (V0). On hardware, the samples fall from 0x8ADE93 to 0x855451.
 *
 * @tc WBuf24F_FloorQuad_V0_ZB1_ZS1
 *   FloorQuad (V0). On hardware, the values match WBuf24F_FloorQuad_V0_ZB0_ZS1.
 *
 * @tc WBuf24D_Riddick_V1_ZB0_ZS0
 *   One triangle with vertices (-12630.8, 21456.2, z 2889041.5, w 2026.68), (270.4, 266.5, z 16736755, w 668074.8) and
 *   (317.25, 262.4, z 16739467, w 714052.2). Samples are at (316, 262), (270, 266), (184, 479) and (150, 463). On
 *   hardware, the samples are 0x0ADF7A, 0x0A31AB, 0x025E76, 0x028382.
 *
 * @tc ZBuf24D_Trunc0_V1_ZB0_ZS0
 *   A quad with its top edge at row -1/16 + 0.001 (z 0, w 58.38) and its bottom edge at row 487.3 (z 500000, w 325.8).
 *   Samples run down column 159, rows 0 to 448 every 32. On hardware, the samples rise from 0x000201 to 0x070590.
 *
 * @tc ZBuf24D_TruncNeg_V1_ZB0_ZS0
 *   A quad with its top edge at row -1/16 (z 0, w 58.38) and its bottom edge at row 487.3 (z 500000, w 325.8). Samples
 *   run down column 159, rows 0 to 448 every 32. On hardware, the samples rise from 0x000241 to 0x070596.
 *
 * @tc WBuf24D_ClipF-150-032_V1_ZB0_ZS1
 *   FloorQuad (V1) with the window clip top edge at row 32, marked by a red line. On hardware, the first 1 sample is
 *   0xFFFFFF, then the samples fall from 0x01203A to 0x011FAC.
 *
 * @tc WBuf24D_ClipF-150-128_V1_ZB0_ZS1
 *   FloorQuad (V1) with the window clip top edge at row 128, marked by a red line. On hardware, the first 4 samples
 *   are 0xFFFFFF, then the samples fall from 0x0078B3 to 0x00786E.
 *
 * @tc WBuf24D_ClipF-150-224_V1_ZB0_ZS1
 *   FloorQuad (V1) with the window clip top edge at row 224, marked by a red line. On hardware, the first 7 samples
 *   are 0xFFFFFF, then the samples fall from 0x0041FF to 0x0041DB.
 *
 * @tc WBuf24D_ClipW-159-000_V1_ZB0_ZS1
 *   WallQuad with the window clip left edge at column 159, marked by a red line. On hardware, the samples rise from
 *   0x001A2F to 0x030CB5.
 *
 * @tc WBuf24D_ClipW-261-000_V1_ZB0_ZS1
 *   WallQuad with the window clip left edge at column 261, marked by a red line. On hardware, the first 3 samples are
 *   0xFFFFFF, then the samples rise from 0x00265C to 0x030CB5.
 *
 * @tc WBuf24D_ClipW-363-000_V1_ZB0_ZS1
 *   WallQuad with the window clip left edge at column 363, marked by a red line. On hardware, the first 6 samples are
 *   0xFFFFFF, then the samples rise from 0x003D94 to 0x030CB5.
 *
 * The OffsetRef_* tests render into a 24-bit fixed point w-buffer (Z24S8, Z_PERSPECTIVE_ENABLE) through a passthrough
 * program with polygon offset fill enabled and polygon offset bias 0. Each draws 4 triangles whose near edge (10
 * pixels long, z = w = 325) lies outside the window clip and whose far vertex (z = w = 58) is 100 pixels away, inside
 * the clip. Triangle "V" has its near edge at offset V (0 to 3) from a multiple of 4 pixels. Each triangle is drawn
 * twice: once in yellow with polygon offset scale factor 65536 and once, displaced by a multiple of 4 pixels, in cyan
 * with scale factor 0. The table prints, for each triangle, the 24-bit zeta value (Z24S8 >> 8) of one pixel of the
 * yellow copy (ZS1), of the same pixel of the cyan copy (ZS0), and ZS1 - ZS0.
 *
 * @tc OffsetRef_ClipTop0
 *   Triangles with a horizontal near edge at row 60 + V and the far vertex directly below the near edge's left end.
 *   The window clip top edge is at row 100. Values are read 1 pixel right of the near edge's left end, at row 104.
 *   On hardware, DIFF is 0x1B581, 0x1C37B, 0x1D221 and 0x1E182 for V = 0 to 3.
 *
 * @tc OffsetRef_ClipTop1
 *   As OffsetRef_ClipTop0 with the window clip top edge at row 101 and values read at row 105. On hardware,
 *   DIFF matches OffsetRef_ClipTop0 to within 1 for every V.
 *
 * @tc OffsetRef_ClipTop2
 *   As OffsetRef_ClipTop0 with the window clip top edge at row 102 and values read at row 106. On hardware,
 *   DIFF matches OffsetRef_ClipTop0 to within 1 for every V.
 *
 * @tc OffsetRef_ClipTop3
 *   As OffsetRef_ClipTop0 with the window clip top edge at row 103 and values read at row 107. On hardware,
 *   DIFF matches OffsetRef_ClipTop0 to within 1 for every V.
 *
 * @tc OffsetRef_ClipLeft0
 *   Triangles with a vertical near edge at column 400 + V and the far vertex directly right of the near edge's top end.
 *   The window clip left edge is at column 440. Values are read 1 pixel below the near edge's top end, at column 444.
 *   On hardware, DIFF is 0x1ABD6, 0x1B9F5, 0x1C8C8 and 0x1D85E for V = 0 to 3.
 *
 * @tc OffsetRef_ClipLeft1
 *   As OffsetRef_ClipLeft0 with the window clip left edge at column 441 and values read at column 445. On hardware,
 *   DIFF matches OffsetRef_ClipLeft0 to within 1 for every V.
 *
 * @tc OffsetRef_ClipLeft2
 *   As OffsetRef_ClipLeft0 with the window clip left edge at column 442 and values read at column 446. On hardware,
 *   DIFF is 0x19190, 0x19E63, 0x1ABD6 and 0x1B9F5 for V = 0 to 3: the V = 2 and 3 values equal the V = 0 and 1 values
 *   of OffsetRef_ClipLeft0.
 *
 * @tc OffsetRef_ClipLeft3
 *   As OffsetRef_ClipLeft0 with the window clip left edge at column 443 and values read at column 447. On hardware,
 *   DIFF matches OffsetRef_ClipLeft2 to within 1 for every V.
 *
 * The OffsetSetup_* tests and WInterp_LargeW_Offset show the w-buffer polygon offset of single primitives: WBuf24D,
 * passthrough program, bias 0. The primitive is drawn with the polygon offset factor. It is then drawn again with
 * factor 0 and a bias in its place, without depth writes, so that the depth test compares the offset with the bias at
 * every pixel. Where the offset is shown as a bar, each pixel line across the bar uses a larger bias and is painted
 * if the offset is at least as large; the bar color alternates every 20 pixels. Except for OffsetSetup_HugeW, the
 * zeta buffer is saved with each page and holds floor(w + offset).
 *
 * @tc OffsetSetup_Shape
 *   The offset for factor 65536 depends on the vertex order of a triangle, not on its plane alone. Window clip left
 *   edge at column 150, as in WBuf24D_TriV_V1_ZB0_ZS1. All triangles have w = 325 at x = x0 + 0.5 and w = 58 at x =
 *   x0 + 200 for every y, and start on an even row y0. Each shape is drawn four times from top to bottom, with x0 =
 *   160, 161, 162 and 163. With b = y0 + 0.5, the shapes are:
 *   SFT, FTS, TSF, STF, TFS, FST: the TriV triangle S = (x0 + 0.5, b), F = (x0 + 200, b), T = (x0 + 0.5, b + 10),
 *   emitted in the vertex order the label gives (three rotations, then the three of the reverse winding).
 *   B: S, (x0 + 200, b), (x0 + 200, b + 10), with the edge at w = 58 vertical.
 *   C: S, (x0 + 0.5, b + 10), (x0 + 200, b + 10), with the w = 58 vertex level with the lower end of the w = 325
 *   edge.
 *   On hardware, the offsets are 403283, 421475, 440927 and 461755 for SFT; 439380, 459200, 480392 and 503086 for
 *   FTS, TSF, B and C; 15782, 15652, 15782 and 15652 for STF and FST; and 17079, 16938, 17079 and 16938 for TFS, all
 *   to within 1. The bars of STF, TFS and FST are therefore only 4 pixels long.
 *   One computation reproduces the values of all six orders to within 1. With v0, v1 and v2 in the order they are
 *   emitted, w = v1.w + L0 * (v0.w - v1.w) + L2 * (v2.w - v1.w), where L0 and L2 are perspective correct weights. The
 *   offset is the factor times the change of this w from one pixel to the next along x within one 2x2 pixel quad at
 *   even coordinates, with L0 taken from the bottom and L2 from the top row of the quad. The quad that fits is at
 *   column 162 for SFT, FTS and TSF. For STF, TFS and FST it is near F, at column 358, 360, 360 and 362 for the four
 *   triangles. SFT and TFS differ from the other orders because w = 58 is emitted second, which makes the two rows
 *   matter.
 *
 * @tc OffsetSetup_ShapeY
 *   As OffsetSetup_Shape for triangles whose w changes along y: w = 325 at y = y0 + 0.5 and w = 58 at y = y0 + 200
 *   for every x. Each group has four triangles from left to right, with y0 = 80, 81, 82 and 83. With a = x0 + 0.5 and
 *   b = y0 + 0.5, the groups are:
 *   0 to 7: the TriH triangle (a, b), (a + 10, b), (a, y0 + 200), moved right by 0 to 7 / 16 pixel.
 *   R: (a, b), (a + 10, b), (a + 10, y0 + 200).
 *   On hardware, every group has the offsets 439380, 459200, 480392 and 503086, the same as FTS in OffsetSetup_Shape.
 *
 * @tc OffsetSetup_Subpixel
 *   SFT of OffsetSetup_Shape moved down by 0 to 7 / 16 pixel. On hardware, the shift does not change the offset by
 *   more than 3, so the bars of all rows are the same.
 *
 * @tc OffsetSetup_RoofSplit
 *   A quad is split into two triangles and each uses its own offset. Draws the RoofQuad of WBuf24D_RoofQuad_V1 (v0
 *   (-1168.6875, 0) and v1 (1808.6875, 0) at z 16572698, w 58.38; v2 (586.75, 487.3125) and v3 (53.1875, 487.3125) at
 *   z 16809768, w 325.8) with factor 65536 and the window clip at the full screen. The color of a pixel gives its
 *   offset: purple for 6466 and 6467, blue for 6510 and 6511, green for 31937 and 31938, yellow for 44201 and 44202,
 *   with the larger value of each pair lighter, and red for any other offset.
 *   On hardware the quad is split on the v0-v2 diagonal: v0 v1 v2 is blue and v0 v2 v3 is green. There is no red. The
 *   lines of the second shade in each triangle are where the fractions of w and of the offset add up to one.
 *
 * @tc OffsetSetup_RoofSplit_V0V2_Clip150
 *   As OffsetSetup_RoofSplit, but drawn as the triangles v0 v1 v2 and v0 v2 v3, with the window clip left edge at
 *   column 150. On hardware v0 v1 v2 is purple and v0 v2 v3 is yellow: the clip changes both offsets. The zeta buffer
 *   is the same as that of the quad in WBuf24D_RoofQuad_V1_ZB0_ZS1.
 *
 * @tc OffsetSetup_RoofSplit_V1V3
 *   As OffsetSetup_RoofSplit, but drawn as the triangles v0 v1 v3 and v1 v2 v3, which split the quad on the other
 *   diagonal. On hardware v0 v1 v3 is blue and v1 v2 v3 is green.
 *
 * @tc OffsetSetup_RoofSplit_V1V3_Clip150
 *   As OffsetSetup_RoofSplit_V1V3 with the window clip left edge at column 150. On hardware v0 v1 v3 is purple, and
 *   v1 v2 v3 is still green: the clip changes only the offset of v0 v1 v3.
 *
 * @tc WInterp_LargeW
 *   The precision of the interpolated w that a w-buffer stores, and its dependence on the vertex order. WBuf24D,
 *   passthrough program, no polygon offset, depth test LEQUAL with writes, colour writes disabled while drawing, window
 *   clip at the full screen, the zeta buffer cleared to its maximum. With w between 2^22 and 2^23 the stored word,
 *   floor(w), has a resolution of 2^-22 to 2^-23 relative to w, about that of a 32-bit float. 18 triangles in 3 rows
 *   of 6 cells, each inside a cell with its top left pixel at (x0, y0) = (40 + 100 * column, 68 + 125 * row). Every
 *   vertex lies on a pixel centre and has z = w:
 *   X row: A (x0 + 0.5, y0 + 0.5) w = 2^22, B (x0 + 80.5, y0 + 0.5) w = 2^23, C (x0 + 0.5, y0 + 80.5) w = 2^22, so
 *   that 1 / w changes along x only.
 *   Y row: A as in X, B (x0 + 80.5, y0 + 0.5) w = 2^22, C (x0 + 0.5, y0 + 80.5) w = 2^23, so that 1 / w changes along
 *   y only.
 *   D row: A as in X, B (x0 + 80.5, y0 + 40.5) w = 3 * 2^21, C (x0 + 20.5, y0 + 80.5) w = 2^23.
 *   The columns, labelled at the top, emit the same triangle in the vertex orders ABC, BCA, CAB, ACB, CBA and BAC
 *   (three rotations, then the three of the reverse winding; culling is disabled).
 *   Every pixel the triangle wrote is painted with d = stored word - floor(exact w), where the exact w is the
 *   perspective w at the pixel centre (1 / w interpolated linearly in screen space): grey for 0, blue for d < 0 and red
 *   for d > 0, with green added in steps of 0x28 for each further unit of |d| (towards cyan and yellow) up to |d| = 7
 *   or more. Pixels the triangle did not write keep the background colour. Below each cell, the page prints the
 *   smallest and largest d (a magnitude above 9 as *) and the number of pixels with d other than 0, as "min max:count".
 *   On hardware, every cell reads -1+1: every stored word is within 1 of floor(exact w), and about 90% of the pixels
 *   are grey. The pixels that differ depend on the vertex order, and no two columns of a row are identical.
 *   In the X and Y rows they fill all or part of some lines of constant w (pixel columns in X, pixel rows in Y). The
 *   count is 247 when the w = 2^23 vertex is emitted first, 337 when it is second and 270 when it is third, for either
 *   winding: 337, 247, 270, 270, 337, 247 for X and 270, 337, 247, 337, 247, 270 for Y. When it is second, many of the
 *   lines break up into dots that change from one pixel to the next along the line.
 *   The direction of the gradient has no effect: each Y cell is an X cell with x and y exchanged (Y ACB is X ABC).
 *   In the D row the pixels are scattered and the counts are 214, 254, 206, 238, 210, 245. Any two of its six orders
 *   differ at 90 to 309 of the 2780 pixels.
 *
 * @tc WInterp_LargeW_Offset
 *   The w-buffer polygon offset of the 18 WInterp_LargeW triangles, drawn with factor 64, depends on the vertex
 *   order. The bar in each triangle starts at its left edge and shows the offset divided by the factor, from 24500
 *   up, with 50 per pixel.
 *   On hardware each triangle has a single offset. Divided by the factor, they are:
 *          X         Y        D
 *   ABC    27391.7   26713.2  25088.6
 *   BCA    27053.5   27047.4  25289.4
 *   CAB    27053.5   26713.2  25229.4
 *   ACB   101037.3   26379.5  25001.5
 *   CBA    99774.1   26713.2  25202.5
 *   BAC   101037.3   26713.2  25061.8
 *   so the bars of ACB, CBA and BAC in X, which are beyond the end of the scale, fill the triangle. Each value is the
 *   change of w from one pixel to the next within one 2x2 pixel quad, computed as in OffsetSetup_Shape, to within
 *   0.3, about the size of the errors of the interpolated w in WInterp_LargeW. Along y, L0 is taken from the left and
 *   L2 from the right column of the quad, and the larger of the slopes along x and y is used. Which quad the hardware
 *   uses is not known. In X the values of the first three orders fit a quad near A and those of the last three, of
 *   the opposite winding, one near B.
 *
 * @tc OffsetSetup_HugeW
 *   Shows that the fraction is lost when the w-buffer polygon offset is added to a large w. State as the other
 *   OffsetSetup_* tests, with color writes on. Each triangle has z = w, with w = 2^20, 2^21, 2^22 or 2^23 along its
 *   top edge and one more at its bottom vertex 320 rows below. It is drawn in red with a polygon offset of 136.9
 *   (factor 43808), then with a bias of 136 in blue and of 137 in green with depth func EQUAL, so the color shows how
 *   much the offset added to Z24. The change from blue to green is where the fractions of w and of the offset add up
 *   to one. The white line is the last blue row for exact arithmetic.
 *   On hardware the first green row below the top edge is 41 for w = 2^20, 81 for 2^21 and 161 for 2^22, and the
 *   triangle for 2^23 is blue throughout; exact arithmetic gives 33 for each. There is no red. These are the rows
 *   that result if w, the offset or both are rounded down to the step of a float with 24 significant bits at w (1/8,
 *   1/4, 1/2 and 1) before they are added; the test does not tell which of them is. For 2^22, 11 pixels of row 160,
 *   where w is less than 1e-7 below the boundary, are green too. At 2^23 and above no fraction is left, so
 *   WBuf24D_LargeZ_V1_ZB0_ZS1 is 136 above WBuf24D_LargeZ_V1_ZB0_ZS0 at every pixel although the exact offset there
 *   is 136.53.
 */
WBufTests::WBufTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "W buffering", config) {
  for (auto depthf : {0, 1, 2, 3, 4, 5, 6, 7}) {
    for (auto zbias : {false, true}) {
      for (auto zslope : {false, true}) {
        bool vsh = true;

        tests_[MakeTestName(kPrimFloorQuad, depthf, zbias, zslope, vsh)] = [this, depthf, zbias, zslope, vsh]() {
          this->Test(depthf, zbias, zslope, vsh, kPrimFloorQuad, [this]() {
            float tu = 1.0;

            host_.Begin(TestHost::PRIMITIVE_QUADS);
            host_.SetTexCoord0(0.0f, 0.0f);
            host_.SetVertex(53.1875f, -34.3125f, 16809768.0f, 325.8057861328125f);

            host_.SetTexCoord0(tu, 0.0f);
            host_.SetVertex(586.75f, -34.3125f, 16809768.0f, 325.8057861328125f);

            host_.SetTexCoord0(tu, tu);
            host_.SetVertex(1808.6875f, 453.0f, 16572698.0f, 58.379993438720703f);

            host_.SetTexCoord0(0.0f, tu);
            host_.SetVertex(-1168.6875f, 453.0f, 16572698.0f, 58.379993438720703f);

            host_.End();
            return kVertSampleCoords;
          });
        };

        tests_[MakeTestName(kPrimRoofQuad, depthf, zbias, zslope, vsh)] = [this, depthf, zbias, zslope, vsh]() {
          this->Test(depthf, zbias, zslope, vsh, kPrimRoofQuad, [this]() {
            float tu = 1.0;

            host_.Begin(TestHost::PRIMITIVE_QUADS);
            host_.SetTexCoord0(0.0f, tu);
            host_.SetVertex(-1168.6875f, 0.0f, 16572698.0f, 58.379993438720703f);

            host_.SetTexCoord0(tu, tu);
            host_.SetVertex(1808.6875f, 0.0f, 16572698.0f, 58.379993438720703f);

            host_.SetTexCoord0(tu, 0.0f);
            host_.SetVertex(586.75f, 487.3125f, 16809768.0f, 325.8057861328125f);

            host_.SetTexCoord0(0.0f, 0.0f);
            host_.SetVertex(53.1875f, 487.3125f, 16809768.0f, 325.8057861328125f);

            host_.End();
            return kVertSampleCoords;
          });
        };

        tests_[MakeTestName(kPrimWallQuad, depthf, zbias, zslope, vsh)] = [this, depthf, zbias, zslope, vsh]() {
          this->Test(depthf, zbias, zslope, vsh, kPrimWallQuad, [this]() {
            float tu = 1.0;

            host_.Begin(TestHost::PRIMITIVE_QUADS);
            host_.SetTexCoord0(0.0f, 0.0f);
            host_.SetVertex(637.3125f, -26.8125f, 16809768.0f, 325.8057861328125f);

            host_.SetTexCoord0(tu, 0.0f);
            host_.SetVertex(637.3125f, 506.75f, 16809768.0f, 325.8057861328125f);

            host_.SetTexCoord0(tu, tu);
            host_.SetVertex(150.0f, 1728.6875f, 16572698.0f, 58.379993438720703f);

            host_.SetTexCoord0(0.0f, tu);
            host_.SetVertex(150.0f, -1248.6875f, 16572698.0f, 58.379993438720703f);

            host_.End();
            return kHorizSampleCoords;
          });
        };

        tests_[MakeTestName(kPrimLargeZ, depthf, zbias, zslope, vsh)] = [this, depthf, zbias, zslope, vsh]() {
          this->Test(depthf, zbias, zslope, vsh, kPrimLargeZ, [this]() {
            float tu = 1.0;
            float md = 16777046.0f;
            float incr = 1.0f;

            host_.Begin(TestHost::PRIMITIVE_QUADS);
            host_.SetTexCoord0(0.0f, 0.0f);
            host_.SetVertex(0.0f, 0.0f, md, md);

            host_.SetTexCoord0(tu, 0.0f);
            host_.SetVertex(640.0f, 0.0f, md, md);

            host_.SetTexCoord0(tu, tu);
            host_.SetVertex(640.0f, 480.0f, md + incr, md + incr);

            host_.SetTexCoord0(0.0f, tu);
            host_.SetVertex(0.0f, 480.0f, md + incr, md + incr);

            host_.End();
            return kVertSampleCoords;
          });
        };

        tests_[MakeTestName(kPrimLineStrip, depthf, zbias, zslope, vsh)] = [this, depthf, zbias, zslope, vsh]() {
          this->Test(depthf, zbias, zslope, vsh, kPrimLineStrip, [this]() {
            float tu = 1.0;

            host_.Begin(TestHost::PRIMITIVE_LINE_STRIP);
            host_.SetTexCoord0(0.0f, 0.0f);
            host_.SetVertex(321.0f, 0.5f, 16777210.0f, 58.379993438720703f);

            host_.SetTexCoord0(tu, 0.0f);
            host_.SetVertex(159.5f, 0.5f, 16777210.0f, 325.8057861328125f);

            host_.SetTexCoord0(tu, tu);
            host_.SetVertex(159.5f, 448.5f, 16572698.0f, 58.379993438720703f);

            host_.SetTexCoord0(0.0f, tu);
            host_.SetVertex(321.0f, 448.5f, 16572698.0f, 325.8057861328125f);

            host_.End();
            return std::vector<int>{
                320, 0,   267, 0,   214, 0,   159, 0,   159, 56,  159, 112, 159, 168, 159,
                224, 159, 280, 159, 336, 159, 392, 159, 448, 214, 448, 267, 448, 320, 448,
            };
          });
        };

        tests_[MakeTestName(kPrimHTri, depthf, zbias, zslope, vsh)] = [this, depthf, zbias, zslope, vsh]() {
          this->Test(depthf, zbias, zslope, vsh, kPrimHTri, [this]() {
            std::vector<int> sample_coords;
            float tu = 1.0;
            host_.Begin(TestHost::PRIMITIVE_TRIANGLES);

            float yshift = 0.0f;
            int y = 0;
            for (int x = 160; x < 640; x += 20) {
              host_.SetTexCoord0(0.0f, 0.0f);
              host_.SetVertex(x + 0.5f, y + yshift + 0.5f, 325.0f, 325.0f);
              sample_coords.push_back(x);
              sample_coords.push_back(y + ceil(yshift));
              host_.SetTexCoord0(tu, 0.0f);
              host_.SetVertex(x + 10 + 0.5f, y + yshift + 0.5f, 325.0f, 325.0f);
              host_.SetTexCoord0(tu, tu);
              host_.SetVertex(x + 0.5f, y + yshift + 200.0f, 58.0f, 58.0f);
              yshift += 1.0f;
            }

            host_.End();
            return sample_coords;
          });
        };

        tests_[MakeTestName(kPrimVTri, depthf, zbias, zslope, vsh)] = [this, depthf, zbias, zslope, vsh]() {
          this->Test(depthf, zbias, zslope, vsh, kPrimVTri, [this]() {
            std::vector<int> sample_coords;
            float tu = 1.0;
            host_.Begin(TestHost::PRIMITIVE_TRIANGLES);

            float xshift = 0.0f;
            int x = 160;
            for (int y = 0; y < 480; y += 20) {
              host_.SetTexCoord0(0.0f, 0.0f);
              host_.SetVertex(x + xshift + 0.5f, y + 0.5f, 325.0f, 325.0f);
              sample_coords.push_back(x + ceil(xshift));
              sample_coords.push_back(y);
              host_.SetTexCoord0(tu, 0.0f);
              host_.SetVertex(x + xshift + 200.0f, y + 0.5f, 58.0f, 58.0f);
              host_.SetTexCoord0(tu, tu);
              host_.SetVertex(x + xshift + 0.5f, y + 10 + 0.5f, 325.0f, 325.0f);
              xshift += 1.0f;
            }

            host_.End();
            return sample_coords;
          });
        };
      }
    }
  }

  for (auto depthf : {0, 1, 2, 3, 4, 5, 6, 7}) {
    for (auto zbias : {false, true}) {
      for (auto zslope : {false, true}) {
        bool vsh = false;

        tests_[MakeTestName(kPrimFloorQuad, depthf, zbias, zslope, vsh)] = [this, depthf, zbias, zslope, vsh]() {
          this->Test(depthf, zbias, zslope, vsh, kPrimFloorQuad, [this]() {
            float tu = 100.0f;

            host_.Begin(TestHost::PRIMITIVE_QUADS);
            host_.SetTexCoord0(0.0f, 0.0f);
            host_.SetVertex(-15000.0f, 0.0f, 30000.0f, 1.0f);

            host_.SetTexCoord0(tu, 0.0f);
            host_.SetVertex(15000.0f, 0.0f, 30000.0f, 1.0f);

            host_.SetTexCoord0(tu, tu);
            host_.SetVertex(15000.0f, 0.0f, -10.0f, 1.0f);

            host_.SetTexCoord0(0.0f, tu);
            host_.SetVertex(-15000.0f, 0.0f, -10.0f, 1.0f);
            host_.End();
            return kVertSampleCoords;
          });
        };
      }
    }
  }

  {
    int depthf = 6;
    bool zbias = false;
    bool zslope = false;
    bool vsh = true;

    tests_[MakeTestName(kPrimRiddick, depthf, zbias, zslope, vsh)] = [this, depthf, zbias, zslope, vsh]() {
      this->Test(depthf, zbias, zslope, vsh, kPrimRiddick, [this]() {
        float tu = 1.0;

        host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
        host_.SetTexCoord0(0.0f, 0.0f);
        host_.SetVertex(-12630.8125f, 21456.1875f, 2889041.50f, 2026.6815185546875f);

        host_.SetTexCoord0(tu, 0.0f);
        host_.SetVertex(270.4375f, 266.50f, 16736755.0f, 668074.8125f);

        host_.SetTexCoord0(tu, tu);
        host_.SetVertex(317.25f, 262.375f, 16739467.0f, 714052.1875f);
        host_.End();
        return kRiddickSampleCoords;
      });
    };
  }

  for (int index = 0; index < 2; index++) {
    int depthf = 2;
    bool zbias = false;
    bool zslope = false;
    bool vsh = true;

    tests_[MakeTestName(index == 0 ? kPrimTrunc0 : kPrimTruncNeg, depthf, zbias, zslope, vsh)] =
        [this, depthf, zbias, zslope, vsh, index]() {
          this->Test(depthf, zbias, zslope, vsh, index == 0 ? kPrimTrunc0 : kPrimTruncNeg, [this, index]() {
            float tu = 1.0;
            float top = (index == 0) ? (-1.0f / 16.0f + 0.001f) : -1.0f / 16.0f;

            host_.Begin(TestHost::PRIMITIVE_QUADS);
            host_.SetTexCoord0(0.0f, tu);
            host_.SetVertex(-1168.6875f, top, 0.0f, 58.379993438720703f);

            host_.SetTexCoord0(tu, tu);
            host_.SetVertex(1808.6875f, top, 0.0f, 58.379993438720703f);

            host_.SetTexCoord0(tu, 0.0f);
            host_.SetVertex(586.75f, 487.3125f, 500000.0f, 325.8057861328125f);

            host_.SetTexCoord0(0.0f, 0.0f);
            host_.SetVertex(53.1875f, 487.3125f, 500000.0f, 325.8057861328125f);

            host_.End();
            return kVertSampleCoords;
          });
        };
  }

  for (int i = 0; i < 3; i++) {
    int depthf = 6;
    bool zbias = false;
    bool zslope = true;
    bool vsh = true;
    uint32_t clip_left = kClipLeft;
    uint32_t clip_top = kVertSampleCoords[3 + 6 * i];

    tests_[MakeTestName(kPrimFloorClip, depthf, zbias, zslope, vsh, clip_left, clip_top)] =
        [this, depthf, zbias, zslope, vsh, clip_left, clip_top]() {
          this->Test(
              depthf, zbias, zslope, vsh, kPrimFloorClip,
              [this]() {
                float tu = 1.0;

                host_.Begin(TestHost::PRIMITIVE_QUADS);
                host_.SetTexCoord0(0.0f, 0.0f);
                host_.SetVertex(53.1875f, -34.3125f, 16809768.0f, 325.8057861328125f);

                host_.SetTexCoord0(tu, 0.0f);
                host_.SetVertex(586.75f, -34.3125f, 16809768.0f, 325.8057861328125f);

                host_.SetTexCoord0(tu, tu);
                host_.SetVertex(1808.6875f, 453.0f, 16572698.0f, 58.379993438720703f);

                host_.SetTexCoord0(0.0f, tu);
                host_.SetVertex(-1168.6875f, 453.0f, 16572698.0f, 58.379993438720703f);

                host_.End();
                return kVertSampleCoords;
              },
              clip_left, clip_top);
        };
  }

  for (int i = 0; i < 3; i++) {
    int depthf = 6;
    bool zbias = false;
    bool zslope = true;
    bool vsh = true;
    uint32_t clip_left = kHorizSampleCoords[6 * i];
    uint32_t clip_top = kClipTop;

    tests_[MakeTestName(kPrimWallClip, depthf, zbias, zslope, vsh, clip_left, clip_top)] =
        [this, depthf, zbias, zslope, vsh, clip_left, clip_top]() {
          this->Test(
              depthf, zbias, zslope, vsh, kPrimWallClip,
              [this]() {
                float tu = 1.0;

                host_.Begin(TestHost::PRIMITIVE_QUADS);
                host_.SetTexCoord0(0.0f, 0.0f);
                host_.SetVertex(637.3125f, -26.8125f, 16809768.0f, 325.8057861328125f);

                host_.SetTexCoord0(tu, 0.0f);
                host_.SetVertex(637.3125f, 506.75f, 16809768.0f, 325.8057861328125f);

                host_.SetTexCoord0(tu, tu);
                host_.SetVertex(150.0f, 1728.6875f, 16572698.0f, 58.379993438720703f);

                host_.SetTexCoord0(0.0f, tu);
                host_.SetVertex(150.0f, -1248.6875f, 16572698.0f, 58.379993438720703f);

                host_.End();
                return kHorizSampleCoords;
              },
              clip_left, clip_top);
        };
  }
  for (uint32_t phase = 0; phase < 4; ++phase) {
    auto name = std::string(kOffsetRefClipTop) + std::to_string(phase);
    tests_[name] = [this, name, phase]() { TestOffsetReference(name, OFFSET_REF_CLIP_TOP, phase); };
    name = std::string(kOffsetRefClipLeft) + std::to_string(phase);
    tests_[name] = [this, name, phase]() { TestOffsetReference(name, OFFSET_REF_CLIP_LEFT, phase); };
  }
  tests_[kOffsetSetupShape] = [this]() { TestOffsetSetupShape(); };
  tests_[kOffsetSetupShapeY] = [this]() { TestOffsetSetupShapeY(); };
  tests_[kOffsetSetupSubpixel] = [this]() { TestOffsetSetupSubpixel(); };
  tests_[kOffsetSetupRoofSplit] = [this]() { TestOffsetSetupRoofSplit(kOffsetSetupRoofSplit, ROOF_QUAD, 0); };
  tests_[kOffsetSetupRoofSplitV0V2Clip] = [this]() {
    TestOffsetSetupRoofSplit(kOffsetSetupRoofSplitV0V2Clip, ROOF_TRIANGLES_V0V2, 150);
  };
  tests_[kOffsetSetupRoofSplitV1V3] = [this]() {
    TestOffsetSetupRoofSplit(kOffsetSetupRoofSplitV1V3, ROOF_TRIANGLES_V1V3, 0);
  };
  tests_[kOffsetSetupRoofSplitV1V3Clip] = [this]() {
    TestOffsetSetupRoofSplit(kOffsetSetupRoofSplitV1V3Clip, ROOF_TRIANGLES_V1V3, 150);
  };
  tests_[kWInterpLargeW] = [this]() { TestWInterpLargeW(); };
  tests_[kWInterpLargeWOffset] = [this]() { TestWInterpLargeWOffset(); };
  tests_[kOffsetHugeW] = [this]() { TestOffsetSetupHugeW(); };
}

void WBufTests::Initialize() { TestSuite::Initialize(); }

void WBufTests::Deinitialize() { TestSuite::Deinitialize(); }

template <typename Func>
void WBufTests::Test(int depthf, bool zbias, bool zslope, bool vsh, const char *prim_name, Func draw_prim,
                     uint32_t clip_left, uint32_t clip_top) {
  float zbias_value = 0.0f;
  float zslope_value = 0.0f;
  bool wbuf = IsWBuf(depthf);
  int depth_bits = GetDepthBits(depthf);
  bool float_depth = IsFloatDepth(depthf);

  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, depth_bits == 16 ? TestHost::SZF_Z16 : TestHost::SZF_Z24S8,
                         host_.GetFramebufferWidth(), host_.GetFramebufferHeight());

  if (vsh) {
    /*
    float depth_buffer_max_value = host_.GetMaxDepthBufferValue();
    auto shader = std::make_shared<PerspectiveVertexShader>(host_.GetFramebufferWidth(), host_.GetFramebufferHeight(),
                                                            0.0f, depth_buffer_max_value, M_PI * 0.25f, 1.0f, 200.0f);
    shader->SetUseD3DStyleViewport();
    vector_t camera_position = {0.0f, 50.0f, -7.0f, 1.0f};
    vector_t camera_look_at = {0.0f, 47.4f, 0.0f, 1.0f};
    shader->LookAt(camera_position, camera_look_at);
    */

    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
  } else {
    host_.SetVertexShaderProgram(nullptr);
    host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
    vector_t eye{0.0f, 50.0f, -7.0f, 1.0f};
    vector_t at{0.0f, 47.0f, 0.0f, 1.0f};
    vector_t up{0.0f, 1.0f, 0.0f, 1.0f};
    matrix4_t matrix;
    host_.BuildD3DModelViewMatrix(matrix, eye, at, up);
    host_.SetFixedFunctionModelViewMatrix(matrix);
  }

  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight(), clip_left, clip_top);
  host_.PrepareDraw(0xFF251135);

  auto p = pb_begin();
  p = pb_push1(p, NV20_TCL_PRIMITIVE_3D_CULL_FACE_ENABLE, false);
  p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, true);
  p = pb_push1(p, NV097_SET_DEPTH_MASK, true);
  p = pb_push1(p, NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LEQUAL);
  p = pb_push1(p, NV097_SET_COMPRESS_ZBUFFER_EN, false);
  p = pb_push1(p, NV097_SET_STENCIL_TEST_ENABLE, false);
  p = pb_push1(p, NV097_SET_STENCIL_MASK, false);
  p = pb_push1(p, NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
  p = pb_push1f(p, NV097_SET_CLIP_MIN, 0.0f);
  p = pb_push1f(p, NV097_SET_CLIP_MAX, 16777215.0f * 16.0f);
  p = pb_push1(p, NV097_SET_CONTROL0,
               0x100000 | (wbuf ? NV097_SET_CONTROL0_Z_PERSPECTIVE_ENABLE : 0) |
                   (float_depth ? NV097_SET_CONTROL0_Z_FORMAT : 0));
  if (zbias) {
    zbias_value = kWBufferZBias;
  }
  if (zslope) {
    zslope_value = wbuf ? kWBufferZSlope : kZBufferZSlope;
  }
  p = pb_push1f(p, NV097_SET_POLYGON_OFFSET_BIAS, zbias_value);
  p = pb_push1f(p, NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, zslope_value);
  p = pb_push1(p, NV097_SET_POLY_OFFSET_FILL_ENABLE, (zbias || zslope) ? 1 : 0);
  pb_end(p);

  // Generate a distinct texture.
  constexpr uint32_t kTextureSize = 256;
  {
    memset(host_.GetTextureMemory(), 0, host_.GetTextureMemorySize());
    GenerateSwizzledRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    texture_stage.SetUWrap(TextureStage::WRAP_REPEAT);
    texture_stage.SetVWrap(TextureStage::WRAP_REPEAT);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  }

  auto sample_coords = draw_prim();

  while (pb_busy()) {
    /* Wait for completion... */
  }

  {
    unsigned int depth_pitch = pb_depth_stencil_pitch();
    unsigned int depth_size = depth_pitch * host_.GetFramebufferHeight();
    auto depth_buf = static_cast<uint8_t *>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
    ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
    ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");

    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
    host_.SetTextureStageEnabled(0, false);
    host_.SetShaderStageProgram(TestHost::STAGE_NONE);
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
    host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());

    auto p = pb_begin();
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, false);
    p = pb_push1(p, NV097_SET_DEPTH_MASK, false);
    p = pb_push1f(p, NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
    p = pb_push1f(p, NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.0f);
    p = pb_push1(p, NV097_SET_POLY_OFFSET_FILL_ENABLE, 0);
    pb_end(p);

    const int bpp = (host_.GetDepthBufferFormat() == NV097_SET_SURFACE_FORMAT_ZETA_Z16) ? 2 : 4;
    const int leftx = (bpp == 4) ? 122 : 102;

    for (int n = 0, y = 32; n < 15; n++, y += 25) {
      if ((2 * n + 1) >= sample_coords.size()) {
        break;
      }
      int x2 = sample_coords[2 * n];
      int y2 = sample_coords[2 * n + 1];

      if (bpp == 2) {
        uint16_t val = *(uint16_t *)&depth_buf[y2 * depth_pitch + x2 * bpp];
        pb_print("Z=0x%04x\n", val);
      } else {
        uint32_t val = *(uint32_t *)&depth_buf[y2 * depth_pitch + x2 * bpp];
        pb_print("Z=0x%06x\n", val >> 8);
      }
      host_.Begin(TestHost::PRIMITIVE_LINES);
      host_.SetDiffuse(1.0f, 1.0f, 0.0f);
      host_.SetVertex(leftx + 0.5f, y + 0.5f, 0.0f, 1.0f);
      float ex = 0.5f / std::max(abs(x2 - leftx), abs(y2 - y));
      host_.SetVertex(x2 + 0.5f + ex * (x2 - leftx), y2 + 0.5f + ex * (y2 - y), 0.0f, 1.0f);
      host_.End();
    }

    if (clip_top != kClipTop) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetDiffuse(1.0f, 0.0f, 0.0f);
      host_.SetVertex(clip_left, clip_top, 0.0f, 1.0f);
      host_.SetVertex(host_.GetFramebufferWidth(), clip_top, 0.0f, 1.0f);
      host_.SetVertex(host_.GetFramebufferWidth(), clip_top + 1, 0.0f, 1.0f);
      host_.SetVertex(clip_left, clip_top + 1, 0.0f, 1.0f);
      host_.End();
    }

    if (clip_left != kClipLeft) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetDiffuse(1.0f, 0.0f, 0.0f);
      host_.SetVertex(clip_left, clip_top, 0.0f, 1.0f);
      host_.SetVertex(clip_left + 1, clip_top, 0.0f, 1.0f);
      host_.SetVertex(clip_left + 1, host_.GetFramebufferHeight(), 0.0f, 1.0f);
      host_.SetVertex(clip_left, host_.GetFramebufferHeight(), 0.0f, 1.0f);
      host_.End();
    }

    MmFreeContiguousMemory(depth_buf);
  }

  pb_printat(10, 20, "Depth value test");
  pb_printat(11, 20, (char *)prim_name);
  pb_print(" %s%d%c", wbuf ? kTestWBuf : kTestZBuf, depth_bits, float_depth ? 'F' : 'D');
  pb_printat(12, 20, "VSH: %s", vsh ? "Prog" : "FF");
  pb_printat(13, 20, "");
  pb_print("ZBias: %.1f", zbias_value);
  pb_printat(14, 20, "");
  pb_print("ZSlope: %.1f", zslope_value);
  pb_draw_text_screen();

  std::string name = MakeTestName(prim_name, depthf, zbias, zslope, vsh, clip_left, clip_top);
  FinishDraw(name, true);
}

void WBufTests::TestOffsetReference(const std::string &name, OffsetRefLayout layout, uint32_t clip_phase) {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  const bool clip_top_layout = layout == OFFSET_REF_CLIP_TOP;
  const uint32_t clip_left = clip_top_layout ? 0 : kOffsetRefClipLeftBase + clip_phase;
  const uint32_t clip_top = clip_top_layout ? kOffsetRefClipTopBase + clip_phase : 0;
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight(), clip_left, clip_top);
  host_.PrepareDraw(0xFF251135);

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetupControl0(false, true);
  host_.SetDepthClip(0.0f, 16777215.0f * 16.0f);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
    Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
    Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LEQUAL);
    Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
    Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
    Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
    Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, true);
    Pushbuffer::End();
  }

  // Draws one triangle whose near edge starts at the center of pixel (x, y).
  auto draw_triangle = [this, clip_top_layout](int x, int y, float slope) {
    Pushbuffer::Begin();
    Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, slope);
    Pushbuffer::End();

    const auto left = static_cast<float>(x) + 0.5f;
    const auto top = static_cast<float>(y) + 0.5f;
    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    if (slope != 0.0f) {
      host_.SetDiffuse(1.0f, 1.0f, 0.0f);
    } else {
      host_.SetDiffuse(0.0f, 1.0f, 1.0f);
    }
    host_.SetVertex(left, top, kOffsetRefNearW, kOffsetRefNearW);
    if (clip_top_layout) {
      host_.SetVertex(left + 10.0f, top, kOffsetRefNearW, kOffsetRefNearW);
      host_.SetVertex(left, static_cast<float>(y) + 100.0f, kOffsetRefFarW, kOffsetRefFarW);
    } else {
      host_.SetVertex(static_cast<float>(x) + 100.0f, top, kOffsetRefFarW, kOffsetRefFarW);
      host_.SetVertex(left, top + 10.0f, kOffsetRefNearW, kOffsetRefNearW);
    }
    host_.End();
  };

  struct Entry {
    int sample_x;
    int sample_y;
    // Displacement of the copy drawn without offset.
    int copy_dx;
    int copy_dy;
  };
  std::vector<Entry> entries;

  for (int phase = 0; phase < 4; ++phase) {
    if (clip_top_layout) {
      const int x = 384 + 64 * phase;
      const int y = kOffsetRefVertexTopBase + phase;
      draw_triangle(x, y, kOffsetRefSlope);
      draw_triangle(x + 16, y, 0.0f);
      entries.push_back({x + 1, static_cast<int>(clip_top) + 4, 16, 0});
    } else {
      const int x = kOffsetRefVertexLeftBase + phase;
      const int y = 48 + 28 * phase;
      draw_triangle(x, y, kOffsetRefSlope);
      draw_triangle(x, y + 12, 0.0f);
      entries.push_back({static_cast<int>(clip_left) + 4, y + 1, 0, 12});
    }
  }

  host_.PBKitBusyWait();

  {
    const uint32_t depth_pitch = pb_depth_stencil_pitch();
    const uint32_t depth_size = depth_pitch * host_.GetFramebufferHeight();
    auto depth_buf = static_cast<uint8_t *>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
    ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
    ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");

    auto read_zeta = [depth_buf, depth_pitch](int x, int y) {
      return *reinterpret_cast<uint32_t *>(&depth_buf[y * depth_pitch + x * 4]) >> 8;
    };

    pb_printat(1, 0, "V ZS1    ZS0    DIFF");
    for (uint32_t i = 0; i < entries.size(); ++i) {
      const auto &entry = entries[i];
      const uint32_t offset_z = read_zeta(entry.sample_x, entry.sample_y);
      const uint32_t plain_z = read_zeta(entry.sample_x + entry.copy_dx, entry.sample_y + entry.copy_dy);
      pb_printat(2 + static_cast<int>(i), 0, "%u %06X %06X %06X", i, offset_z, plain_z, offset_z - plain_z);
    }

    MmFreeContiguousMemory(depth_buf);
  }

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
    Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
    Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
    Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                     NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                     NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
    Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.0f);
    Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, false);
    Pushbuffer::End();
  }
  host_.SetupControl0();
  host_.SetDepthClip(0.0f, host_.GetMaxDepthBufferValue());
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(11, 0, "WBuf24D prog, bias 0, w 325 -> 58");
  pb_printat(12, 0, "ZS1: factor 65536, ZS0: factor 0");
  if (clip_top_layout) {
    pb_printat(13, 0, "Near edge at row %d + V", kOffsetRefVertexTopBase);
    pb_printat(14, 0, "Clip top %u, sampled at row %u", clip_top, clip_top + 4);
  } else {
    pb_printat(13, 0, "Near edge at col %d + V", kOffsetRefVertexLeftBase);
    pb_printat(14, 0, "Clip left %u, sampled at col %u", clip_left, clip_left + 4);
  }
  pb_draw_text_screen();

  FinishDraw(name, true);
}

void WBufTests::BeginOffsetSetup(uint32_t clip_left) {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight(), clip_left, 0);
  host_.PrepareDraw(0xFF251135);

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetupControl0(false, true);
  host_.SetDepthClip(0.0f, 16777215.0f * 16.0f);
  host_.SetColorMask(0);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LEQUAL);
  Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, true);
  Pushbuffer::End();
}

void WBufTests::EndOffsetSetup(const char *name, bool save_zbuffer) {
  host_.SetColorMask();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                   NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                   NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.0f);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, false);
  Pushbuffer::End();
  host_.SetupControl0();
  host_.SetDepthClip(0.0f, host_.GetMaxDepthBufferValue());
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());

  pb_printat(0, 0, "%s", name);
  pb_draw_text_screen();
  FinishDraw(name, save_zbuffer);
}

void WBufTests::SetPolygonOffset(float factor, float bias) {
  Pushbuffer::Begin();
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, factor);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, bias);
  Pushbuffer::End();
}

void WBufTests::SetDepthWriteAndFunc(bool write, uint32_t func) {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, write);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, func);
  Pushbuffer::End();
}

template <typename Func>
void WBufTests::DrawOffsetBars(BarDirection direction, int start, int length, float first, float step, Func draw) {
  static constexpr int kTickLength = 20;
  SetDepthWriteAndFunc(false, NV097_SET_DEPTH_FUNC_V_LEQUAL);
  for (int i = 0; i < length; ++i) {
    // The right and bottom edges of the window clip are inclusive.
    const int line = start + i;
    if (direction == BAR_RIGHT) {
      host_.SetWindowClip(line, host_.GetFramebufferHeight(), line, 0);
    } else {
      host_.SetWindowClip(host_.GetFramebufferWidth(), line, 0, line);
    }
    SetPolygonOffset(0.0f, first + step * static_cast<float>(i));
    if ((i / kTickLength) & 1) {
      host_.SetDiffuse(1.0f, 0.5f, 0.0f);
    } else {
      host_.SetDiffuse(1.0f, 1.0f, 0.0f);
    }
    draw();
  }
}

//! Pixel-centre vertex of an OffsetSetup triangle: screen position and w (= z).
struct OffsetSetupVertex {
  float x;
  float y;
  float w;
};

static void DrawOffsetSetupTriangle(TestHost &host, const OffsetSetupVertex (&vertices)[3], const int (&order)[3]) {
  host.Begin(TestHost::PRIMITIVE_TRIANGLES);
  for (auto index : order) {
    const auto &v = vertices[index];
    host.SetVertex(v.x, v.y, v.w, v.w);
  }
  host.End();
}

//! The OffsetSetup triangle shapes, S first. X shapes use the plane w = 325 at x0 + 0.5 to 58 at x0 + 200, Y shapes
//! the plane w = 325 at y0 + 0.5 to 58 at y0 + 200, with the far vertices placed as in TriV and TriH.
enum OffsetSetupShape { SHAPE_TRIV, SHAPE_TIP_LEFT, SHAPE_FAR_LOW, SHAPE_TRIH, SHAPE_FAR_RIGHT };

static void MakeOffsetSetupTriangle(OffsetSetupShape shape, float x0, float y0, OffsetSetupVertex (&out)[3]) {
  static constexpr float kNear = 325.0f;
  static constexpr float kFar = 58.0f;
  const float left = x0 + 0.5f;
  const float top = y0 + 0.5f;
  out[0] = {left, top, kNear};
  switch (shape) {
    case SHAPE_TRIV:
      out[1] = {x0 + 200.0f, top, kFar};
      out[2] = {left, top + 10.0f, kNear};
      break;
    case SHAPE_TIP_LEFT:
      out[1] = {x0 + 200.0f, top, kFar};
      out[2] = {x0 + 200.0f, top + 10.0f, kFar};
      break;
    case SHAPE_FAR_LOW:
      out[1] = {left, top + 10.0f, kNear};
      out[2] = {x0 + 200.0f, top + 10.0f, kFar};
      break;
    case SHAPE_TRIH:
      out[1] = {left + 10.0f, top, kNear};
      out[2] = {left, y0 + 200.0f, kFar};
      break;
    case SHAPE_FAR_RIGHT:
      out[1] = {left + 10.0f, top, kNear};
      out[2] = {left + 10.0f, y0 + 200.0f, kFar};
      break;
  }
}

static constexpr int kOffsetSetupNumPhases = 4;
static constexpr uint32_t kOffsetSetupClipLeft = 150;

//! Draws the triangles of an OffsetSetup page with the offset, then the bars that show it. draw_phase(p) must draw all
//! triangles that are moved by p pixels along the gradient of w, in which direction the bars extend from start + p.
template <typename Func>
void WBufTests::DrawOffsetSetupPage(BarDirection direction, int start, Func draw_phase) {
  static constexpr int kBarLength = 200;
  static constexpr float kOffsetPerPixel = 5000.0f;
  BeginOffsetSetup(kOffsetSetupClipLeft);
  host_.SetColorMask();
  SetPolygonOffset(kOffsetRefSlope, 0.0f);
  host_.SetDiffuse(0.4f, 0.4f, 0.45f);
  for (int phase = 0; phase < kOffsetSetupNumPhases; ++phase) {
    draw_phase(phase);
  }
  for (int phase = 0; phase < kOffsetSetupNumPhases; ++phase) {
    DrawOffsetBars(direction, start + phase, kBarLength, 0.0f, kOffsetPerPixel,
                   [&draw_phase, phase]() { draw_phase(phase); });
  }
}

struct OffsetSetupRow {
  const char *label;
  OffsetSetupShape shape;
  int order[3];
  float shift;
};

void WBufTests::TestOffsetSetupRows(const char *name, const OffsetSetupRow (&rows)[8]) {
  static constexpr int kLeft = 160;
  DrawOffsetSetupPage(BAR_RIGHT, kLeft, [this, &rows](int phase) {
    for (int row = 0; row < 8; ++row) {
      // The offset depends on where the 2x2 pixel quads lie, so every triangle starts on an even row.
      const int top = 50 + 50 * row + 10 * phase;
      OffsetSetupVertex vertices[3];
      MakeOffsetSetupTriangle(rows[row].shape, static_cast<float>(kLeft + phase),
                              static_cast<float>(top) + rows[row].shift, vertices);
      DrawOffsetSetupTriangle(host_, vertices, rows[row].order);
    }
  });
  for (int row = 0; row < 8; ++row) {
    pb_printat(1 + 2 * row, 0, "%s", rows[row].label);
  }
  pb_printat(1, 38, "Bar: offset,");
  pb_printat(2, 38, "5000 per pixel,");
  pb_printat(3, 38, "color changes");
  pb_printat(4, 38, "every 100000");
  pb_printat(6, 38, "Left edges at");
  pb_printat(7, 38, "x = %d to %d", kLeft, kLeft + kOffsetSetupNumPhases - 1);
  EndOffsetSetup(name, true);
}

void WBufTests::TestOffsetSetupShape() {
  static constexpr OffsetSetupRow kRows[] = {
      {"SFT", SHAPE_TRIV, {0, 1, 2}, 0.0f},   {"FTS", SHAPE_TRIV, {1, 2, 0}, 0.0f},
      {"TSF", SHAPE_TRIV, {2, 0, 1}, 0.0f},   {"STF", SHAPE_TRIV, {0, 2, 1}, 0.0f},
      {"TFS", SHAPE_TRIV, {2, 1, 0}, 0.0f},   {"FST", SHAPE_TRIV, {1, 0, 2}, 0.0f},
      {"B", SHAPE_TIP_LEFT, {0, 1, 2}, 0.0f}, {"C", SHAPE_FAR_LOW, {0, 1, 2}, 0.0f},
  };
  TestOffsetSetupRows(kOffsetSetupShape, kRows);
}

void WBufTests::TestOffsetSetupSubpixel() {
  static constexpr OffsetSetupRow kRows[] = {
      {"SFT", SHAPE_TRIV, {0, 1, 2}, 0.0f},        {"SFT+1/16", SHAPE_TRIV, {0, 1, 2}, 0.0625f},
      {"SFT+2/16", SHAPE_TRIV, {0, 1, 2}, 0.125f}, {"SFT+3/16", SHAPE_TRIV, {0, 1, 2}, 0.1875f},
      {"SFT+4/16", SHAPE_TRIV, {0, 1, 2}, 0.25f},  {"SFT+5/16", SHAPE_TRIV, {0, 1, 2}, 0.3125f},
      {"SFT+6/16", SHAPE_TRIV, {0, 1, 2}, 0.375f}, {"SFT+7/16", SHAPE_TRIV, {0, 1, 2}, 0.4375f},
  };
  TestOffsetSetupRows(kOffsetSetupSubpixel, kRows);
}

void WBufTests::TestOffsetSetupShapeY() {
  static constexpr int kLeft = 160;
  static constexpr int kTop = 80;
  static constexpr int kNumShifts = 8;
  static constexpr int kGroupPitch = 48;
  static constexpr int kOrder[3] = {0, 1, 2};

  DrawOffsetSetupPage(BAR_DOWN, kTop, [this](int phase) {
    // H with each shift, then R.
    for (int group = 0; group <= kNumShifts; ++group) {
      const bool is_r = group == kNumShifts;
      const float shift = is_r ? 0.0f : static_cast<float>(group) / 16.0f;
      OffsetSetupVertex vertices[3];
      MakeOffsetSetupTriangle(is_r ? SHAPE_FAR_RIGHT : SHAPE_TRIH,
                              static_cast<float>(kLeft + kGroupPitch * group + 12 * phase) + shift,
                              static_cast<float>(kTop + phase), vertices);
      DrawOffsetSetupTriangle(host_, vertices, kOrder);
    }
  });
  pb_printat(1, 0, "H + k/16, k =");
  for (int group = 0; group < kNumShifts; ++group) {
    pb_printat(1, (kLeft + kGroupPitch * group) / 10, "%d", group);
  }
  pb_printat(1, (kLeft + kGroupPitch * kNumShifts) / 10, "R");
  pb_printat(12, 0, "Bar: offset, 5000 per pixel, color changes every 100000");
  pb_printat(13, 0, "Top edges at y = %d to %d", kTop, kTop + kOffsetSetupNumPhases - 1);
  EndOffsetSetup(kOffsetSetupShapeY, true);
}

void WBufTests::TestOffsetSetupRoofSplit(const char *name, RoofShape shape, uint32_t clip_left) {
  static constexpr float kFarZ = 16572698.0f;
  static constexpr float kFarW = 58.379993438720703f;
  static constexpr float kNearZ = 16809768.0f;
  static constexpr float kNearW = 325.8057861328125f;
  struct RoofVertex {
    float x;
    float y;
    float z;
    float w;
  };
  static constexpr RoofVertex kRoof[4] = {
      {-1168.6875f, 0.0f, kFarZ, kFarW},
      {1808.6875f, 0.0f, kFarZ, kFarW},
      {586.75f, 487.3125f, kNearZ, kNearW},
      {53.1875f, 487.3125f, kNearZ, kNearW},
  };
  struct Band {
    float offset;
    float r;
    float g;
    float b;
  };
  static constexpr Band kBands[] = {
      {6466.0f, 0.4f, 0.1f, 0.5f},   {6467.0f, 0.6f, 0.3f, 0.8f},   {6510.0f, 0.1f, 0.2f, 0.6f},
      {6511.0f, 0.2f, 0.4f, 0.9f},   {31937.0f, 0.1f, 0.35f, 0.1f}, {31938.0f, 0.1f, 0.5f, 0.2f},
      {44201.0f, 0.5f, 0.35f, 0.0f}, {44202.0f, 0.7f, 0.5f, 0.1f},
  };
  // The two triangles of each split.
  static constexpr int kTriangles[2][6] = {{0, 1, 2, 0, 2, 3}, {0, 1, 3, 1, 2, 3}};

  BeginOffsetSetup(clip_left);
  host_.SetColorMask();

  auto draw = [this, shape]() {
    auto emit = [this](const RoofVertex &v) { host_.SetVertex(v.x, v.y, v.z, v.w); };
    if (shape == ROOF_QUAD) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      for (const auto &v : kRoof) {
        emit(v);
      }
    } else {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      for (auto index : kTriangles[shape == ROOF_TRIANGLES_V1V3]) {
        emit(kRoof[index]);
      }
    }
    host_.End();
  };
  SetPolygonOffset(kOffsetRefSlope, 0.0f);
  host_.SetDiffuse(1.0f, 0.0f, 0.0f);
  draw();
  SetDepthWriteAndFunc(false, NV097_SET_DEPTH_FUNC_V_EQUAL);
  for (const auto &band : kBands) {
    SetPolygonOffset(0.0f, band.offset);
    host_.SetDiffuse(band.r, band.g, band.b);
    draw();
  }

  pb_printat(1, 0, "Offsets: purple 6466, 6467; blue 6510, 6511;");
  pb_printat(2, 0, "green 31937, 31938; yellow 44201, 44202; red other");
  EndOffsetSetup(name, true);
}

//! WInterp_LargeW vertex: the pixel at whose centre it lies, relative to its cell, and w (= z) in units of 2^21.
struct WInterpVertex {
  int x;
  int y;
  int w;
};

static constexpr int kWInterpCellSize = 80;
static constexpr int kWInterpNumOrders = 6;
static constexpr int kWInterpNumPlanes = 3;
static constexpr int kWInterpWUnit = 1 << 21;
static constexpr const char *kWInterpPlaneLabels[kWInterpNumPlanes] = {"X", "Y", "D"};
static constexpr WInterpVertex kWInterpTriangles[kWInterpNumPlanes][3] = {
    {{0, 0, 2}, {80, 0, 4}, {0, 80, 2}},
    {{0, 0, 2}, {80, 0, 2}, {0, 80, 4}},
    {{0, 0, 2}, {80, 40, 3}, {20, 80, 4}},
};
static constexpr const char *kWInterpOrderLabels[kWInterpNumOrders] = {"ABC", "BCA", "CAB", "ACB", "CBA", "BAC"};
static constexpr int kWInterpOrders[kWInterpNumOrders][3] = {{0, 1, 2}, {1, 2, 0}, {2, 0, 1},
                                                             {0, 2, 1}, {2, 1, 0}, {1, 0, 2}};

static int WInterpCellLeft(int column) { return 40 + 100 * column; }
static int WInterpCellTop(int row) { return 68 + 125 * row; }

//! Exact w, as numerator / denominator, at the centre of pixel (x, y) of a WInterp_LargeW cell.
static void GetWInterpExactW(const WInterpVertex (&tri)[3], int x, int y, int64_t &numerator, int &denominator) {
  const int area = (tri[1].x - tri[0].x) * (tri[2].y - tri[0].y) - (tri[2].x - tri[0].x) * (tri[1].y - tri[0].y);
  const int e1 = (x - tri[0].x) * (tri[2].y - tri[0].y) - (tri[2].x - tri[0].x) * (y - tri[0].y);
  const int e2 = (tri[1].x - tri[0].x) * (y - tri[0].y) - (x - tri[0].x) * (tri[1].y - tri[0].y);
  const int e0 = area - e1 - e2;
  numerator = static_cast<int64_t>(area) * tri[0].w * tri[1].w * tri[2].w * kWInterpWUnit;
  denominator = e0 * tri[1].w * tri[2].w + e1 * tri[0].w * tri[2].w + e2 * tri[0].w * tri[1].w;
}

//! Draws one WInterp_LargeW triangle.
static void DrawWInterpTriangle(TestHost &host, int row, int column) {
  const auto x0 = static_cast<float>(WInterpCellLeft(column));
  const auto y0 = static_cast<float>(WInterpCellTop(row));
  host.Begin(TestHost::PRIMITIVE_TRIANGLES);
  for (auto index : kWInterpOrders[column]) {
    const auto &v = kWInterpTriangles[row][index];
    const auto w = static_cast<float>(v.w * kWInterpWUnit);
    host.SetVertex(x0 + static_cast<float>(v.x) + 0.5f, y0 + static_cast<float>(v.y) + 0.5f, w, w);
  }
  host.End();
}

//! Draws the WInterp_LargeW triangles without a polygon offset into a cleared zeta buffer and returns a copy of it, to
//! be freed by the caller.
static uint8_t *DrawWInterpTriangles(TestHost &host) {
  host.ClearDepthStencilRegion(0xFFFFFF, 0);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, false);
  Pushbuffer::End();

  for (int row = 0; row < kWInterpNumPlanes; ++row) {
    for (int column = 0; column < kWInterpNumOrders; ++column) {
      DrawWInterpTriangle(host, row, column);
    }
  }
  host.PBKitBusyWait();

  const uint32_t depth_size = pb_depth_stencil_pitch() * host.GetFramebufferHeight();
  auto zeta = static_cast<uint8_t *>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
  ASSERT(zeta && "Failed to allocate contiguous buffer for depth readback");
  ASSERT(gpum_copy(zeta, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");
  return zeta;
}

void WBufTests::TestWInterpLargeW() {
  static constexpr uint32_t kUndrawn = 0xFFFFFF;

  BeginOffsetSetup(0);
  auto zeta = DrawWInterpTriangles(host_);
  const uint32_t depth_pitch = pb_depth_stencil_pitch();

  auto shade = [](int d) -> uint32_t {
    if (!d) {
      return 0xFF808080;
    }
    const uint32_t green = 0x28 * static_cast<uint32_t>(std::min(std::abs(d), 7) - 1);
    return (d > 0 ? 0xFFFF0000 : 0xFF0000FF) | green << 8;
  };

  // Always two characters: a longer string in the last cell of row 15 would scroll the page.
  auto format_d = [](int d) {
    std::string ret(1, d < 0 ? '-' : '+');
    ret += std::abs(d) > 9 ? '*' : static_cast<char>('0' + std::abs(d));
    return ret;
  };

  const uint32_t framebuffer_pitch = pb_back_buffer_pitch();
  auto framebuffer = reinterpret_cast<uint8_t *>(pb_back_buffer());
  for (int row = 0; row < kWInterpNumPlanes; ++row) {
    pb_printat((WInterpCellTop(row) + 30) / 25 - 1, 0, "%s", kWInterpPlaneLabels[row]);
    for (int column = 0; column < kWInterpNumOrders; ++column) {
      const int x0 = WInterpCellLeft(column);
      const int y0 = WInterpCellTop(row);
      int min_d = 0;
      int max_d = 0;
      int count = 0;
      for (int y = 0; y <= kWInterpCellSize; ++y) {
        auto dst = reinterpret_cast<uint32_t *>(framebuffer + (y0 + y) * framebuffer_pitch);
        auto src = reinterpret_cast<const uint32_t *>(zeta + (y0 + y) * depth_pitch);
        for (int x = 0; x <= kWInterpCellSize; ++x) {
          const uint32_t word = src[x0 + x] >> 8;
          if (word == kUndrawn) {
            continue;
          }
          // Exact integer arithmetic: w is an integer at some pixels, where a rounded value can have a floor 1 too low.
          int64_t numerator;
          int denominator;
          GetWInterpExactW(kWInterpTriangles[row], x, y, numerator, denominator);
          const int d = static_cast<int>(word - numerator / denominator);
          min_d = std::min(min_d, d);
          max_d = std::max(max_d, d);
          count += d != 0;
          dst[x0 + x] = shade(d);
        }
      }
      pb_printat(5 + 5 * row, 10 * column, "%s%s:%d", format_d(min_d).c_str(), format_d(max_d).c_str(), count);
    }
  }
  MmFreeContiguousMemory(zeta);

  pb_printat(0, 17, "d=Z24-floor(w) 0 grey, neg blue, pos red");
  for (int column = 0; column < kWInterpNumOrders; ++column) {
    pb_printat(1, 2 + 10 * column, "%s", kWInterpOrderLabels[column]);
  }
  EndOffsetSetup(kWInterpLargeW);
}

void WBufTests::TestWInterpLargeWOffset() {
  static constexpr float kFactor = 64.0f;
  static constexpr int kFirstSlope = 24500;
  static constexpr int kSlopePerPixel = 50;

  BeginOffsetSetup(0);
  host_.SetColorMask();

  auto draw_column = [this](int column) {
    for (int row = 0; row < kWInterpNumPlanes; ++row) {
      DrawWInterpTriangle(host_, row, column);
    }
  };
  SetPolygonOffset(kFactor, 0.0f);
  host_.SetDiffuse(0.4f, 0.4f, 0.45f);
  for (int column = 0; column < kWInterpNumOrders; ++column) {
    draw_column(column);
  }
  for (int column = 0; column < kWInterpNumOrders; ++column) {
    DrawOffsetBars(BAR_RIGHT, WInterpCellLeft(column), kWInterpCellSize, kFactor * kFirstSlope,
                   kFactor * kSlopePerPixel, [&draw_column, column]() { draw_column(column); });
    pb_printat(1, (WInterpCellLeft(column) + 15) / 10, "%s", kWInterpOrderLabels[column]);
  }
  for (int row = 0; row < kWInterpNumPlanes; ++row) {
    pb_printat(2 + 5 * row, 0, "%s", kWInterpPlaneLabels[row]);
  }
  pb_printat(15, 0, "Bar: offset / %d, from %d, %d per pixel", static_cast<int>(kFactor), kFirstSlope, kSlopePerPixel);
  EndOffsetSetup(kWInterpLargeWOffset, true);
}

void WBufTests::TestOffsetSetupHugeW() {
  static constexpr int kExponents[] = {20, 21, 22, 23};
  static constexpr int kCellLeft = 24;
  static constexpr int kCellPitch = 150;
  static constexpr int kCellWidth = 140;
  static constexpr int kCellTop = 76;
  static constexpr int kCellHeight = 320;
  // The offset is kFactor / kCellHeight = 136.9.
  static constexpr float kFactor = 43808.0f;
  // With exact arithmetic, the offset rounds to 136 up to this row of a cell and to 137 below it.
  static constexpr int kExactRow = 32;

  BeginOffsetSetup(0);
  host_.SetColorMask();

  // Visible between the triangles, which are drawn over it.
  const auto line_top = static_cast<float>(kCellTop + kExactRow);
  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetDiffuse(1.0f, 1.0f, 1.0f);
  host_.SetVertex(0.0f, line_top, 1.0f, 1.0f);
  host_.SetVertex(host_.GetFramebufferWidthF(), line_top, 1.0f, 1.0f);
  host_.SetVertex(host_.GetFramebufferWidthF(), line_top + 1.0f, 1.0f, 1.0f);
  host_.SetVertex(0.0f, line_top + 1.0f, 1.0f, 1.0f);
  host_.End();
  host_.ClearDepthStencilRegion(0xFFFFFF, 0);

  auto draw = [this](float factor, float bias, uint32_t depth_func, float r, float g, float b) {
    Pushbuffer::Begin();
    Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, factor);
    Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, bias);
    Pushbuffer::Push(NV097_SET_DEPTH_FUNC, depth_func);
    Pushbuffer::End();
    for (int i = 0; i < static_cast<int>(sizeof(kExponents) / sizeof(kExponents[0])); ++i) {
      const auto w = static_cast<float>(1 << kExponents[i]);
      const auto left = static_cast<float>(kCellLeft + kCellPitch * i) + 0.5f;
      const auto top = static_cast<float>(kCellTop) + 0.5f;
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetDiffuse(r, g, b);
      host_.SetVertex(left, top, w, w);
      host_.SetVertex(left + static_cast<float>(kCellWidth), top, w, w);
      host_.SetVertex(left + static_cast<float>(kCellWidth / 2), top + static_cast<float>(kCellHeight), w + 1.0f,
                      w + 1.0f);
      host_.End();
    }
  };
  // The first pass writes Z24 with the offset. The others keep it, since they only draw where they match it.
  draw(kFactor, 0.0f, NV097_SET_DEPTH_FUNC_V_LEQUAL, 1.0f, 0.0f, 0.0f);
  draw(0.0f, 136.0f, NV097_SET_DEPTH_FUNC_V_EQUAL, 0.2f, 0.4f, 1.0f);
  draw(0.0f, 137.0f, NV097_SET_DEPTH_FUNC_V_EQUAL, 0.2f, 0.8f, 0.2f);

  Pushbuffer::Begin();
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
  Pushbuffer::End();

  for (int i = 0; i < static_cast<int>(sizeof(kExponents) / sizeof(kExponents[0])); ++i) {
    pb_printat(1, (kCellLeft + kCellPitch * i + kCellWidth / 2 - 50) / 10, "w = 2^%d", kExponents[i]);
  }
  pb_printat(15, 0, "Offset 136.9. Blue +136, green +137. Line: exact change");
  EndOffsetSetup(kOffsetHugeW);
}
