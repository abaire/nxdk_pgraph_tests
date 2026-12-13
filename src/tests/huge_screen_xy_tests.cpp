#include "huge_screen_xy_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <memory>
#include <utility>

#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "xbox_math_matrix.h"

namespace {

float BitsToFloat(uint32_t bits) {
  float ret;
  memcpy(&ret, &bits, sizeof(ret));
  return ret;
}

struct Cell {
  const char* label;
  uint32_t x_bits;
  uint32_t y_bits;
};

// The far vertex of each cell is (x, y). The first four cells use y = x / 2 (FLT_MAX / 2 for FLT_MAX), so an exact
// triangle edge from a near vertex to the far vertex has a slope of 0.5. The remaining cells pair an infinite
// coordinate (0x7F800000) with 2^127 or 2^125 to separate per-axis saturation from a fixed saturated direction.
constexpr Cell kCells[] = {
    {"2^100, 2^99", 0x71800000, 0x71000000},  {"2^126, 2^125", 0x7E800000, 0x7E000000},
    {"2^127, 2^126", 0x7F000000, 0x7E800000}, {"FLT_MAX, MAX/2", 0x7F7FFFFF, 0x7EFFFFFF},
    {"inf, 2^127", 0x7F800000, 0x7F000000},   {"2^127, inf", 0x7F000000, 0x7F800000},
    {"inf, 2^125", 0x7F800000, 0x7E000000},   {"2^125, inf", 0x7E000000, 0x7F800000},
};

// Cells are laid out in a 4x2 grid aligned to the pbkit text grid (column c is at X = 20 + 10c, row r at Y = 25 + 25r).
constexpr uint32_t kCellsPerRow = 4;
constexpr uint32_t kCellTextColumns = 15;
constexpr uint32_t kCellFirstTextColumn = 1;
constexpr uint32_t kCellLabelTextRows[] = {2, 9};
constexpr uint32_t kCellTops[] = {100, 280};
constexpr uint32_t kCellWidth = 140;
constexpr uint32_t kCellHeight = 130;
// The near edge of the triangle is a vertical segment inset from the left of the cell.
constexpr float kNearInset = 8.f;
constexpr float kNearTopInset = 10.f;
constexpr float kNearHeight = 40.f;

constexpr float kViewportOffsetX = 320.f;
constexpr float kViewportOffsetY = 240.f;

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc HugeXY_FixedFunction
 *   Fixed function pipeline with identity model view and projection matrices, viewport offset (320, 240), vertex w = 1
 *   and no texture. Eight cells (4x2 grid, each confined by the window clip) each draw a gray reference triangle with
 *   its far vertex at (2^20, 2^19), then a cyan triangle sharing the same short vertical near edge at the left of the
 *   cell with its far vertex at the labeled screen (x, y). Each triangle appears as a 40 pixel tall band leaving the
 *   near edge. Finite coordinates up to 2^127 are used as is, and FLT_MAX and +inf saturate per axis to about 2^127:
 *   - (2^100, 2^99), (2^126, 2^125) and (2^127, 2^126): the cyan band descends with a slope of 0.5 and completely
 *     covers the gray reference.
 *   - (FLT_MAX, FLT_MAX / 2), (+inf, 2^127) and (2^127, +inf): the cyan band descends at 45 degrees (slope 1), below
 *     the gray band, which remains visible above it.
 *   - (+inf, 2^125): the cyan band descends with a slope of 0.25, above the gray band, which remains visible below it.
 *   - (2^125, +inf): the cyan band descends steeply with a slope of 4 and leaves the bottom of the cell within about
 *     30 pixels of the near edge; the gray band remains visible to its right.
 *
 * @tc HugeXY_Program
 *   As HugeXY_FixedFunction using the passthrough vertex program, which outputs the vertex position unchanged as screen
 *   space coordinates. The output matches HugeXY_FixedFunction exactly.
 *
 * Each page starts from a cleared framebuffer; every cell sets its window clip and draws its own geometry.
 */
HugeScreenXYTests::HugeScreenXYTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Huge screen xy", config) {
  tests_["HugeXY_FixedFunction"] = [this]() { Test("HugeXY_FixedFunction", true); };
  tests_["HugeXY_Program"] = [this]() { Test("HugeXY_Program", false); };
}

void HugeScreenXYTests::TearDownTest() {
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  TestSuite::TearDownTest();
}

void HugeScreenXYTests::Test(const std::string& name, bool fixed_function) {
  float offset_x = 0.f;
  float offset_y = 0.f;
  if (fixed_function) {
    host_.SetVertexShaderProgram(nullptr);
    host_.SetViewportOffset(kViewportOffsetX, kViewportOffsetY, 0, 0);
    host_.SetViewportScale(0, 0, 0, 0);
    matrix4_t matrix;
    MatrixSetIdentity(matrix);
    host_.SetFixedFunctionModelViewMatrix(matrix);
    host_.SetFixedFunctionProjectionMatrix(matrix);
    offset_x = kViewportOffsetX;
    offset_y = kViewportOffsetY;
  } else {
    host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  }
  host_.PrepareDraw(0xFF251135);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100001);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
    Pushbuffer::End();
  }
  host_.SetBlend(false);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  auto draw_triangle = [this, offset_x, offset_y](float near_x, float near_top, float near_bottom, float far_x,
                                                  float far_y, float r, float g, float b) {
    host_.SetDiffuse(r, g, b, 1.f);
    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    host_.SetVertex(near_x - offset_x, near_top - offset_y, 0.f, 1.f);
    host_.SetVertex(near_x - offset_x, near_bottom - offset_y, 0.f, 1.f);
    host_.SetVertex(far_x, far_y, 0.f, 1.f);
    host_.End();
  };

  for (uint32_t i = 0; i < sizeof(kCells) / sizeof(kCells[0]); ++i) {
    const uint32_t cell_col = i % kCellsPerRow;
    const uint32_t cell_row = i / kCellsPerRow;
    const uint32_t text_col = kCellFirstTextColumn + cell_col * kCellTextColumns;
    const uint32_t cell_left = 20 + 10 * text_col;
    const uint32_t cell_top = kCellTops[cell_row];

    host_.SetWindowClip(cell_left + kCellWidth, cell_top + kCellHeight, cell_left, cell_top);

    const float near_x = static_cast<float>(cell_left) + kNearInset;
    const float near_top = static_cast<float>(cell_top) + kNearTopInset;
    const float near_bottom = near_top + kNearHeight;

    // Reference band with a known finite far vertex, then the cell's own far vertex.
    draw_triangle(near_x, near_top, near_bottom, 1048576.f, 524288.f, 0.35f, 0.35f, 0.35f);
    draw_triangle(near_x, near_top, near_bottom, BitsToFloat(kCells[i].x_bits), BitsToFloat(kCells[i].y_bits), 0.f, 1.f,
                  1.f);

    pb_printat(kCellLabelTextRows[cell_row], text_col, "%s", kCells[i].label);
  }

  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Gray: far vertex (2^20, 2^19). Cyan: cell (x, y)");
  pb_draw_text_screen();

  FinishDraw(name);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                   NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                   NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
  Pushbuffer::End();
  host_.SetupControl0();
  host_.SetBlend();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetDefaultViewportAndFixedFunctionMatrices();
}
