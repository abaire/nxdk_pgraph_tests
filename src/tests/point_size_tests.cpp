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
static const char kVertexShaderPointSizeCapTest[] = "VSPointSizeCap";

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
 * @tc VSPointSizeCap
 *   Asks how large a point a vertex program's oPts draws between 62 and 64 pixels and beyond, with point params
 *   enabled. ZPassPointSizeVS (ZPass pixel count) only covers SET_POINT_SIZE values without point params, VSPointSize
 *   only sizes up to 50 and LargestPointSize_VS only 1 and 511 through SET_POINT_SIZE; none of them shows where oPts
 *   stops growing or whether a fraction such as 63.5 draws 63 or 64 pixels.
 *   A passthrough vertex program draws 16 white, unsmoothed points from a vertex buffer whose point size attribute
 *   (copied to oPts) is printed above each point. Point params are set as in VSPointSize's "Scale 1x" rows: enabled,
 *   scale factors (1, 0, 0), size range 64, scale bias 0, min size 1. Below each point the page prints its width x
 *   height in pixels, counted along the rows and columns through the point's position.
 *   Expected outcomes: if the size is the whole part of oPts, 62.x draws 62 and 63.x draws 63; if it rounds, 62.5 ..
 *   62.875 draw 63. A cap at 64 (as with SET_POINT_SIZE 0x1F8 .. 0x1FF) gives 64 x 64 for every size from 63 (or
 *   63.5) up; a cap at 63.875 (the largest SET_POINT_SIZE value) or at min size + size range (65) shows as the largest
 *   size drawn in the second row. A size that keeps growing past 64 shows that oPts is not limited there.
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
  tests_[kVertexShaderPointSizeCapTest] = [this]() { TestVertexShaderPointSizeCap(); };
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

void PointSizeTests::TestVertexShaderPointSizeCap() {
  static constexpr float kSizes[] = {62.f, 62.5f,   62.875f, 63.f, 63.125f, 63.25f, 63.5f, 63.875f,
                                     64.f, 64.125f, 64.5f,   65.f, 66.f,    68.f,   70.f,  72.f};
  static constexpr uint32_t kNumSizes = sizeof(kSizes) / sizeof(kSizes[0]);
  static constexpr uint32_t kPointsPerRow = 8;
  static constexpr uint32_t kBackground = 0xFF444444;
  // Point centres; text column c is at X = 20 + 10c and text row r at Y = 25 + 25r.
  static constexpr uint32_t kFirstX = 50;
  static constexpr uint32_t kSpacingX = 76;
  static constexpr uint32_t kRowY[] = {160, 330};
  static constexpr int kSizeTextRow[] = {3, 10};
  static constexpr int kResultTextRow[] = {8, 15};
  // Half of the scan window around each point; less than the distance to the next point's edge.
  static constexpr uint32_t kScanRadius = 40;

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.PrepareDraw(kBackground);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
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

  auto buffer = host_.AllocateVertexBuffer(kNumSizes);
  {
    auto vertex = buffer->Lock();
    for (uint32_t i = 0; i < kNumSizes; ++i, ++vertex) {
      const uint32_t x = kFirstX + kSpacingX * (i % kPointsPerRow);
      const uint32_t y = kRowY[i / kPointsPerRow];
      vertex->SetPosition(static_cast<float>(x), static_cast<float>(y), 1.f);
      vertex->SetDiffuse(1.f, 1.f, 1.f, 1.f);
      vertex->SetPointSize(kSizes[i]);
    }
    buffer->Unlock();
  }
  host_.SetVertexBuffer(buffer);
  host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE | TestHost::POINT_SIZE, TestHost::PRIMITIVE_POINTS);

  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    auto drawn = [fb, pitch_pixels](uint32_t x, uint32_t y) { return fb[y * pitch_pixels + x] != kBackground; };
    for (uint32_t i = 0; i < kNumSizes; ++i) {
      const uint32_t x = kFirstX + kSpacingX * (i % kPointsPerRow);
      const uint32_t y = kRowY[i / kPointsPerRow];
      uint32_t width = 0;
      uint32_t height = 0;
      for (uint32_t d = 0; d < 2 * kScanRadius; ++d) {
        width += drawn(x - kScanRadius + d, y);
        height += drawn(x, y - kScanRadius + d);
      }
      const int column = static_cast<int>((x - 20) / 10) - 3;
      char label[16];
      snprintf(label, sizeof(label), "%6.3f", kSizes[i]);
      pb_printat(kSizeTextRow[i / kPointsPerRow], column, "%s", label);
      pb_printat(kResultTextRow[i / kPointsPerRow], column, "%ux%u", width, height);
    }
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::End();
  host_.SetVertexShaderProgram(nullptr);

  pb_printat(0, 0, "%s", kVertexShaderPointSizeCapTest);
  pb_printat(1, 0, "oPts above each point, drawn width x height below");
  pb_printat(2, 0, "Point params on: scale (1, 0, 0), range 64, min 1");
  pb_draw_text_screen();
  FinishDraw(kVertexShaderPointSizeCapTest);
}
