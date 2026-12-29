#include "point_size_tests.h"

#include <xbox_math_d3d.h>
#include <xbox_math_matrix.h>

#include <memory>

#include "shaders/passthrough_vertex_shader.h"
#include "texture_generator.h"

// clang-format off
static const uint32_t kPtsColorShader[] = {
#include "passthrough_diffuse_from_point_size_mul_const.vshinc"
};
// clang-format on

struct TestConfig {
  const char* name;
  bool point_smooth_enabled;
  int point_size_increment;
  bool use_shader;
};

static const TestConfig testConfigs[]{
    {"PointSmoothOn_01_FF", true, 1, false},  {"PointSmoothOff_01_FF", false, 1, false},
    {"PointSmoothOn_04_FF", true, 4, false},  {"PointSmoothOff_04_FF", false, 4, false},
    {"PointSmoothOn_08_FF", true, 8, false},  {"PointSmoothOff_08_FF", false, 8, false},
    {"PointSmoothOn_16_FF", true, 16, false}, {"PointSmoothOff_16_FF", false, 16, false},
    {"PointSmoothOn_01_VS", true, 1, true},   {"PointSmoothOff_01_VS", false, 1, true},
    {"PointSmoothOn_04_VS", true, 4, true},   {"PointSmoothOff_04_VS", false, 4, true},
    {"PointSmoothOn_08_VS", true, 8, true},   {"PointSmoothOff_08_VS", false, 8, true},
    {"PointSmoothOn_16_VS", true, 16, true},  {"PointSmoothOff_16_VS", false, 16, true},
};

static const char kLargestValueTest[] = "LargestPointSize";
static const char kSmallestValueTest[] = "SmallestPointSize";
static const char kVertexShaderPointSizeTest[] = "VSPointSize";
static const char kPointSizeInsideBeginEndTest[] = "InsideBeginEnd";
static const char kPointParamsFixedFunctionTest[] = "PointParams_FF";
static const char kVertexShaderPointSizeClampPage[] = "VSPointSize_Clamp";
static const char kPointEdgesTest[] = "PointEdges";

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc PointSmoothOn_01_FF
 *   Renders points using the fixed function pipeline with point smoothing enabled. Point size starts at 0 and increases
 *   by 1 per point starting at the upper left point.
 *
 * @tc PointSmoothOff_01_FF
 *   Renders points using the fixed function pipeline with point smoothing disabled. Point size starts at 0 and
 * increases by 1 per point starting at the upper left point.
 *
 * @tc PointSmoothOn_04_FF
 *   Renders points using the fixed function pipeline with point smoothing enabled. Point size starts at 0 and increases
 *   by 4 per point starting at the upper left point.
 *
 * @tc PointSmoothOff_04_FF
 *   Renders points using the fixed function pipeline with point smoothing disabled. Point size starts at 0 and
 * increases by 4 per point starting at the upper left point.
 *
 * @tc PointSmoothOn_08_FF
 *   Renders points using the fixed function pipeline with point smoothing enabled. Point size starts at 0 and increases
 *   by 8 per point starting at the upper left point.
 *
 * @tc PointSmoothOff_08_FF
 *   Renders points using the fixed function pipeline with point smoothing disabled. Point size starts at 0 and
 * increases by 8 per point starting at the upper left point.
 *
 * @tc PointSmoothOn_16_FF
 *   Renders points using the fixed function pipeline with point smoothing enabled. Point size starts at 0 and increases
 *   by 16 per point starting at the upper left point.
 *
 * @tc PointSmoothOff_16_FF
 *   Renders points using the fixed function pipeline with point smoothing disabled. Point size starts at 0 and
 * increases by 16 per point starting at the upper left point.
 *
 * @tc PointSmoothOn_01_VS
 *   Renders points using a programmable shader with point smoothing enabled. Point size starts at 0 and increases
 *   by 1 per point starting at the upper left point.
 *
 * @tc PointSmoothOff_01_VS
 *   Renders points using a programmable shader with point smoothing disabled. Point size starts at 0 and increases
 *   by 1 per point starting at the upper left point.
 *
 * @tc PointSmoothOn_04_VS
 *   Renders points using a programmable shader with point smoothing enabled. Point size starts at 0 and increases
 *   by 1 per point starting at the upper left point.
 *
 * @tc PointSmoothOff_04_VS
 *   Renders points using a programmable shader with point smoothing disabled. Point size starts at 0 and increases
 *   by 1 per point starting at the upper left point.
 *
 * @tc PointSmoothOn_08_VS
 *   Renders points using a programmable shader with point smoothing enabled. Point size starts at 0 and increases
 *   by 8 per point starting at the upper left point.
 *
 * @tc PointSmoothOff_08_VS
 *   Renders points using a programmable shader with point smoothing disabled. Point size starts at 0 and increases
 *   by 8 per point starting at the upper left point.
 *
 * @tc PointSmoothOn_16_VS
 *   Renders points using a programmable shader with point smoothing enabled. Point size starts at 0 and increases
 *   by 16 per point starting at the upper left point.
 *
 * @tc PointSmoothOff_16_VS
 *   Renders points using a programmable shader with point smoothing disabled. Point size starts at 0 and increases
 *   by 16 per point starting at the upper left point.
 *
 * @tc LargestPointSize_FF
 *   Using the fixed function pipeline:
 *     Top row renders a single point with a point size of 1 pixel (8), then a huge value with ~0x1FF set.
 *     Bottom row renders a single point with a point size of 511 (0x1FF), then a huge value with ~0x1FF set.
 *     64 pixel ruler quads are rendered near the huge value points.
 *     Demonstrates that values larger than 0x1FF are completely ignored rather than masked.
 *
 * @tc LargestPointSize_VS
 *   Using the programmable pipeline:
 *     Top row renders a single point with a point size of 1 pixel (8), then a huge value with ~0x1FF set.
 *     Bottom row renders a single point with a point size of 511 (0x1FF), then a huge value with ~0x1FF set.
 *     64 pixel ruler quads are rendered near the huge value points.
 *     Demonstrates that values larger than 0x1FF are completely ignored rather than masked.
 *
 * @tc SmallestPointSize_FF
 *   Using the fixed function pipeline, render points sized 0 - 1 with point params and smoothing off.
 *
 * @tc SmallestPointSize_VS
 *   Using the programmable pipeline, render points sized 0 - 1 with point params enabled and smoothing off.
 *
 * @tc VSPointSize
 *   Using the programmable pipeline, renders two rows with a point using immediate mode (SET_POINT_SIZE) followed by a
 *   DrawArrays with a configured point size (v6) parameter. Then renders another two rows with point params enabled
 *   with a constant scale factor.
 *   Demonstrates that point size is entirely governed by SET_POINT_SIZE when point params is disabled and that it is
 *   not possible for the vertex shader to influence point size. Further demonstrates that point size is entirely
 *   goverened by oPts if point params are enabled.
 *
 *   A second image, VSPointSize_Clamp, draws white points with point params enabled and point smoothing disabled,
 *   their oPts (3, 31, 33, 62.5, 63, 63.875, 64, 100) printed above each column. Below each point is its drawn width x
 *   height in pixels, counted from the framebuffer along the row and column through the point's position. Row 1 uses
 *   scale factor A 1, size range 64 and min size 1. Row 2 uses A 0.25, size range 8 and min size 16. Row 3 repeats
 *   row 2 with every point moved +0.5 px in x and y.
 *   Rows 1 and 2 are identical (4x4, 32x32, 34x34, 62x62, then 64x64 for 63 and up): the point params scale factor,
 *   size range and min size do not affect oPts. Row 3 reads 3x3, 31x31, 33x33, then 63x63 for 62.5 and up. Sizes
 *   above 63.875 (the largest SET_POINT_SIZE value, 0x1FF) are clamped to it. The pixel count of a point depends on
 *   its sub-pixel position: at whole-pixel positions an odd size covers one extra column and row, and 62.5 covers 62.
 *
 * @tc InsideBeginEnd
 *   Using the fixed function pipeline with point smoothing and point params disabled, tests whether
 *   NV097_SET_POINT_SIZE is honored when sent between NV097_SET_BEGIN_END(POINTS) and NV097_SET_BEGIN_END(END).
 *   Rows from top to bottom:
 *     1. SET_POINT_SIZE(32px) before BEGIN. Reference; expected to be 32px.
 *     2. SET_POINT_SIZE(4px) before BEGIN, SET_POINT_SIZE(32px) after BEGIN and before the vertex. 4px if the in-block
 *        method is ignored, 32px if it is honored.
 *     3. A point rendered with no SET_POINT_SIZE at all. 4px if the in-block method from row 2 was discarded, 32px if
 *        it was latched (immediately or deferred until END).
 *     4. SET_POINT_SIZE(4px) before BEGIN, then two vertices within a single BEGIN/END with SET_POINT_SIZE(32px)
 *        between them. Both 4px if the in-block method is ignored, 4px then 32px if it is honored per-vertex.
 *     5. SET_POINT_SIZE(16px) before BEGIN. Expected to be 16px, verifying that state is not corrupted by the previous
 *        rows.
 *
 * @tc PointParams_FF
 *   Using the fixed function pipeline with point params enabled (scale factors B and C 0) and point smoothing disabled,
 *   measures the point size produced by each combination of scale factor A, size range, min size, scale bias and
 *   NV097_SET_POINT_SIZE listed in the table. Each row draws 16 points whose X positions step through one pixel in
 *   1/16 px increments and prints their mean drawn width, read back from the framebuffer.
 *   The widths follow clamp(range * (1 / sqrt(A) + bias) + min, min, min + range), capped at 63.875 px, with the
 *   result slightly low for larger sizes: A 1 and range 16 reads 15.9375, A 4 reads 7.9375, A 16 reads 3.9375, A 2
 *   reads 11.3125. A min size of 2 adds 2 (9.9375), and A 0.25 is clamped to min + range (18.0625). Scale bias is added
 *   to 1 / sqrt(A) before the range scale: +0.25 reads 13.9375 and -0.25 reads 5.9375. SET_POINT_SIZE has no effect
 *   (9.9375 with 50 px). Range 0 draws the min size (8.0000), and nothing when the min size is also 0. A 1 with range
 *   64 reads 63.5625, below the 63.875 cap; with min size 4 it is capped (63.9375), as is a min size of 70 with range
 * 0.
 *
 * @tc PointEdges
 *   With point smoothing off, does a point whose edge lies exactly on a pixel centre cover that pixel, and does the
 *   answer differ between the left and right (top and bottom) edge, between whole, quarter and half pixel positions, or
 *   between the size coming from oPts and from NV097_SET_POINT_SIZE?
 *   Draws 16 white points: one row each for a vertex program (passthrough) writing oPts 3 and 4 with point params on
 *   (A 1, size range 64, min size 1), and for the fixed function pipeline with point params off and SET_POINT_SIZE 24
 *   and 32 (3 and 4 px). The fixed function rows use identity model view and projection matrices and a viewport offset
 *   of 0, so both paths put the point centre exactly at the given position. Columns place the centre at (X + f, Y + f)
 *   with f = 0, 0.25, 0.5 and 0.75. Taking pixel centres at +0.5, the edges fall exactly on pixel centres for 3 px at
 *   f = 0 and for 4 px at f = 0.5, and nowhere else.
 *   The table gives, per point, the first and last covered column relative to X (along row Y) and the first and last
 *   covered row relative to Y (along column X), read back from the framebuffer.
 *   The oPts and SET_POINT_SIZE rows are identical, and columns and rows always match. 3 px reads -2+1 at f = 0 (4 px
 *   wide: the pixels on both edges are covered) and -1+1 at 0.25, 0.5 and 0.75. 4 px reads -2+1 at f = 0, 0.25 and 0.5
 *   and -1+2 at 0.75; at 0.5 the pixel on the left (top) edge is covered and the one on the right (bottom) edge is not.
 */
PointSizeTests::PointSizeTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Point size", config) {
  for (auto testConfig : testConfigs) {
    tests_[testConfig.name] = [this, testConfig]() {
      Test(testConfig.name, testConfig.point_smooth_enabled, testConfig.point_size_increment, testConfig.use_shader);
    };
  }

  for (auto use_shader : {false, true}) {
    std::string name = kLargestValueTest;
    name += use_shader ? "_VS" : "_FF";
    tests_[name] = [this, name, use_shader]() { TestLargestPointSize(name, use_shader); };

    name = kSmallestValueTest;
    name += use_shader ? "_VS" : "_FF";
    tests_[name] = [this, name, use_shader]() { TestSmallestPointSize(name, use_shader); };
  }

  tests_[kVertexShaderPointSizeTest] = [this]() { TestVertexShaderPointSize(); };
  tests_[kPointSizeInsideBeginEndTest] = [this]() { TestPointSizeInsideBeginEnd(); };
  tests_[kPointParamsFixedFunctionTest] = [this]() { TestPointParamsFixedFunction(); };
  tests_[kPointEdgesTest] = [this]() { TestPointEdges(); };
}

void PointSizeTests::Initialize() {
  TestSuite::Initialize();

  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::End();
}

template <typename RenderPointCB>
static void RenderPoints(RenderPointCB&& on_render_point, int x_inc, int y_inc) {
  float red = 0.1f;
  for (auto y = 100; y < 480; y += y_inc) {
    float blue = 0.1f;
    for (auto x = 20; x < 640; x += x_inc) {
      on_render_point(static_cast<float>(x), static_cast<float>(y), 0.5f, red, 0.65f, blue);
      blue += 0.1f;
    }

    red += 0.1f;
  }
}

void PointSizeTests::Test(const std::string& name, bool point_smooth_enabled, int point_size_increment,
                          bool use_shader) {
  if (use_shader) {
    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
  } else {
    host_.SetVertexShaderProgram(nullptr);
  }

  host_.PrepareDraw(0xFF222322);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, point_smooth_enabled);
    Pushbuffer::End();
  }

  uint32_t point_size = 0;
  auto on_render_point = [this, use_shader, &point_size, point_size_increment](float x, float y, float z, float red,
                                                                               float green, float blue) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SIZE, point_size);
    point_size += point_size_increment;
    Pushbuffer::End();

    host_.Begin(TestHost::PRIMITIVE_POINTS);

    host_.SetDiffuse(red, green, blue);

    vector_t screen_point{x, y, z, 1.f};
    if (!use_shader) {
      vector_t transformed;
      host_.UnprojectPoint(transformed, screen_point);
      VectorCopyVector(screen_point, transformed);
    }
    host_.SetVertex(screen_point);

    host_.End();
  };

  int x_inc = 40;
  int y_inc = 30;
  if (point_size_increment > 1) {
    x_inc = 64;
    y_inc = 64;
  }
  RenderPoints(on_render_point, x_inc, y_inc);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
    Pushbuffer::End();
  }

  pb_print("%s\n", name.c_str());
  pb_draw_text_screen();
  FinishDraw(name);
}

void PointSizeTests::TestLargestPointSize(const std::string& name, bool use_shader) {
  if (use_shader) {
    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
  } else {
    host_.SetVertexShaderProgram(nullptr);
  }

  // Anything over 0x1FF is silently ignored, even values passing a 0x1FF mask are discarded.
  static constexpr uint32_t kLargePointSize = 0x2F0;

  host_.PrepareDraw(0xFF444444);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
    Pushbuffer::End();
  }

  static constexpr float kRulerOffset = 2.f;
  static constexpr float kRulerSize = 2.f;
  static constexpr float kMaxPointSize = 64.f;

  auto draw = [this, use_shader](float cy) {
    float cx = floorf((host_.GetFramebufferWidthF() - kMaxPointSize) / 3.f);

    auto draw_point = [this, use_shader](float cx, float cy) {
      host_.Begin(TestHost::PRIMITIVE_POINTS);

      vector_t screen_point{cx, cy, 1.f, 1.f};
      if (!use_shader) {
        vector_t transformed;
        host_.UnprojectPoint(transformed, screen_point);
        VectorCopyVector(screen_point, transformed);
      }
      host_.SetVertex(screen_point);

      host_.End();
    };

    host_.SetDiffuse(0xFFBBBBBB);
    draw_point(cx, cy);

    host_.SetDiffuse(0xFF00BB00);
    cx *= 2.f;
    float left = cx - (kMaxPointSize * 0.5f);
    float top = cy - (kMaxPointSize * 0.5f);

    if (!use_shader) {
      host_.DrawScreenQuad(left, top, left + kMaxPointSize, top + kMaxPointSize, 1.f);
      host_.DrawScreenQuad(left - (kRulerOffset + kRulerSize), top, left - kRulerOffset, top + kMaxPointSize, 1.f);
      host_.DrawScreenQuad(left, top - (kRulerOffset + kRulerSize), left + kMaxPointSize, top - kRulerOffset, 1.f);
    } else {
      auto draw_rect = [this](float left, float top, float right, float bottom) {
        host_.SetVertex(left, top, 1.f);
        host_.SetVertex(right, top, 1.f);
        host_.SetVertex(right, bottom, 1.f);
        host_.SetVertex(left, bottom, 1.f);
      };

      host_.Begin(TestHost::PRIMITIVE_QUADS);
      draw_rect(left, top, left + kMaxPointSize, top + kMaxPointSize);
      draw_rect(left - (kRulerOffset + kRulerSize), top, left - kRulerOffset, top + kMaxPointSize);
      draw_rect(left, top - (kRulerOffset + kRulerSize), left + kMaxPointSize, top - kRulerOffset);
      host_.End();
    }

    host_.SetDiffuse(0xFFFFFFFF);

    {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_POINT_SIZE, kLargePointSize);
      Pushbuffer::End();
    }
    draw_point(cx, cy);
  };

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SIZE, 0x08);
    Pushbuffer::End();
  }
  float cy = floorf((host_.GetFramebufferHeightF() - kMaxPointSize) / 3.f);
  draw(cy);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SIZE, 0x1FF);
    Pushbuffer::End();
  }
  draw(cy * 2);

  pb_print("%s\n", name.c_str());
  pb_print("Point size 0x%08X\n", kLargePointSize);

  pb_draw_text_screen();
  FinishDraw(name);
}

void PointSizeTests::TestSmallestPointSize(const std::string& name, bool use_shader) {
  if (use_shader) {
    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
  } else {
    host_.SetVertexShaderProgram(nullptr);
  }

  host_.PrepareDraw(0xFF444444);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, use_shader);
    Pushbuffer::End();
  }

  auto draw_point = [this, use_shader](float cx, float cy, uint32_t point_size) {
    if (use_shader) {
      auto buffer = host_.AllocateVertexBuffer(1);
      auto vertex = buffer->Lock();
      vertex->SetPointSize(static_cast<float>(point_size) / 8.f);
      vertex->SetPosition(cx, cy, 1.f);
      buffer->Unlock();

      host_.SetVertexBuffer(buffer);
      host_.DrawArrays(TestHost::POSITION | TestHost::POINT_SIZE, TestHost::PRIMITIVE_POINTS);
      TestHost::PBKitBusyWait();
    } else {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_POINT_SIZE, point_size);
      Pushbuffer::End();
      host_.Begin(TestHost::PRIMITIVE_POINTS);
      vector_t screen_point{cx, cy, 1.f, 1.f};
      vector_t transformed;
      host_.UnprojectPoint(transformed, screen_point);
      VectorCopyVector(screen_point, transformed);
      host_.SetVertex(screen_point);
      host_.End();
    }
  };

  host_.SetDiffuse(0xFFFFFFFF);

  static constexpr float kMargin = 16.f;
  static constexpr float kTop = 240.f;

  float left = kMargin;
  float increment = floorf((host_.GetFramebufferWidthF() - (kMargin * 2.f) - 8.f) / 7.f);

  for (uint32_t i = 0; i <= 8; ++i) {
    draw_point(left, kTop, i);
    left += increment;
  }

  pb_print("%s\n", name.c_str());
  pb_print("Fractional point sizes 0-8\n");

  pb_draw_text_screen();
  FinishDraw(name);
}

void PointSizeTests::TestVertexShaderPointSize() {
  auto passthroughShader = std::make_shared<PassthroughVertexShader>();
  auto shader = std::make_shared<PassthroughVertexShader>();
  shader->SetShader(kPtsColorShader, sizeof(kPtsColorShader));
  static constexpr float kPointSizeToColor = 1.f / 64.f;
  shader->SetUniformF(120 - PassthroughVertexShader::kShaderUserConstantOffset, kPointSizeToColor, kPointSizeToColor,
                      kPointSizeToColor, 1);

  host_.PrepareDraw(0xFF444444);

  auto draw = [this, &passthroughShader, &shader](float y, float immediate_size, float ia_size) {
    {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_POINT_SIZE, static_cast<uint32_t>(immediate_size * 8.f));
      Pushbuffer::End();
    }

    host_.SetVertexShaderProgram(passthroughShader);

    host_.SetDiffuse(0xFFFF0000);
    host_.Begin(TestHost::PRIMITIVE_POINTS);
    vector_t screen_point{128.f, y, 1.f, 1.f};
    host_.SetVertex(screen_point);
    host_.End();

    // Draw another point using inline arrays.
    auto buffer = host_.AllocateVertexBuffer(1);
    auto vertex = buffer->Lock();
    vertex->SetPointSize(ia_size);
    vertex->SetPosition(400.f, y, 1.f);
    buffer->Unlock();

    host_.SetVertexShaderProgram(shader);

    host_.SetVertexBuffer(buffer);
    host_.DrawArrays(TestHost::POSITION | TestHost::POINT_SIZE, TestHost::PRIMITIVE_POINTS);
    TestHost::PBKitBusyWait();
  };

  static constexpr auto kLeftX = 1;
  static constexpr auto kRightX = 24;

  auto text_row = 5;
  auto draw_y = 150.f;
  static constexpr int kIncRow = 2;
  static constexpr float kIncY = 60.f;

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
    Pushbuffer::End();

    pb_printat(text_row, kLeftX, "30 px");
    pb_printat(text_row, kRightX, "2 px");
    draw(draw_y, 30.f, 2.f);
    text_row += kIncRow;
    draw_y += kIncY;

    pb_printat(text_row, kLeftX, "10 px");
    pb_printat(text_row, kRightX, "50 px");
    draw(draw_y, 10.f, 50.f);
  }

  text_row += kIncRow;
  pb_printat(text_row++, 0, "Scale 1x");
  draw_y += kIncY + 16.f;

  {
    static constexpr float kSizeRange = 64.f;
    static constexpr float kScaleBias = 0.f;
    static constexpr float kMinSize = 1.f;

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, true);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_A, 1.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_B, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_C, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE, kSizeRange);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_1, kSizeRange);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_2, kSizeRange);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_BIAS, kScaleBias);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_MIN_SIZE, kMinSize);
    Pushbuffer::End();

    pb_printat(text_row, kLeftX, "30 px");
    pb_printat(text_row, kRightX, "2 px");
    draw(draw_y, 30.f, 2.f);
    text_row += kIncRow;
    draw_y += kIncY;

    Pushbuffer::Begin();
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_A, 0.25f);
    Pushbuffer::End();
    pb_printat(text_row++, kLeftX, "Scale 2x");

    pb_printat(text_row, kLeftX, "10 px");
    pb_printat(text_row, kRightX, "25 px");
    draw(draw_y, 10.f, 25.f);
  }

  pb_printat(0, 0, "%s\n", kVertexShaderPointSizeTest);
  pb_printat(1, 26, "IA color = iPts / 64\n");
  pb_printat(3, 6, "Immediate");
  pb_printat(3, 32, "Inline Array");

  pb_draw_text_screen();
  FinishDraw(kVertexShaderPointSizeTest);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::End();

  TestVertexShaderPointSizeClamp();
}

void PointSizeTests::TestPointSizeInsideBeginEnd() {
  host_.SetVertexShaderProgram(nullptr);
  host_.PrepareDraw(0xFF444444);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::End();

  auto draw_point = [this](float x, float y) {
    vector_t screen_point{x, y, 1.f, 1.f};
    vector_t transformed;
    host_.UnprojectPoint(transformed, screen_point);
    host_.SetVertex(transformed);
  };

  // Rows are vertically centered on text rows 3, 5, 7, 9, 11 (Y = 25 + 25 * row + 8).
  auto row_center = [](int text_row) { return 33.f + 25.f * static_cast<float>(text_row); };

  static constexpr float kPointX = 480.f;
  static constexpr float kSecondPointX = 560.f;
  static constexpr float kSmallSize = 4.f;
  static constexpr float kMedSize = 8.f;
  static constexpr float kLargeSize = 32.f;

  host_.SetDiffuse(0xFFFFFFFF);

  // 1. Reference
  host_.SetPointSize(kLargeSize);
  host_.Begin(TestHost::PRIMITIVE_POINTS);
  draw_point(kPointX, row_center(3));
  host_.End();

  // 2. Point size sent inside the BEGIN/END block.
  host_.SetDiffuse(0xFF00FF00);
  host_.SetPointSize(kSmallSize);
  host_.Begin(TestHost::PRIMITIVE_POINTS);
  host_.SetPointSize(kLargeSize);
  draw_point(kPointX, row_center(5));
  host_.End();

  // 3. No point size update; shows whether the in-block value from row 2 was retained.
  host_.SetDiffuse(0xFF00FFFF);
  host_.Begin(TestHost::PRIMITIVE_POINTS);
  draw_point(kPointX, row_center(7));
  host_.End();

  // 4. Point size sent between two vertices within one block.
  host_.SetDiffuse(0xFFFFFF00);
  host_.SetPointSize(kMedSize);
  host_.Begin(TestHost::PRIMITIVE_POINTS);
  draw_point(kPointX, row_center(9));
  host_.SetPointSize(kLargeSize);
  draw_point(kSecondPointX, row_center(9));
  host_.End();

  // 5. Sanity check that subsequent out-of-block updates still work.
  host_.SetDiffuse(0xFFFF00FF);
  host_.SetPointSize(16.f);
  host_.Begin(TestHost::PRIMITIVE_POINTS);
  draw_point(kPointX, row_center(11));
  host_.End();

  host_.SetPointSize(1.f);

  pb_printat(0, 0, "%s", kPointSizeInsideBeginEndTest);
  pb_printat(3, 0, "32 before BEGIN");
  pb_printat(5, 0, "4 before BEGIN, 32 inside");
  pb_printat(7, 0, "No SET_POINT_SIZE");
  pb_printat(9, 0, "8 before BEGIN, 32 inside 2 pts");
  pb_printat(11, 0, "16 before BEGIN");

  pb_printat(14, 0, "SET_POINT_SIZE is ignored inside BEGIN/END block");
  pb_draw_text_screen();

  FinishDraw(kPointSizeInsideBeginEndTest);
}

void PointSizeTests::TestVertexShaderPointSizeClamp() {
  static constexpr float kSizes[] = {3.f, 31.f, 33.f, 62.5f, 63.f, 63.875f, 64.f, 100.f};
  static constexpr uint32_t kNumSizes = sizeof(kSizes) / sizeof(kSizes[0]);
  static constexpr uint32_t kBackground = 0xFF444444;
  // Point centres; text column c is at X = 20 + 10c and text row r at Y = 25 + 25r.
  static constexpr uint32_t kFirstX = 50;
  static constexpr uint32_t kSpacingX = 76;
  static constexpr int kSizeTextRow = 3;
  // Half of the scan window around each point; less than the distance to the next point's edge.
  static constexpr uint32_t kScanRadius = 40;

  struct Row {
    uint32_t y;
    int result_text_row;
    float scale_factor_a;
    float size_range;
    float min_size;
    float subpixel_offset;
  };
  static constexpr Row kRows[] = {
      {150, 7, 1.f, 64.f, 1.f, 0.f},
      {255, 11, 0.25f, 8.f, 16.f, 0.f},
      {360, 15, 0.25f, 8.f, 16.f, 0.5f},
  };

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.PrepareDraw(kBackground);

  for (auto& row : kRows) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, true);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_A, row.scale_factor_a);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_B, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_C, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE, row.size_range);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_1, row.size_range);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_2, row.size_range);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_BIAS, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_MIN_SIZE, row.min_size);
    Pushbuffer::End();

    auto buffer = host_.AllocateVertexBuffer(kNumSizes);
    {
      auto vertex = buffer->Lock();
      for (uint32_t i = 0; i < kNumSizes; ++i, ++vertex) {
        const float x = static_cast<float>(kFirstX + kSpacingX * i) + row.subpixel_offset;
        const float y = static_cast<float>(row.y) + row.subpixel_offset;
        vertex->SetPosition(x, y, 1.f);
        vertex->SetDiffuse(1.f, 1.f, 1.f, 1.f);
        vertex->SetPointSize(kSizes[i]);
      }
      buffer->Unlock();
    }
    host_.SetVertexBuffer(buffer);
    host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE | TestHost::POINT_SIZE, TestHost::PRIMITIVE_POINTS);
  }

  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    auto drawn = [fb, pitch_pixels](uint32_t x, uint32_t y) { return fb[y * pitch_pixels + x] != kBackground; };
    for (uint32_t i = 0; i < kNumSizes; ++i) {
      const uint32_t x = kFirstX + kSpacingX * i;
      const int column = static_cast<int>((x - 20) / 10) - 3;
      char label[16];
      snprintf(label, sizeof(label), "%6.3f", kSizes[i]);
      pb_printat(kSizeTextRow, column, "%s", label);

      for (auto& row : kRows) {
        uint32_t width = 0;
        uint32_t height = 0;
        for (uint32_t d = 0; d < 2 * kScanRadius; ++d) {
          width += drawn(x - kScanRadius + d, row.y);
          height += drawn(x, row.y - kScanRadius + d);
        }
        pb_printat(row.result_text_row, column, "%ux%u", width, height);
      }
    }
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::End();
  host_.SetVertexShaderProgram(nullptr);

  pb_printat(0, 0, "%s: point params on", kVertexShaderPointSizeClampPage);
  pb_printat(1, 0, "1: A 1, range 64, min 1   2: A 0.25, range 8, min 16");
  pb_printat(2, 0, "3: as 2, +0.5 px. oPts above, width x height below");
  pb_draw_text_screen();
  FinishDraw(kVertexShaderPointSizeClampPage);
}

void PointSizeTests::TestPointParamsFixedFunction() {
  static constexpr uint32_t kBackground = 0xFF444444;
  struct Row {
    float scale_factor_a;
    float size_range;
    float min_size;
    float scale_bias;
    uint32_t point_size;  // NV097_SET_POINT_SIZE, 1/8 px.
  };
  static constexpr Row kRows[] = {
      {1.f, 16.f, 0.f, 0.f, 64},   {4.f, 16.f, 0.f, 0.f, 64},    {16.f, 16.f, 0.f, 0.f, 64},
      {2.f, 16.f, 0.f, 0.f, 64},   {4.f, 16.f, 2.f, 0.f, 64},    {0.25f, 16.f, 2.f, 0.f, 64},
      {4.f, 16.f, 2.f, 0.25f, 64}, {4.f, 16.f, 2.f, -0.25f, 64}, {4.f, 16.f, 2.f, 0.f, 400},
      {1.f, 0.f, 8.f, 0.f, 64},    {1.f, 0.f, 0.f, 0.f, 64},     {1.f, 64.f, 0.f, 0.f, 64},
      {1.f, 64.f, 4.f, 0.f, 64},   {1.f, 0.f, 70.f, 0.f, 64},
  };

  // Each row is measured by drawing kNumSamples points whose X positions step through one pixel in 1/16 px increments
  // and averaging their drawn widths.
  static constexpr uint32_t kNumSamples = 16;
  static constexpr uint32_t kSamplesPerLine = 8;
  static constexpr uint32_t kFirstX = 50;
  static constexpr uint32_t kSpacingX = 76;
  static constexpr uint32_t kLineY[] = {120, 300};
  // Half of the scan window around each point; less than the distance to the next point's edge.
  static constexpr uint32_t kScanRadius = 40;

  host_.SetVertexShaderProgram(nullptr);

  float mean_width[sizeof(kRows) / sizeof(kRows[0])];
  for (uint32_t r = 0; r < sizeof(kRows) / sizeof(kRows[0]); ++r) {
    const Row& row = kRows[r];
    host_.PrepareDraw(kBackground);

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
    Pushbuffer::Push(NV097_SET_POINT_SIZE, row.point_size);
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, true);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_A, row.scale_factor_a);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_B, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_C, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE, row.size_range);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_1, row.size_range);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_2, row.size_range);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_BIAS, row.scale_bias);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_MIN_SIZE, row.min_size);
    Pushbuffer::End();

    host_.SetDiffuse(0xFFFFFFFF);
    host_.Begin(TestHost::PRIMITIVE_POINTS);
    for (uint32_t i = 0; i < kNumSamples; ++i) {
      const float x = static_cast<float>(kFirstX + kSpacingX * (i % kSamplesPerLine)) + static_cast<float>(i) / 16.f;
      const float y = static_cast<float>(kLineY[i / kSamplesPerLine]) + 0.5f;
      vector_t screen_point{x, y, 1.f, 1.f};
      vector_t transformed;
      host_.UnprojectPoint(transformed, screen_point);
      host_.SetVertex(transformed);
    }
    host_.End();

    host_.PBKitBusyWait();
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    uint32_t total = 0;
    for (uint32_t i = 0; i < kNumSamples; ++i) {
      const uint32_t x = kFirstX + kSpacingX * (i % kSamplesPerLine);
      const uint32_t y = kLineY[i / kSamplesPerLine];
      for (uint32_t d = 0; d < 2 * kScanRadius; ++d) {
        total += fb[y * pitch_pixels + x - kScanRadius + d] != kBackground;
      }
    }
    mean_width[r] = static_cast<float>(total) / static_cast<float>(kNumSamples);
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_SIZE, 8);
  Pushbuffer::End();

  host_.PrepareDraw(kBackground);
  pb_printat(0, 0, "%s: mean width of 16 points, 1/16 px steps", kPointParamsFixedFunctionTest);
  pb_printat(1, 0, "     A   range    min   bias  SET_PT_SIZE    width");
  for (uint32_t r = 0; r < sizeof(kRows) / sizeof(kRows[0]); ++r) {
    const Row& row = kRows[r];
    char line[64];
    snprintf(line, sizeof(line), "%6.2f %6.1f %6.1f %6.2f %8.1f %12.4f", row.scale_factor_a, row.size_range,
             row.min_size, row.scale_bias, static_cast<float>(row.point_size) / 8.f, mean_width[r]);
    pb_printat(2 + static_cast<int>(r), 0, "%s", line);
  }
  pb_draw_text_screen();
  FinishDraw(kPointParamsFixedFunctionTest);
}

void PointSizeTests::TestPointEdges() {
  static constexpr uint32_t kBackground = 0xFF444444;
  static constexpr float kFractions[] = {0.f, 0.25f, 0.5f, 0.75f};
  static constexpr uint32_t kNumFractions = sizeof(kFractions) / sizeof(kFractions[0]);
  static constexpr uint32_t kFirstX = 100;
  static constexpr uint32_t kSpacingX = 120;
  // Half of the scan window around each point; less than half the spacing between points.
  static constexpr int kScanRadius = 12;

  struct Row {
    const char* label;
    bool use_shader;
    float size;  // oPts for the vertex program rows, SET_POINT_SIZE / 8 for the fixed function rows.
    uint32_t y;
  };
  static constexpr Row kRows[] = {
      {"VS oPts 3", true, 3.f, 100},
      {"VS oPts 4", true, 4.f, 160},
      {"FF size 24", false, 3.f, 220},
      {"FF size 32", false, 4.f, 280},
  };

  host_.PrepareDraw(kBackground);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
  Pushbuffer::End();

  // Vertex program rows: oPts sets the size when point params are enabled.
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, true);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_A, 1.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_B, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_C, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE, 64.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_1, 64.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_2, 64.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_BIAS, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_MIN_SIZE, 1.f);
  Pushbuffer::End();
  for (auto& row : kRows) {
    if (!row.use_shader) {
      continue;
    }
    auto buffer = host_.AllocateVertexBuffer(kNumFractions);
    {
      auto vertex = buffer->Lock();
      for (uint32_t i = 0; i < kNumFractions; ++i, ++vertex) {
        vertex->SetPosition(static_cast<float>(kFirstX + kSpacingX * i) + kFractions[i],
                            static_cast<float>(row.y) + kFractions[i], 1.f);
        vertex->SetDiffuse(1.f, 1.f, 1.f, 1.f);
        vertex->SetPointSize(row.size);
      }
      buffer->Unlock();
    }
    host_.SetVertexBuffer(buffer);
    host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE | TestHost::POINT_SIZE, TestHost::PRIMITIVE_POINTS);
    host_.PBKitBusyWait();
  }

  // Fixed function rows: identity matrices and a zero viewport offset put the point exactly at the given position.
  host_.SetVertexShaderProgram(nullptr);
  matrix4_t identity;
  MatrixSetIdentity(identity);
  host_.SetFixedFunctionModelViewMatrix(identity);
  host_.SetFixedFunctionProjectionMatrix(identity);
  host_.SetViewportOffset(0.f, 0.f, 0.f, 0.f);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::End();
  for (auto& row : kRows) {
    if (row.use_shader) {
      continue;
    }
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SIZE, static_cast<uint32_t>(row.size * 8.f));
    Pushbuffer::End();
    host_.SetDiffuse(0xFFFFFFFF);
    host_.Begin(TestHost::PRIMITIVE_POINTS);
    for (uint32_t i = 0; i < kNumFractions; ++i) {
      host_.SetVertex(static_cast<float>(kFirstX + kSpacingX * i) + kFractions[i],
                      static_cast<float>(row.y) + kFractions[i], 1.f, 1.f);
    }
    host_.End();
  }
  host_.PBKitBusyWait();

  char results[sizeof(kRows) / sizeof(kRows[0])][kNumFractions][16];
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    auto drawn = [fb, pitch_pixels](uint32_t x, uint32_t y) { return fb[y * pitch_pixels + x] != kBackground; };
    for (uint32_t r = 0; r < sizeof(kRows) / sizeof(kRows[0]); ++r) {
      const uint32_t y = kRows[r].y;
      for (uint32_t i = 0; i < kNumFractions; ++i) {
        const uint32_t x = kFirstX + kSpacingX * i;
        int left = kScanRadius, right = -kScanRadius, top = kScanRadius, bottom = -kScanRadius;
        for (int d = -kScanRadius; d <= kScanRadius; ++d) {
          if (drawn(x + d, y)) {
            left = d < left ? d : left;
            right = d > right ? d : right;
          }
          if (drawn(x, y + d)) {
            top = d < top ? d : top;
            bottom = d > bottom ? d : bottom;
          }
        }
        if (right < left || bottom < top) {
          snprintf(results[r][i], sizeof(results[r][i]), "none");
        } else {
          snprintf(results[r][i], sizeof(results[r][i]), "%+d%+d,%+d%+d", left, right, top, bottom);
        }
      }
    }
  }

  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SIZE, 8);
  Pushbuffer::End();

  pb_printat(0, 0, "%s: smooth off, centre (X+f, Y+f)", kPointEdgesTest);
  pb_printat(1, 0, "first..last column - X, first..last row - Y");
  static constexpr const char* kFractionLabels[] = {"f = 0", "0.25", "0.5", "0.75"};
  for (uint32_t i = 0; i < kNumFractions; ++i) {
    pb_printat(11, 12 + 11 * static_cast<int>(i), "%s", kFractionLabels[i]);
  }
  for (uint32_t r = 0; r < sizeof(kRows) / sizeof(kRows[0]); ++r) {
    pb_printat(12 + static_cast<int>(r), 0, "%s", kRows[r].label);
    for (uint32_t i = 0; i < kNumFractions; ++i) {
      pb_printat(12 + static_cast<int>(r), 12 + 11 * static_cast<int>(i), "%s", results[r][i]);
    }
  }
  pb_draw_text_screen();
  FinishDraw(kPointEdgesTest);
}
