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
 *  On hardware the x1 row is 0x00, 0x00, 0x01, 0x01, 0x01, 0x02, 0x02, 0x02 and 0x03 across the columns: each exact
 *  half step gives the lower value and 1/16 of a step above it gives the upper one. The x4 and x16 rows are the same
 *  steps times 4 and 16 (up to 0x0C and 0x30), with no finer steps.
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

    // Power 2.0
    Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + 0x00, -0.170208f, -0.855843f, 1.68563f);
    Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + 0x0c, -0.0f, -0.494592f, 1.49459f);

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
