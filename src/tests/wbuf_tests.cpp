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

static constexpr const char kOffsetRefTriH[] = "OffsetRef_TriH";
static constexpr const char kOffsetRefTriV[] = "OffsetRef_TriV";
static constexpr const char kOffsetRefClipTop[] = "OffsetRef_ClipTop";
static constexpr const char kOffsetRefClipLeft[] = "OffsetRef_ClipLeft";
static constexpr float kOffsetRefSlope = 65536.0f;
static constexpr float kOffsetRefNearW = 325.0f;
static constexpr float kOffsetRefFarW = 58.0f;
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
 * Only the OffsetRef_* tests are documented here. They ask where the hardware evaluates the w gradient that scales
 * NV097_SET_POLYGON_OFFSET_SCALE_FACTOR when w-buffering. All of them render into a 24-bit fixed point w-buffer
 * (Z24S8, Z_PERSPECTIVE_ENABLE) through a passthrough program, with polygon offset bias 0. Every triangle is drawn
 * twice side by side, once with scale factor 65536 (left / upper copy, yellow) and once with scale factor 0 (right /
 * lower copy, cyan), the copies being shifted by a multiple of 4 pixels. Its z equals w: 325 at the near (top or left)
 * edge and 58 at the far vertex, 100 pixels away. The table on the left prints the 24-bit zeta value (Z24S8 >> 8) of
 * one pixel of each copy: "ZS1" for the offset copy and "ZS0" for the plain one, so ZS1 - ZS0 is the offset applied to
 * that triangle. The polygon offset slope term is constant per triangle; comparing it across the tile phases shows
 * which point of the triangle (or of the clipped triangle) the hardware takes the w gradient at.
 *
 * @tc OffsetRef_TriH
 *   16 triangles with a horizontal 10 pixel top edge and a far vertex 100 rows below the top left vertex. The top left
 *   vertex of entry "XY" is at pixel (X, Y) of a 4x4 tile (pixel centre, +0.5). The value printed is at pixel
 *   (vertex x + 1, vertex y + 8). Equal ZS1 - ZS0 for all 16 phases means the reference point does not depend on the
 *   triangle's position within a tile; a change every phase means a per-pixel reference, a step at one phase a tile
 *   aligned one.
 *
 * @tc OffsetRef_TriV
 *   As OffsetRef_TriH with triangles turned on their side: a vertical 10 pixel left edge and a far vertex 100 columns
 *   to the right of the top left vertex. The value printed is at pixel (vertex x + 8, vertex y + 1).
 *
 * @tc OffsetRef_ClipTop0
 *   8 OffsetRef_TriH triangles whose top vertex (tile phase "XY", y = 60 + Y) lies above the window clip, whose top
 * edge is at row 100. The value printed is at pixel (vertex x + 1, clip top + 4). Compared with OffsetRef_ClipTop1..3,
 * this shows whether the reference point follows the first unclipped row.
 *
 * @tc OffsetRef_ClipTop1
 *   As OffsetRef_ClipTop0 with the window clip top edge at row 101.
 *
 * @tc OffsetRef_ClipTop2
 *   As OffsetRef_ClipTop0 with the window clip top edge at row 102.
 *
 * @tc OffsetRef_ClipTop3
 *   As OffsetRef_ClipTop0 with the window clip top edge at row 103.
 *
 * @tc OffsetRef_ClipLeft0
 *   8 OffsetRef_TriV triangles whose left vertices (tile phase "XY", x = 400 + X) lie left of the window clip, whose
 *   left edge is at column 440. The value printed is at pixel (clip left + 4, vertex y + 1).
 *
 * @tc OffsetRef_ClipLeft1
 *   As OffsetRef_ClipLeft0 with the window clip left edge at column 441.
 *
 * @tc OffsetRef_ClipLeft2
 *   As OffsetRef_ClipLeft0 with the window clip left edge at column 442.
 *
 * @tc OffsetRef_ClipLeft3
 *   As OffsetRef_ClipLeft0 with the window clip left edge at column 443.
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
  tests_[kOffsetRefTriH] = [this]() { TestOffsetReference(kOffsetRefTriH, OFFSET_REF_TRI_H, 0); };
  tests_[kOffsetRefTriV] = [this]() { TestOffsetReference(kOffsetRefTriV, OFFSET_REF_TRI_V, 0); };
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

  uint32_t clip_left = 0;
  uint32_t clip_top = 0;
  if (layout == OFFSET_REF_CLIP_TOP) {
    clip_top = kOffsetRefClipTopBase + clip_phase;
  } else if (layout == OFFSET_REF_CLIP_LEFT) {
    clip_left = kOffsetRefClipLeftBase + clip_phase;
  }
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight(), clip_left, clip_top);
  host_.PrepareDraw(0xFF251135);

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
    Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
    Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LEQUAL);
    Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
    Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
    Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::PushF(NV097_SET_CLIP_MIN, 0.0f);
    Pushbuffer::PushF(NV097_SET_CLIP_MAX, 16777215.0f * 16.0f);
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100000 | NV097_SET_CONTROL0_Z_PERSPECTIVE_ENABLE);
    Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.0f);
    Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, 1);
    Pushbuffer::End();
  }

  const bool horizontal = layout == OFFSET_REF_TRI_H || layout == OFFSET_REF_CLIP_TOP;

  // Draws one triangle with its top left vertex at the center of pixel (x, y).
  auto draw_triangle = [this, horizontal](int x, int y, float slope) {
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
    if (horizontal) {
      host_.SetVertex(left + 10.0f, top, kOffsetRefNearW, kOffsetRefNearW);
      host_.SetVertex(left, static_cast<float>(y) + 100.0f, kOffsetRefFarW, kOffsetRefFarW);
    } else {
      host_.SetVertex(static_cast<float>(x) + 100.0f, top, kOffsetRefFarW, kOffsetRefFarW);
      host_.SetVertex(left, top + 10.0f, kOffsetRefNearW, kOffsetRefNearW);
    }
    host_.End();
  };

  struct Entry {
    uint32_t phase_x;
    uint32_t phase_y;
    // Sample position in the offset copy.
    int sample_x;
    int sample_y;
    // Displacement of the copy drawn without offset.
    int copy_dx;
    int copy_dy;
  };
  std::vector<Entry> entries;

  switch (layout) {
    case OFFSET_REF_TRI_H:
      for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t px = i % 4;
        const uint32_t py = i / 4;
        const int x = 384 + 32 * static_cast<int>(i % 8) + static_cast<int>(px);
        const int y = 48 + 220 * static_cast<int>(i / 8) + static_cast<int>(py);
        draw_triangle(x, y, kOffsetRefSlope);
        draw_triangle(x + 16, y, 0.0f);
        entries.push_back({px, py, x + 1, y + 8, 16, 0});
      }
      break;

    case OFFSET_REF_TRI_V:
      for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t px = i % 4;
        const uint32_t py = i / 4;
        const int x = 384 + 128 * static_cast<int>(i / 8) + static_cast<int>(px);
        const int y = 48 + 28 * static_cast<int>(i % 8) + static_cast<int>(py);
        draw_triangle(x, y, kOffsetRefSlope);
        draw_triangle(x, y + 12, 0.0f);
        entries.push_back({px, py, x + 8, y + 1, 0, 12});
      }
      break;

    case OFFSET_REF_CLIP_TOP:
      for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t px = i % 4;
        const uint32_t py = i / 4;
        const int x = 384 + 32 * static_cast<int>(i) + static_cast<int>(px);
        const int y = 60 + static_cast<int>(py);
        draw_triangle(x, y, kOffsetRefSlope);
        draw_triangle(x + 16, y, 0.0f);
        entries.push_back({px, py, x + 1, static_cast<int>(clip_top) + 4, 16, 0});
      }
      break;

    case OFFSET_REF_CLIP_LEFT:
      for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t px = i / 4;
        const uint32_t py = i % 4;
        const int x = 400 + static_cast<int>(px);
        const int y = 48 + 28 * static_cast<int>(i) + static_cast<int>(py);
        draw_triangle(x, y, kOffsetRefSlope);
        draw_triangle(x, y + 12, 0.0f);
        entries.push_back({px, py, static_cast<int>(clip_left) + 4, y + 1, 0, 12});
      }
      break;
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

    pb_printat(1, 0, "XY ZS1    ZS0");
    pb_printat(1, 18, "XY ZS1    ZS0");
    for (uint32_t i = 0; i < entries.size(); ++i) {
      const auto &entry = entries[i];
      const uint32_t offset_z = read_zeta(entry.sample_x, entry.sample_y);
      const uint32_t plain_z = read_zeta(entry.sample_x + entry.copy_dx, entry.sample_y + entry.copy_dy);
      pb_printat(2 + static_cast<int>(i / 2), (i & 1) ? 18 : 0, "%u%u %06X %06X", entry.phase_x, entry.phase_y,
                 offset_z, plain_z);
    }

    MmFreeContiguousMemory(depth_buf);
  }

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
    Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
    Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.0f);
    Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, 0);
    Pushbuffer::End();
  }
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(11, 0, "WBuf24D prog, bias 0, w 325 -> 58");
  pb_printat(12, 0, "XY: top left vertex phase in 4x4 tile");
  pb_printat(13, 0, "ZS1: factor 65536, ZS0: factor 0");
  switch (layout) {
    case OFFSET_REF_TRI_H:
      pb_printat(14, 0, "Sampled at vertex + (1, 8)");
      break;
    case OFFSET_REF_TRI_V:
      pb_printat(14, 0, "Sampled at vertex + (8, 1)");
      break;
    case OFFSET_REF_CLIP_TOP:
      pb_printat(14, 0, "Clip top %u, sampled at row %u", clip_top, clip_top + 4);
      break;
    case OFFSET_REF_CLIP_LEFT:
      pb_printat(14, 0, "Clip left %u, sampled at col %u", clip_left, clip_left + 4);
      break;
  }
  pb_draw_text_screen();

  FinishDraw(name, true);
}
