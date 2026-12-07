#include "combiner_r0_alpha_tests.h"

#include <pbkit/pbkit.h>

#include <memory>
#include <utility>

#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"

namespace {

// RGB portion: the selected product has blue = 0.5, which "blue to alpha" copies to alpha.
constexpr float kBlueConstant[] = {0.f, 0.f, 0.5f, 0.f};
// Alpha portion: the selected output is 0.25.
constexpr float kAlphaConstant[] = {0.f, 0.f, 0.f, 0.25f};

enum class Product { AB, CD, SUM, NONE };

struct Case {
  const char* label;
  // The RGB product that carries the blue-to-alpha flag (NONE disables the flag and the RGB write).
  Product blue_product;
  // The alpha product that writes r0.a (NONE discards the alpha portion).
  Product alpha_product;
};

constexpr Case kCases[] = {
    {"RGB AB / A AB", Product::AB, Product::AB},    {"RGB AB / A CD", Product::AB, Product::CD},
    {"RGB AB / A SUM", Product::AB, Product::SUM},  {"RGB CD / A AB", Product::CD, Product::AB},
    {"RGB CD / A CD", Product::CD, Product::CD},    {"RGB CD / A SUM", Product::CD, Product::SUM},
    {"RGB AB / A off", Product::AB, Product::NONE}, {"RGB off / A AB", Product::NONE, Product::AB},
};

// Cells are laid out in a 4x2 grid aligned to the pbkit text grid (column c is at X = 20 + 10c, row r at Y = 25 + 25r).
constexpr uint32_t kCellsPerRow = 4;
constexpr uint32_t kCellTextColumns = 15;
constexpr uint32_t kCellFirstTextColumn = 1;
constexpr uint32_t kCellLabelTextRows[] = {3, 9};
constexpr float kCellQuadsTop[] = {125.f, 275.f};
constexpr float kCellQuadWidth = 120.f;
constexpr float kCellQuadHeight = 100.f;

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc R0_Alpha_Double_Write
 *   Draws 8 cells with a single combiner stage and shows r0.a as a gray level (the final combiner outputs r0.a in all
 *   channels). In the RGB portion, the selected product (AB or CD) is the constant (0, 0, 0.5) and its output goes to
 *   r0 with the matching "alpha from blue" flag set, which copies the blue channel (0.5) to alpha. In the alpha
 *   portion, the selected product (AB, CD or SUM) is the constant 0.25 and its output goes to r0 as well, so r0.a is
 *   written twice by one stage. The unselected alpha products are zero.
 *   The first 6 cells cover RGB AB / CD against alpha AB / CD / SUM. The last 2 are controls: the RGB portion with the
 *   alpha portion discarded (expected gray from 0.5 alone) and the alpha portion with the flag off (gray from 0.25
 *   alone). Gray 0x80 means the blue-to-alpha value survived, 0x40 means the alpha portion's value survived, and any
 *   other level means the two were combined or something else happened.
 *   Every cell sets the complete combiner state again before it is drawn.
 */
CombinerR0AlphaTests::CombinerR0AlphaTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Combiner r0 alpha", config) {
  tests_["R0_Alpha_Double_Write"] = [this]() { Test("R0_Alpha_Double_Write"); };
}

void CombinerR0AlphaTests::Initialize() {
  TestSuite::Initialize();
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
}

void CombinerR0AlphaTests::TearDownTest() {
  host_.SetCombinerControl();
  TestSuite::TearDownTest();
}

void CombinerR0AlphaTests::Test(const std::string& name) {
  host_.PrepareDraw(0xFF000000);

  using T = TestHost;
  auto pick = [](bool use, const T::CombinerInput& value) {
    return use ? value : static_cast<const T::CombinerInput&>(T::ZeroInput());
  };

  for (uint32_t i = 0; i < sizeof(kCases) / sizeof(kCases[0]); ++i) {
    const Case& c = kCases[i];
    const uint32_t cell_col = i % kCellsPerRow;
    const uint32_t cell_row = i / kCellsPerRow;
    const uint32_t text_col = kCellFirstTextColumn + cell_col * kCellTextColumns;
    const float left = static_cast<float>(20 + 10 * text_col);
    const float top = kCellQuadsTop[cell_row];

    host_.SetCombinerControl(1);
    host_.ClearInputColorCombiners();
    host_.ClearInputAlphaCombiners();
    host_.ClearOutputColorCombiners();
    host_.ClearOutputAlphaCombiners();

    // RGB portion. C0 is multiplied by 1 in whichever product is selected; the other product is zero.
    const bool blue_ab = c.blue_product == Product::AB;
    const bool blue_cd = c.blue_product == Product::CD;
    host_.SetInputColorCombiner(0, pick(blue_ab, T::ColorInput(T::SRC_C0)), pick(blue_ab, T::OneInput()),
                                pick(blue_cd, T::ColorInput(T::SRC_C0)), pick(blue_cd, T::OneInput()));
    host_.SetOutputColorCombiner(0, blue_ab ? T::DST_R0 : T::DST_DISCARD, blue_cd ? T::DST_R0 : T::DST_DISCARD,
                                 T::DST_DISCARD, false, false, T::SM_SUM, T::OP_IDENTITY, blue_ab, blue_cd);

    // Alpha portion.
    const bool a_ab = c.alpha_product == Product::AB || c.alpha_product == Product::SUM;
    const bool a_cd = c.alpha_product == Product::CD;
    host_.SetInputAlphaCombiner(0, pick(a_ab, T::AlphaInput(T::SRC_C1)), pick(a_ab, T::OneInput()),
                                pick(a_cd, T::AlphaInput(T::SRC_C1)), pick(a_cd, T::OneInput()));
    host_.SetOutputAlphaCombiner(0, c.alpha_product == Product::AB ? T::DST_R0 : T::DST_DISCARD,
                                 c.alpha_product == Product::CD ? T::DST_R0 : T::DST_DISCARD,
                                 c.alpha_product == Product::SUM ? T::DST_R0 : T::DST_DISCARD);

    host_.SetCombinerFactorC0(0, kBlueConstant[0], kBlueConstant[1], kBlueConstant[2], kBlueConstant[3]);
    host_.SetCombinerFactorC1(0, kAlphaConstant[0], kAlphaConstant[1], kAlphaConstant[2], kAlphaConstant[3]);

    host_.SetFinalCombiner0Just(T::SRC_R0, true);
    host_.SetFinalCombiner1Just(T::SRC_ZERO, true, true);

    host_.SetDiffuse(1.f, 1.f, 1.f, 1.f);
    host_.DrawScreenQuad(left, top, left + kCellQuadWidth, top + kCellQuadHeight, 0.f);

    pb_printat(kCellLabelTextRows[cell_row], text_col, "%s", c.label);
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Gray = r0.a: 0x80 blue-to-alpha, 0x40 alpha portion");
  pb_draw_text_screen();

  FinishDraw(name);
}
