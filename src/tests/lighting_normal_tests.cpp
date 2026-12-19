#include "lighting_normal_tests.h"

#include <pbkit/pbkit.h>

#include <cmath>

#include "debug_output.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "vertex_buffer.h"
#include "xbox_math_matrix.h"

struct MaterialParams {
  bool set_normal;
  float normal[3];
};

static constexpr MaterialParams kTests[] = {
    {false, {0.0f, 0.0f, 0.0f}},
    {true, {0.0f, 0.0f, 1.0f}},
    {true, {0.0f, 0.0f, -1.0f}},
    {true, {1.0f, 0.0f, 0.0f}},
    {true, {0.7071067811865475f, 0.0f, 0.7071067811865475f}},
    {true, {0.9486832980505138f, 0.0f, 0.31622776601683794f}},
    {true, {0.24253562503633297f, 0.0f, 0.9701425001453319f}},
};

static constexpr char kRotatedModelViewTest[] = "RotatedModelView";

static constexpr LightingNormalTests::DrawMode kDrawMode[] = {
    LightingNormalTests::DRAW_ARRAYS,
    LightingNormalTests::DRAW_INLINE_BUFFERS,
    LightingNormalTests::DRAW_INLINE_ARRAYS,
    LightingNormalTests::DRAW_INLINE_ELEMENTS,
};

LightingNormalTests::LightingNormalTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Lighting normals", config) {
  for (auto draw_mode : kDrawMode) {
    for (auto params : kTests) {
      std::string name = MakeTestName(params.set_normal, params.normal, draw_mode);
      tests_[name] = [this, params, draw_mode]() { Test(params.set_normal, params.normal, draw_mode); };
    }
  }
  tests_[kRotatedModelViewTest] = [this]() { TestRotatedModelView(); };
}

static void SetLightAndMaterial() {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_SPECULAR_PARAMS, 0xbf34dce5);
  Pushbuffer::Push(0x09e4, 0xc020743f);
  Pushbuffer::Push(0x09e8, 0x40333d06);
  Pushbuffer::Push(0x09ec, 0xbf003612);
  Pushbuffer::Push(0x09f0, 0xbff852a5);
  Pushbuffer::Push(0x09f4, 0x401c1bce);

  Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
  Pushbuffer::Push(NV097_SET_SCENE_AMBIENT_COLOR, 0x0, 0x0, 0x0);
  Pushbuffer::Push(NV097_SET_MATERIAL_EMISSION, 0x0, 0x0, 0x0);
  Pushbuffer::PushF(NV097_SET_MATERIAL_ALPHA, 1.0f);

  Pushbuffer::Push(NV097_SET_LIGHT_AMBIENT_COLOR, 0, 0, 0);
  Pushbuffer::PushF(NV097_SET_LIGHT_DIFFUSE_COLOR, 0.0f, 1.0f, 0.7f);
  Pushbuffer::Push(NV097_SET_LIGHT_SPECULAR_COLOR, 0, 0, 0);
  Pushbuffer::Push(NV097_SET_LIGHT_LOCAL_RANGE, 0x7149f2ca);  // 1e30
  Pushbuffer::Push(NV097_SET_LIGHT_INFINITE_HALF_VECTOR, 0, 0, 0);
  Pushbuffer::PushF(NV097_SET_LIGHT_INFINITE_DIRECTION, 0.0f, 0.0f, 1.0f);

  Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_INFINITE);

  Pushbuffer::End();
}

void LightingNormalTests::Initialize() {
  TestSuite::Initialize();

  host_.SetVertexShaderProgram(nullptr);
  CreateGeometry();
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, true);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);

  Pushbuffer::Push(NV097_SET_VERTEX_DATA4UB + (4 * NV2A_VERTEX_ATTR_SPECULAR), 0);
  Pushbuffer::Push(NV097_SET_VERTEX_DATA4UB + (4 * NV2A_VERTEX_ATTR_BACK_DIFFUSE), 0xFFFFFFFF);
  Pushbuffer::Push(NV097_SET_VERTEX_DATA4UB + (4 * NV2A_VERTEX_ATTR_BACK_SPECULAR), 0);
  Pushbuffer::End();

  SetLightAndMaterial();
}

void LightingNormalTests::Deinitialize() {
  normal_bleed_buffer_.reset();
  lit_buffer_.reset();
  TestSuite::Deinitialize();
}

void LightingNormalTests::CreateGeometry() {
  float left = -2.75f;
  float right = 2.75f;
  float top = 1.75f;
  float bottom = -1.75f;
  float mid_width = 0.0f;

  {
    normal_bleed_buffer_ = host_.AllocateVertexBuffer(3);
    Color one{0.0f, 1.0f, 0.0f, 0.5f};
    Color two{0.4f, 0.4f, 1.0f, 1.0f};
    Color three{1.0f, 0.0f, 0.0f, 0.25f};

    float z = 3.0f;
    float one_pos[3] = {left, top, z};
    float two_pos[3] = {mid_width, top, z};
    float three_pos[3] = {left + (mid_width - left) * 0.5f, bottom, z};
    normal_bleed_buffer_->DefineTriangle(0, one_pos, two_pos, three_pos, one, two, three);
  }

  {
    lit_buffer_ = host_.AllocateVertexBuffer(3);
    Color one{0.4f, 0.1f, 0.1f, 1.0f};
    Color two{1.0f, 0.6f, 0.3f, 1.0f};
    Color three{1.0f, 1.0f, 0.4f, 1.0f};

    float z = 1.0f;
    float one_pos[3] = {mid_width, top, z};
    float two_pos[3] = {right, top, z};
    float three_pos[3] = {mid_width + (right - mid_width) * 0.5f, bottom, z};
    lit_buffer_->DefineTriangle(0, one_pos, two_pos, three_pos, one, two, three);

    lit_index_buffer_.clear();
    lit_index_buffer_.push_back(2);  // Intentionally specify the vertices out of order.
    lit_index_buffer_.push_back(0);
    lit_index_buffer_.push_back(1);
  }
}

void LightingNormalTests::Test(bool set_normal, const float* normal, DrawMode draw_mode) {
  static constexpr uint32_t kBackgroundColor = 0xFF303030;
  host_.PrepareDraw(kBackgroundColor);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SHADE_MODEL, NV097_SET_SHADE_MODEL_SMOOTH);
    Pushbuffer::End();
  }

  if (set_normal) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, 0x20001);
    Pushbuffer::End();

    Vertex* buf = normal_bleed_buffer_->Lock();
    memcpy(buf[2].normal, normal, sizeof(buf[2].normal));
    normal_bleed_buffer_->Unlock();

    host_.SetVertexBuffer(normal_bleed_buffer_);
    host_.DrawArrays(host_.POSITION | host_.NORMAL);
  }

  // Render the test subject with no normals but lighting enabled.
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, 0x10001);
  Pushbuffer::End();

  uint32_t vertex_elements = host_.POSITION | host_.DIFFUSE;
  host_.SetVertexBuffer(lit_buffer_);
  switch (draw_mode) {
    case DRAW_ARRAYS:
      host_.DrawArrays(vertex_elements);
      break;

    case DRAW_INLINE_BUFFERS:
      host_.DrawInlineBuffer(vertex_elements);
      break;

    case DRAW_INLINE_ELEMENTS:
      host_.DrawInlineElements16(lit_index_buffer_, vertex_elements);
      break;

    case DRAW_INLINE_ARRAYS:
      host_.DrawInlineArray(vertex_elements);
      break;
  }

  if (!set_normal) {
    pb_print("No normal\n");
  } else {
    pb_print("Nx: %g\nNy: %g\nNz: %g\n", normal[0], normal[1], normal[2]);
  }

  switch (draw_mode) {
    case DRAW_ARRAYS:
      break;

    case DRAW_INLINE_BUFFERS:
      pb_print("Inline buffer\n");
      break;

    case DRAW_INLINE_ELEMENTS:
      pb_print("Inline elements\n");
      break;

    case DRAW_INLINE_ARRAYS:
      pb_print("Inline arrays\n");
      break;
  }
  pb_draw_text_screen();

  std::string name = MakeTestName(set_normal, normal, draw_mode);
  FinishDraw(name);
}

/**
 * @tc RotatedModelView
 *   How the fixed function turns normals into eye space under a rotated model-view. The model-view is a rotation of
 *   (0.3, 0.5, 0) radians followed by the XDK default view; pbkit sends its inverse to SET_INVERSE_MODEL_VIEW_MATRIX as
 *   usual.
 *   A quad with normal (0, 0, -1) is lit by one infinite light (diffuse 0, 1, 0.7) with normalization on. The light
 *   points along the normal as rule A turns it: each eye-space component is the normal's dot product with one row of
 *   the inverse (the inverse transpose, as GL needs). Rule B sums the rows weighted by the normal's components (the
 *   inverse itself). The page prints the green both rules predict and the green read back at the centre of the quad.
 */
void LightingNormalTests::TestRotatedModelView() {
  host_.PrepareDraw(0xFF303030);

  matrix4_t saved_model_view;
  MatrixCopyMatrix(saved_model_view, host_.GetFixedFunctionModelViewMatrix());

  matrix4_t view;
  TestHost::BuildDefaultXDKModelViewMatrix(view);
  matrix4_t model;
  MatrixSetIdentity(model);
  vector_t rotation = {0.3f, 0.5f, 0.0f, 0.0f};
  MatrixRotate(model, rotation);
  matrix4_t model_view;
  MatrixMultMatrix(model, view, model_view);
  host_.SetFixedFunctionModelViewMatrix(model_view);

  matrix4_t inverse;
  MatrixInvert(model_view, inverse);
  static constexpr float kNormal[3] = {0.0f, 0.0f, -1.0f};
  float a[3] = {0.0f, 0.0f, 0.0f};
  float b[3] = {0.0f, 0.0f, 0.0f};
  for (int j = 0; j < 3; ++j) {
    for (int i = 0; i < 3; ++i) {
      a[j] += kNormal[i] * inverse[j][i];
      b[j] += kNormal[i] * inverse[i][j];
    }
  }
  auto normalize = [](float* v) {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int i = 0; i < 3; ++i) {
      v[i] /= length;
    }
  };
  normalize(a);
  normalize(b);
  const float b_dot = std::fmax(a[0] * b[0] + a[1] * b[1] + a[2] * b[2], 0.0f);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_SHADE_MODEL, NV097_SET_SHADE_MODEL_SMOOTH);
  Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, 0x20001);
  Pushbuffer::Push(NV097_SET_NORMALIZATION_ENABLE, true);
  Pushbuffer::PushF(NV097_SET_LIGHT_INFINITE_DIRECTION, a[0], a[1], a[2]);
  Pushbuffer::End();

  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetNormal(kNormal[0], kNormal[1], kNormal[2]);
  host_.SetVertex(-1.5f, 1.5f, 0.0f, 1.0f);
  host_.SetVertex(1.5f, 1.5f, 0.0f, 1.0f);
  host_.SetVertex(1.5f, -1.5f, 0.0f, 1.0f);
  host_.SetVertex(-1.5f, -1.5f, 0.0f, 1.0f);
  host_.End();

  host_.PBKitBusyWait();
  auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  const uint32_t centre = fb[(host_.GetFramebufferHeight() / 2) * pitch_pixels + host_.GetFramebufferWidth() / 2];

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_NORMALIZATION_ENABLE, false);
  Pushbuffer::PushF(NV097_SET_LIGHT_INFINITE_DIRECTION, 0.0f, 0.0f, 1.0f);
  Pushbuffer::End();
  host_.SetFixedFunctionModelViewMatrix(saved_model_view);

  pb_print("Rotated model-view, N (0, 0, -1)\n");
  pb_print("Rule A (row dots): G %d\n", 255);
  pb_print("Rule B (row sum): G %d\n", static_cast<int>(b_dot * 255.0f + 0.5f));
  pb_print("Centre pixel: 0x%08X (G %d)\n", static_cast<unsigned>(centre), static_cast<int>((centre >> 8) & 0xFF));
  pb_draw_text_screen();

  FinishDraw(kRotatedModelViewTest);
}

std::string LightingNormalTests::MakeTestName(bool set_normal, const float* normal, DrawMode draw_mode) {
  char buf[128] = {0};
  static constexpr const char* kModeSuffix[] = {
      "",
      "-inlinebuf",
      "-inlinearrays",
      "-inlineelements",
  };

  if (!set_normal) {
    snprintf(buf, 127, "NoNormal%s", kModeSuffix[draw_mode]);
  } else {
    snprintf(buf, 127, "Nz_%d%s", (int)(normal[2] * 100), kModeSuffix[draw_mode]);
  }
  return buf;
}
