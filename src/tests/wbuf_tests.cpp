#include "wbuf_tests.h"

#include <pbkit/pbkit.h>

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
 *   TriH. On hardware, every sample is 0x000145.
 *
 * @tc WBuf24D_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0x000145.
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
 *   FloorQuad (V1). On hardware, the samples fall from 0x86EAF3 to 0x84D69B.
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
 *   TriH. On hardware, every sample is 0x874500.
 *
 * @tc WBuf24F_TriV_V1_ZB0_ZS0
 *   TriV. On hardware, every sample is 0x874500.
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
