#include "lighting_accumulation_tests.h"

#include <light.h>
#include <pbkit/pbkit.h>

#include "debug_output.h"
#include "models/flat_mesh_grid_model.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_generator.h"
#include "vertex_buffer.h"
#include "xbox_math_matrix.h"

static constexpr uint32_t kCheckerboardA = 0xFF202020;
static constexpr uint32_t kCheckerboardB = 0xFF909090;

static constexpr vector_t kSceneAmbientColor{0.f, 0.f, 0.f, 0.f};

static constexpr vector_t kLightAmbientColor{0.f, 0.1f, 0.f, 0.f};
static constexpr vector_t kLightDiffuseColor{0.2f, 0.f, 0.f, 0.f};
static constexpr vector_t kLightSpecularColor{0.f, 0.f, 0.2f, 0.f};

// Pointing into the screen.
static constexpr vector_t kDirectionalLightDir{0.f, 0.f, 1.f, 1.f};

static constexpr vector_t kPositionalLightPosition{0.f, 0.f, -2.f, 1.f};
static constexpr float kLightRange = 3.f;
static constexpr float kAttenuationConstant = 1.f;
static constexpr float kAttenuationLinear = 0.f;
static constexpr float kAttenuationQuadratic = 0.f;

static constexpr float kFalloffPenumbraDegrees = 45.f;
static constexpr float kFalloffUmbraDegrees = 10.f;
static constexpr float kFalloffParam0 = 0.f;
static constexpr float kFalloffParam1 = -0.494592f;
static constexpr float kFalloffParam2 = 1.494592f;

static constexpr char kDirectionalName[] = "Directional";
static constexpr char kPointName[] = "Point";
static constexpr char kSpotName[] = "Spot";
static constexpr char kMixed[] = "All";
static constexpr char kColorPrecisionName[] = "ColorPrecision";
static constexpr char kColorThresholdName[] = "ColorPrecision-Threshold";

static std::string MakeTestName(const std::string& prefix, uint32_t num_lights) {
  char buf[32];
  snprintf(buf, sizeof(buf), "-%d", num_lights);
  return prefix + buf;
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc ColorPrecision-Base00
 *  Lighting is enabled with one directional light whose ambient, diffuse and specular colors are 0, so the lit diffuse
 *  color is the scene ambient color. The scene ambient color is set to k/1024 (k = 0..8, one column each) in all
 *  channels. Each column is a quad of constant color. Rows: "x1" shows the diffuse color as is; "x4" and "x16" show
 *  4 * (diffuse - base) and 16 * (diffuse - base) using combiner OP_SHIFT_LEFT_2 stages, with base (combiner C0) = 0.
 *  On hardware the x1 row is 0x00 for k = 0..2, 0x01 for k = 3..6 and 0x02 for k = 7..8. The x4 row is 0x00, 0x04 and
 *  0x08, and the x16 row is 0x00, 0x10 and 0x20, over the same columns. The lit color is rounded to the nearest 1/255
 *  and no finer steps appear in the scaled rows.
 *
 * @tc ColorPrecision-Base80
 *  As ColorPrecision-Base00, but the scene ambient color is 128/255 + k/1024 and base (C0) = 0x80, so the x4 and x16
 *  rows show the amount above 0x80.
 *  On hardware the x1 row is 0x80 for k = 0..2, 0x81 for k = 3..6 and 0x82 for k = 7..8. The x4 and x16 rows match
 *  ColorPrecision-Base00.
 *
 * @tc ColorPrecision-HalfStep
 *  As ColorPrecision-Base00, but the scene ambient color is c/255 with c = 0.4375, 0.5, 0.5625, 1.4375, 1.5, 1.5625,
 *  2.4375, 2.5 and 2.5625 (one column each): exactly half an 8-bit step past 0, 1 and 2, each with 1/16 of a step
 *  below and above.
 *  On hardware the x1 row is 0x00, 0x00, 0x01, 0x01, 0x01, 0x02, 0x02, 0x02 and 0x03 across the columns: each half
 *  step (as a float, up to 1e-7 of a step above the exact half) gives the lower value and 1/16 of a step above it gives
 *  the upper one; see ColorPrecision-Threshold. The x4 and x16 rows are the same steps times 4 and 16 (up to 0x0C and
 *  0x30), with no finer steps.
 *
 * @tc ColorPrecision-Threshold
 *  Shows the precision of color and lighting arithmetic. For each color source (rows) and x (columns), prints the bit
 *  pattern of the lowest 32-bit float t for which the resulting color byte is x + 1 rather than x. It is found by
 *  bisection, drawing a flat quad for each value tried and reading it back. "-" marks colors the row cannot reach.
 *  The sources are:
 *    off:         vertex diffuse color t, lighting disabled.
 *    VS:          vertex diffuse color t passed through by a vertex program.
 *    amb:         scene ambient color t. "+.25" and "+.2+.11" add one or two infinite lights of that diffuse color.
 *    N.L:         an infinite light with diffuse color 1 and normal (0, 0, t). "*.75" and "*1.3" change the diffuse
 *                 color. ".15+" and ".4+" add a scene ambient color.
 *    mat:         vertex diffuse color t used as the material diffuse color, with a light of diffuse color 1.
 *    2 lights:    scene ambient color 0.06 and two infinite lights of diffuse color 0.5 and 0.37, normal (0, 0, t).
 *    N.H:         specular output of a light with N.H = t and specular color 1. "*.8" changes the specular color.
 *  Expected output:
 *    x            2         125       126       127       191
 *    off        3C20A400  3EFBFC00  3EFE0000  3F000000  3F404400
 *    VS         3C20A400  3EFBFC00  3EFE0000  3F000000  3F404400
 *    amb        3C20A200  3EFBFA00  3EFDFE00  3F000000  3F404200
 *    N.L        3C20A200  3EFBFA00  3EFDFE00  3F000000  3F404200
 *    mat        3C20A200  3EFBFA00  3EFDFE00  3F000000  3F404200
 *    N.L*.75    3C562E00  3F280000  3F295600  3F2AAA00  3F802E00
 *    N.L*1.3    3BF72200  3EC1D200  3EC36200  3EC4EA00  3F13E600
 *    amb+.25    -         3E77F600  3E7C0000  3E800000  3F004200
 *    amb+.2+.11 -         3E3A8A00  3E3E9200  3E429200  3EE1D200
 *    .15+N.L*.6 -         3F11FE00  3F13AE00  3F155600  3F803A00
 *    .4+N.L*.35 -         3E86D200  3E8C9200  3E924A00  3F806200
 *    2 lights   -         3EFE5600  3F005200  3F017A00  3F4B5600
 *    N.H        3C20AA00  3EFC0200  3EFE0600  3F000600  3F404A00
 *    N.H*.8     3C48D600  3F1D8600  3F1ECA00  3F200A00  3F705E00
 *  These are the values that result from the following behavior:
 *   - With lighting disabled or a vertex program, the color is truncated to 13 bits of mantissa (not counting the
 *     implicit leading 1).
 *   - With lighting enabled, each input is rounded to 13 bits of mantissa, halves up. The carry only passes through
 *     the low 8 bits: a value whose low 8 of the 13 bits are all 1 is truncated instead (e.g., N.L*.75 at x = 125, and
 *     amb at x = 127, where values just below 0.5 stay below it).
 *   - Terms are added in order, starting with the scene ambient color. The result of each step is truncated to 13 bits
 *     of mantissa, but a product (e.g., N.L times the light's diffuse color) is added without being truncated first.
 *   - The specular rows behave as if N.H were additionally multiplied by 1 - 2^-13.
 *   - The result is converted to the nearest 8-bit value, halves up. An unscaled color of exactly 0.5 gives 0x80,
 *     except in the N.H row, where it gives 0x7F.
 */
LightingAccumulationTests::LightingAccumulationTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Lighting accumulation", config) {
  auto light_common_setup = [](std::shared_ptr<Light> light) {
    light->SetAmbient(kLightAmbientColor);
    light->SetDiffuse(kLightDiffuseColor);
    light->SetSpecular(kLightSpecularColor);
  };

  for (auto num_lights : {2, 4, 5}) {
    std::string name = MakeTestName(kDirectionalName, num_lights);
    tests_[name] = [this, light_common_setup, name, num_lights]() {
      std::vector<std::shared_ptr<Light>> lights;
      for (auto i = 0; i < num_lights; ++i) {
        auto light = std::make_shared<DirectionalLight>(i, kDirectionalLightDir);
        light_common_setup(light);
        lights.emplace_back(light);
      }

      Test(name, lights);
    };

    name = MakeTestName(kPointName, num_lights);
    tests_[name] = [this, light_common_setup, name, num_lights]() {
      std::vector<std::shared_ptr<Light>> lights;
      for (auto i = 0; i < num_lights; ++i) {
        auto light = std::make_shared<PointLight>(i, kPositionalLightPosition, kLightRange, kAttenuationConstant,
                                                  kAttenuationLinear, kAttenuationQuadratic);
        light_common_setup(light);
        lights.emplace_back(light);
      }
      Test(name, lights);
    };

    name = MakeTestName(kSpotName, num_lights);
    tests_[name] = [this, light_common_setup, name, num_lights]() {
      std::vector<std::shared_ptr<Light>> lights;
      for (auto i = 0; i < num_lights; ++i) {
        auto light = std::make_shared<Spotlight>(i, kPositionalLightPosition, kDirectionalLightDir, kLightRange,
                                                 kFalloffPenumbraDegrees, kFalloffUmbraDegrees, kAttenuationConstant,
                                                 kAttenuationLinear, kAttenuationQuadratic, kFalloffParam0,
                                                 kFalloffParam1, kFalloffParam2);
        light_common_setup(light);
        lights.emplace_back(light);
      }
      Test(name, lights);
    };
  }

  tests_[kMixed] = [this, light_common_setup] {
    std::vector<std::shared_ptr<Light>> lights;
    {
      auto light = std::make_shared<DirectionalLight>(0, kDirectionalLightDir);
      light_common_setup(light);
      lights.emplace_back(light);
    }
    {
      auto light = std::make_shared<PointLight>(1, kPositionalLightPosition, kLightRange, kAttenuationConstant,
                                                kAttenuationLinear, kAttenuationQuadratic);
      light_common_setup(light);
      lights.emplace_back(light);
    }
    {
      auto light = std::make_shared<Spotlight>(2, kPositionalLightPosition, kDirectionalLightDir, kLightRange,
                                               kFalloffPenumbraDegrees, kFalloffUmbraDegrees, kAttenuationConstant,
                                               kAttenuationLinear, kAttenuationQuadratic, kFalloffParam0,
                                               kFalloffParam1, kFalloffParam2);
      light_common_setup(light);
      lights.emplace_back(light);
    }
    Test(kMixed, lights);
  };

  // Steps of 1/1024, about a quarter of an 8-bit step.
  static const std::vector<ColorPrecisionColumn> kQuarterStepColumns = {
      {0.f / 1024.f, "0"}, {1.f / 1024.f, "1"}, {2.f / 1024.f, "2"}, {3.f / 1024.f, "3"}, {4.f / 1024.f, "4"},
      {5.f / 1024.f, "5"}, {6.f / 1024.f, "6"}, {7.f / 1024.f, "7"}, {8.f / 1024.f, "8"},
  };
  static constexpr char kQuarterStepDescription[] = "ambient = base + k/1024";

  // Exactly half of an 8-bit step past 0, 1 and 2, each with 1/16 of a step below and above.
  static const std::vector<ColorPrecisionColumn> kHalfStepColumns = {
      {0.4375f / 255.f, "0.44"}, {0.5f / 255.f, "0.5"}, {0.5625f / 255.f, "0.56"},
      {1.4375f / 255.f, "1.44"}, {1.5f / 255.f, "1.5"}, {1.5625f / 255.f, "1.56"},
      {2.4375f / 255.f, "2.44"}, {2.5f / 255.f, "2.5"}, {2.5625f / 255.f, "2.56"},
  };
  static constexpr char kHalfStepDescription[] = "ambient = base + c/255";

  tests_[std::string(kColorPrecisionName) + "-Base00"] = [this]() {
    TestColorPrecision(std::string(kColorPrecisionName) + "-Base00", 0x00, kQuarterStepColumns,
                       kQuarterStepDescription);
  };
  tests_[std::string(kColorPrecisionName) + "-Base80"] = [this]() {
    TestColorPrecision(std::string(kColorPrecisionName) + "-Base80", 0x80, kQuarterStepColumns,
                       kQuarterStepDescription);
  };
  tests_[std::string(kColorPrecisionName) + "-HalfStep"] = [this]() {
    TestColorPrecision(std::string(kColorPrecisionName) + "-HalfStep", 0x00, kHalfStepColumns, kHalfStepDescription);
  };
  tests_[kColorThresholdName] = [this]() { TestColorThreshold(); };
}

void LightingAccumulationTests::Deinitialize() { vertex_buffer_mesh_.reset(); }

void LightingAccumulationTests::CreateGeometry() {
  // SET_COLOR_MATERIAL below causes per-vertex diffuse color to be ignored entirely.
  vector_t diffuse{0.f, 0.f, 0.0f, 0.f};
  vector_t specular{1.f, 1.f, 1.f, 0.25f};

  auto model = FlatMeshGridModel(diffuse, specular);
  vertex_buffer_mesh_ = host_.AllocateVertexBuffer(model.GetVertexCount());
  model.PopulateVertexBuffer(vertex_buffer_mesh_);
}

static void SetDefaultCombiners(TestHost& host) {
  host.SetCombinerControl(1);
  host.SetInputColorCombiner(0, TestHost::SRC_DIFFUSE, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                             false, TestHost::MAP_UNSIGNED_INVERT, TestHost::SRC_SPECULAR, false,
                             TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO, false, TestHost::MAP_UNSIGNED_INVERT);

  host.SetInputAlphaCombiner(0, TestHost::SRC_DIFFUSE, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO, false,
                             TestHost::MAP_UNSIGNED_INVERT, TestHost::SRC_SPECULAR, true,
                             TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO, false, TestHost::MAP_UNSIGNED_INVERT);

  host.SetOutputColorCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
  host.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);

  host.SetFinalCombiner0Just(TestHost::SRC_R0);
  host.SetFinalCombiner1(TestHost::SRC_ZERO, false, false, TestHost::SRC_ZERO, false, false, TestHost::SRC_R0, true,
                         false, /*specular_add_invert_r0*/ false, /* specular_add_invert_v1*/ false,
                         /* specular_clamp */ true);
}

static void PushDefaultSpecularParams() {
  // Power 2.0
  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + 0x00, -0.170208f, -0.855843f, 1.68563f);
  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + 0x0c, -0.0f, -0.494592f, 1.49459f);
}

void LightingAccumulationTests::Initialize() {
  TestSuite::Initialize();
  CreateGeometry();

  SetDefaultCombiners(host_);

  {
    Pushbuffer::Begin();

    Pushbuffer::Push3F(NV097_SET_SCENE_AMBIENT_COLOR, kSceneAmbientColor);

    Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
    Pushbuffer::Push(NV097_SET_MATERIAL_EMISSION, 0x0, 0x0, 0x0);
    Pushbuffer::PushF(NV097_SET_MATERIAL_ALPHA, 1.f);

    PushDefaultSpecularParams();

    Pushbuffer::End();
  }
}

void LightingAccumulationTests::Test(const std::string& name, std::vector<std::shared_ptr<Light>> lights) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetVertexShaderProgram(nullptr);

  static constexpr uint32_t kBackgroundColor = 0xFF232623;
  host_.PrepareDraw(kBackgroundColor);

  SetDefaultCombiners(host_);
  {
    Pushbuffer::Begin();
    Pushbuffer::Push3F(NV097_SET_SCENE_AMBIENT_COLOR, kSceneAmbientColor);
    Pushbuffer::End();
  }

  host_.DrawCheckerboardUnproject(kCheckerboardA, kCheckerboardB, 24);

  vector_t eye{0.0f, 0.0f, -7.0f, 1.0f};
  vector_t at{0.0f, 0.0f, 0.0f, 1.0f};

  vector_t look_dir{0.f, 0.f, 0.f, 1.f};
  VectorSubtractVector(at, eye, look_dir);
  VectorNormalize(look_dir);
  uint32_t light_mode_bitvector = 0;
  for (auto& light : lights) {
    light->Commit(host_, look_dir);
    light_mode_bitvector |= light->light_enable_mask();
  }

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, light_mode_bitvector);

    Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR |
                                                  NV097_SET_LIGHT_CONTROL_V_ALPHA_FROM_MATERIAL_SPECULAR);

    Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, true);
    Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);

    Pushbuffer::End();
  }

  host_.SetVertexBuffer(vertex_buffer_mesh_);
  host_.DrawArrays(host_.POSITION | host_.NORMAL | host_.DIFFUSE | host_.SPECULAR);

  pb_print("%s\n", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}

void LightingAccumulationTests::TestColorPrecision(const std::string& name, uint32_t base,
                                                   const std::vector<ColorPrecisionColumn>& columns,
                                                   const char* offset_description) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetVertexShaderProgram(nullptr);

  static constexpr uint32_t kBackgroundColor = 0xFF2A1060;  // Deep purple, unlike any gray the quads show.
  host_.PrepareDraw(kBackgroundColor);

  vector_t eye{0.0f, 0.0f, -7.0f, 1.0f};
  vector_t at{0.0f, 0.0f, 0.0f, 1.0f};
  vector_t look_dir{0.f, 0.f, 0.f, 1.f};
  VectorSubtractVector(at, eye, look_dir);
  VectorNormalize(look_dir);

  DirectionalLight light(0, kDirectionalLightDir);
  light.SetAmbient(0.f, 0.f, 0.f);
  light.SetDiffuse(0.f, 0.f, 0.f);
  light.SetSpecular(0.f, 0.f, 0.f);
  light.Commit(host_, look_dir);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, light.light_enable_mask());
    Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR |
                                                  NV097_SET_LIGHT_CONTROL_V_ALPHA_FROM_MATERIAL_SPECULAR);
    Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, true);
    Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);
    Pushbuffer::End();
  }

  const uint32_t base_color = 0xFF000000 | (base << 16) | (base << 8) | base;
  const float base_value = static_cast<float>(base) / 255.f;

  host_.SetCombinerControl(2);
  host_.SetCombinerFactorC0(0, base_color);
  host_.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD);
  host_.SetOutputAlphaCombiner(1, TestHost::DST_DISCARD);
  host_.SetFinalCombiner0Just(TestHost::SRC_R0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  static constexpr float kQuadLeft = 40.f;
  static constexpr float kQuadWidth = 56.f;
  static constexpr float kQuadSpacing = 8.f;
  static constexpr float kQuadHeight = 70.f;
  static constexpr float kRowTop[] = {100.f, 200.f, 300.f};
  static constexpr const char* kRowLabels[] = {"x1: diffuse", "x4: 4 * (diffuse - base)", "x16: 16 * (diffuse - base)"};

  for (uint32_t row = 0; row < 3; ++row) {
    if (row == 0) {
      host_.SetInputColorCombiner(0, TestHost::ColorInput(TestHost::SRC_DIFFUSE), TestHost::OneInput());
      host_.SetOutputColorCombiner(0, TestHost::DST_R0);
    } else {
      host_.SetInputColorCombiner(0, TestHost::ColorInput(TestHost::SRC_DIFFUSE), TestHost::OneInput(),
                                  TestHost::ColorInput(TestHost::SRC_C0), TestHost::NegativeOneInput());
      host_.SetOutputColorCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0, false, false,
                                   TestHost::SM_SUM, TestHost::OP_SHIFT_LEFT_2);
    }
    host_.SetInputColorCombiner(1, TestHost::ColorInput(TestHost::SRC_R0), TestHost::OneInput());
    host_.SetOutputColorCombiner(1, TestHost::DST_R0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, false, false,
                                 TestHost::SM_SUM, row == 2 ? TestHost::OP_SHIFT_LEFT_2 : TestHost::OP_IDENTITY);

    for (uint32_t k = 0; k < columns.size(); ++k) {
      const float ambient = base_value + columns[k].offset;
      Pushbuffer::Begin();
      Pushbuffer::PushF(NV097_SET_SCENE_AMBIENT_COLOR, ambient, ambient, ambient);
      Pushbuffer::End();

      const float left = kQuadLeft + static_cast<float>(k) * (kQuadWidth + kQuadSpacing);
      const float right = left + kQuadWidth;
      const float top = kRowTop[row];
      const float bottom = top + kQuadHeight;

      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetNormal(0.f, 0.f, -1.f);
      host_.SetDiffuse(0.f, 0.f, 0.f, 1.f);
      host_.SetSpecular(0.f, 0.f, 0.f, 1.f);
      host_.SetScreenVertex(left, top, 0.f);
      host_.SetScreenVertex(right, top, 0.f);
      host_.SetScreenVertex(right, bottom, 0.f);
      host_.SetScreenVertex(left, bottom, 0.f);
      host_.End();
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(0, 25, "%s, base %02X", offset_description, base);
  for (uint32_t k = 0; k < columns.size(); ++k) {
    const auto center =
        static_cast<uint32_t>(kQuadLeft + static_cast<float>(k) * (kQuadWidth + kQuadSpacing) + kQuadWidth * 0.5f);
    pb_printat(1, (center - 20) / 10, "%s", columns[k].label);
  }
  for (uint32_t row = 0; row < 3; ++row) {
    pb_printat(2 + 4 * row, 0, "%s", kRowLabels[row]);
  }
  pb_draw_text_screen();

  FinishDraw(name);
}

void LightingAccumulationTests::TestColorThreshold() {
  static constexpr uint32_t kBackgroundColor = 0xFF2A1060;

  // Where the searched value t is sent.
  enum Input {
    kUnlit,
    kVertexProgram,
    kSceneAmbient,
    kNDotL,
    kMaterialDiffuse,
    kNDotH,
  };
  struct Row {
    const char* label;
    Input input;
    // Constant inputs.
    float scene_ambient;
    float light0_diffuse;
    float light1_diffuse;
    float light0_specular;
    // The color is t * scale + offset.
    float scale;
    float offset;
  };
  static constexpr Row kRows[] = {
      {"off", kUnlit, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f},
      {"VS", kVertexProgram, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f},
      {"amb", kSceneAmbient, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f},
      {"N.L", kNDotL, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f},
      {"mat", kMaterialDiffuse, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f},
      {"N.L*.75", kNDotL, 0.f, 0.75f, 0.f, 0.f, 0.75f, 0.f},
      {"N.L*1.3", kNDotL, 0.f, 1.3f, 0.f, 0.f, 1.3f, 0.f},
      {"amb+.25", kSceneAmbient, 0.f, 0.25f, 0.f, 0.f, 1.f, 0.25f},
      {"amb+.2+.11", kSceneAmbient, 0.f, 0.2f, 0.11f, 0.f, 1.f, 0.31f},
      {".15+N.L*.6", kNDotL, 0.15f, 0.6f, 0.f, 0.f, 0.6f, 0.15f},
      {".4+N.L*.35", kNDotL, 0.4f, 0.35f, 0.f, 0.f, 0.35f, 0.4f},
      {"2 lights", kNDotL, 0.06f, 0.5f, 0.37f, 0.f, 0.87f, 0.06f},
      {"N.H", kNDotH, 0.f, 0.f, 0.f, 1.f, 1.f, 0.f},
      {"N.H*.8", kNDotH, 0.f, 0.f, 0.f, 0.8f, 0.8f, 0.f},
  };
  static constexpr uint32_t kNumRows = sizeof(kRows) / sizeof(kRows[0]);
  static constexpr uint32_t kSteps[] = {2, 125, 126, 127, 191};
  static constexpr uint32_t kNumSteps = sizeof(kSteps) / sizeof(kSteps[0]);

  static constexpr uint32_t kCellLeft = 40;
  static constexpr uint32_t kCellTop = 40;
  static constexpr uint32_t kCellSize = 8;
  static constexpr uint32_t kCellPitch = 16;

  // Positive floats sort in the same order as their bit patterns.
  auto to_float = [](uint32_t bits) {
    float ret;
    memcpy(&ret, &bits, sizeof(ret));
    return ret;
  };
  auto to_bits = [](float value) {
    uint32_t ret;
    memcpy(&ret, &value, sizeof(ret));
    return ret;
  };

  host_.SetVertexShaderProgram(nullptr);
  matrix4_t identity;
  MatrixSetIdentity(identity);
  host_.SetFixedFunctionModelViewMatrix(identity);
  host_.SetFixedFunctionProjectionMatrix(identity);
  host_.SetViewportOffset(0.f, 0.f, 0.f, 0.f);

  host_.PrepareDraw(kBackgroundColor);

  host_.SetCombinerControl(1);
  host_.SetOutputColorCombiner(0, TestHost::DST_R0);
  host_.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD);
  host_.SetFinalCombiner0Just(TestHost::SRC_R0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  // Distance between the registers of two lights.
  static constexpr uint32_t kLightStride = 0x80;

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_NORMALIZATION_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LIGHT_TWO_SIDE_ENABLE, false);
  Pushbuffer::PushF(NV097_SET_EYE_POSITION, 0.f, 0.f, 0.f, 1.f);
  Pushbuffer::PushF(NV097_SET_MATERIAL_EMISSION, 0.f, 0.f, 0.f);
  Pushbuffer::PushF(NV097_SET_MATERIAL_ALPHA, 1.f);
  // The specular term is N.H.
  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS, 0.f, 0.f, 1.f);
  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + 0x0C, 0.f, 0.f, 1.f);
  for (uint32_t light = 0; light < 2; ++light) {
    const uint32_t offset = light * kLightStride;
    Pushbuffer::PushF(NV097_SET_LIGHT_AMBIENT_COLOR + offset, 0.f, 0.f, 0.f);
    Pushbuffer::PushF(NV097_SET_LIGHT_SPECULAR_COLOR + offset, 0.f, 0.f, 0.f);
    Pushbuffer::PushF(NV097_SET_LIGHT_INFINITE_HALF_VECTOR + offset, 0.f, 0.f, 1.f);
    Pushbuffer::PushF(NV097_SET_LIGHT_INFINITE_DIRECTION + offset, 0.f, 0.f, 1.f);
  }
  Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK,
                   NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_INFINITE | (NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_INFINITE << 2));
  Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);
  Pushbuffer::End();

  auto draw = [&](const Row& row, uint32_t row_index, uint32_t column, float t) {
    const float ambient = row.input == kSceneAmbient ? t : row.scene_ambient;
    const float normal_z = row.input == kNDotL || row.input == kNDotH ? t : 1.f;
    Pushbuffer::Begin();
    Pushbuffer::PushF(NV097_SET_SCENE_AMBIENT_COLOR, ambient, ambient, ambient);
    Pushbuffer::End();

    const auto left = static_cast<float>(kCellLeft + column * kCellPitch);
    const auto top = static_cast<float>(kCellTop + row_index * kCellPitch);
    const auto right = left + static_cast<float>(kCellSize);
    const auto bottom = top + static_cast<float>(kCellSize);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetNormal(0.f, 0.f, normal_z);
    host_.SetDiffuse(t, t, t, 1.f);
    host_.SetVertex(left, top, 0.f, 1.f);
    host_.SetVertex(right, top, 0.f, 1.f);
    host_.SetVertex(right, bottom, 0.f, 1.f);
    host_.SetVertex(left, bottom, 0.f, 1.f);
    host_.End();
  };

  auto shader = std::make_shared<PassthroughVertexShader>();
  uint32_t thresholds[kNumRows][kNumSteps];
  bool found[kNumRows][kNumSteps];

  for (uint32_t r = 0; r < kNumRows; ++r) {
    const Row& row = kRows[r];
    if (row.input == kVertexProgram) {
      host_.SetVertexShaderProgram(shader);
    } else {
      host_.SetVertexShaderProgram(nullptr);
    }
    host_.SetInputColorCombiner(
        0, TestHost::ColorInput(row.input == kNDotH ? TestHost::SRC_SPECULAR : TestHost::SRC_DIFFUSE),
        TestHost::OneInput());
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, row.input != kUnlit && row.input != kVertexProgram);
    Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, row.input == kMaterialDiffuse
                                                   ? NV097_SET_COLOR_MATERIAL_DIFFUSE_FROM_VERTEX_DIFFUSE
                                                   : NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
    Pushbuffer::PushF(NV097_SET_LIGHT_DIFFUSE_COLOR, row.light0_diffuse, row.light0_diffuse, row.light0_diffuse);
    Pushbuffer::PushF(NV097_SET_LIGHT_DIFFUSE_COLOR + kLightStride, row.light1_diffuse, row.light1_diffuse,
                      row.light1_diffuse);
    Pushbuffer::PushF(NV097_SET_LIGHT_SPECULAR_COLOR, row.light0_specular, row.light0_specular, row.light0_specular);
    Pushbuffer::End();

    // Draws one quad per step with the given values and tests whether each gives a byte above the step.
    auto is_above = [&](const uint32_t* bits, bool* above) {
      for (uint32_t c = 0; c < kNumSteps; ++c) {
        draw(row, r, c, to_float(bits[c]));
      }
      host_.PBKitBusyWait();
      auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
      const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
      for (uint32_t c = 0; c < kNumSteps; ++c) {
        const uint32_t x = kCellLeft + c * kCellPitch + kCellSize / 2;
        const uint32_t y = kCellTop + r * kCellPitch + kCellSize / 2;
        above[c] = (fb[y * pitch_pixels + x] & 0xFF) > kSteps[c];
      }
    };

    // The threshold is above `low` and at or below `high`.
    uint32_t low[kNumSteps];
    uint32_t high[kNumSteps];
    for (uint32_t c = 0; c < kNumSteps; ++c) {
      const auto step = static_cast<float>(kSteps[c]);
      const float low_value = ((step + 0.25f) / 255.f - row.offset) / row.scale;
      const float high_value = ((step + 0.75f) / 255.f - row.offset) / row.scale;
      found[r][c] = low_value > 0.f;
      low[c] = found[r][c] ? to_bits(low_value) : 0;
      high[c] = found[r][c] ? to_bits(high_value) : 0;
    }

    bool above[kNumSteps];
    is_above(low, above);
    for (uint32_t c = 0; c < kNumSteps; ++c) {
      found[r][c] = found[r][c] && !above[c];
    }
    is_above(high, above);
    for (uint32_t c = 0; c < kNumSteps; ++c) {
      found[r][c] = found[r][c] && above[c];
    }

    // The interval is below 2^23, so this always ends with adjacent floats.
    for (uint32_t i = 0; i < 23; ++i) {
      uint32_t middle[kNumSteps];
      for (uint32_t c = 0; c < kNumSteps; ++c) {
        middle[c] = low[c] + (high[c] - low[c]) / 2;
      }
      is_above(middle, above);
      for (uint32_t c = 0; c < kNumSteps; ++c) {
        if (above[c]) {
          high[c] = middle[c];
        } else {
          low[c] = middle[c];
        }
      }
    }
    for (uint32_t c = 0; c < kNumSteps; ++c) {
      thresholds[r][c] = high[c];
    }
  }

  host_.SetVertexShaderProgram(nullptr);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_OFF);
  Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
  PushDefaultSpecularParams();
  Pushbuffer::PushF(NV097_SET_SCENE_AMBIENT_COLOR, 0.f, 0.f, 0.f);
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::End();
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  host_.PrepareDraw(kBackgroundColor);
  pb_printat(0, 0, "%s: lowest t giving byte x+1", kColorThresholdName);
  pb_printat(1, 0, "x");
  for (uint32_t c = 0; c < kNumSteps; ++c) {
    pb_printat(1, 13 + 9 * static_cast<int>(c), "%u", kSteps[c]);
  }
  for (uint32_t r = 0; r < kNumRows; ++r) {
    const int text_row = 2 + static_cast<int>(r);
    pb_printat(text_row, 0, "%s", kRows[r].label);
    for (uint32_t c = 0; c < kNumSteps; ++c) {
      const int text_column = 13 + 9 * static_cast<int>(c);
      if (found[r][c]) {
        pb_printat(text_row, text_column, "%08X", thresholds[r][c]);
      } else {
        pb_printat(text_row, text_column, "-");
      }
    }
  }
  pb_draw_text_screen();
  FinishDraw(kColorThresholdName);
}
