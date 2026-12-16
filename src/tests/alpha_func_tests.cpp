#include "alpha_func_tests.h"

#include <memory>

#include "shaders/passthrough_vertex_shader.h"

struct TestConfig {
  const char* name;
  uint32_t alpha_func;
};

static constexpr char kRampPlacementTest[] = "AlphaRampPlacement";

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
 *  Expected outcomes:
 *  - Rows 1 and 6, 2 and 7, 3 and 8 identical: the columns do not depend on the vertical position or draw order.
 *  - R TL and F TL columns placed symmetrically about x = 320 (and matching the red / blue rects of
 *    AlphaFuncEqual_Enabled): the interpolated alpha is symmetric in the ramp direction; otherwise the offset depends
 *    on the direction (e.g. rounding of the alpha gradient or of the starting vertex value).
 *  - TL and TR rows identical: the triangle split / starting vertex does not change the interpolated alpha.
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
  pb_printat(1, 0, "EQUAL 0x7F; white where alpha is 7F; bottom drawn first");
  pb_printat(11, 0, "R: alpha 0->1, F: 1->0, N: 0.495->0.505 (x 64..576)");
  pb_printat(12, 0, "TL: TL,TR,BR,BL  TR: TR,BR,BL,TL");
  pb_printat(13, 0, "Rows 6-8 repeat rows 1-3 lower down");
  pb_draw_text_screen();
  FinishDraw(name);
}
