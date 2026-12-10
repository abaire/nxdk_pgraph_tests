#include "constant_diffuse_specular_tests.h"

#include <light.h>
#include <pbkit/pbkit.h>

#include <memory>
#include <utility>

#include "shaders/vertex_shader_program.h"
#include "test_host.h"

// clang-format off
static constexpr uint32_t kConstantShader[] = {
#include "constant_diffuse_specular.vshinc"
};
// clang-format on

namespace {

constexpr float kConstantDiffuse[] = {0.1f, 0.2f, 0.3f, 0.4f};
constexpr float kConstantSpecular[] = {0.5f, 0.6f, 0.7f, 0.8f};
// Values of the vertex attributes, which the program ignores. They differ from the constants.
constexpr float kAttributeDiffuse[] = {0.9f, 0.1f, 0.9f, 0.9f};
constexpr float kAttributeSpecular[] = {0.1f, 0.9f, 0.1f, 0.2f};

struct LightControl {
  const char* label;
  uint32_t value;
};

constexpr LightControl kLightControls[] = {
    {"SEP+AFM", NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR | NV097_SET_LIGHT_CONTROL_V_ALPHA_FROM_MATERIAL_SPECULAR},
    {"SEP", NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR},
    {"AFM", NV097_SET_LIGHT_CONTROL_V_ALPHA_FROM_MATERIAL_SPECULAR},
    {"none", 0},
};

// Each cell has four stripes: oDiffuse RGB, oDiffuse alpha (gray), oSpecular RGB, oSpecular alpha (gray).
constexpr uint32_t kNumStripes = 4;
constexpr float kStripeWidth = 32.f;
constexpr float kStripeGap = 2.f;
constexpr float kStripeHeight = 100.f;

// Cells are laid out in a 4x2 grid aligned to the pbkit text grid (column c is at X = 20 + 10c, row r at Y = 25 + 25r).
constexpr uint32_t kCellTextColumns = 15;
constexpr uint32_t kCellFirstTextColumn = 1;
constexpr uint32_t kCellLabelTextRows[] = {3, 9};
constexpr float kCellQuadsTop[] = {125.f, 280.f};

constexpr XboxMath::vector_t kLightDirection{1.f, 0.f, 1.f, 1.f};
constexpr XboxMath::vector_t kLightAmbient{0.f, 0.f, 0.05f, 0.f};
constexpr XboxMath::vector_t kLightDiffuse{0.25f, 0.f, 0.f, 0.f};
constexpr XboxMath::vector_t kLightSpecular{0.f, 0.2f, 0.4f, 0.f};

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc Constant_OD0_OD1_LightingOff
 *   A vertex program writes the constant (0.1, 0.2, 0.3, 0.4) to oDiffuse and (0.5, 0.6, 0.7, 0.8) to oSpecular and
 *   passes the position through; the vertex diffuse and specular attributes are set to different values that the
 *   program ignores. NV097_SET_LIGHTING_ENABLE is false. Eight cells (4x2) are drawn: the top row has
 *   NV097_SET_SPECULAR_ENABLE = false and the bottom row true; the columns have NV097_SET_LIGHT_CONTROL =
 *   SEPARATE_SPECULAR + ALPHA_FROM_MATERIAL_SPECULAR, SEPARATE_SPECULAR, ALPHA_FROM_MATERIAL_SPECULAR and 0. Each cell
 * has four stripes read from left to right: the diffuse RGB, the diffuse alpha as a gray level, the specular RGB and
 * the specular alpha as a gray level, each routed to the output through the first combiner stage. A stripe equal to the
 *   program's constant shows the value passed through; any other color shows a replacement made by hardware.
 *
 * @tc Constant_OD0_OD1_LightingOn
 *   As Constant_OD0_OD1_LightingOff with NV097_SET_LIGHTING_ENABLE true and a directional light (direction (1, 0, 1),
 *   ambient (0, 0, 0.05), diffuse (0.25, 0, 0), specular (0, 0.2, 0.4)) enabled, and with vertex normals supplied.
 *
 * Each page clears the framebuffer, sets the program constants, lighting state, light control, specular enable and
 * combiners itself, and every cell sets its own light control and specular enable before it is drawn.
 */
ConstantDiffuseSpecularTests::ConstantDiffuseSpecularTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Constant diffuse specular", config) {
  tests_["Constant_OD0_OD1_LightingOff"] = [this]() { Test("Constant_OD0_OD1_LightingOff", false); };
  tests_["Constant_OD0_OD1_LightingOn"] = [this]() { Test("Constant_OD0_OD1_LightingOn", true); };
}

void ConstantDiffuseSpecularTests::Initialize() { TestSuite::Initialize(); }

void ConstantDiffuseSpecularTests::TearDownTest() {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_ALPHA_FROM_MATERIAL_SPECULAR |
                                                NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR);
  Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_OFF);
  Pushbuffer::End();
  host_.SetBlend();
  TestSuite::TearDownTest();
}

void ConstantDiffuseSpecularTests::Test(const std::string& name, bool lighting_enabled) {
  auto program = std::make_shared<VertexShaderProgram>(kConstantShader, sizeof(kConstantShader));
  program->SetUniformF(0, kConstantDiffuse[0], kConstantDiffuse[1], kConstantDiffuse[2], kConstantDiffuse[3]);
  program->SetUniformF(1, kConstantSpecular[0], kConstantSpecular[1], kConstantSpecular[2], kConstantSpecular[3]);
  host_.SetVertexShaderProgram(program);
  host_.PrepareDraw(0xFF202020);

  host_.SetBlend(false);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  uint32_t light_mask = NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_OFF;
  if (lighting_enabled) {
    auto light = DirectionalLight(0, kLightDirection);
    light.SetAmbient(kLightAmbient);
    light.SetDiffuse(kLightDiffuse);
    light.SetSpecular(kLightSpecular);
    const XboxMath::vector_t look_dir{0.f, 0.f, 1.f, 1.f};
    light.Commit(host_, look_dir);
    light_mask = light.light_enable_mask();
  }
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, lighting_enabled);
  Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, light_mask);
  Pushbuffer::End();

  // Routes `source` (diffuse or specular), as RGB or as its alpha replicated, to the output through combiner stage 0.
  auto route = [this](TestHost::CombinerSource source, bool alpha) {
    host_.SetCombinerControl(1);
    host_.SetInputColorCombiner(0, source, alpha, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO, false,
                                TestHost::MAP_UNSIGNED_INVERT);
    host_.SetInputAlphaCombiner(0, source, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO, false,
                                TestHost::MAP_UNSIGNED_INVERT);
    host_.SetOutputColorCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
    host_.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
    host_.SetFinalCombiner0Just(TestHost::SRC_R0);
    host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  };

  auto draw_stripe = [this](float left, float top) {
    const float right = left + kStripeWidth;
    const float bottom = top + kStripeHeight;
    host_.SetDiffuse(kAttributeDiffuse[0], kAttributeDiffuse[1], kAttributeDiffuse[2], kAttributeDiffuse[3]);
    host_.SetSpecular(kAttributeSpecular[0], kAttributeSpecular[1], kAttributeSpecular[2], kAttributeSpecular[3]);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetNormal(0.f, 0.f, -1.f);
    host_.SetVertex(left, top, 0.f, 1.f);
    host_.SetNormal(0.f, 0.f, -1.f);
    host_.SetVertex(right, top, 0.f, 1.f);
    host_.SetNormal(0.f, 0.f, -1.f);
    host_.SetVertex(right, bottom, 0.f, 1.f);
    host_.SetNormal(0.f, 0.f, -1.f);
    host_.SetVertex(left, bottom, 0.f, 1.f);
    host_.End();
  };

  for (uint32_t specular_enable = 0; specular_enable < 2; ++specular_enable) {
    for (uint32_t i = 0; i < 4; ++i) {
      const uint32_t text_col = kCellFirstTextColumn + i * kCellTextColumns;
      const float cell_left = static_cast<float>(20 + 10 * text_col);
      const float top = kCellQuadsTop[specular_enable];

      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, specular_enable);
      Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, kLightControls[i].value);
      Pushbuffer::End();

      for (uint32_t stripe = 0; stripe < kNumStripes; ++stripe) {
        const bool specular = stripe >= 2;
        const bool alpha = (stripe & 1) != 0;
        route(specular ? TestHost::SRC_SPECULAR : TestHost::SRC_DIFFUSE, alpha);
        draw_stripe(cell_left + static_cast<float>(stripe) * (kStripeWidth + kStripeGap), top);
      }

      pb_printat(kCellLabelTextRows[specular_enable], text_col, "SE%u %s", specular_enable, kLightControls[i].label);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Stripes: D0 rgb, D0 a, D1 rgb, D1 a. D0 = .1 .2 .3 .4  D1 = .5 .6 .7 .8");
  pb_draw_text_screen();

  FinishDraw(name);
}
