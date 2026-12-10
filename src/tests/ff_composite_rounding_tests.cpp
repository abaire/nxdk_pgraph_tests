#include "ff_composite_rounding_tests.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <windows.h>
#pragma clang diagnostic pop

#include <xboxkrnl/xboxkrnl.h>

#include <cmath>
#include <cstring>
#include <utility>

#include "debug_output.h"
#include "test_host.h"
#include "third_party/gpu_m2m.h"
#include "xbox_math_matrix.h"

namespace {

using Case = FFCompositeRoundingTests::Case;

// c is the IEEE round-to-nearest-even value of a * b. The exact product is 0.25, 0.75, 0.25 and 0.75 ulp (and for
// Rugby, a value from a real projection) away from c.
constexpr Case kProductCases[] = {
    {"+0.25", 0x3F800800, 0x3F800400, 0x3F800C00}, {"+0.75", 0x3F800800, 0x3F800C00, 0x3F801401},
    {"-0.25", 0xBF800800, 0x3F800400, 0xBF800C00}, {"-0.75", 0xBF800800, 0x3F800C00, 0xBF801401},
    {"Rugby", 0xBF80309E, 0xC2200000, 0x42203CC6},
};

// c is the IEEE round-to-nearest-even value of a + b. The first five cases have sums 0.25, 0.75, 0.25, 0.75 and 0.5
// (a tie) ulp away from c; the last three probe the alignment of the smaller addend (Kept, Lost, Strad).
constexpr Case kSumCases[] = {
    {"+0.25", 0x3F800000, 0x33000000, 0x3F800000}, {"+0.75", 0x3F800000, 0x33C00000, 0x3F800001},
    {"-0.25", 0xBF800000, 0xB3000000, 0xBF800000}, {"-0.75", 0xBF800000, 0xB3C00000, 0xBF800001},
    {"Tie", 0x3F800001, 0x33800000, 0x3F800002},   {"Kept", 0x3F800000, 0xB1800000, 0x3F800000},
    {"Lost", 0x3F800000, 0xB1000000, 0x3F800000},  {"Strad", 0x3F800000, 0xB3840000, 0x3F7FFFFF},
};

constexpr int kScaleLog2 = 28;
constexpr float kDepthOffset = 8388608.f;  // 0x800000
constexpr float kPointCenterY = 110.f;
constexpr float kFirstPointX = 60.f;
constexpr float kPointPitch = 70.f;
constexpr uint32_t kPointSizeEighths = 24 * 8;
constexpr uint32_t kFirstResultRow = 6;
constexpr float kViewportOffsetX = 320.f;
constexpr float kViewportOffsetY = 240.f;

float AsFloat(uint32_t bits) {
  float ret;
  memcpy(&ret, &bits, sizeof(ret));
  return ret;
}

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc FF_Composite_Product
 *   Fixed function pipeline with an identity model view and a user projection (composite) matrix, viewport offset
 *   (320, 240), 24-bit fixed point zeta, depth test ALWAYS. One 24 pixel point is drawn per case. The vertex is
 *   (a, c, 1, 1), where c is the IEEE round-to-nearest-even value of a * b, and the screen z column of the composite
 *   matrix is (b * 2^28, -2^28, 0x800000, 0), so z = a * (b * 2^28) - c * 2^28 + 0x800000. x, y and w come from the
 *   constant bottom row of the matrix, placing the point and leaving w = 1. The cases are the OpRounding_DP4 operands
 *   (+0.25, +0.75, -0.25, -0.75 ulp and the Rugby 2005 projection operands). The printed value for each case is the
 *   zeta word at the center of the point minus 0x800000, in depth units (one ulp of c is 32 units, except Rugby with
 *   1024). A fully IEEE round-to-nearest evaluation of each product and the sum gives 0 for every case.
 *
 * @tc FF_Composite_Sum
 *   As FF_Composite_Product with the vertex (a, b, c, 1) and the z column (2^28, 2^28, -2^28, 0x800000), so
 *   z = (a + b - c) * 2^28 + 0x800000 computed as one four term dot product. The cases are the OpRounding_DP4SumAB
 *   operands (0.25, 0.75, 0.25, 0.75 ulp, and a tie) followed by the OpRounding_ADDWindow operands (Kept, Lost and
 *   Strad). The printed value is the zeta word minus 0x800000. A fully IEEE round-to-nearest evaluation gives 0 for
 *   every case with an inexact sum and the exact distance to c is the alternative.
 *
 * @tc FF_Composite_MatrixLayout
 *   Checks the matrix convention assumed by the two pages above. One point is drawn with the vertex (2, 3, 5, 8) and a
 *   composite matrix whose only z entries are m[0][2] = 1, m[1][2] = 16, m[2][2] = 256 and m[3][2] = 4096 (the position
 *   comes from m[3][0], m[3][1] and m[3][3] = 1/8 so that w stays 1). The zeta word at the point is printed. The
 *   convention in which the vertex is a row vector multiplied by the matrix (z = sum of vertex[i] * m[i][2]) gives
 *   2 + 48 + 1280 + 32768 = 34098; other combinations of the entries give different words, which are listed on the
 * page.
 *
 * @tc FF_Composite_PrimitiveDepth
 *   Checks that a point, a quad and a triangle drawn with the same vertex z get the same depth word on the fixed
 *   function path (identity matrices, viewport offset (320, 240), flat z). Three rows for z = 1000, 2^23 + 5 and
 *   2^24 - 1; each row draws a 24 pixel point, a quad and a triangle (a point's depth has been assumed above to equal
 *   its vertex z). The page prints the zeta word at the center of each shape. Point size is the register value 192 (24
 *   pixels, see PointSizeTests for the register units).
 *
 * Each page starts from a cleared color and depth buffer and sets the matrices, depth state and point size itself.
 */
FFCompositeRoundingTests::FFCompositeRoundingTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "FF composite rounding", config) {
  tests_["FF_Composite_Product"] = [this]() {
    Test("FF_Composite_Product", Mode::PRODUCT, kProductCases, sizeof(kProductCases) / sizeof(kProductCases[0]));
  };
  tests_["FF_Composite_Sum"] = [this]() {
    Test("FF_Composite_Sum", Mode::SUM, kSumCases, sizeof(kSumCases) / sizeof(kSumCases[0]));
  };
  tests_["FF_Composite_MatrixLayout"] = [this]() { TestMatrixLayout("FF_Composite_MatrixLayout"); };
  tests_["FF_Composite_PrimitiveDepth"] = [this]() { TestPrimitiveDepth("FF_Composite_PrimitiveDepth"); };
}

void FFCompositeRoundingTests::Initialize() { TestSuite::Initialize(); }

void FFCompositeRoundingTests::Test(const std::string& name, Mode mode, const Case* cases, uint32_t num_cases) {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(false);
  host_.SetVertexShaderProgram(nullptr);
  host_.SetViewportOffset(kViewportOffsetX, kViewportOffsetY, 0, 0);
  host_.SetViewportScale(0, 0, 0, 0);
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
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_SIZE, kPointSizeEighths);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.f);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, false);
  Pushbuffer::End();
  host_.SetDepthClip(0.0f, 16777215.f);

  host_.SetBlend(false);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  matrix4_t identity;
  MatrixSetIdentity(identity);
  host_.SetFixedFunctionModelViewMatrix(identity);

  const float scale = std::ldexp(1.f, kScaleLog2);

  for (uint32_t i = 0; i < num_cases; ++i) {
    const float a = AsFloat(cases[i].a);
    const float b = AsFloat(cases[i].b);
    const float c = AsFloat(cases[i].c);
    const float point_x = kFirstPointX + kPointPitch * static_cast<float>(i);

    // Row vector convention: out[j] = sum over i of in[i] * m[i][j]. The matrix is zero except for the screen z column
    // and for the bottom row, which supplies the point position and w = 1 for in[3] = 1.
    matrix4_t m;
    memset(m, 0, sizeof(m));
    m[3][0] = point_x - kViewportOffsetX;
    m[3][1] = kPointCenterY - kViewportOffsetY;
    m[3][3] = 1.f;
    vector_t input;
    if (mode == Mode::PRODUCT) {
      m[0][2] = b * scale;
      m[1][2] = -scale;
      m[2][2] = kDepthOffset;
      input[0] = a;
      input[1] = c;
      input[2] = 1.f;
      input[3] = 1.f;
    } else {
      m[0][2] = scale;
      m[1][2] = scale;
      m[2][2] = -scale;
      m[3][2] = kDepthOffset;
      input[0] = a;
      input[1] = b;
      input[2] = c;
      input[3] = 1.f;
    }
    host_.SetFixedFunctionProjectionMatrix(m);

    host_.SetDiffuse(0.4f + 0.07f * static_cast<float>(i), 0.8f, 0.5f, 1.f);
    host_.Begin(TestHost::PRIMITIVE_POINTS);
    host_.SetVertex(input[0], input[1], input[2], input[3]);
    host_.End();
  }

  host_.PBKitBusyWait();

  {
    const uint32_t depth_pitch = pb_depth_stencil_pitch();
    const uint32_t depth_size = depth_pitch * host_.GetFramebufferHeight();
    auto depth_buf = static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
    ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
    ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");

    pb_printat(1, 0, "z = (a*b - c)*2^28 + 0x800000 via the composite matrix");
    pb_printat(2, 0, "Case    depth - 0x800000 (IEEE round to nearest: 0)");
    for (uint32_t i = 0; i < num_cases; ++i) {
      const auto x = static_cast<uint32_t>(kFirstPointX + kPointPitch * static_cast<float>(i));
      const auto y = static_cast<uint32_t>(kPointCenterY);
      const uint32_t value = *reinterpret_cast<const uint32_t*>(depth_buf + y * depth_pitch + x * 4);
      if ((value >> 8) == 0xFFFFFF) {
        pb_printat(kFirstResultRow + i, 0, "%-7s not drawn", cases[i].label);
      } else {
        pb_printat(kFirstResultRow + i, 0, "%-7s %d", cases[i].label,
                   static_cast<int32_t>(value >> 8) - static_cast<int32_t>(kDepthOffset));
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
  Pushbuffer::Push(NV097_SET_POINT_SIZE, 8);
  Pushbuffer::End();

  pb_printat(0, 0, "%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name, true);

  host_.SetDepthBufferFloatMode(false);
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z16, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetupControl0();
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

void FFCompositeRoundingTests::BeginPage() {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(false);
  host_.SetVertexShaderProgram(nullptr);
  host_.SetViewportOffset(kViewportOffsetX, kViewportOffsetY, 0, 0);
  host_.SetViewportScale(0, 0, 0, 0);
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
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_SIZE, kPointSizeEighths);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.f);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, false);
  Pushbuffer::End();
  host_.SetDepthClip(0.0f, 16777215.f);

  host_.SetBlend(false);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
}

void FFCompositeRoundingTests::EndPage(const std::string& name) {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                   NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                   NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
  Pushbuffer::Push(NV097_SET_POINT_SIZE, 8);
  Pushbuffer::End();

  pb_printat(0, 0, "%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name, true);

  host_.SetDepthBufferFloatMode(false);
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z16, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetupControl0();
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

void FFCompositeRoundingTests::TestMatrixLayout(const std::string& name) {
  BeginPage();

  matrix4_t m;
  memset(m, 0, sizeof(m));
  m[0][2] = 1.f;
  m[1][2] = 16.f;
  m[2][2] = 256.f;
  m[3][2] = 4096.f;
  const float point_x = 200.f;
  const float point_y = 110.f;
  m[3][0] = (point_x - kViewportOffsetX) / 8.f;
  m[3][1] = (point_y - kViewportOffsetY) / 8.f;
  m[3][3] = 1.f / 8.f;
  matrix4_t identity;
  MatrixSetIdentity(identity);
  host_.SetFixedFunctionModelViewMatrix(identity);
  host_.SetFixedFunctionProjectionMatrix(m);

  host_.SetDiffuse(0.4f, 0.8f, 0.5f, 1.f);
  host_.Begin(TestHost::PRIMITIVE_POINTS);
  host_.SetVertex(2.f, 3.f, 5.f, 8.f);
  host_.End();

  host_.PBKitBusyWait();

  const uint32_t depth_pitch = pb_depth_stencil_pitch();
  const uint32_t depth_size = depth_pitch * host_.GetFramebufferHeight();
  auto depth_buf = static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
  ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
  ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");
  const uint32_t value = *reinterpret_cast<const uint32_t*>(depth_buf + static_cast<uint32_t>(point_y) * depth_pitch +
                                                            static_cast<uint32_t>(point_x) * 4);
  MmFreeContiguousMemory(depth_buf);

  pb_printat(1, 0, "vertex (2, 3, 5, 8); m[i][2] = 1, 16, 256, 4096");
  pb_printat(3, 0, "Zeta word: %u (0x%06X)", value >> 8, value >> 8);
  pb_printat(5, 0, "sum v[i] * m[i][2] = 34098");
  pb_printat(6, 0, "m[2][2] * v[2] only = 1280");
  pb_printat(7, 0, "0xFFFFFF = nothing drawn");

  EndPage(name);
}

void FFCompositeRoundingTests::TestPrimitiveDepth(const std::string& name) {
  static constexpr float kZs[3] = {1000.f, 8388613.f, 16777215.f};
  static constexpr float kRowY[3] = {100.f, 150.f, 200.f};
  static constexpr float kShapeX[3] = {120.f, 260.f, 400.f};
  static constexpr float kHalf = 12.f;

  BeginPage();
  matrix4_t identity;
  MatrixSetIdentity(identity);
  host_.SetFixedFunctionModelViewMatrix(identity);
  host_.SetFixedFunctionProjectionMatrix(identity);

  for (uint32_t row = 0; row < 3; ++row) {
    const float z = kZs[row];
    const float y = kRowY[row] - kViewportOffsetY;
    for (uint32_t shape = 0; shape < 3; ++shape) {
      const float x = kShapeX[shape] - kViewportOffsetX;
      host_.SetDiffuse(0.3f + 0.3f * static_cast<float>(shape), 0.8f - 0.2f * static_cast<float>(row), 0.5f, 1.f);
      if (shape == 0) {
        host_.Begin(TestHost::PRIMITIVE_POINTS);
        host_.SetVertex(x, y, z, 1.f);
      } else if (shape == 1) {
        host_.Begin(TestHost::PRIMITIVE_QUADS);
        host_.SetVertex(x - kHalf, y - kHalf, z, 1.f);
        host_.SetVertex(x + kHalf, y - kHalf, z, 1.f);
        host_.SetVertex(x + kHalf, y + kHalf, z, 1.f);
        host_.SetVertex(x - kHalf, y + kHalf, z, 1.f);
      } else {
        host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
        host_.SetVertex(x - kHalf, y + kHalf, z, 1.f);
        host_.SetVertex(x - kHalf, y - kHalf, z, 1.f);
        host_.SetVertex(x + kHalf, y + kHalf, z, 1.f);
      }
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  const uint32_t depth_pitch = pb_depth_stencil_pitch();
  const uint32_t depth_size = depth_pitch * host_.GetFramebufferHeight();
  auto depth_buf = static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
  ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
  ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");

  pb_printat(1, 0, "Shapes left to right: point (24 px), quad, triangle");
  for (uint32_t row = 0; row < 3; ++row) {
    pb_printat(8 + row, 0, "z %8.0f", kZs[row]);
    for (uint32_t shape = 0; shape < 3; ++shape) {
      // The triangle's lower left is covered; sample slightly inside it.
      const float sample_x = kShapeX[shape] + (shape == 2 ? -6.f : 0.f);
      const float sample_y = kRowY[row] + (shape == 2 ? 6.f : 0.f);
      const uint32_t value = *reinterpret_cast<const uint32_t*>(
          depth_buf + static_cast<uint32_t>(sample_y) * depth_pitch + static_cast<uint32_t>(sample_x) * 4);
      pb_printat(8 + row, 12 + 10 * shape, "%06X", value >> 8);
    }
  }
  MmFreeContiguousMemory(depth_buf);

  EndPage(name);
}
