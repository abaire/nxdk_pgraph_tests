#include "w_param_tests.h"

#include <pbkit/pbkit.h>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_generator.h"
#include "vertex_buffer.h"
#include "xbox_math_matrix.h"

static constexpr char kTexturePerspectiveEnabledSuffix[] = "_tex_persp";
static constexpr const char kTestWGaps[] = "w_gaps";
static constexpr const char kTestWPositiveTriangleStrip[] = "w_pos_strip";
static constexpr const char kTestWNegativeTriangleStrip[] = "w_neg_strip";
static constexpr const char kTestFixedFunctionZeroW[] = "ff_w_zero_";
static constexpr const char kTestFixedFunctionZeroInfW[] = "ff_w_zero_inf_";
static constexpr const char kTestProgZeroInfW[] = "prog_w_zero_inf_";
static constexpr const char kTestRccZeroInfW[] = "rcc_w_zero_inf_";
static constexpr const char kTestCornerW[] = "corner_w_";
static constexpr float kMinW = 5.421011e-20f;
static constexpr float kMaxW = 1.8446744e19f;

static const uint32_t kRccTestVsh[] = {
#include "rcc_clamp_test.vshinc"
};

static std::string AugmentTestName(const std::string &test_name, bool texture_perspective_enable) {
  return test_name + (texture_perspective_enable ? kTexturePerspectiveEnabledSuffix : "");
};

static std::string format_float(float value) {
  char buf[32] = {0};

  if (*(uint32_t *)&value == 0x80000000) {
    // snprintf doesn't handle sign of negative zero
    snprintf(buf, sizeof(buf), "-0.00");
  } else {
    bool simple = (value == 0.0f || (abs(value) >= 0.01f && abs(value) <= 100.0f));
    snprintf(buf, sizeof(buf), simple ? "%.02f" : "%.02e", value);

    char *ptr = strchr(buf, '+');
    if (ptr) {
      memmove(ptr, ptr + 1, strlen(ptr));
    }
  }

  return std::string(buf);
}

static std::string MakeFFZeroWTestName(bool draw_quad, bool texture_perspective_enable) {
  return std::string(kTestFixedFunctionZeroW) + (draw_quad ? "_quad" : "_bitri") +
         (texture_perspective_enable ? kTexturePerspectiveEnabledSuffix : "");
}

static std::string MakeFFZeroInfWTestName(bool draw_quad, float w_multiplier) {
  return std::string(kTestFixedFunctionZeroInfW) + (draw_quad ? "_quad" : "_bitri") + "_w" + format_float(w_multiplier);
}

static std::string MakeProgZeroInfWTestName(bool draw_quad, float w_multiplier) {
  return std::string(kTestProgZeroInfW) + (draw_quad ? "_quad" : "_bitri") + "_w" + format_float(w_multiplier);
}

static std::string MakeRccZeroInfWTestName(float w_multiplier) {
  return std::string(kTestRccZeroInfW) + "_z" + format_float(w_multiplier);
}

//! How the far corner of the CornerW triangles is specified.
enum class CornerWMode {
  //! Fixed function, clip (x, y) = (100, 100) * w, so x / w is always (100, 100).
  FF_SCALED,
  //! Fixed function, clip (x, y) = (100, 100) regardless of w, so x / w grows as w shrinks.
  FF_FIXED,
  //! Passthrough program, screen position (420, 340) regardless of w.
  PROG,
};

static const char *CornerWModeName(CornerWMode mode) {
  switch (mode) {
    case CornerWMode::FF_SCALED:
      return "ff_scaled";
    case CornerWMode::FF_FIXED:
      return "ff_fixed";
    case CornerWMode::PROG:
      return "prog";
  }
  return "?";
}

static std::string MakeCornerWTestName(int mode, float w) {
  return std::string(kTestCornerW) + CornerWModeName(static_cast<CornerWMode>(mode)) + "_w" + format_float(w);
}

static bool IsNegative(float value) { return *(int32_t *)&value < 0; }

// pb_print doesn't print the sign for negative zero floats
static void print_negzero_sign(float value) {
  if (*(uint32_t *)&value == 0x80000000) {
    pb_print("-");
  }
}

static void print_precision_warning() {
  pb_print("\n\nNOTE!\n");
  pb_print("Numerical\ninstability\npossible with\nOpenGL/Vulkan.\n");
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc corner_w_ff_scaled_w1.00
 *   Control for the corner_w_* tests. A fixed function triangle (identity matrices, viewport offset 320, 240, texture
 *   perspective enabled) with two corners at w = 1, screen (120, 100) and (520, 100), and a third corner whose clip
 *   position is (100 * w, 100 * w, 0, w), so it lands at screen (420, 340) for any valid w. The corners are red, green
 *   and blue, modulated by a 4x4 checkerboard texture (white / grey) spanning the triangle.
 *
 * @tc corner_w_ff_scaled_w0.95e-06
 *   As corner_w_ff_scaled_w1.00 with the third corner's w = 2^-20. Comparing the colour and checker run towards the
 *   third corner with the control shows how perspective-correct interpolation treats a very small w.
 *
 * @tc corner_w_ff_scaled_w9.09e-13
 *   As corner_w_ff_scaled_w1.00 with the third corner's w = 2^-40.
 *
 * @tc corner_w_ff_scaled_w5.42e-20
 *   As corner_w_ff_scaled_w1.00 with the third corner's w = 2^-64, the smallest magnitude w the hardware is thought to
 *   keep without clamping.
 *
 * @tc corner_w_ff_scaled_w-0.95e-06
 *   As corner_w_ff_scaled_w1.00 with the third corner's w = -2^-20. x / w is still (100, 100), so a triangle drawn
 *   through screen (420, 340) means the corner is set up from x / w; no triangle, or one reaching the screen edge,
 *   means w <= 0 is clipped or handled by a separate path.
 *
 * @tc corner_w_ff_scaled_w-1.00
 *   As corner_w_ff_scaled_w-0.95e-06 with the third corner's w = -1.
 *
 * @tc corner_w_ff_fixed_w1.00
 *   As corner_w_ff_scaled_w1.00, but the third corner's clip position is (100, 100, 0, w) for every w, so x / w grows
 *   as w shrinks (2^64 * 100 for w = 2^-64). Where the long edges leave the screen shows whether the screen position
 *   is clamped, wrapped or set up some other way.
 *
 * @tc corner_w_ff_fixed_w0.95e-06
 *   As corner_w_ff_fixed_w1.00 with w = 2^-20.
 *
 * @tc corner_w_ff_fixed_w9.09e-13
 *   As corner_w_ff_fixed_w1.00 with w = 2^-40.
 *
 * @tc corner_w_ff_fixed_w5.42e-20
 *   As corner_w_ff_fixed_w1.00 with w = 2^-64.
 *
 * @tc corner_w_ff_fixed_w-0.95e-06
 *   As corner_w_ff_fixed_w1.00 with w = -2^-20 (x / w points up and to the left).
 *
 * @tc corner_w_ff_fixed_w-1.00
 *   As corner_w_ff_fixed_w1.00 with w = -1 (x / w = (-100, -100), screen (220, 140)).
 *
 * @tc corner_w_prog_w1.00
 *   As corner_w_ff_scaled_w1.00, drawn with a passthrough vertex program that outputs the screen positions directly:
 *   the third corner is always at screen (420, 340) with the given w.
 *
 * @tc corner_w_prog_w0.95e-06
 *   As corner_w_prog_w1.00 with w = 2^-20.
 *
 * @tc corner_w_prog_w9.09e-13
 *   As corner_w_prog_w1.00 with w = 2^-40.
 *
 * @tc corner_w_prog_w5.42e-20
 *   As corner_w_prog_w1.00 with w = 2^-64.
 *
 * @tc corner_w_prog_w-0.95e-06
 *   As corner_w_prog_w1.00 with w = -2^-20.
 *
 * @tc corner_w_prog_w-1.00
 *   As corner_w_prog_w1.00 with w = -1.
 */
WParamTests::WParamTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "W param", config) {
  for (auto texture_perspective_enable : {false, true}) {
    auto fullname = [texture_perspective_enable](const std::string &test_name) {
      return AugmentTestName(test_name, texture_perspective_enable);
    };

    tests_[fullname(kTestWGaps)] = [this, texture_perspective_enable]() { TestWGaps(texture_perspective_enable); };
    tests_[fullname(kTestWPositiveTriangleStrip)] = [this, texture_perspective_enable]() {
      TestPositiveWTriangleStrip(texture_perspective_enable);
    };
    tests_[fullname(kTestWNegativeTriangleStrip)] = [this, texture_perspective_enable]() {
      TestNegativeWTriangleStrip(texture_perspective_enable);
    };

    for (auto quad : {false, true}) {
      tests_[MakeFFZeroWTestName(quad, texture_perspective_enable)] = [this, quad, texture_perspective_enable]() {
        TestFixedFunctionZeroW(quad, texture_perspective_enable);
      };
    }
  }

  for (auto quad : {false, true}) {
    for (auto w_multiplier : {0.0f,
                              0.25f,
                              0.5f,
                              1.0f,
                              2.0f,
                              4.0f,
                              INFINITY,
                              -INFINITY,
                              -4.0f,
                              -2.0f,
                              -1.0f,
                              -0.5f,
                              -0.25f,
                              -0.0f,
                              -kMinW * (1048576.0f * kMinW),
                              -kMinW * (32768.0f * kMinW),
                              -kMinW * (512.0f * kMinW),
                              -kMinW * (256.0f * kMinW),
                              -kMinW * (128.0f * kMinW),
                              -kMinW * (64.0f * kMinW)}) {
      tests_[MakeFFZeroInfWTestName(quad, w_multiplier)] = [this, quad, w_multiplier]() {
        this->TestFixedFunctionZeroInfW(quad, w_multiplier);
      };
      tests_[MakeProgZeroInfWTestName(quad, w_multiplier)] = [this, quad, w_multiplier]() {
        this->TestProgZeroInfW(quad, w_multiplier);
      };
      if (!quad) {
        tests_[MakeRccZeroInfWTestName(w_multiplier)] = [this, w_multiplier]() { this->TestRccZeroInfW(w_multiplier); };
      }
    }
  }

  for (auto mode : {CornerWMode::FF_SCALED, CornerWMode::FF_FIXED, CornerWMode::PROG}) {
    for (auto w : {1.0f, 0x1p-20f, 0x1p-40f, 0x1p-64f, -0x1p-20f, -1.0f}) {
      const auto mode_int = static_cast<int>(mode);
      tests_[MakeCornerWTestName(mode_int, w)] = [this, mode_int, w]() { this->TestCornerW(mode_int, w); };
    }
  }
}

void WParamTests::Initialize() {
  TestSuite::Initialize();
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
}

void WParamTests::Deinitialize() {
  triangle_strip_.reset();
  triangles_.reset();
  TestSuite::Deinitialize();
}

void WParamTests::CreateGeometryWGaps() {
  auto fb_width = static_cast<float>(host_.GetFramebufferWidth());
  auto fb_height = static_cast<float>(host_.GetFramebufferHeight());

  const float left = floorf(fb_width / 5.0f);
  const float top = floorf(fb_height / 6.0f);
  const float bottom = top + (fb_height - top * 2.0f);
  const float right = left + (fb_width - left * 2.0f);
  float width = right - left;
  float mid_height = top + (bottom - top) * 0.5f - 4;

  triangle_strip_ = host_.AllocateVertexBuffer(40);

  triangle_strip_->SetPositionIncludesW();
  auto vertex = triangle_strip_->Lock();

  auto add_vertex = [&vertex](float x, float y, float w, float r, float g, float b) {
    vertex->SetPosition(x, y, 0.0, w);
    vertex->SetDiffuse(r, g, b);
    ++vertex;
  };

  float x = left;
  const float inc = width / 14.0f;

  auto add_visible_quad = [add_vertex, &x, mid_height, top, inc](float r, float g, float b) {
    add_vertex(x, mid_height, INFINITY, 0.75, 0.75, 0.75);
    add_vertex(x, top, INFINITY, 1.0, 1.0, 1.0);
    x += inc;
    add_vertex(x, mid_height, INFINITY, 0.5, 0.5, 0.5);
    add_vertex(x, top, INFINITY, r, g, b);
  };

  add_visible_quad(0.0f, 1.0f, 1.0f);

  // Invisible quad with 0 w.
  add_vertex(x, top, 0.0, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 0.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.75f, 0.75f, 0.1f);

  // Invisible quad with 1 > w > 0.
  add_vertex(x, top, 0.9, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 0.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.0f, 1.0f, 0.0f);

  // Invisible quad with w > 1.
  add_vertex(x, top, 10.9, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 0.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.0f, 0.0f, 1.0f);

  // Invisible quad with 0 > w > -1.
  add_vertex(x, top, -0.9, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 0.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.0f, 0.5, 1.0f);

  // Invisible quad with -1 > w.
  add_vertex(x, top, -10.9, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 10.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.5f, 0.5f, 0.5f);

  // Invisible quad with INFINITE w.
  add_vertex(x, top, INFINITY, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, INFINITY, 0.5, 0.0, 0.0);

  add_visible_quad(0.3f, 1.0f, 0.3f);

  triangle_strip_->Unlock();

  triangles_ = triangle_strip_->ConvertFromTriangleStripToTriangles();
  triangles_->Translate(-6.0f, 6.0f + (bottom - top) * 0.5f, 0.0f, 0.0f);
}

void WParamTests::TestWGaps(bool texture_perspective_enable) {
  CreateGeometryWGaps();
  host_.PrepareDraw();

  if (!texture_perspective_enable) {
    host_.SetupControl0(true, false, false);
  }

  host_.SetVertexBuffer(triangle_strip_);
  host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  // Note: This shouldn't strictly be necessary, but at the moment xemu disallows different fill modes for front and
  // back.
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  Pushbuffer::Push(NV097_SET_DIFFUSE_COLOR4I, 0xFFFFFFFF);
  Pushbuffer::End();

  host_.DrawArrays(TestHost::POSITION, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::End();

  host_.SetVertexBuffer(triangles_);
  host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  // Note: This shouldn't strictly be necessary, but at the moment xemu disallows different fill modes for front and
  // back.
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  Pushbuffer::Push(NV097_SET_DIFFUSE_COLOR4I, 0xFFFFFFFF);
  Pushbuffer::End();

  host_.DrawArrays(TestHost::POSITION);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::End();

  pb_printat(5, 0, (char *)"Strip");
  pb_printat(12, 0, (char *)"Tris");
  pb_printat(1, 14, (char *)"0,0");
  pb_printat(15, 18, (char *)"0.9,0");
  pb_printat(1, 23, (char *)"10.9,0");
  pb_printat(15, 28, (char *)"-0.9,0");
  pb_printat(1, 33, (char *)"-10.9,10");
  pb_printat(15, 39, (char *)"inf,inf");
  pb_draw_text_screen();

  host_.SetupControl0();
  FinishDraw(AugmentTestName(kTestWGaps, texture_perspective_enable));
}

void WParamTests::CreateGeometryPositiveWTriangleStrip() {
  auto fb_width = static_cast<float>(host_.GetFramebufferWidth());
  auto fb_height = static_cast<float>(host_.GetFramebufferHeight());

  const float left = floorf(fb_width / 5.0f);
  const float top = floorf(fb_height / 6.0f);
  const float bottom = top + (fb_height - top * 2.0f);
  const float right = left + (fb_width - left * 2.0f);
  float width = right - left;
  float mid_width = left + width * 0.5f;

  triangle_strip_ = host_.AllocateVertexBuffer(6);

  triangle_strip_->SetPositionIncludesW();
  auto vertex = triangle_strip_->Lock();

  auto add_vertex = [&vertex](float x, float y, float w, float r, float g, float b) {
    vertex->SetPosition(x, y, 0.0, w);
    vertex->SetDiffuse(r, g, b);
    ++vertex;
  };

  add_vertex(left, bottom, 0.0f, 0.75f, 0.75f, 0.75f);
  add_vertex(left, top, INFINITY, 0.0f, 1.0f, 0.0f);
  add_vertex(mid_width, bottom, 0.1f, 1.0f, 0.0f, 0.0f);
  add_vertex(mid_width, top, 0.5, 0.0f, 0.0f, 1.0f);
  add_vertex(right, bottom, 1.5, 0.0f, 0.5f, 0.75f);
  add_vertex(right, top, 10.5, 0.7f, 0.9f, 0.2f);
}

void WParamTests::TestPositiveWTriangleStrip(bool texture_perspective_enable) {
  CreateGeometryPositiveWTriangleStrip();
  host_.SetVertexBuffer(triangle_strip_);
  host_.PrepareDraw();
  if (!texture_perspective_enable) {
    host_.SetupControl0(true, false, false);
  }

  host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  host_.SetupControl0();
  FinishDraw(AugmentTestName(kTestWPositiveTriangleStrip, texture_perspective_enable));
}

void WParamTests::CreateGeometryNegativeWTriangleStrip() {
  auto fb_width = static_cast<float>(host_.GetFramebufferWidth());
  auto fb_height = static_cast<float>(host_.GetFramebufferHeight());

  const float left = floorf(fb_width / 5.0f);
  const float top = floorf(fb_height / 6.0f);
  const float bottom = top + (fb_height - top * 2.0f);
  const float right = left + (fb_width - left * 2.0f);
  float width = right - left;
  float mid_width = left + width * 0.5f;

  triangle_strip_ = host_.AllocateVertexBuffer(6);

  triangle_strip_->SetPositionIncludesW();
  auto vertex = triangle_strip_->Lock();

  auto add_vertex = [&vertex](float x, float y, float w, float r, float g, float b) {
    vertex->SetPosition(x, y, 0.0, w);
    vertex->SetDiffuse(r, g, b);
    ++vertex;
  };

  const float w = 1.0f;
  add_vertex(left, bottom, w, 0.75, 0.75, 0.75);
  add_vertex(left, top, w, 1.0, 1.0, 1.0);
  add_vertex(mid_width, bottom, w, 0.5, 0.5, 0.5);
  add_vertex(mid_width, top, w, 0.0f, 1.0f, 0.0f);

  add_vertex(mid_width, top, -0.1, 1.0, 0.0, 0.0);
  add_vertex(right, bottom, w, 0.0, 0.5, 0.5);

  triangle_strip_->Unlock();
}

void WParamTests::TestNegativeWTriangleStrip(bool texture_perspective_enable) {
  CreateGeometryNegativeWTriangleStrip();
  host_.SetVertexBuffer(triangle_strip_);
  host_.PrepareDraw();

  if (!texture_perspective_enable) {
    host_.SetupControl0(true, false, false);
  }

  host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  // Note: This shouldn't strictly be necessary, but at the moment xemu disallows different fill modes for front and
  // back.
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  Pushbuffer::Push(NV097_SET_DIFFUSE_COLOR4I, 0xFFFFFFFF);
  Pushbuffer::End();

  host_.DrawArrays(TestHost::POSITION, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::End();

  host_.SetupControl0();
  FinishDraw(AugmentTestName(kTestWNegativeTriangleStrip, texture_perspective_enable));
}

void WParamTests::TestFixedFunctionZeroW(bool draw_quad, bool texture_perspective_enable) {
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  host_.PrepareDraw(0xFE251135);

  // Generate a distinct texture.
  constexpr uint32_t kTextureSize = 256;
  {
    memset(host_.GetTextureMemory(), 0, host_.GetTextureMemorySize());
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  }

  if (!texture_perspective_enable) {
    host_.SetupControl0(true, false, false);
  }

  {
    const float left = -1.75f;
    const float top = 1.75f;
    const float right = 1.75f;
    const float bottom = -1.75f;
    const auto depth = 0.0f;

    if (draw_quad) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetTexCoord0(0.0f, 0.0f);
      host_.SetVertex(left, top, depth, 0.0f);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      host_.SetVertex(right, bottom, depth, 1.0f);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);
      host_.End();
    } else {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetTexCoord0(0.0f, 0.0f);
      host_.SetVertex(left, top, depth, 0.0f);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      host_.SetVertex(right, bottom, depth, 1.0f);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.End();
    }
  }

  host_.SetupControl0();
  FinishDraw(MakeFFZeroWTestName(draw_quad, texture_perspective_enable));

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void WParamTests::TestFixedFunctionZeroInfW(bool draw_quad, float w_multiplier) {
  host_.SetVertexShaderProgram(nullptr);
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetViewportOffset(320, 240, 0, 0);
  host_.SetViewportScale(0, 0, 0, 0);

  {
    matrix4_t matrix;
    MatrixSetIdentity(matrix);
    host_.SetFixedFunctionModelViewMatrix(matrix);
    host_.SetFixedFunctionProjectionMatrix(matrix);
  }
  host_.PrepareDraw(0xFE251135);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100001);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();
  }

  // Generate a distinct texture.
  constexpr uint32_t kTextureSize = 256;
  {
    memset(host_.GetTextureMemory(), 0, host_.GetTextureMemorySize());
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4, 0xFF00FFFF,
                             0xFFFF0000);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

    host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);
  }

  const float top_left_w = kMinW / w_multiplier;
  const float bottom_right_w = kMaxW * w_multiplier;

  {
    const float left = -80.0f;
    const float top = -80.0f;
    const float right = 80.0f;
    const float bottom = 80.0f;
    const auto depth = 0.0f;

    if (draw_quad) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetTexCoord0(0.0f, 0.0f);
      host_.SetVertex(left * kMinW, top * kMinW, depth, top_left_w);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      host_.SetVertex(right * kMaxW, bottom * kMaxW, depth, bottom_right_w);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);
      host_.End();

      pb_print("Quad ");
    } else {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetTexCoord0(0.0f, 0.0f);
      host_.SetVertex(left * kMinW, top * kMinW, depth, top_left_w);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      host_.SetVertex(right * kMaxW, bottom * kMaxW, depth, bottom_right_w);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.End();
      pb_print("Bitri ");
    }
  }

  pb_print("FixedF");
  pb_printat(1, 0, "W=");
  pb_print("%e / ", kMinW);
  print_negzero_sign(w_multiplier);
  pb_print("%f = ", w_multiplier);
  print_negzero_sign(top_left_w);
  pb_print("%e", top_left_w);
  print_precision_warning();
  pb_printat(15, 11, "W=");
  pb_print("%e * ", kMaxW);
  print_negzero_sign(w_multiplier);
  pb_print("%f = ", w_multiplier);
  print_negzero_sign(bottom_right_w);
  pb_print("%e", bottom_right_w);
  pb_draw_text_screen();

  FinishDraw(MakeFFZeroInfWTestName(draw_quad, w_multiplier));

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void WParamTests::TestProgZeroInfW(bool draw_quad, float w_multiplier) {
  {
    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
  }
  host_.PrepareDraw(0xFE251135);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100001);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();
  }

  // Generate a distinct texture.
  constexpr uint32_t kTextureSize = 256;
  {
    memset(host_.GetTextureMemory(), 0, host_.GetTextureMemorySize());
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4, 0xFF00C0C0,
                             0xFFC00000);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

    host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);
  }

  const float top_left_w = kMinW / w_multiplier;
  const float bottom_right_w = kMaxW * w_multiplier;

  {
    const float left = 160.0f;
    const float top = 70.0f;
    const float right = 480.0f;
    const float bottom = 390.0f;
    const auto depth = 0.0f;

    if (draw_quad) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetTexCoord0(0.0f, 0.0f);
      if (IsNegative(top_left_w)) {
        host_.SetVertex(right, bottom, depth, top_left_w);
      } else {
        host_.SetVertex(left, top, depth, top_left_w);
      }

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      if (IsNegative(bottom_right_w)) {
        host_.SetVertex(left, top, depth, bottom_right_w);
      } else {
        host_.SetVertex(right, bottom, depth, bottom_right_w);
      }

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);
      host_.End();

      pb_print("Quad ");
    } else {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetTexCoord0(0.0f, 0.0f);
      if (IsNegative(top_left_w)) {
        host_.SetVertex(right, bottom, depth, top_left_w);
      } else {
        host_.SetVertex(left, top, depth, top_left_w);
      }

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, kMinW);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, kMinW);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      if (IsNegative(bottom_right_w)) {
        host_.SetVertex(left, top, depth, bottom_right_w);
      } else {
        host_.SetVertex(right, bottom, depth, bottom_right_w);
      }

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, kMaxW);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, kMaxW);

      host_.End();
      pb_print("Bitri ");
    }
  }

  pb_print("Prog");
  pb_printat(1, 0, "W=");
  pb_print("%e / ", kMinW);
  print_negzero_sign(w_multiplier);
  pb_print("%e = ", w_multiplier);
  print_negzero_sign(top_left_w);
  pb_print("%e", top_left_w);
  print_precision_warning();
  pb_printat(15, 11, "W=");
  pb_print("%e * ", kMaxW);
  print_negzero_sign(w_multiplier);
  pb_print("%e = ", w_multiplier);
  print_negzero_sign(bottom_right_w);
  pb_print("%e", bottom_right_w);
  pb_draw_text_screen();

  FinishDraw(MakeProgZeroInfWTestName(draw_quad, w_multiplier));

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void WParamTests::TestRccZeroInfW(float w_multiplier) {
  {
    auto shader = std::make_shared<VertexShaderProgram>();
    shader->SetShader(kRccTestVsh, sizeof(kRccTestVsh));
    host_.SetVertexShaderProgram(shader);
  }
  host_.PrepareDraw(0xFE251135);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100001);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();

    host_.SetTextureStageEnabled(0, false);
    host_.SetShaderStageProgram(TestHost::STAGE_NONE);
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
    host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);
  }

  const float top_left_z = kMinW / w_multiplier;
  const float bottom_right_z = kMaxW * w_multiplier;

  {
    const float left = 160.0f;
    const float top = 70.0f;
    const float right = 480.0f;
    const float bottom = 390.0f;

    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);

    host_.SetDiffuse(1.0f, 0.0f, 0.0f);
    if (IsNegative(top_left_z)) {
      host_.SetVertex(-left * kMinW, -top * kMinW, top_left_z, 1.0f);
    } else {
      host_.SetVertex(left * kMinW, top * kMinW, top_left_z, 1.0f);
    }

    host_.SetDiffuse(1.0f, 1.0f, 0.0f);
    host_.SetVertex(right * kMinW, top * kMinW, kMinW, 1.0f);

    host_.SetDiffuse(0.0f, 1.0f, 1.0f);
    host_.SetVertex(left * kMinW, bottom * kMinW, kMinW, 1.0f);

    host_.SetDiffuse(0.0f, 1.0f, 0.0f);
    if (IsNegative(bottom_right_z)) {
      host_.SetVertex(-right * kMaxW, -bottom * kMaxW, bottom_right_z, 1.0f);
    } else {
      host_.SetVertex(right * kMaxW, bottom * kMaxW, bottom_right_z, 1.0f);
    }

    host_.SetDiffuse(0.0f, 1.0f, 1.0f);
    host_.SetVertex(left * kMaxW, bottom * kMaxW, kMaxW, 1.0f);

    host_.SetDiffuse(1.0f, 1.0f, 0.0f);
    host_.SetVertex(right * kMaxW, top * kMaxW, kMaxW, 1.0f);

    host_.End();
  }

  pb_print("RCC calculates 1/Z and multiplies");
  pb_printat(1, 0, "Z=");
  pb_print("%e / ", kMinW);
  print_negzero_sign(w_multiplier);
  pb_print("%e = ", w_multiplier);
  print_negzero_sign(top_left_z);
  pb_print("%e", top_left_z);
  print_precision_warning();
  pb_printat(15, 11, "Z=");
  pb_print("%e * ", kMaxW);
  print_negzero_sign(w_multiplier);
  pb_print("%e = ", w_multiplier);
  print_negzero_sign(bottom_right_z);
  pb_print("%e", bottom_right_z);
  pb_draw_text_screen();

  FinishDraw(MakeRccZeroInfWTestName(w_multiplier));

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void WParamTests::TestCornerW(int mode_int, float w) {
  const auto mode = static_cast<CornerWMode>(mode_int);
  const bool fixed_function = mode != CornerWMode::PROG;

  if (fixed_function) {
    host_.SetVertexShaderProgram(nullptr);
    host_.SetViewportOffset(320, 240, 0, 0);
    host_.SetViewportScale(0, 0, 0, 0);

    matrix4_t matrix;
    MatrixSetIdentity(matrix);
    host_.SetFixedFunctionModelViewMatrix(matrix);
    host_.SetFixedFunctionProjectionMatrix(matrix);
  } else {
    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
  }
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.PrepareDraw(0xFE251135);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100001);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();
  }

  // A 4x4 checkerboard over the whole triangle.
  static constexpr uint32_t kTextureSize = 32;
  {
    memset(host_.GetTextureMemory(), 0, kTextureSize * kTextureSize * 4);
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4, 0xFFFFFFFF,
                             0xFF808080, kTextureSize / 4);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0(TestHost::SRC_TEX0, false, false, TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  }

  {
    const auto depth = 0.0f;
    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);

    host_.SetDiffuse(1.0f, 0.0f, 0.0f);
    host_.SetTexCoord0(0.0f, 0.0f);
    if (fixed_function) {
      host_.SetVertex(-200.0f, -140.0f, depth, 1.0f);
    } else {
      host_.SetVertex(120.0f, 100.0f, depth, 1.0f);
    }

    host_.SetDiffuse(0.0f, 1.0f, 0.0f);
    host_.SetTexCoord0(kTextureSize, 0.0f);
    if (fixed_function) {
      host_.SetVertex(200.0f, -140.0f, depth, 1.0f);
    } else {
      host_.SetVertex(520.0f, 100.0f, depth, 1.0f);
    }

    host_.SetDiffuse(0.0f, 0.0f, 1.0f);
    host_.SetTexCoord0(kTextureSize * 0.5f, kTextureSize);
    switch (mode) {
      case CornerWMode::FF_SCALED:
        host_.SetVertex(100.0f * w, 100.0f * w, depth, w);
        break;
      case CornerWMode::FF_FIXED:
        host_.SetVertex(100.0f, 100.0f, depth, w);
        break;
      case CornerWMode::PROG:
        host_.SetVertex(420.0f, 340.0f, depth, w);
        break;
    }

    host_.End();
  }

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  const auto name = MakeCornerWTestName(mode_int, w);
  pb_print("%s\n", name.c_str());
  switch (mode) {
    case CornerWMode::FF_SCALED:
      pb_print("FF, far corner clip xy = (100, 100) * w\n");
      break;
    case CornerWMode::FF_FIXED:
      pb_print("FF, far corner clip xy = (100, 100)\n");
      break;
    case CornerWMode::PROG:
      pb_print("Prog, far corner screen xy = (420, 340)\n");
      break;
  }
  pb_print("far corner w = %e\n", w);
  pb_draw_text_screen();

  FinishDraw(name);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}
