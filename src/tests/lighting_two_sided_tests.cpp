#include "lighting_two_sided_tests.h"

#include <pbkit/pbkit.h>

#include "debug_output.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "vertex_buffer.h"

static constexpr char kTestName[] = "TwoSidedLighting";
static constexpr char kVertexShaderTestName[] = "TwoSidedVertexShader";
static constexpr char kBackMaterialSourceTestName[] = "BackMaterialSource";
static constexpr char kBackMaterialSourceAlphaTestName[] = "BackMaterialSourceAlpha";

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc TwoSidedLighting
 *   Renders four quads with fixed function lighting, culling disabled, and a single infinite light shining along +Z
 *   with diffuse (1.0, 0.0, 0.25), back ambient (0.0, 0.0, 0.25) and back diffuse (0.0, 0.75, 0.35). All material
 *   colors come from the material, the scene ambient is 0.031373, the material alpha is 1.0 and the back material alpha
 *   is 0.5. In each row, the left quad is front facing with normal (0, 0, 1) and the right quad is back facing with
 *   normal (0, 0, -1). The upper row is drawn with NV097_SET_LIGHT_TWO_SIDE_ENABLE true and the lower row with it
 *   false. Both front facing quads are opaque red (0xFF, 0x08, 0x48). With two-sided lighting enabled, the back facing
 *   quad is lit using the back light colors with the normal negated, giving (0.0, 0.75, 0.6) at half transparency, and
 *   appears teal (0x21, 0x81, 0x6E) over the background. With it disabled, the back facing quad receives only the scene
 *   ambient and is nearly black (0x08, 0x08, 0x08).
 *
 * @tc TwoSidedVertexShader
 *   Renders four quads with a passthrough vertex shader, fixed function lighting disabled, culling disabled, a red
 *   diffuse color (1.0, 0.2, 0.2) and a blue back diffuse color (0.2, 0.2, 1.0). In each row, the left quad's vertices
 *   are submitted clockwise on screen (front facing) and the right quad's counterclockwise (back facing). The upper row
 *   is drawn with NV097_SET_LIGHT_TWO_SIDE_ENABLE true and the lower row with it false. With two-sided lighting enabled
 *   the back facing quad uses the back diffuse color and is blue; all other quads are red.
 *
 * @tc BackMaterialSource
 *   Renders a grid of back facing quads with fixed function lighting, NV097_SET_LIGHT_TWO_SIDE_ENABLE true, culling
 *   disabled, specular enabled with separate specular, and a single infinite light shining along +Z with half vector
 *   (0, 0, 1). All quads have normal (0, 0, -1). The pixel shader outputs diffuse + specular. The vertex diffuse color
 *   is green (0, 0.75, 0), vertex specular is red (0.75, 0, 0), vertex back diffuse is blue (0, 0, 0.75) and vertex
 *   back specular is magenta (0.75, 0, 0.75), all with alpha 1.0. Front light colors, scene ambient and material
 *   emission are 0, front color material sources are all from material, and the back material alpha is 1.0. Each row
 *   isolates one back lighting term; all other back light colors, the back scene ambient and the back material
 *   emission are 0:
 *     Emissive: back scene ambient (0.25, 0.25, 0.25) and back material emission (0.5, 0.5, 0.5).
 *     Ambient: back light ambient (0.5, 0.5, 0.5).
 *     Diffuse: back light diffuse (0.5, 0.5, 0.5).
 *     Specular: back light specular (0.5, 0.5, 0.5).
 *   Each column sets the row's back SET_COLOR_MATERIAL field (bits 8-15) to: material, vertex diffuse, vertex specular.
 *   All other back fields are from material.
 *   Vertex sources select the front vertex diffuse and specular colors; the vertex back colors are not used. In the
 *   Emissive row, the material cell is dark gray (0x40, 0x40, 0x40), the vertex diffuse cell is light green
 *   (0x40, 0x9F, 0x40) and the vertex specular cell is light red (0x9F, 0x40, 0x40). In the other rows, the material
 *   cells are gray (0x80, 0x80, 0x80 for Ambient and Diffuse; 0x7F, 0x7F, 0x7F for Specular), the vertex diffuse cells
 *   are green (0x00, 0x60, 0x00) and the vertex specular cells are red (0x60, 0x00, 0x00).
 *
 * @tc BackMaterialSourceAlpha
 *   Renders three back facing quads with fixed function lighting, NV097_SET_LIGHT_TWO_SIDE_ENABLE true, culling
 *   disabled, and a single infinite light shining along +Z. All quads have normal (0, 0, -1). The pixel shader outputs
 *   the diffuse alpha replicated into the color channels. All light colors, scene ambient colors and material emissions
 *   are 0, and front color material sources are all from material. The back material alpha is 0.1. The vertex diffuse
 *   alpha is 0.3, vertex specular alpha is 0.5, vertex back diffuse alpha is 0.7 and vertex back specular alpha is 0.9.
 *   From left to right, the back diffuse SET_COLOR_MATERIAL field (bits 12-13) is set to: material, vertex diffuse,
 *   vertex specular. All other back fields are from material.
 *   The quads are gray levels matching the back material alpha (0x19), the vertex diffuse alpha (0x4C) and the vertex
 *   specular alpha (0x80); the vertex back alphas are not used.
 */
LightingTwoSidedTests::LightingTwoSidedTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Lighting Two Sided", config) {
  tests_[kTestName] = [this]() { Test(); };
  tests_[kVertexShaderTestName] = [this]() { TestVertexShader(); };
  tests_[kBackMaterialSourceTestName] = [this]() { TestBackMaterialSource(); };
  tests_[kBackMaterialSourceAlphaTestName] = [this]() { TestBackMaterialSourceAlpha(); };
}

static void SetLight() {
  Pushbuffer::Begin();

  Pushbuffer::Push(NV097_SET_LIGHT_AMBIENT_COLOR, 0, 0, 0);
  Pushbuffer::PushF(NV097_SET_LIGHT_DIFFUSE_COLOR, 1.f, 0.f, 0.25f);
  Pushbuffer::PushF(NV097_SET_LIGHT_SPECULAR_COLOR, 0.f, 1.f, 0.f);

  Pushbuffer::PushF(NV097_SET_BACK_LIGHT_AMBIENT_COLOR, 0, 0, 0.25f);
  Pushbuffer::PushF(NV097_SET_BACK_LIGHT_DIFFUSE_COLOR, 0.f, 0.75f, 0.35f);
  Pushbuffer::PushF(NV097_SET_BACK_LIGHT_SPECULAR_COLOR, 0.66f, 0.f, 0.66f);

  //  Pushbuffer::PushF( NV097_SET_LIGHT_LOCAL_RANGE, 10.f);
  //  Pushbuffer::PushF( NV097_SET_LIGHT_LOCAL_POSITION, 0.f, 0.f, 2.f);
  //  Pushbuffer::PushF( NV097_SET_LIGHT_LOCAL_ATTENUATION, 0.25f, 0.5f, 0.25f);
  //  Pushbuffer::Push( NV097_SET_LIGHT_ENABLE_MASK, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_LOCAL);

  Pushbuffer::PushF(NV097_SET_LIGHT_LOCAL_RANGE, 1e30f);
  Pushbuffer::Push(NV097_SET_LIGHT_INFINITE_HALF_VECTOR, 0, 0, 0);
  Pushbuffer::PushF(NV097_SET_LIGHT_INFINITE_DIRECTION, 0.0f, 0.0f, 1.0f);
  Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_INFINITE);

  Pushbuffer::End();
}

static void SetLightAndMaterial() {
  Pushbuffer::Begin();

  Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
  Pushbuffer::PushF(NV097_SET_SCENE_AMBIENT_COLOR, 0.031373, 0.031373, 0.031373);
  Pushbuffer::Push(NV097_SET_MATERIAL_EMISSION, 0x0, 0x0, 0x0);
  Pushbuffer::PushF(NV097_SET_MATERIAL_ALPHA, 1.0f);
  Pushbuffer::Push(NV097_SET_SCENE_AMBIENT_COLOR_BACK, 0x0, 0x0, 0x0);
  Pushbuffer::Push(NV097_SET_MATERIAL_EMISSION_BACK, 0x0, 0x0, 0x0);
  // By default back alpha is 0, so it must be set in the test.
  // It is set to half transparent to demonstrate that it has no effect when two sided lighting is off.
  Pushbuffer::PushF(NV097_SET_BACK_MATERIAL_ALPHA, 0.5f);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, false);
  Pushbuffer::End();

  SetLight();
}

static void SetVertexColorAttributes() {
  Pushbuffer::Begin();
  Pushbuffer::PushF(NV097_SET_VERTEX_DATA4F_M + (4 * NV2A_VERTEX_ATTR_DIFFUSE), 1.f, 1.f, 1.f, 1.f);
  Pushbuffer::PushF(NV097_SET_VERTEX_DATA4F_M + (4 * NV2A_VERTEX_ATTR_SPECULAR), 0.f, 1.f, 0.f, 1.f);
  Pushbuffer::PushF(NV097_SET_VERTEX_DATA4F_M + (4 * NV2A_VERTEX_ATTR_BACK_DIFFUSE), 0.7f, 0.f, 1.f, 1.f);
  Pushbuffer::PushF(NV097_SET_VERTEX_DATA4F_M + (4 * NV2A_VERTEX_ATTR_BACK_SPECULAR), 0.5f, 0.f, 0.5f, 1.f);
  Pushbuffer::End();
}

void LightingTwoSidedTests::Initialize() {
  TestSuite::Initialize();

  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, 0x1);

    // Culling must be disabled for two-sided lighting to have any effect.
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
    Pushbuffer::End();
  }

  host_.SetCombinerControl(1);
  host_.SetOutputColorCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
  host_.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);

  host_.SetFinalCombiner0Just(TestHost::SRC_R0);
  host_.SetFinalCombiner1(TestHost::SRC_ZERO, false, false, TestHost::SRC_ZERO, false, false, TestHost::SRC_R0, true,
                          false, /*specular_add_invert_r0*/ false, /* specular_add_invert_v1*/ false,
                          /* specular_clamp */ true);
}

static void SetDiffuseOnlyPixelShader(TestHost &host) {
  host.SetInputColorCombiner(0, TestHost::SRC_DIFFUSE, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                             false, TestHost::MAP_UNSIGNED_INVERT);
  host.SetInputAlphaCombiner(0, TestHost::SRC_DIFFUSE, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO, false,
                             TestHost::MAP_UNSIGNED_INVERT);
}

void LightingTwoSidedTests::Deinitialize() {
  vertex_buffer_.reset();
  TestSuite::Deinitialize();
}

void LightingTwoSidedTests::Test() {
  static constexpr uint32_t kBackgroundColor = 0xFF424243;

  host_.SetVertexShaderProgram(nullptr);
  SetDiffuseOnlyPixelShader(host_);
  SetLightAndMaterial();
  SetVertexColorAttributes();
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, true);
    Pushbuffer::End();
  }

  host_.PrepareDraw(kBackgroundColor);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHT_TWO_SIDE_ENABLE, true);
    Pushbuffer::End();
  }

  static constexpr float z = -1.f;
  // Front face
  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {-1.5f, 0.1f},
        {-1.25f, 1.5f},
        {-0.35f, 1.5f},
        {-0.25f, 0.1f},
    };

    // clang-format on
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetNormal(0.f, 0.f, 1.f);
    for (auto pt : kVertices) {
      host_.SetVertex(pt[0], pt[1], z);
    }
    host_.End();
  }

  // Back face
  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {0.25f, 0.1f},
        {1.25f, 0.1f},
        {1.35f, 1.5f},
        {0.1f, 1.5f},
    };

    // clang-format on
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetNormal(0.f, 0.f, -1.f);
    for (auto pt : kVertices) {
      host_.SetVertex(pt[0], pt[1], z);
    }
    host_.End();
  }

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHT_TWO_SIDE_ENABLE, false);
    Pushbuffer::End();
  }

  // Front face
  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {-1.5f, -1.5f},
        {-1.25f, -0.1f},
        {-0.35f, -0.1f},
        {-0.25f, -1.5f},
    };

    // clang-format on
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetNormal(0.f, 0.f, 1.f);
    for (auto pt : kVertices) {
      host_.SetVertex(pt[0], pt[1], z);
    }
    host_.End();
  }

  // Back face
  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {0.25f, -1.5f},
        {1.25f, -1.5f},
        {1.35f, -0.1f},
        {0.1f, -0.1f},
    };

    // clang-format on
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetNormal(0.f, 0.f, -1.f);
    for (auto pt : kVertices) {
      host_.SetVertex(pt[0], pt[1], z);
    }
    host_.End();
  }

  pb_printat(1, 19, "Front ON");
  pb_printat(1, 36, "Back ON");
  pb_printat(15, 19, "Front OFF");
  pb_printat(15, 36, "Back OFF");

  pb_draw_text_screen();

  FinishDraw(kTestName);
}

void LightingTwoSidedTests::TestVertexShader() {
  static constexpr uint32_t kBackgroundColor = 0xFF424243;

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  SetDiffuseOnlyPixelShader(host_);
  SetVertexColorAttributes();
  {
    // Fixed function lighting replaces the vertex program's colors, so it must be disabled.
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
    Pushbuffer::End();
  }

  host_.PrepareDraw(kBackgroundColor);

  // The buffers must outlive the draws, which are not complete until FinishDraw.
  std::vector<std::shared_ptr<VertexBuffer>> buffers;
  for (auto two_side_enabled : {true, false}) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHT_TWO_SIDE_ENABLE, two_side_enabled);
    Pushbuffer::End();

    const float top = two_side_enabled ? 100.f : 260.f;
    const float bottom = top + 120.f;

    auto buffer = host_.AllocateVertexBuffer(8);
    buffers.push_back(buffer);
    auto vertex = buffer->Lock();
    auto add_quad = [&vertex, top, bottom](float left, float right, bool front_facing) {
      const float clockwise[4][2] = {{left, bottom}, {left, top}, {right, top}, {right, bottom}};
      const float counterclockwise[4][2] = {{left, bottom}, {right, bottom}, {right, top}, {left, top}};
      for (auto &pt : front_facing ? clockwise : counterclockwise) {
        vertex->SetPosition(pt[0], pt[1], 0.f);
        vertex->SetDiffuse(1.f, 0.2f, 0.2f, 1.f);
        vertex->SetBackDiffuse(0.2f, 0.2f, 1.f, 1.f);
        ++vertex;
      }
    };
    add_quad(150.f, 310.f, true);
    add_quad(330.f, 490.f, false);
    buffer->Unlock();

    host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE | TestHost::BACK_DIFFUSE, TestHost::PRIMITIVE_QUADS);
  }

  host_.ClearVertexBuffer();
  host_.SetVertexShaderProgram(nullptr);

  pb_printat(0, 0, "%s", kVertexShaderTestName);
  pb_printat(2, 19, "Front ON");
  pb_printat(2, 36, "Back ON");
  pb_printat(15, 19, "Front OFF");
  pb_printat(15, 36, "Back OFF");

  pb_draw_text_screen();

  FinishDraw(kVertexShaderTestName);
}

static void SetBackMaterialSourceLighting() {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, true);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);
  Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR);
  Pushbuffer::Push(NV097_SET_LIGHT_TWO_SIDE_ENABLE, true);

  Pushbuffer::Push(NV097_SET_SCENE_AMBIENT_COLOR, 0x0, 0x0, 0x0);
  Pushbuffer::Push(NV097_SET_MATERIAL_EMISSION, 0x0, 0x0, 0x0);
  Pushbuffer::PushF(NV097_SET_MATERIAL_ALPHA, 1.f);
  Pushbuffer::PushF(NV097_SET_BACK_MATERIAL_ALPHA, 1.f);

  Pushbuffer::Push(NV097_SET_LIGHT_AMBIENT_COLOR, 0x0, 0x0, 0x0);
  Pushbuffer::Push(NV097_SET_LIGHT_DIFFUSE_COLOR, 0x0, 0x0, 0x0);
  Pushbuffer::Push(NV097_SET_LIGHT_SPECULAR_COLOR, 0x0, 0x0, 0x0);

  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + 0x00, -0.170208f, -0.855843f, 1.68563f);
  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + 0x0c, -0.0f, -0.494592f, 1.49459f);
  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS_BACK + 0x00, -0.170208f, -0.855843f, 1.68563f);
  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS_BACK + 0x0c, -0.0f, -0.494592f, 1.49459f);

  Pushbuffer::PushF(NV097_SET_LIGHT_LOCAL_RANGE, 1e30f);
  Pushbuffer::PushF(NV097_SET_LIGHT_INFINITE_HALF_VECTOR, 0.f, 0.f, 1.f);
  Pushbuffer::PushF(NV097_SET_LIGHT_INFINITE_DIRECTION, 0.f, 0.f, 1.f);
  Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_INFINITE);
  Pushbuffer::End();
}

void LightingTwoSidedTests::TestBackMaterialSource() {
  static constexpr uint32_t kBackgroundColor = 0xFF101010;

  struct Row {
    const char *name;
    uint32_t source_shift;
    float back_scene_ambient;
    float back_material_emission;
    float back_light_ambient;
    float back_light_diffuse;
    float back_light_specular;
  };
  static constexpr Row kRows[] = {
      {"Emissive", 8, 0.25f, 0.5f, 0.f, 0.f, 0.f},
      {"Ambient", 10, 0.f, 0.f, 0.5f, 0.f, 0.f},
      {"Diffuse", 12, 0.f, 0.f, 0.f, 0.5f, 0.f},
      {"Specular", 14, 0.f, 0.f, 0.f, 0.f, 0.5f},
  };
  static constexpr uint32_t kSources[] = {0, 1, 2};
  static constexpr float kColumnLeft[] = {130.f, 300.f, 470.f};
  static constexpr float kColumnWidth = 150.f;
  static constexpr float kRowTop[] = {70.f, 170.f, 270.f, 370.f};
  static constexpr int kRowTextRow[] = {3, 7, 11, 15};
  static constexpr float kRowHeight = 80.f;

  host_.SetVertexShaderProgram(nullptr);

  host_.SetInputColorCombiner(0, TestHost::SRC_DIFFUSE, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT, TestHost::SRC_SPECULAR, false,
                              TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO, false,
                              TestHost::MAP_UNSIGNED_INVERT);
  host_.SetInputAlphaCombiner(0, TestHost::SRC_DIFFUSE, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  SetBackMaterialSourceLighting();

  host_.PrepareDraw(kBackgroundColor);

  for (uint32_t row = 0; row < 4; ++row) {
    const auto &r = kRows[row];

    Pushbuffer::Begin();
    Pushbuffer::PushF(NV097_SET_SCENE_AMBIENT_COLOR_BACK, r.back_scene_ambient, r.back_scene_ambient,
                      r.back_scene_ambient);
    Pushbuffer::PushF(NV097_SET_MATERIAL_EMISSION_BACK, r.back_material_emission, r.back_material_emission,
                      r.back_material_emission);
    Pushbuffer::PushF(NV097_SET_BACK_LIGHT_AMBIENT_COLOR, r.back_light_ambient, r.back_light_ambient,
                      r.back_light_ambient);
    Pushbuffer::PushF(NV097_SET_BACK_LIGHT_DIFFUSE_COLOR, r.back_light_diffuse, r.back_light_diffuse,
                      r.back_light_diffuse);
    Pushbuffer::PushF(NV097_SET_BACK_LIGHT_SPECULAR_COLOR, r.back_light_specular, r.back_light_specular,
                      r.back_light_specular);
    Pushbuffer::End();

    const float top = kRowTop[row];
    const float bottom = top + kRowHeight;

    for (uint32_t col = 0; col < 3; ++col) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, kSources[col] << r.source_shift);
      Pushbuffer::End();

      const float left = kColumnLeft[col];
      const float right = left + kColumnWidth;
      const float pts[4][2] = {{left, bottom}, {right, bottom}, {right, top}, {left, top}};

      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetNormal(0.f, 0.f, -1.f);
      host_.SetDiffuse(0.f, 0.75f, 0.f, 1.f);
      host_.SetSpecular(0.75f, 0.f, 0.f, 1.f);
      host_.SetBackDiffuse(0.f, 0.f, 0.75f, 1.f);
      host_.SetBackSpecular(0.75f, 0.f, 0.75f, 1.f);
      for (auto &pt : pts) {
        host_.SetScreenVertex(pt[0], pt[1]);
      }
      host_.End();
    }

    pb_printat(kRowTextRow[row], 1, "%s", r.name);
  }

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
    Pushbuffer::Push(NV097_SET_LIGHT_TWO_SIDE_ENABLE, false);
    Pushbuffer::End();
  }

  pb_printat(0, 0, "%s", kBackMaterialSourceTestName);
  pb_printat(1, 11, "Material");
  pb_printat(1, 28, "V.Diffuse");
  pb_printat(1, 45, "V.Specular");

  pb_draw_text_screen();

  FinishDraw(kBackMaterialSourceTestName);
}

void LightingTwoSidedTests::TestBackMaterialSourceAlpha() {
  static constexpr uint32_t kBackgroundColor = 0xFF101010;
  static constexpr uint32_t kSources[] = {
      NV097_SET_COLOR_MATERIAL_BACK_DIFFUSE_FROM_MATERIAL,
      NV097_SET_COLOR_MATERIAL_BACK_DIFFUSE_FROM_VERTEX_DIFFUSE,
      NV097_SET_COLOR_MATERIAL_BACK_DIFFUSE_FROM_VERTEX_SPECULAR,
  };
  static constexpr float kColumnLeft[] = {130.f, 300.f, 470.f};
  static constexpr float kColumnWidth = 150.f;
  static constexpr float kTop = 170.f;
  static constexpr float kBottom = 330.f;

  host_.SetVertexShaderProgram(nullptr);

  host_.SetInputColorCombiner(0, TestHost::SRC_DIFFUSE, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);
  host_.SetInputAlphaCombiner(0, TestHost::SRC_ZERO, true, TestHost::MAP_UNSIGNED_INVERT, TestHost::SRC_ZERO, false,
                              TestHost::MAP_UNSIGNED_INVERT);

  SetBackMaterialSourceLighting();
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SCENE_AMBIENT_COLOR_BACK, 0x0, 0x0, 0x0);
    Pushbuffer::Push(NV097_SET_MATERIAL_EMISSION_BACK, 0x0, 0x0, 0x0);
    Pushbuffer::Push(NV097_SET_BACK_LIGHT_AMBIENT_COLOR, 0x0, 0x0, 0x0);
    Pushbuffer::Push(NV097_SET_BACK_LIGHT_DIFFUSE_COLOR, 0x0, 0x0, 0x0);
    Pushbuffer::Push(NV097_SET_BACK_LIGHT_SPECULAR_COLOR, 0x0, 0x0, 0x0);
    Pushbuffer::PushF(NV097_SET_BACK_MATERIAL_ALPHA, 0.1f);
    Pushbuffer::End();
  }

  host_.PrepareDraw(kBackgroundColor);

  for (uint32_t col = 0; col < 3; ++col) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, kSources[col]);
    Pushbuffer::End();

    const float left = kColumnLeft[col];
    const float right = left + kColumnWidth;
    const float pts[4][2] = {{left, kBottom}, {right, kBottom}, {right, kTop}, {left, kTop}};

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetNormal(0.f, 0.f, -1.f);
    host_.SetDiffuse(0.f, 0.75f, 0.f, 0.3f);
    host_.SetSpecular(0.75f, 0.f, 0.f, 0.5f);
    host_.SetBackDiffuse(0.f, 0.f, 0.75f, 0.7f);
    host_.SetBackSpecular(0.75f, 0.f, 0.75f, 0.9f);
    for (auto &pt : pts) {
      host_.SetScreenVertex(pt[0], pt[1]);
    }
    host_.End();
  }

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
    Pushbuffer::Push(NV097_SET_LIGHT_TWO_SIDE_ENABLE, false);
    Pushbuffer::End();
  }

  pb_printat(0, 0, "%s", kBackMaterialSourceAlphaTestName);
  pb_printat(5, 11, "Material");
  pb_printat(5, 28, "V.Diffuse");
  pb_printat(5, 45, "V.Specular");

  pb_draw_text_screen();

  FinishDraw(kBackMaterialSourceAlphaTestName);
}
