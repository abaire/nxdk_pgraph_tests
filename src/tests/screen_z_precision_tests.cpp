#include "screen_z_precision_tests.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <windows.h>
#pragma clang diagnostic pop

#include <xboxkrnl/xboxkrnl.h>

#include <memory>
#include <utility>

#include "debug_output.h"
#include "pbkit_ext.h"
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

// ScreenZ_FloatZeta_Ramps: each row draws an 8 pixel and a 64 pixel wide quad whose screen z goes from the left word to
// the right word, both given as 24-bit float zeta words (e8m16) so the values are exact.
struct FloatRamp {
  const char* label;
  uint32_t left_word;
  uint32_t right_word;
};

constexpr uint32_t kNumFloatRamps = 7;
constexpr FloatRamp kFloatRamps[kNumFloatRamps] = {
    {"0 .. 2^-17", 0x000000, 0x6E0000},     {"2^-37 .. 0.5", 0x5A0000, 0x7E0000}, {"0.5 .. 2^-37", 0x7E0000, 0x5A0000},
    {"2^-17 .. 2^-16", 0x6E0000, 0x6F0000}, {"0.25 .. 0.75", 0x7D0000, 0x7E8000}, {"1 .. 2^16", 0x7F0000, 0x8F0000},
    {"0 .. 1", 0x000000, 0x7F0000},
};

constexpr uint32_t kFloatRampFirstTextRow = 1;
constexpr uint32_t kFloatRampHeight = 8;
constexpr uint32_t kFloatRampNarrowLeft = 400;
constexpr uint32_t kFloatRampNarrowWidth = 8;
constexpr uint32_t kFloatRampWideLeft = 424;
constexpr uint32_t kFloatRampWideWidth = 64;

// Text row of the label of ramp `row`; the words of the narrow quad are printed on the next text row.
constexpr uint32_t FloatRampTextRow(uint32_t row) { return kFloatRampFirstTextRow + 2 * row; }
constexpr uint32_t FloatRampTop(uint32_t row) { return 25 + 25 * FloatRampTextRow(row) + 8; }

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
 * @tc ScreenZ_FixedFunction_Assumptions
 *   Checks the assumptions of ScreenZ_Precision_FixedFunction on the fixed function path. Four rows of 8 flat quads at
 *   z = 2^23 + 0 .. 7 (all exactly representable), each row with its own setup:
 *   row 1: viewport z scale 0 and a composite z scale of 1 (the baseline);
 *   row 2: as row 1 with the viewport z scale set to 16777215 (the value ScreenZ_Precision_FixedFunction runs with),
 * which shows whether the fixed function path multiplies z by the viewport scale; row 3: as row 1 with the viewport z
 * offset set to 1000, which shows whether the fixed function path adds the viewport z offset; row 4: the composite z
 * scale is 256 and the vertex z is the listed z divided by 256, which shows whether the composite matrix z row is
 * applied to the vertex z as written. If the assumptions hold, all four rows read back the same words as row 1.
 *
 * @tc ScreenZ_FloatZeta_Ramps
 *   Draws 7 rows on a 24-bit float zeta surface (Z24S8 with NV097_SET_CONTROL0_Z_FORMAT_FLOAT, depth test ALWAYS,
 *   cleared to 0, clip range 0 .. 1e30) with the passthrough vertex program, so the screen z of each vertex is the
 *   value passed by the test. Each row has an 8x8 quad and a 64x8 quad whose left corners have the row's first z and
 *   whose right corners have its second z. The values are given as float zeta words (exponent in bits 23..16, 16 bit
 *   mantissa), so each is exact: 0 .. 2^-17, 2^-37 .. 0.5, 0.5 .. 2^-37, 2^-17 .. 2^-16 (one exponent step),
 *   0.25 .. 0.75 (same exponent), 1 .. 2^16 and 0 .. 1.
 *   After drawing, the CPU reads the zeta surface and paints every pixel of both quads with its stored 24-bit word as
 *   the color (red = bits 23..16, green = 15..8, blue = 7..0). The words at the center row of the 8x8 quad, x = 0 .. 7
 *   from its left edge, are printed as hex under each row label.
 *   If z is interpolated linearly in screen space and rounded to the 16 bit mantissa, the words grow with x across
 *   each quad and both triangles of a quad agree. Words that stay constant over groups of pixels, step at the quad's
 *   center, or differ between the two triangles show that the hardware interpolates float z at a lower precision or
 *   in another domain (Depth_buffer DepthFmt_z24_*_FZy shows z constant per 4 pixel half of 8 pixel quads whose left
 *   and right z differ by orders of magnitude).
 *
 * Each page starts from a cleared color and depth buffer and sets every state it depends on.
 */
ScreenZPrecisionTests::ScreenZPrecisionTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Screen z precision", config) {
  tests_["ScreenZ_Precision_FixedFunction"] = [this]() { Test("ScreenZ_Precision_FixedFunction", true); };
  tests_["ScreenZ_Precision_Program"] = [this]() { Test("ScreenZ_Precision_Program", false); };
  tests_["ScreenZ_FixedFunction_Assumptions"] = [this]() {
    TestFixedFunctionAssumptions("ScreenZ_FixedFunction_Assumptions");
  };
  tests_["ScreenZ_FloatZeta_Ramps"] = [this]() { TestFloatZetaRamps("ScreenZ_FloatZeta_Ramps"); };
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

void ScreenZPrecisionTests::TestFixedFunctionAssumptions(const std::string& name) {
  struct RowSetup {
    const char* label;
    float viewport_scale_z;
    float viewport_offset_z;
    float composite_scale_z;
  };
  static constexpr RowSetup kSetups[kNumRows] = {
      {"vp scale 0, composite 1", 0.f, 0.f, 1.f},
      {"vp scale 16777215, composite 1", 16777215.f, 0.f, 1.f},
      {"vp offset z 1000, composite 1", 0.f, 1000.f, 1.f},
      {"vp scale 0, composite 256, z/256", 0.f, 0.f, 256.f},
  };

  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(false);
  host_.SetVertexShaderProgram(nullptr);
  host_.SetDefaultViewportAndFixedFunctionMatrices();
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

  matrix4_t base_projection;
  MatrixCopyMatrix(base_projection, host_.GetFixedFunctionProjectionMatrix());

  for (uint32_t row = 0; row < kNumRows; ++row) {
    const RowSetup& setup = kSetups[row];
    host_.SetViewportScale(320.f, -240.f, setup.viewport_scale_z, 0.f);
    host_.SetViewportOffset(320.f, 240.f, setup.viewport_offset_z, 0.f);
    matrix4_t projection;
    MatrixCopyMatrix(projection, base_projection);
    projection[2][2] = setup.composite_scale_z;
    host_.SetFixedFunctionProjectionMatrix(projection);

    for (uint32_t cell = 0; cell < kCellsPerRow; ++cell) {
      const float z = kTwo23 + static_cast<float>(cell);
      const float world_z = z / setup.composite_scale_z;
      const float left = CellLeft(cell);
      const float top = CellTop(row);
      const float right = left + kCellWidth;
      const float bottom = top + kCellHeight;

      host_.SetDiffuse(0.4f + 0.07f * static_cast<float>(cell), 0.3f + 0.15f * static_cast<float>(row), 0.8f, 1.f);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      vector_t world;
      const float xy[4][2] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
      for (auto& corner : xy) {
        vector_t screen{corner[0], corner[1], z, 1.f};
        host_.UnprojectPoint(world, screen, world_z);
        world[2] = world_z;
        host_.SetVertex(world);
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
      pb_printat(LabelTextRow(row), 1, "%s", kSetups[row].label);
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

void ScreenZPrecisionTests::TestFloatZetaRamps(const std::string& name) {
  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.SetDepthBufferFloatMode(true);
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.PrepareDraw(0xFF222222, 0x00000000, 0x00);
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
  host_.SetDepthClip(0.0f, host_.GetMaxDepthBufferValue());

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  host_.SetDiffuse(0.5f, 0.5f, 0.5f, 1.f);

  for (uint32_t row = 0; row < kNumFloatRamps; ++row) {
    const float z_left = z24_to_float(kFloatRamps[row].left_word);
    const float z_right = z24_to_float(kFloatRamps[row].right_word);
    const auto top = static_cast<float>(FloatRampTop(row));
    const auto bottom = top + static_cast<float>(kFloatRampHeight);
    for (auto [x, width] :
         {std::pair{kFloatRampNarrowLeft, kFloatRampNarrowWidth}, std::pair{kFloatRampWideLeft, kFloatRampWideWidth}}) {
      const auto left = static_cast<float>(x);
      const auto right = static_cast<float>(x + width);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetVertex(left, top, z_left, 1.f);
      host_.SetVertex(right, top, z_right, 1.f);
      host_.SetVertex(right, bottom, z_right, 1.f);
      host_.SetVertex(left, bottom, z_left, 1.f);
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

    auto word_at = [depth_buf, depth_pitch](uint32_t x, uint32_t y) {
      return *reinterpret_cast<const uint32_t*>(depth_buf + y * depth_pitch + x * 4) >> 8;
    };

    // Paint both quads of every row with their stored words.
    const uint32_t framebuffer_pitch = host_.GetFramebufferWidth() * 4;
    auto framebuffer = reinterpret_cast<uint8_t*>(pb_back_buffer());
    for (uint32_t row = 0; row < kNumFloatRamps; ++row) {
      const uint32_t top = FloatRampTop(row);
      for (uint32_t y = top; y < top + kFloatRampHeight; ++y) {
        auto dst = reinterpret_cast<uint32_t*>(framebuffer + y * framebuffer_pitch);
        for (uint32_t x = kFloatRampNarrowLeft; x < kFloatRampWideLeft + kFloatRampWideWidth; ++x) {
          if (x >= kFloatRampNarrowLeft + kFloatRampNarrowWidth && x < kFloatRampWideLeft) {
            continue;
          }
          dst[x] = 0xFF000000 | word_at(x, y);
        }
      }

      pb_printat(FloatRampTextRow(row), 1, "%s", kFloatRamps[row].label);
      const uint32_t center_y = top + kFloatRampHeight / 2;
      for (uint32_t i = 0; i < kFloatRampNarrowWidth; ++i) {
        pb_printat(FloatRampTextRow(row) + 1, 1 + 7 * i, "%06X", word_at(kFloatRampNarrowLeft + i, center_y));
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
  pb_printat(0, 30, "word = RGB");
  pb_draw_text_screen();

  FinishDraw(name, true);

  host_.SetDepthBufferFloatMode(false);
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z16, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetupControl0();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}
