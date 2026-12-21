#include "alpha_func_tests.h"

#include <memory>

#include "shaders/passthrough_vertex_shader.h"

struct TestConfig {
  const char* name;
  uint32_t alpha_func;
};

static constexpr char kRampPlacementTest[] = "AlphaRampPlacement";
static constexpr char kRampVertexOrderTest[] = "AlphaRampOrder";

static const TestConfig testConfigs[]{
    {"AlphaFuncNever", NV097_SET_ALPHA_FUNC_V_NEVER},
    {"AlphaFuncLessThan", NV097_SET_ALPHA_FUNC_V_LESS},
    {"AlphaFuncEqual", NV097_SET_ALPHA_FUNC_V_EQUAL},
    {"AlphaFuncLessThanOrEqual", NV097_SET_ALPHA_FUNC_V_LEQUAL},
    {"AlphaFuncGreaterThan", NV097_SET_ALPHA_FUNC_V_GREATER},
    {"AlphaFuncNotEqual", NV097_SET_ALPHA_FUNC_V_NOTEQUAL},
    {"AlphaFuncGreaterThanOrEqual", NV097_SET_ALPHA_FUNC_V_GEQUAL},
    {"AlphaFuncAlways", NV097_SET_ALPHA_FUNC_V_ALWAYS},
};

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc AlphaFuncNever_Enabled
 *  Tests NV097_SET_ALPHA_FUNC_V_NEVER with NV097_SET_ALPHA_TEST_ENABLE = true
 *
 * @tc AlphaFuncLessThan_Enabled
 *  Tests NV097_SET_ALPHA_FUNC_V_LESS with NV097_SET_ALPHA_TEST_ENABLE = true
 *
 * @tc AlphaFuncEqual_Enabled
 *  Tests NV097_SET_ALPHA_FUNC_V_EQUAL with NV097_SET_ALPHA_TEST_ENABLE = true
 *
 * @tc AlphaFuncLessThanOrEqual_Enabled
 *  Tests NV097_SET_ALPHA_FUNC_V_LEQUAL with NV097_SET_ALPHA_TEST_ENABLE = true
 *
 * @tc AlphaFuncGreaterThan_Enabled
 *  Tests NV097_SET_ALPHA_FUNC_V_GREATER with NV097_SET_ALPHA_TEST_ENABLE = true
 *
 * @tc AlphaFuncNotEqual_Enabled
 *  Tests NV097_SET_ALPHA_FUNC_V_NOTEQUAL with NV097_SET_ALPHA_TEST_ENABLE =
 *  true
 *
 * @tc AlphaFuncGreaterThanOrEqual_Enabled
 *  Tests NV097_SET_ALPHA_FUNC_V_GEQUAL with NV097_SET_ALPHA_TEST_ENABLE = true
 *
 * @tc AlphaFuncAlways_Enabled
 *  Tests NV097_SET_ALPHA_FUNC_V_ALWAYS with NV097_SET_ALPHA_TEST_ENABLE = true
 *
 * @tc AlphaFuncNever_Disabled
 *  Tests NV097_SET_ALPHA_FUNC_V_NEVER with NV097_SET_ALPHA_TEST_ENABLE = false
 *
 * @tc AlphaFuncLessThan_Disabled
 *  Tests NV097_SET_ALPHA_FUNC_V_LESS with NV097_SET_ALPHA_TEST_ENABLE = false
 *
 * @tc AlphaFuncEqual_Disabled
 *  Tests NV097_SET_ALPHA_FUNC_V_EQUAL with NV097_SET_ALPHA_TEST_ENABLE = false
 *
 * @tc AlphaFuncLessThanOrEqual_Disabled
 *  Tests NV097_SET_ALPHA_FUNC_V_LEQUAL with NV097_SET_ALPHA_TEST_ENABLE = false
 *
 * @tc AlphaFuncGreaterThan_Disabled
 *  Tests NV097_SET_ALPHA_FUNC_V_GREATER with NV097_SET_ALPHA_TEST_ENABLE =
 *  false
 *
 * @tc AlphaFuncNotEqual_Disabled
 *  Tests NV097_SET_ALPHA_FUNC_V_NOTEQUAL with NV097_SET_ALPHA_TEST_ENABLE =
 *  false
 *
 * @tc AlphaFuncGreaterThanOrEqual_Disabled
 *  Tests NV097_SET_ALPHA_FUNC_V_GEQUAL with NV097_SET_ALPHA_TEST_ENABLE = false
 *
 * @tc AlphaFuncAlways_Disabled
 *  Tests NV097_SET_ALPHA_FUNC_V_ALWAYS with NV097_SET_ALPHA_TEST_ENABLE = false
 *
 * @tc AlphaRampPlacement
 *  Asks what decides which columns of an interpolated alpha ramp equal the alpha reference 0x7F. In
 *  AlphaFuncEqual_Enabled the alpha == 0x7F columns sit at different offsets from the exact screen-linear value in the
 *  red (rising), blue (falling) and green (0.495 - 0.505) rects, which differ in alpha direction, alpha range, vertical
 *  position and draw order at once. This page separates those.
 *  Every band is a white 512 x 20 pixel quad from x = 64 to x = 576 with NV097_SET_ALPHA_FUNC_V_EQUAL and reference
 *  0x7F, so only the columns whose alpha equals 0x7F are drawn. The quads are drawn from the bottom band to the top
 *  band, i.e. in the reverse of their vertical order. Labels: R = alpha 0 -> 1 left to right, F = 1 -> 0, N = 0.495 ->
 *  0.505; TL = vertices given from the top left corner (TL, TR, BR, BL, as AlphaFuncEqual_Enabled), TR = from the top
 *  right corner (TR, BR, BL, TL; the quad splits along the other diagonal). Rows are counted from the top; rows 6 to 8
 *  repeat rows 1 to 3 further down.
 *  Passing pixels are blended over the background (alpha 0x7F), so they appear grey (~0x90).
 *  Expected output (columns are framebuffer x; band rows 0 - 9 are the upper half of a band, 10 - 19 the lower half):
 *  - Rows 1 and 6, 2 and 7, 3 and 8 are pixel identical: vertical position and draw order have no effect.
 *  - R TL: x = 316 - 317 in rows 0 - 9; the lower half (the TL, BR, BL triangle) jitters per row between 314 - 315,
 *    315 - 316 and 316 - 317.
 *  - F TL: x = 320 - 321 in rows 0 - 9; the lower half jitters per row between 318 - 319, 319 - 320 and 320 - 321,
 *    and row 12 has no passing pixel at all (the interpolated alpha skips 0x7F there).
 *  - N TL: a wide band from x ~146 - 148 to x ~315 - 317 (the right edge matches R TL), with the same per-row jitter
 *    in the lower half.
 *  - R TR: x = 318 - 319 in rows 0 - 9 (the TR, BL, TL triangle) and 316 - 317 in rows 10 - 19 (TR, BR, BL), with no
 *    per-row jitter.
 *  - F TR: x = 322 - 323 in rows 0 - 9 and 320 - 321 in rows 10 - 19, with no per-row jitter.
 *  So the 0x7F columns depend on the ramp direction (rising sits ~3 pixels left of the screen-linear x ~319 - 321,
 *  falling on it) and on the triangle / its vertex order, but not on vertical position or draw order.
 *
 * @tc AlphaRampOrder_XR
 *  Asks which vertex of a triangle sets where the columns of an interpolated alpha ramp equal 0x7F, the question left
 *  open by AlphaRampPlacement (the 0x7F columns move with the triangle and its vertex order). Every band is one white
 *  triangle (PRIMITIVE_TRIANGLES, culling off) drawn with NV097_SET_ALPHA_FUNC_V_EQUAL and reference 0x7F, alpha 0 at
 *  x = 64 rising to 1 at x = 576 (alpha depends on x only), 16 pixels tall, bands 18 pixels apart from y = 40.
 *  Bands 0 - 5, 6 - 11, 12 - 17 and 18 - 23 are the right triangles S0 - S3 with corners (in units of the band, u
 *  along x, v down) S0: A (0,0) B (1,0) C (1,1); S1: A (0,0) B (1,1) C (0,1); S2: A (1,0) B (1,1) C (0,1); and
 *  S3: A (1,0) B (0,1) C (0,0), each in the vertex orders ABC, ACB, BAC, BCA, CAB and CBA. Rounded exact
 *  interpolation puts 0x7F at x = 318 - 319. Passing pixels are blended over the background and appear grey.
 *  The position is set by the second vertex given: the band is at the exact position when the second vertex has
 *  alpha 0 and one alpha step high (~2 pixels toward the low-alpha end) when it has alpha 1. The first vertex, the
 *  last vertex and the winding do not decide it. This also explains AlphaRampPlacement's TR bands ((TR, BL, TL) has
 *  an alpha 0 second vertex in R, (TR, BR, BL) an alpha 1 one).
 *  Expected output: S0 and S3 pass in band rows 0 - 7, S1 and S2 in rows 8 - 15 (the half of the band that reaches
 *  x ~318), with no per-row jitter. x = 318 - 319 where the second vertex is at u = 0 (S0 BAC CAB; S1 ACB BAC BCA CAB;
 *  S2 ACB BCA; S3 ABC ACB BCA CBA) and x = 316 - 317 in the other 12 bands.
 *
 * @tc AlphaRampOrder_XF
 *  As AlphaRampOrder_XR with alpha 1 at x = 64 falling to 0 at x = 576. Rounded exact interpolation puts 0x7F at
 *  x = 320 - 321. Every band is 4 pixels right of the same band in AlphaRampOrder_XR: x = 322 - 323 where the second
 *  vertex is at u = 0 (now alpha 1) and 320 - 321 where it is at u = 1 (alpha 0), so again the band is exact when the
 *  second vertex has alpha 0 and one alpha step high when it has alpha 1.
 *
 * @tc AlphaRampOrder_YR
 *  As AlphaRampOrder_XR turned by 90 degrees: alpha 0 at y = 40 rising to 1 at y = 440 (alpha depends on y only), each
 *  triangle 16 pixels wide, columns 24 pixels apart from x = 36, u along y and v along x. Rounded exact interpolation
 *  puts 0x7F at y = 238 - 239. S0 and S3 pass in the left half of their column (x offsets 0 - 7), S1 and S2 in the
 *  right half (8 - 15). The second vertex splits the bands as in AlphaRampOrder_XR, but the split is ~3 rows (about
 *  2 alpha steps) and the shape also matters: S0 and S2 (the edge across the ramp at the bottom) sit ~2 rows lower
 *  than S1 and S3 (that edge at the top), which the x pages do not show. Some columns jitter or skip 0x7F:
 *  - Second vertex alpha 0: y = 240 - 241 in S0 and S2, 238 - 239 in S1 and S3.
 *  - Second vertex alpha 1: y = 237 (one row) in S0 and S2, 235 - 236 in S1 and S3.
 *  - S0 CAB and S2 ACB have no passing pixel in offsets 4 - 7 and 8 - 11. S1 ABC is at y = 237 in offsets 8 - 11,
 *    S3 BAC at y = 237 in offsets 4 - 7.
 *
 * @tc AlphaRampOrder_YF
 *  As AlphaRampOrder_YR with alpha 1 at y = 40 falling to 0 at y = 440. Rounded exact interpolation puts 0x7F at
 *  y = 240 - 241. Same split and shape shift as AlphaRampOrder_YR:
 *  - Second vertex alpha 0 (at u = 1): y = 240 - 241 in S0 and S2, 238 - 239 in S1 and S3.
 *  - Second vertex alpha 1 (at u = 0): y = 243 - 244 in S0 and S2, y = 242 (one row) in S1 and S3.
 *  - S0 CAB is at y = 242 in offsets 4 - 7, S2 ACB at y = 242 in offsets 8 - 11. S1 ABC and S3 BAC have no passing
 *    pixel in offsets 8 - 11 and 4 - 7.
 *
 * @tc AlphaRampOrder_XR_Steep
 *  As AlphaRampOrder_XR with the ramp spanning 64 pixels, x = 288 to 352 (about 4 alpha steps per pixel), and
 *  NV097_SET_ALPHA_FUNC_V_GREATER instead of EQUAL, so the band is drawn from the first column whose alpha is above
 *  0x7F to the right end. Exact interpolation starts it at x = 320 (alpha 0x7E at x = 319, 0x82 at x = 320); a
 *  fixed 2 pixel offset as in AlphaRampOrder_XR would start it at x = 318 or 322.
 *  Every row in which the triangle covers x = 320 starts at x = 320 (other rows start at the triangle's edge), and
 *  the six orders of each shape are pixel identical: the order dependent offset is below about 2 alpha steps, not a
 *  fixed 2 pixel shift.
 */
AlphaFuncTests::AlphaFuncTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Alpha func", config) {
  for (auto testConfig : testConfigs) {
    {
      std::string test_name = testConfig.name;
      test_name += "_Enabled";
      tests_[test_name] = [this, testConfig, test_name]() { Test(test_name, testConfig.alpha_func, true); };
    }

    {
      std::string test_name = testConfig.name;
      test_name += "_Disabled";
      tests_[test_name] = [this, testConfig, test_name]() { Test(test_name, testConfig.alpha_func, false); };
    }
  }

  tests_[kRampPlacementTest] = [this]() { TestRampPlacement(kRampPlacementTest); };
  struct OrderPage {
    const char* suffix;
    bool vertical;
    bool rising;
    float span;
    uint32_t alpha_func = NV097_SET_ALPHA_FUNC_V_EQUAL;
  };
  static constexpr OrderPage kOrderPages[] = {
      {"_XR", false, true, 512.f},
      {"_XF", false, false, 512.f},
      {"_YR", true, true, 400.f},
      {"_YF", true, false, 400.f},
      {"_XR_Steep", false, true, 64.f, NV097_SET_ALPHA_FUNC_V_GREATER},
  };
  for (auto& page : kOrderPages) {
    std::string test_name = std::string(kRampVertexOrderTest) + page.suffix;
    tests_[test_name] = [this, test_name, page]() {
      TestRampVertexOrder(test_name, page.vertical, page.rising, page.span, page.alpha_func);
    };
  }
}

void AlphaFuncTests::Initialize() {
  TestSuite::Initialize();

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::End();
}

void AlphaFuncTests::Test(const std::string& name, uint32_t alpha_func, bool enable) {
  const auto kFBHeight = host_.GetFramebufferHeightF();
  const auto kTop = (kFBHeight - 256.f) / 3.f * 2.f;

  host_.PrepareDraw(0xFF222322);

  host_.SetAlphaReference(0x7F);
  host_.SetAlphaFunc(enable, alpha_func);
  auto top = kTop;
  auto bottom = top + 64.f;
  Draw(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, top, bottom);
  top = bottom;
  bottom += 64.f;
  Draw(0.0f, 0.0f, 1.0f, 1.0f, 0.0f, top, bottom);
  top = bottom;
  bottom += 64.f;
  Draw(0.0f, 1.0f, 0.0f, 0.495f, 0.505f, top, bottom);

  top = bottom;
  bottom += 32.f;
  {
    const auto kFBWidth = host_.GetFramebufferWidthF();
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0x7FFFFFFF);
    host_.SetVertex(0.f, top, 0.1f, 1.0f);
    host_.SetVertex(kFBWidth, top, 0.1f, 1.0f);
    host_.SetVertex(kFBWidth, bottom, 0.1f, 1.0f);
    host_.SetVertex(0.f, bottom, 0.1f, 1.0f);
    host_.End();
  }

  // TODO: Needed?
  host_.WaitForGPU();
  host_.SetAlphaFunc(false);

  pb_print("%s\n", name.c_str());
  pb_print("Alpha ref 0x7F\n");
  pb_print("Blue rect alpha 1 -> 0\n");
  pb_print("Red rect alpha 0 -> 1\n");
  pb_print("Green rect alpha 0.495 - 0.505\n");
  pb_print("White rect alpha 0x7F\n");
  pb_draw_text_screen();
  FinishDraw(name);
}

void AlphaFuncTests::Draw(float red, float green, float blue, float left_alpha, float right_alpha, float top,
                          float bottom) const {
  const auto kFBWidth = host_.GetFramebufferWidthF();

  const auto kLeft = (kFBWidth - 512.f) / 2.f;
  const auto kRight = kLeft + 512.f;

  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetDiffuse(red, green, blue, left_alpha);
  host_.SetVertex(kLeft, top, 0.1f, 1.0f);
  host_.SetDiffuse(red, green, blue, right_alpha);
  host_.SetVertex(kRight, top, 0.1f, 1.0f);
  host_.SetDiffuse(red, green, blue, right_alpha);
  host_.SetVertex(kRight, bottom, 0.1f, 1.0f);
  host_.SetDiffuse(red, green, blue, left_alpha);
  host_.SetVertex(kLeft, bottom, 0.1f, 1.0f);
  host_.End();
}

void AlphaFuncTests::TestRampPlacement(const std::string& name) {
  struct Band {
    const char* label;
    float left_alpha;
    float right_alpha;
    bool start_top_right;
  };
  static constexpr Band kBands[] = {
      {"R TL", 0.f, 1.f, false}, {"F TL", 1.f, 0.f, false},       {"N TL", 0.495f, 0.505f, false},
      {"R TR", 0.f, 1.f, true},  {"F TR", 1.f, 0.f, true},        {"R TL", 0.f, 1.f, false},
      {"F TL", 1.f, 0.f, false}, {"N TL", 0.495f, 0.505f, false},
  };
  static constexpr uint32_t kNumBands = sizeof(kBands) / sizeof(kBands[0]);
  static constexpr int kFirstBandTextRow = 2;
  static constexpr float kBandHeight = 20.f;
  static constexpr float kLeft = 64.f;
  static constexpr float kRight = kLeft + 512.f;

  host_.PrepareDraw(0xFF222322);

  host_.SetAlphaReference(0x7F);
  host_.SetAlphaFunc(true, NV097_SET_ALPHA_FUNC_V_EQUAL);

  for (int i = kNumBands - 1; i >= 0; --i) {
    const auto& band = kBands[i];
    // Text row r is at Y = 25 + 25r.
    const float top = 25.f + 25.f * static_cast<float>(kFirstBandTextRow + i);
    const float bottom = top + kBandHeight;

    struct Corner {
      float x;
      float y;
      float alpha;
    };
    const Corner tl{kLeft, top, band.left_alpha};
    const Corner tr{kRight, top, band.right_alpha};
    const Corner br{kRight, bottom, band.right_alpha};
    const Corner bl{kLeft, bottom, band.left_alpha};
    const Corner tl_order[] = {tl, tr, br, bl};
    const Corner tr_order[] = {tr, br, bl, tl};
    const Corner* corners = band.start_top_right ? tr_order : tl_order;

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    for (uint32_t c = 0; c < 4; ++c) {
      host_.SetDiffuse(1.f, 1.f, 1.f, corners[c].alpha);
      host_.SetVertex(corners[c].x, corners[c].y, 0.1f, 1.0f);
    }
    host_.End();

    pb_printat(kFirstBandTextRow + i, 0, "%s", band.label);
  }

  host_.SetAlphaFunc(false);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "EQUAL 0x7F; drawn where alpha is 7F; bottom drawn first");
  pb_printat(11, 0, "R: alpha 0->1, F: 1->0, N: 0.495->0.505 (x 64..576)");
  pb_printat(12, 0, "TL: TL,TR,BR,BL  TR: TR,BR,BL,TL");
  pb_printat(13, 0, "Rows 6-8 repeat rows 1-3 lower down");
  pb_draw_text_screen();
  FinishDraw(name);
}

void AlphaFuncTests::TestRampVertexOrder(const std::string& name, bool vertical, bool rising, float span,
                                         uint32_t alpha_func) {
  // Right triangles as (u, v) corners: u runs along the ramp, v across it.
  static constexpr float kShapes[4][3][2] = {
      {{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}},
      {{0.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}},
      {{1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}},
      {{1.f, 0.f}, {0.f, 1.f}, {0.f, 0.f}},
  };
  static constexpr uint32_t kOrders[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
  static constexpr float kThickness = 16.f;

  host_.PrepareDraw(0xFF222322);

  host_.SetAlphaReference(0x7F);
  host_.SetAlphaFunc(true, alpha_func);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::End();

  const float ramp_start = vertical ? 40.f : 320.f - span * 0.5f;
  for (uint32_t band = 0; band < 24; ++band) {
    const auto& shape = kShapes[band / 6];
    const auto& order = kOrders[band % 6];
    const float across = vertical ? 36.f + 24.f * static_cast<float>(band) : 40.f + 18.f * static_cast<float>(band);

    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    for (auto corner : order) {
      const float u = shape[corner][0];
      const float v = shape[corner][1];
      const float along = ramp_start + u * span;
      const float side = across + v * kThickness;
      host_.SetDiffuse(1.f, 1.f, 1.f, rising ? u : 1.f - u);
      if (vertical) {
        host_.SetVertex(side, along, 0.1f, 1.0f);
      } else {
        host_.SetVertex(along, side, 0.1f, 1.0f);
      }
    }
    host_.End();
  }

  host_.SetAlphaFunc(false);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::End();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "%s", vertical ? "Columns left->right:" : "Bands top->bottom:");
  pb_printat(2, 0, "4 shapes x 6 orders");
  pb_printat(3, 0, "ABC ACB BAC BCA CAB CBA");
  pb_printat(4, 0, "S0 A00 B10 C11");
  pb_printat(5, 0, "S1 A00 B11 C01");
  pb_printat(6, 0, "S2 A10 B11 C01");
  pb_printat(7, 0, "S3 A10 B01 C00 (uv)");
  pb_draw_text_screen();
  FinishDraw(name);
}
