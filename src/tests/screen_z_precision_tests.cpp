#include "screen_z_precision_tests.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <windows.h>
#pragma clang diagnostic pop

#include <xboxkrnl/xboxkrnl.h>

#include <memory>
#include <utility>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "third_party/gpu_m2m.h"
#include "xbox_math_matrix.h"

namespace {

constexpr uint32_t kCellsPerRow = 8;
constexpr uint32_t kNumRows = 4;

constexpr float kTwo22 = 4194304.f;
constexpr float kTwo23 = 8388608.f;
constexpr float kTwo24 = 16777216.f;

struct Row {
  const char* label;
  float first;
  float step;
};

// Every value is exactly representable as a 32-bit float.
constexpr Row kRows[kNumRows] = {
    {"2^23 - 4 .. 2^23 + 3, step 1", kTwo23 - 4.f, 1.f},
    {"2^24 - 8 .. 2^24 - 1, step 1", kTwo24 - 8.f, 1.f},
    {"2^24 .. 2^24 + 14, step 2", kTwo24, 2.f},
    {"2^22 .. 2^22 + 3.5, step 0.5", kTwo22, 0.5f},
};

constexpr float kCellWidth = 40.f;
constexpr float kCellHeight = 20.f;
constexpr uint32_t kRowTextStride = 3;
constexpr uint32_t kFirstTextRow = 2;

// Text row of the label of data row `row`; the values are on the next row and the cells are on the one after that.
constexpr uint32_t LabelTextRow(uint32_t row) { return kFirstTextRow + kRowTextStride * row; }
constexpr float CellTop(uint32_t row) { return static_cast<float>(25 + 25 * (LabelTextRow(row) + 2) + 2); }
constexpr float CellLeft(uint32_t cell) { return static_cast<float>(20 + 10 * (1 + 7 * cell)); }

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc ScreenZ_Precision_FixedFunction
 *   Draws 4 rows of 8 flat quads on a 24-bit fixed point zeta surface (depth test ALWAYS, depth clip 0..2^26 with
 *   clamping, no polygon offset), each quad at a different constant screen space z. The fixed function pipeline is used
 *   with identity model view and a projection that maps vertex z to screen z with a scale of 1 (vertex w = 1), so the
 *   float z that reaches the rasterizer is the value passed by the test. The rows are z = 2^23 - 4 to 2^23 + 3 in steps
 *   of 1, z = 2^24 - 8 to 2^24 - 1 in steps of 1, z = 2^24 to 2^24 + 14 in steps of 2 and z = 2^22 to 2^22 + 3.5 in
 *   steps of 0.5. The zeta word at the center of each quad is printed as 24-bit hex.
 *
 * @tc ScreenZ_Precision_Program
 *   As ScreenZ_Precision_FixedFunction using the passthrough vertex program, which outputs the vertex z unchanged.
 *
 * Each page starts from a cleared color and depth buffer and sets every state it depends on.
 */
ScreenZPrecisionTests::ScreenZPrecisionTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Screen z precision", config) {
  tests_["ScreenZ_Precision_FixedFunction"] = [this]() { Test("ScreenZ_Precision_FixedFunction", true); };
  tests_["ScreenZ_Precision_Program"] = [this]() { Test("ScreenZ_Precision_Program", false); };
}

void ScreenZPrecisionTests::Initialize() { TestSuite::Initialize(); }

void ScreenZPrecisionTests::Test(const std::string& name, bool fixed_function) {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(false);

  if (fixed_function) {
    host_.SetVertexShaderProgram(nullptr);
    host_.SetDefaultViewportAndFixedFunctionMatrices();
    // Keep the default projection but make the z row an identity so that screen z equals vertex z.
    matrix4_t projection;
    MatrixCopyMatrix(projection, host_.GetFixedFunctionProjectionMatrix());
    projection[2][2] = 1.f;
    host_.SetFixedFunctionProjectionMatrix(projection);
  } else {
    host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  }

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
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, false);
  Pushbuffer::End();
  host_.SetDepthClip(0.0f, kTwo24 * 4.f);

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  for (uint32_t row = 0; row < kNumRows; ++row) {
    for (uint32_t cell = 0; cell < kCellsPerRow; ++cell) {
      const float z = kRows[row].first + kRows[row].step * static_cast<float>(cell);
      const float left = CellLeft(cell);
      const float top = CellTop(row);
      const float right = left + kCellWidth;
      const float bottom = top + kCellHeight;

      host_.SetDiffuse(0.4f + 0.07f * static_cast<float>(cell), 0.3f + 0.15f * static_cast<float>(row), 0.8f, 1.f);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      if (fixed_function) {
        vector_t world;
        const float xy[4][2] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
        for (auto& corner : xy) {
          vector_t screen{corner[0], corner[1], z, 1.f};
          host_.UnprojectPoint(world, screen, z);
          // Pass the exact value rather than whatever the inverse matrix produced.
          world[2] = z;
          host_.SetVertex(world);
        }
      } else {
        host_.SetVertex(left, top, z, 1.f);
        host_.SetVertex(right, top, z, 1.f);
        host_.SetVertex(right, bottom, z, 1.f);
        host_.SetVertex(left, bottom, z, 1.f);
      }
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  {
    const uint32_t depth_pitch = pb_depth_stencil_pitch();
    const uint32_t depth_size = depth_pitch * host_.GetFramebufferHeight();
    auto depth_buf = static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
    ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
    ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");

    for (uint32_t row = 0; row < kNumRows; ++row) {
      pb_printat(LabelTextRow(row), 1, "%s", kRows[row].label);
      const auto y = static_cast<uint32_t>(CellTop(row) + kCellHeight * 0.5f);
      for (uint32_t cell = 0; cell < kCellsPerRow; ++cell) {
        const auto x = static_cast<uint32_t>(CellLeft(cell) + kCellWidth * 0.5f);
        const uint32_t value = *reinterpret_cast<const uint32_t*>(depth_buf + y * depth_pitch + x * 4);
        pb_printat(LabelTextRow(row) + 1, 1 + 7 * cell, "%06X", value >> 8);
      }
    }
    MmFreeContiguousMemory(depth_buf);
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                   NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                   NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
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
