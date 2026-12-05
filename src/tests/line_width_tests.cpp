#include "line_width_tests.h"

#include <pbkit/pbkit.h>

#include "debug_output.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "texture_format.h"
#include "vertex_buffer.h"

static constexpr LineWidthTests::fixed_t kDefaultWidth = (1 << 3);

static std::string MakeTestName(bool is_filled, LineWidthTests::fixed_t width) {
  char buf[32];
  if (width == 0xFFFFFFFF) {
    snprintf(buf, sizeof(buf), "%s_FFFFFFFF", is_filled ? "Fill" : "Line");
  } else {
    snprintf(buf, sizeof(buf), "%s_%04u.%u", is_filled ? "Fill" : "Line", width >> 3, width & 0x7);
  }
  return buf;
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc AntiAliasedSurface_0001.0
 *   Renders 1 pixel wide lines into three 96x108 offscreen surfaces using (left to right)
 *   ANTI_ALIASING_CENTER_CORNER_2, ANTI_ALIASING_SQUARE_OFFSET_4, and ANTI_ALIASING_CENTER_1, then displays each
 *   panel at 192x216 with nearest filtering so that every sample of the AA surfaces is visible. Each panel contains
 *   three vertical lines (top left) at integer, +0.25, and +0.5 pixel offsets, two diagonal lines (top right), and
 *   three horizontal lines (bottom) at integer, +0.25, and +0.5 pixel offsets.
 *
 *   Line width is in pixels regardless of the AA mode but is rasterized against the surface's sample positions. On
 *   hardware every axis-aligned line is 1 pixel (2 screen pixels) thick in every panel, so a vertical line covers both
 *   samples of a pixel in the CenterCorner2 panel and both sample columns in the SquareOffset4 panel. A horizontal line
 *   at an integer y in the CenterCorner2 panel lands between pixel rows, covering the center samples of one row and the
 *   corner samples of the row above, which appears as a checkered two row line. The diagonal lines cover a similar
 *   area in all panels. Reproduces xemu-project/xemu#3215.
 *
 * @tc AntiAliasedSurface_0001.4
 *   As AntiAliasedSurface_0001.0 with a line width of 1.5 pixels. Fractional widths resolve at sample granularity: in
 *   the AA panels vertical lines are 3 samples (3 screen pixels) wide, and SquareOffset4 horizontal lines are 3 sample
 *   rows tall, while CenterCorner2 horizontal lines are 1 or 2 pixel rows tall. In the non-AA panel lines are 1 or 2
 *   pixels thick depending on their subpixel offset.
 *
 * @tc AntiAliasedSurface_0002.0
 *   As AntiAliasedSurface_0001.0 with a line width of 2 pixels. Axis-aligned lines are 2 pixels (4 screen pixels) thick
 *   in every panel.
 *
 * @tc AntiAliasedSurface_0004.0
 *   As AntiAliasedSurface_0001.0 with a line width of 4 pixels. Axis-aligned lines are 4 pixels (8 screen pixels) thick
 *   in every panel.
 *
 * @tc AntiAliasedSurfaceLS_0001.0
 *   As AntiAliasedSurface_0001.0 with NV097_SET_LINE_SMOOTH_ENABLE enabled, NV097_SET_SMOOTHING_CONTROL multisample
 *   disabled (required for line smoothing to take effect), and SRC_ALPHA / ONE_MINUS_SRC_ALPHA blending. All three
 *   panels are identical on hardware: smoothing is computed per pixel rather than per sample, and lines gain partially
 *   transparent edges. Axis-aligned lines are 1 or 2 pixels thick depending on their subpixel offset.
 *
 * @tc AntiAliasedSurfaceLS_0001.4
 *   As AntiAliasedSurfaceLS_0001.0 with a line width of 1.5 pixels. All three panels are identical; axis-aligned lines
 *   are 2 or 3 pixels thick depending on their subpixel offset.
 *
 * @tc AntiAliasedSurfaceLS_0002.0
 *   As AntiAliasedSurfaceLS_0001.0 with a line width of 2 pixels. All three panels are identical; axis-aligned lines
 *   are 2 or 3 pixels thick depending on their subpixel offset.
 *
 * @tc AntiAliasedSurfaceLS_0004.0
 *   As AntiAliasedSurfaceLS_0001.0 with a line width of 4 pixels. All three panels are identical; axis-aligned lines
 *   are 4 or 5 pixels thick depending on their subpixel offset.
 */
LineWidthTests::LineWidthTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Line width", config) {
  // SET_LINE_WIDTH only affects lines, so the vast majority are unfilled.

  for (fixed_t line_width = 0; line_width < (2 << 3); ++line_width) {
    const std::string test_name = MakeTestName(false, line_width);
    tests_[test_name] = [this, test_name, line_width]() { Test(test_name, false, line_width); };
  }

  // Test larger values, skipping over fractional ones.
  for (fixed_t line_width = 3 << 3; line_width < (16 << 3); line_width += (1 << 3)) {
    const std::string test_name = MakeTestName(false, line_width);
    tests_[test_name] = [this, test_name, line_width]() { Test(test_name, false, line_width); };
  }

  // Even larger values, skipping by 8's
  for (fixed_t line_width = 16 << 3; line_width < (57 << 3); line_width += (8 << 3)) {
    const std::string test_name = MakeTestName(false, line_width);
    tests_[test_name] = [this, test_name, line_width]() { Test(test_name, false, line_width); };
  }

  // Step up towards 64, the max value that seems to have any effect.
  for (fixed_t line_width = 57 << 3; line_width < (65 << 3); line_width += (1 << 3)) {
    const std::string test_name = MakeTestName(false, line_width);
    tests_[test_name] = [this, test_name, line_width]() { Test(test_name, false, line_width); };
  }

  // Show behavior around the boundary point.
  for (fixed_t line_width = 63 << 3; line_width < (65 << 3); ++line_width) {
    const std::string test_name = MakeTestName(false, line_width);
    tests_[test_name] = [this, test_name, line_width]() { Test(test_name, false, line_width); };
  }

  // Test -1
  {
    const std::string test_name = MakeTestName(false, 0xFFFFFFFF);
    tests_[test_name] = [this, test_name]() { Test(test_name, false, 0xFFFFFFFF); };
  }

  // Add a few filled tests to prove that there's no effect on filled polys.
  for (auto line_width : {0, 1 << 3, 32 << 3}) {
    const std::string test_name = MakeTestName(true, line_width);
    tests_[test_name] = [this, test_name, line_width]() { Test(test_name, true, line_width); };
  }

  for (auto line_smooth : {false, true}) {
    for (fixed_t line_width : {1 << 3, (1 << 3) + 4, 2 << 3, 4 << 3}) {
      char buf[48];
      snprintf(buf, sizeof(buf), "AntiAliasedSurface%s_%04u.%u", line_smooth ? "LS" : "", line_width >> 3,
               line_width & 0x7);
      const std::string test_name = buf;
      tests_[test_name] = [this, test_name, line_width, line_smooth]() {
        TestAntiAliasedSurface(test_name, line_width, line_smooth);
      };
    }
  }
}

void LineWidthTests::Initialize() {
  TestSuite::Initialize();

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();
  host_.SetBlend(true);
}

static void SetFill(bool enabled) {
  Pushbuffer::Begin();
  uint32_t fill_mode = enabled ? NV097_SET_FRONT_POLYGON_MODE_V_FILL : NV097_SET_FRONT_POLYGON_MODE_V_LINE;
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, fill_mode);
  // Note: This shouldn't strictly be necessary, but at the moment xemu disallows different fill modes for front and
  // back.
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, fill_mode);
  Pushbuffer::End();
}

void LineWidthTests::TearDownTest() {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LINE_WIDTH, kDefaultWidth);
  Pushbuffer::End();
  SetFill(true);
}

static constexpr uint32_t kPalette[] = {
    0xFFFF3333, 0xFF33FF33, 0xFF3333FF, 0xFFFFFF33, 0xFF33FFFF, 0xFFFF33FF, 0xFF808080, 0xFFFFFFFF,
};
static constexpr uint32_t kNumPaletteEntries = sizeof(kPalette) / sizeof(kPalette[0]);

static void Draw(TestHost &host, float x, float y) {
  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {19.000000f, 15.000000f},  {56.000000f, 29.000000f},  {74.000000f, 77.000000f},  {45.694406f, 101.330152f},
        {36.000000f, 38.369815f},  {14.000000f, 23.000000f},  {85.000000f, 98.000000f},  {31.000000f, 40.000000f},
        {98.000000f, 38.000000f},  {17.000000f, 104.000000f}, {78.000000f, 65.000000f},  {31.644774f, 49.000000f},
        {105.000000f, 11.968842f}, {9.000000f, 40.000000f},   {105.962647f, 76.068491f}, {80.000000f, 87.000000f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_POINTS);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {196.000000f, 47.000000f}, {194.000000f, 19.000000f},  {182.000000f, 97.000000f}, {106.186250f, 80.000000f},
        {127.000000f, 94.581630f}, {133.597443f, 13.763389f},  {205.000000f, 62.000000f}, {115.543920f, 16.000000f},
        {122.000000f, 3.000000f},  {117.062706f, 87.735558f},  {201.000000f, 28.664894f}, {146.114091f, 10.000000f},
        {205.356591f, 88.000000f}, {125.000000f, 107.000000f}, {190.828953f, 35.510304f}, {163.000000f, 105.956814f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_LINE_LOOP);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {265.185925f, 35.000000f}, {249.778838f, 22.523717f}, {310.000000f, 19.000000f},
        {243.978231f, 47.650185f}, {304.000000f, 37.000000f}, {232.000000f, 102.522615f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_TRIANGLES);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {0.000000f, 239.000000f},  {0.000000f, 120.000000f},   {52.500000f, 225.400000f},
        {54.750000f, 175.500000f}, {105.000000f, 239.000000f}, {105.000000f, 120.000000f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_QUAD_STRIP);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {158.500000f, 205.000000f}, {115.545455f, 239.000000f}, {120.318182f, 120.000000f}, {147.045455f, 157.400000f},
        {158.500000f, 128.500000f}, {166.136364f, 145.500000f}, {204.318182f, 159.100000f}, {209.750000f, 239.000000f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_TRIANGLE_FAN);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {218.000000f, 232.000000f}, {237.772727f, 142.100000f}, {258.772727f, 120.000000f},
        {302.681818f, 169.300000f}, {317.000000f, 230.500000f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_POLYGON);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }

  {
    // clang-format off
    constexpr float kVertices[][2] = {
        {0.f, 350.f},
        {60.f, 340.f},
        {58.5f, 425.4f},
        {12.75f, 407.5f},
    };
    // clang-format on
    host.Begin(TestHost::PRIMITIVE_QUADS);
    uint32_t i = 0;
    for (auto pt : kVertices) {
      host.SetDiffuse(kPalette[i]);
      host.SetVertex(x + pt[0], y + pt[1], 1.0f);
      i = (i + 1) % kNumPaletteEntries;
    }
    host.End();
  }
}

void LineWidthTests::Test(const std::string &name, bool fill, fixed_t width) {
  host_.PrepareDraw(0xFF202224);

  SetFill(fill);
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LINE_WIDTH, width);
    Pushbuffer::End();
  }

  const float x = host_.GetFramebufferWidthF() * 0.25f;
  const float y = host_.GetFramebufferHeightF() * 0.10f;
  Draw(host_, x, y);

  pb_print("%s\n", name.c_str());
  pb_printat(0, 15, (char *)"Pts");
  pb_printat(0, 28, (char *)"LLoop");
  pb_printat(0, 40, (char *)"Tri");

  pb_printat(11, 15, (char *)"QStrip");
  pb_printat(11, 28, (char *)"TFan");
  pb_printat(11, 39, (char *)"Poly");

  pb_printat(13, 15, (char *)"Quad");

  pb_draw_text_screen();

  FinishDraw(name);
}

void LineWidthTests::TestAntiAliasedSurface(const std::string &name, fixed_t line_width, bool line_smooth) {
  static constexpr uint32_t kPanelWidth = 96;
  static constexpr uint32_t kPanelHeight = 108;
  static constexpr float kPanelScale = 2.f;
  static constexpr uint32_t kPanelMemoryStride = 0x40000;
  static constexpr uint32_t kPanelBackground = 0xFF202060;
  static constexpr float kOffsets[] = {0.f, 0.25f, 0.5f};
  static constexpr float kDiagonals[][4] = {{56.f, 8.f, 88.f, 48.f}, {56.f, 44.f, 88.f, 12.f}};

  static constexpr struct {
    TestHost::AntiAliasingSetting aa;
    uint32_t scale_x;
    uint32_t scale_y;
    const char *name;
    uint32_t label_col;
  } kPanels[] = {
      {TestHost::AA_CENTER_CORNER_2, 2, 1, "CenterCorner2", 5},
      {TestHost::AA_SQUARE_OFFSET_4, 2, 2, "SquareOffset4", 25},
      {TestHost::AA_CENTER_1, 1, 1, "Center1", 48},
  };

  host_.PrepareDraw(0xFF202224);

  auto panel_color = [this](uint32_t index) { return host_.GetTextureMemoryForStage(0) + kPanelMemoryStride * index; };
  auto panel_zeta = [this](uint32_t index) { return host_.GetTextureMemoryForStage(1) + kPanelMemoryStride * index; };

  host_.DisableTextureStages();
  host_.SetupTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  for (uint32_t i = 0; i < std::size(kPanels); ++i) {
    const auto &panel = kPanels[i];

    host_.RenderToSurfaceStart(panel_color(i), TestHost::SCF_A8R8G8B8, panel_zeta(i), TestHost::SZF_Z24S8, kPanelWidth,
                               kPanelHeight, false, 0, 0, 0, 0, panel.aa);
    // RenderToSurfaceStart over-allocates the pitch for SQUARE_OFFSET_4, use the minimum pitch as a title would.
    const uint32_t pitch = kPanelWidth * panel.scale_x * 4;
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH,
                     SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, pitch) | SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, pitch));
    Pushbuffer::Push(NV097_SET_LINE_WIDTH, line_width);
    Pushbuffer::Push(NV097_SET_LINE_SMOOTH_ENABLE, line_smooth);
    Pushbuffer::End();
    host_.SetSmoothingControl(!line_smooth);
    host_.SetBlend(true);
    host_.ClearColorRegion(kPanelBackground, 0, 0, kPanelWidth, kPanelHeight);
    host_.ClearDepthStencilRegion(0xFFFFFFFF, 0, 0, 0, kPanelWidth, kPanelHeight);

    host_.Begin(TestHost::PRIMITIVE_LINES);
    host_.SetDiffuse(0xFFFFFFFF);
    for (uint32_t line = 0; line < std::size(kOffsets); ++line) {
      const float x = 12.f + 16.f * static_cast<float>(line) + kOffsets[line];
      host_.SetVertex(x, 8.f, 0.1f, 1.f);
      host_.SetVertex(x, 48.f, 0.1f, 1.f);
    }
    host_.SetDiffuse(0xFF00FFFF);
    for (auto &diagonal : kDiagonals) {
      host_.SetVertex(diagonal[0], diagonal[1], 0.1f, 1.f);
      host_.SetVertex(diagonal[2], diagonal[3], 0.1f, 1.f);
    }
    host_.SetDiffuse(0xFFFFFF00);
    for (uint32_t line = 0; line < std::size(kOffsets); ++line) {
      const float y = 64.f + 16.f * static_cast<float>(line) + kOffsets[line];
      host_.SetVertex(8.f, y, 0.1f, 1.f);
      host_.SetVertex(88.f, y, 0.1f, 1.f);
    }
    host_.End();

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LINE_WIDTH, kDefaultWidth);
    Pushbuffer::Push(NV097_SET_LINE_SMOOTH_ENABLE, false);
    Pushbuffer::End();
    host_.SetSmoothingControl(true);

    host_.RenderToSurfaceEnd();
  }

  // Composite each panel to the screen with nearest filtering such that each AA sample maps to at least one pixel.
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  static constexpr float kPanelTop = 101.f;
  static constexpr float kPanelLeft[] = {40.f, 240.f, 440.f};
  for (uint32_t i = 0; i < std::size(kPanels); ++i) {
    const auto &panel = kPanels[i];
    const uint32_t backing_width = kPanelWidth * panel.scale_x;
    const uint32_t backing_height = kPanelHeight * panel.scale_y;

    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    texture_stage.SetImageDimensions(backing_width, backing_height);
    texture_stage.SetFilter();
    host_.SetTextureStageEnabled(0, true);
    host_.SetupTextureStages();
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_TEXTURE_OFFSET, VRAM_ADDR(panel_color(i)));
    Pushbuffer::End();

    const float left = kPanelLeft[i];
    const float right = left + static_cast<float>(kPanelWidth) * kPanelScale;
    const float bottom = kPanelTop + static_cast<float>(kPanelHeight) * kPanelScale;
    const auto max_u = static_cast<float>(backing_width);
    const auto max_v = static_cast<float>(backing_height);

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.f, 0.f);
    host_.SetVertex(left, kPanelTop, 0.1f, 1.f);
    host_.SetTexCoord0(max_u, 0.f);
    host_.SetVertex(right, kPanelTop, 0.1f, 1.f);
    host_.SetTexCoord0(max_u, max_v);
    host_.SetVertex(right, bottom, 0.1f, 1.f);
    host_.SetTexCoord0(0.f, max_v);
    host_.SetVertex(left, bottom, 0.1f, 1.f);
    host_.End();
  }

  host_.SetDefaultTextureParams(0);
  host_.DisableTextureStages();
  host_.SetupTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  pb_printat(0, 0, "%s", name.c_str());
  for (const auto &panel : kPanels) {
    pb_printat(2, panel.label_col, "%s", panel.name);
  }
  pb_printat(12, 0, "Vertical (top left), diagonal (top right),");
  pb_printat(13, 0, "and horizontal (bottom) lines");
  pb_printat(14, 0, "Axis aligned offsets +0, +0.25, +0.5 px");
  pb_printat(15, 0, "Line smoothing %s", line_smooth ? "ON" : "OFF");
  pb_draw_text_screen();

  FinishDraw(name);
}
