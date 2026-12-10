#include "blend_unknown_value_tests.h"

#include <pbkit/pbkit.h>

#include <memory>
#include <utility>

#include "pushbuffer.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"

namespace {

constexpr float kDestination[] = {0.25f, 0.5f, 0.125f, 0.5f};
constexpr float kSource[] = {0.75f, 0.25f, 0.5f, 0.75f};

// Values that are not defined blend factors.
constexpr uint32_t kUnknownFactors[] = {0x0002, 0x0309, 0x0400, 0x8000, 0x8005, 0x0310, 0x0100, 0xFFFF};
// Values that are not defined blend equations.
constexpr uint32_t kUnknownEquations[] = {0x0000, 0x0001, 0x8000, 0x8009, 0x800C, 0xF004, 0xF007, 0xFFFF};

struct Valid {
  const char* label;
  uint32_t value;
};

constexpr Valid kValidFactors[] = {
    {"0", NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO},
    {"1", NV097_SET_BLEND_FUNC_SFACTOR_V_ONE},
    {"srcRGB", NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_COLOR},
    {"dstRGB", NV097_SET_BLEND_FUNC_SFACTOR_V_DST_COLOR},
};

constexpr Valid kValidEquations[] = {
    {"ADD", NV097_SET_BLEND_EQUATION_V_FUNC_ADD},
    {"SUB", NV097_SET_BLEND_EQUATION_V_FUNC_SUBTRACT},
    {"REVSUB", NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT},
    {"MIN", NV097_SET_BLEND_EQUATION_V_MIN},
    {"MAX", NV097_SET_BLEND_EQUATION_V_MAX},
};

// Cells are laid out in a 4x2 grid aligned to the pbkit text grid (column c is at X = 20 + 10c, row r at Y = 25 + 25r).
constexpr uint32_t kCellsPerRow = 4;
constexpr uint32_t kCellTextColumns = 15;
constexpr uint32_t kCellFirstTextColumn = 1;
constexpr uint32_t kCellLabelTextRows[] = {2, 7};
constexpr uint32_t kCellQuadsTop[] = {100, 225};
constexpr float kCellQuadWidth = 110.f;
constexpr float kCellQuadHeight = 80.f;

constexpr uint32_t kReferenceLabelTextRow = 12;
constexpr float kReferenceQuadsTop = 350.f;
constexpr float kReferenceQuadWidth = 80.f;
constexpr float kReferenceQuadHeight = 50.f;
constexpr float kReferenceQuadPitch = 100.f;
constexpr float kReferenceQuadsLeft = 30.f;

void Rect(const TestHost& host, float left, float top, float width, float height, const float* color) {
  const float right = left + width;
  const float bottom = top + height;
  host.Begin(TestHost::PRIMITIVE_QUADS);
  host.SetDiffuse(color[0], color[1], color[2], color[3]);
  host.SetVertex(left, top, 0.1f, 1.0f);
  host.SetVertex(right, top, 0.1f, 1.0f);
  host.SetVertex(right, bottom, 0.1f, 1.0f);
  host.SetVertex(left, bottom, 0.1f, 1.0f);
  host.End();
}

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc Blend_Unknown_SFactor
 *   Every cell fills a rectangle with a known destination color, sets blend equation ADD, source factor SRC_COLOR and
 *   destination factor ONE, writes an undefined value to NV097_SET_BLEND_FUNC_SFACTOR, and draws a source quad over
 *   the rectangle. The 8 cells use the undefined values 0x0002, 0x0309, 0x0400, 0x8000, 0x8005, 0x0310, 0x0100 and
 *   0xFFFF. The strip at the bottom repeats the same quad with the defined source factors ZERO, ONE, SRC_COLOR and
 *   DST_COLOR, written the same way. Comparing a cell to the strip shows which defined factor the hardware used (the
 *   previous SRC_COLOR if the write was discarded, or the factor selected by an undefined value).
 *
 * @tc Blend_Unknown_DFactor
 *   Same as Blend_Unknown_SFactor, but the known state is source factor ONE and destination factor SRC_COLOR, and the
 *   undefined values are written to NV097_SET_BLEND_FUNC_DFACTOR. The strip shows the defined destination factors.
 *
 * @tc Blend_Unknown_Equation
 *   Every cell fills a rectangle with a known destination color, sets blend equation SUBTRACT with source and
 *   destination factors ONE, writes an undefined value to NV097_SET_BLEND_EQUATION, and draws a source quad over the
 *   rectangle. The 8 cells use the undefined values 0x0000, 0x0001, 0x8000, 0x8009, 0x800C, 0xF004, 0xF007 and 0xFFFF.
 *   The strip at the bottom repeats the same quad with the defined equations ADD, SUBTRACT, REVERSE_SUBTRACT, MIN and
 *   MAX. The source and destination colors are chosen so that all five give different results in every channel
 *   that is not clamped.
 *
 * Every cell sets all of the blend state it depends on (enable, equation, both factors) before the value under test,
 * so no cell depends on an earlier cell.
 */
BlendUnknownValueTests::BlendUnknownValueTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Blend unknown values", config) {
  tests_["Blend_Unknown_SFactor"] = [this]() { Test("Blend_Unknown_SFactor", Target::SFACTOR); };
  tests_["Blend_Unknown_DFactor"] = [this]() { Test("Blend_Unknown_DFactor", Target::DFACTOR); };
  tests_["Blend_Unknown_Equation"] = [this]() { Test("Blend_Unknown_Equation", Target::EQUATION); };
}

void BlendUnknownValueTests::Initialize() {
  TestSuite::Initialize();
  host_.SetCombinerControl(1);
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void BlendUnknownValueTests::TearDownTest() {
  host_.SetBlend();
  TestSuite::TearDownTest();
}

void BlendUnknownValueTests::Test(const std::string& name, Target target) {
  host_.PrepareDraw(0xFF202020);

  // Sets the complete blend state, then writes `value` to the register under test.
  auto draw_cell = [this, target](float left, float top, float width, float height, uint32_t value) {
    host_.SetBlend(false);
    Rect(host_, left, top, width, height, kDestination);

    uint32_t equation = NV097_SET_BLEND_EQUATION_V_FUNC_ADD;
    uint32_t sfactor = NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_COLOR;
    uint32_t dfactor = NV097_SET_BLEND_FUNC_DFACTOR_V_ONE;
    switch (target) {
      case Target::SFACTOR:
        break;
      case Target::DFACTOR:
        sfactor = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE;
        dfactor = NV097_SET_BLEND_FUNC_DFACTOR_V_SRC_COLOR;
        break;
      case Target::EQUATION:
        equation = NV097_SET_BLEND_EQUATION_V_FUNC_SUBTRACT;
        sfactor = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE;
        dfactor = NV097_SET_BLEND_FUNC_DFACTOR_V_ONE;
        break;
    }
    host_.SetBlend(true, equation, sfactor, dfactor);

    Pushbuffer::Begin();
    switch (target) {
      case Target::SFACTOR:
        Pushbuffer::Push(NV097_SET_BLEND_FUNC_SFACTOR, value);
        break;
      case Target::DFACTOR:
        Pushbuffer::Push(NV097_SET_BLEND_FUNC_DFACTOR, value);
        break;
      case Target::EQUATION:
        Pushbuffer::Push(NV097_SET_BLEND_EQUATION, value);
        break;
    }
    Pushbuffer::End();

    Rect(host_, left, top, width, height, kSource);
    host_.SetBlend(false);
  };

  const bool is_equation = target == Target::EQUATION;
  const uint32_t* unknowns = is_equation ? kUnknownEquations : kUnknownFactors;

  for (uint32_t i = 0; i < 8; ++i) {
    const uint32_t cell_col = i % kCellsPerRow;
    const uint32_t cell_row = i / kCellsPerRow;
    const uint32_t text_col = kCellFirstTextColumn + cell_col * kCellTextColumns;
    const float left = static_cast<float>(20 + 10 * text_col);
    draw_cell(left, static_cast<float>(kCellQuadsTop[cell_row]), kCellQuadWidth, kCellQuadHeight, unknowns[i]);
    pb_printat(kCellLabelTextRows[cell_row], text_col, "0x%04X", unknowns[i]);
  }

  pb_printat(kReferenceLabelTextRow, 1, "Defined values:");
  const Valid* valid = is_equation ? kValidEquations : kValidFactors;
  const uint32_t num_valid = is_equation ? sizeof(kValidEquations) / sizeof(kValidEquations[0])
                                         : sizeof(kValidFactors) / sizeof(kValidFactors[0]);
  for (uint32_t i = 0; i < num_valid; ++i) {
    const float left = kReferenceQuadsLeft + static_cast<float>(i) * kReferenceQuadPitch;
    draw_cell(left, kReferenceQuadsTop, kReferenceQuadWidth, kReferenceQuadHeight, valid[i].value);
    pb_printat(kReferenceLabelTextRow + 1, static_cast<uint32_t>((left - 20.f) / 10.f), "%s", valid[i].label);
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}
