#include "polygon_offset_slope_tests.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <windows.h>
#pragma clang diagnostic pop

#include <xboxkrnl/xboxkrnl.h>

#include <memory>
#include <utility>
#include <vector>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "third_party/gpu_m2m.h"

namespace {

constexpr char kSlopeSweep[] = "PolygonOffset_Slope_Sweep";
constexpr char kFactorSweep[] = "PolygonOffset_Factor_Sweep";

constexpr uint32_t kNumSteps = 16;
constexpr float kTileSize = 16.f;
constexpr float kTileLeft = 16.f;
// An offset tile is followed by an identical tile drawn with a factor of 0.
constexpr float kTilePairPitch = 38.f;
constexpr float kTwinOffset = 19.f;
constexpr float kGroupTops[] = {110.f, 150.f, 190.f};
constexpr uint32_t kGroupTextRows[] = {8, 10, 12};

// Zeta units. 2^18 keeps fp32 vertex z exact at 1/32 steps.
constexpr float kBaseZ = 262144.f;

constexpr float kSweepFactor = 16.f;

enum class Gradient { DY_POSITIVE, DX_POSITIVE, DY_NEGATIVE };

struct Tile {
  float x;
  float y;
};

void SetFactor(float factor) {
  Pushbuffer::Begin();
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, factor);
  Pushbuffer::End();
}

// Draws a kTileSize square whose z changes by `total_dz` across the tile in the direction given by `gradient`.
void DrawTile(TestHost& host, const Tile& tile, Gradient gradient, float total_dz, float r, float g, float b) {
  const float x0 = tile.x;
  const float y0 = tile.y;
  const float x1 = x0 + kTileSize;
  const float y1 = y0 + kTileSize;

  float z_ul = kBaseZ;
  float z_ur = kBaseZ;
  float z_lr = kBaseZ;
  float z_ll = kBaseZ;
  switch (gradient) {
    case Gradient::DY_POSITIVE:
      z_ll = z_lr = kBaseZ + total_dz;
      break;
    case Gradient::DX_POSITIVE:
      z_ur = z_lr = kBaseZ + total_dz;
      break;
    case Gradient::DY_NEGATIVE:
      z_ul = z_ur = kBaseZ + total_dz;
      break;
  }

  host.SetDiffuse(r, g, b, 1.f);
  host.Begin(TestHost::PRIMITIVE_QUADS);
  host.SetVertex(x0, y0, z_ul, 1.f);
  host.SetVertex(x1, y0, z_ur, 1.f);
  host.SetVertex(x1, y1, z_lr, 1.f);
  host.SetVertex(x0, y1, z_ll, 1.f);
  host.End();
}

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc PolygonOffset_Slope_Sweep
 *   Draws, on a 24-bit fixed point zeta surface (passthrough vertex program, vertex w = 1, depth test ALWAYS, depth
 *   clip 0..2^24, polygon offset fill enabled, bias 0) pairs of 16x16 pixel tiles. Both tiles of a pair have the same
 *   depth gradient; the left one is drawn with NV097_SET_POLYGON_OFFSET_SCALE_FACTOR = 16, the right one with 0. The
 *   gradient (total depth change over the tile, in zeta units) is k, for k = 0 to 15, i.e. a slope of k / 16 per
 *   pixel. There are three rows of 16 pairs: depth increasing downward, depth increasing to the right, and depth
 *   decreasing downward (total change -k). The printed value for each pair is the zeta word at the tile center minus
 *   the zeta word at the center of its twin, so it is the offset the hardware added for that slope.
 *
 * @tc PolygonOffset_Factor_Sweep
 *   As PolygonOffset_Slope_Sweep, but every tile has a total depth change of 16 zeta units over its 16 pixels (slope 1
 *   per pixel) and the factor of the left tile is k / 4 for k = 0 to 15. The three rows use the same three gradient
 *   directions. The printed value is the offset added to the center of the tile.
 *
 * Each page starts from a cleared framebuffer and depth buffer, sets bias, factor and enable explicitly, and draws
 * every tile with its own gradient.
 */
PolygonOffsetSlopeTests::PolygonOffsetSlopeTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Polygon offset slope", config) {
  tests_[kSlopeSweep] = [this]() { TestSlopeSweep(kSlopeSweep); };
  tests_[kFactorSweep] = [this]() { TestFactorSweep(kFactorSweep); };
}

void PolygonOffsetSlopeTests::Initialize() { TestSuite::Initialize(); }

void PolygonOffsetSlopeTests::BeginPage() {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(false);
  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.PrepareDraw(0xFF222222);
  host_.SetupControl0(false, false);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.f);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, true);
  Pushbuffer::End();
  host_.SetDepthClip(0.0f, 16777216.f);

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
}

void PolygonOffsetSlopeTests::EndPage(const std::string& name) {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                   NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                   NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, false);
  Pushbuffer::End();

  pb_printat(0, 0, "%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name, true);

  host_.SetDepthBufferFloatMode(false);
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z16, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetupControl0();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

void PolygonOffsetSlopeTests::TestSlopeSweep(const std::string& name) {
  BeginPage();

  static constexpr Gradient kGradients[] = {Gradient::DY_POSITIVE, Gradient::DX_POSITIVE, Gradient::DY_NEGATIVE};
  std::vector<std::pair<Tile, Tile>> tiles[3];

  for (uint32_t group = 0; group < 3; ++group) {
    for (uint32_t k = 0; k < kNumSteps; ++k) {
      const float total_dz = (kGradients[group] == Gradient::DY_NEGATIVE ? -1.f : 1.f) * static_cast<float>(k);
      const Tile offset_tile{kTileLeft + kTilePairPitch * static_cast<float>(k), kGroupTops[group]};
      const Tile twin_tile{offset_tile.x + kTwinOffset, offset_tile.y};
      const float shade = 0.3f + 0.04f * static_cast<float>(k);

      SetFactor(kSweepFactor);
      DrawTile(host_, offset_tile, kGradients[group], total_dz, shade, 0.5f, 0.2f);
      SetFactor(0.f);
      DrawTile(host_, twin_tile, kGradients[group], total_dz, 0.2f, 0.5f, shade);
      tiles[group].push_back({offset_tile, twin_tile});
    }
  }

  host_.PBKitBusyWait();

  {
    const uint32_t depth_pitch = pb_depth_stencil_pitch();
    const uint32_t depth_size = depth_pitch * host_.GetFramebufferHeight();
    auto depth_buf = static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
    ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
    ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");

    auto read_zeta = [depth_buf, depth_pitch](const Tile& tile) {
      const auto x = static_cast<uint32_t>(tile.x + kTileSize * 0.5f);
      const auto y = static_cast<uint32_t>(tile.y + kTileSize * 0.5f);
      return *reinterpret_cast<uint32_t*>(&depth_buf[y * depth_pitch + x * 4]) >> 8;
    };

    static constexpr const char* kGroupLabels[] = {"dz/dy +", "dz/dx +", "dz/dy -"};
    pb_printat(1, 0, "Factor %.0f, bias 0. Offset tile minus twin, zeta units", kSweepFactor);
    pb_printat(2, 0, "Tile k has total dz = k (or -k) over 16 px; rows: dy+, dx+, dy-");
    for (uint32_t group = 0; group < 3; ++group) {
      for (uint32_t half = 0; half < 2; ++half) {
        const uint32_t row = kGroupTextRows[group] + half;
        pb_printat(row, 0, "%s", half == 0 ? kGroupLabels[group] : "");
        for (uint32_t i = 0; i < kNumSteps / 2; ++i) {
          const uint32_t k = half * kNumSteps / 2 + i;
          const int32_t diff = static_cast<int32_t>(read_zeta(tiles[group][k].first)) -
                               static_cast<int32_t>(read_zeta(tiles[group][k].second));
          pb_printat(row, 8 + 6 * i, "%d", diff);
        }
      }
    }
    MmFreeContiguousMemory(depth_buf);
  }

  EndPage(name);
}

void PolygonOffsetSlopeTests::TestFactorSweep(const std::string& name) {
  BeginPage();

  static constexpr Gradient kGradients[] = {Gradient::DY_POSITIVE, Gradient::DX_POSITIVE, Gradient::DY_NEGATIVE};
  static constexpr float kTotalDz = 16.f;
  std::vector<std::pair<Tile, Tile>> tiles[3];

  for (uint32_t group = 0; group < 3; ++group) {
    for (uint32_t k = 0; k < kNumSteps; ++k) {
      const float total_dz = (kGradients[group] == Gradient::DY_NEGATIVE ? -1.f : 1.f) * kTotalDz;
      const Tile offset_tile{kTileLeft + kTilePairPitch * static_cast<float>(k), kGroupTops[group]};
      const Tile twin_tile{offset_tile.x + kTwinOffset, offset_tile.y};
      const float shade = 0.3f + 0.04f * static_cast<float>(k);

      SetFactor(static_cast<float>(k) * 0.25f);
      DrawTile(host_, offset_tile, kGradients[group], total_dz, shade, 0.5f, 0.2f);
      SetFactor(0.f);
      DrawTile(host_, twin_tile, kGradients[group], total_dz, 0.2f, 0.5f, shade);
      tiles[group].push_back({offset_tile, twin_tile});
    }
  }

  host_.PBKitBusyWait();

  {
    const uint32_t depth_pitch = pb_depth_stencil_pitch();
    const uint32_t depth_size = depth_pitch * host_.GetFramebufferHeight();
    auto depth_buf = static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
    ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
    ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");

    auto read_zeta = [depth_buf, depth_pitch](const Tile& tile) {
      const auto x = static_cast<uint32_t>(tile.x + kTileSize * 0.5f);
      const auto y = static_cast<uint32_t>(tile.y + kTileSize * 0.5f);
      return *reinterpret_cast<uint32_t*>(&depth_buf[y * depth_pitch + x * 4]) >> 8;
    };

    static constexpr const char* kGroupLabels[] = {"dz/dy +", "dz/dx +", "dz/dy -"};
    pb_printat(1, 0, "Total dz 16 per tile, bias 0. Offset tile minus twin");
    pb_printat(2, 0, "Tile k has factor k/4 (0 to 3.75); rows: dy+, dx+, dy-");
    for (uint32_t group = 0; group < 3; ++group) {
      for (uint32_t half = 0; half < 2; ++half) {
        const uint32_t row = kGroupTextRows[group] + half;
        pb_printat(row, 0, "%s", half == 0 ? kGroupLabels[group] : "");
        for (uint32_t i = 0; i < kNumSteps / 2; ++i) {
          const uint32_t k = half * kNumSteps / 2 + i;
          const int32_t diff = static_cast<int32_t>(read_zeta(tiles[group][k].first)) -
                               static_cast<int32_t>(read_zeta(tiles[group][k].second));
          pb_printat(row, 8 + 6 * i, "%d", diff);
        }
      }
    }
    MmFreeContiguousMemory(depth_buf);
  }

  EndPage(name);
}
