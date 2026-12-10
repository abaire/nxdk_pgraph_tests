#include "logic_op_tests.h"

#include <pbkit/pbkit.h>

#include "nxdk_ext.h"
#include "pbkit_ext.h"
#include "test_host.h"

struct NamedLogicOp {
  const char *name;
  uint32_t op;
};

static constexpr NamedLogicOp kLogicOps[] = {
    {"CLEAR", NV097_SET_LOGIC_OP_V_CLEAR},
    {"AND", NV097_SET_LOGIC_OP_V_AND},
    {"AND_REVERSE", NV097_SET_LOGIC_OP_V_AND_REVERSE},
    {"COPY", NV097_SET_LOGIC_OP_V_COPY},
    {"AND_INVERTED", NV097_SET_LOGIC_OP_V_AND_INVERTED},
    {"NOOP", NV097_SET_LOGIC_OP_V_NOOP},
    {"XOR", NV097_SET_LOGIC_OP_V_XOR},
    {"OR", NV097_SET_LOGIC_OP_V_OR},
    {"NOR", NV097_SET_LOGIC_OP_V_NOR},
    {"EQUIV", NV097_SET_LOGIC_OP_V_EQUIV},
    {"INVERT", NV097_SET_LOGIC_OP_V_INVERT},
    {"OR_REVERSE", NV097_SET_LOGIC_OP_V_OR_REVERSE},
    {"COPY_INVERTED", NV097_SET_LOGIC_OP_V_COPY_INVERTED},
    {"OR_INVERTED", NV097_SET_LOGIC_OP_V_OR_INVERTED},
    {"NAND", NV097_SET_LOGIC_OP_V_NAND},
    {"SET", NV097_SET_LOGIC_OP_V_SET},
};

static constexpr uint32_t kBackgroundColor = 0x202020;
static constexpr uint32_t kSourceColor = 0xF0CCAA;
// As signed bytes, red and blue are positive and green is negative.
static constexpr uint32_t kSignedSourceColor = 0x24FC33;
static constexpr uint32_t kDestinationColors[] = {0x000000, 0xFFFFFF, 0x3C0F55, 0x9933CC};

static constexpr float kColumnLeft[] = {60.f, 195.f, 330.f, 465.f};
static constexpr float kColumnWidth = 110.f;
static constexpr int kColumnTextColumn[] = {4, 17, 31, 44};
static constexpr float kTop = 120.f;
static constexpr float kMiddle = 240.f;
static constexpr float kBottom = 360.f;

static constexpr char kBlendPrecedenceTestName[] = "BlendPrecedence";
static constexpr char kBlendPrecedenceSignedAddTestName[] = "BlendPrecedenceSignedAdd";
static constexpr char kNoopDepthStencilTestName[] = "NoopDepthStencil";

static constexpr uint32_t kRGBWriteMask = NV097_SET_COLOR_MASK_RED_WRITE_ENABLE |
                                          NV097_SET_COLOR_MASK_GREEN_WRITE_ENABLE |
                                          NV097_SET_COLOR_MASK_BLUE_WRITE_ENABLE;

static void SetLogicOp(bool enable, uint32_t op = NV097_SET_LOGIC_OP_V_COPY) {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, enable);
  Pushbuffer::Push(NV097_SET_LOGIC_OP, op);
  Pushbuffer::End();
}

static void FillRect(TestHost &host, uint32_t rgb, float left, float top, float right, float bottom) {
  host.SetDiffuse(static_cast<float>((rgb >> 16) & 0xFF) / 255.f, static_cast<float>((rgb >> 8) & 0xFF) / 255.f,
                  static_cast<float>(rgb & 0xFF) / 255.f, 1.f);
  host.DrawScreenQuad(left, top, right, bottom, 1.f);
}

/**
 * Each column's top half is a destination color drawn without a logic op: 0x000000, 0xFFFFFF, 0x3C0F55, 0x9933CC.
 * The background between columns is 0x202020. A source color of 0xF0CCAA is then drawn with the logic op under test
 * across the bottom half of every column and the gaps between them.
 *
 * @tc Op_CLEAR
 *   NV097_SET_LOGIC_OP_V_CLEAR (0x1500). On hardware, each pixel becomes 0: the bottom halves are 000000, 000000,
 *   000000, 000000 left to right, and the gaps are 000000.
 *
 * @tc Op_AND
 *   NV097_SET_LOGIC_OP_V_AND (0x1501). On hardware, each pixel becomes src AND dst: the bottom halves are 000000,
 *   F0CCAA, 300C00, 900088 left to right, and the gaps are 200020.
 *
 * @tc Op_AND_REVERSE
 *   NV097_SET_LOGIC_OP_V_AND_REVERSE (0x1502). On hardware, each pixel becomes src AND NOT dst: the bottom halves are
 *   F0CCAA, 000000, C0C0AA, 60CC22 left to right, and the gaps are D0CC8A.
 *
 * @tc Op_COPY
 *   NV097_SET_LOGIC_OP_V_COPY (0x1503). On hardware, each pixel becomes src: the bottom halves are F0CCAA, F0CCAA,
 *   F0CCAA, F0CCAA left to right, and the gaps are F0CCAA.
 *
 * @tc Op_AND_INVERTED
 *   NV097_SET_LOGIC_OP_V_AND_INVERTED (0x1504). On hardware, each pixel becomes NOT src AND dst: the bottom halves are
 *   000000, 0F3355, 0C0355, 093344 left to right, and the gaps are 002000.
 *
 * @tc Op_NOOP
 *   NV097_SET_LOGIC_OP_V_NOOP (0x1505). On hardware, each pixel becomes dst: the bottom halves are 000000, FFFFFF,
 *   3C0F55, 9933CC left to right, and the gaps are 202020.
 *
 * @tc Op_XOR
 *   NV097_SET_LOGIC_OP_V_XOR (0x1506). On hardware, each pixel becomes src XOR dst: the bottom halves are F0CCAA,
 *   0F3355, CCC3FF, 69FF66 left to right, and the gaps are D0EC8A.
 *
 * @tc Op_OR
 *   NV097_SET_LOGIC_OP_V_OR (0x1507). On hardware, each pixel becomes src OR dst: the bottom halves are F0CCAA, FFFFFF,
 *   FCCFFF, F9FFEE left to right, and the gaps are F0ECAA.
 *
 * @tc Op_NOR
 *   NV097_SET_LOGIC_OP_V_NOR (0x1508). On hardware, each pixel becomes NOT (src OR dst): the bottom halves are 0F3355,
 *   000000, 033000, 060011 left to right, and the gaps are 0F1355.
 *
 * @tc Op_EQUIV
 *   NV097_SET_LOGIC_OP_V_EQUIV (0x1509). On hardware, each pixel becomes NOT (src XOR dst): the bottom halves are
 *   0F3355, F0CCAA, 333C00, 960099 left to right, and the gaps are 2F1375.
 *
 * @tc Op_INVERT
 *   NV097_SET_LOGIC_OP_V_INVERT (0x150A). On hardware, each pixel becomes NOT dst: the bottom halves are FFFFFF,
 *   000000, C3F0AA, 66CC33 left to right, and the gaps are DFDFDF.
 *
 * @tc Op_OR_REVERSE
 *   NV097_SET_LOGIC_OP_V_OR_REVERSE (0x150B). On hardware, each pixel becomes src OR NOT dst: the bottom halves are
 *   FFFFFF, F0CCAA, F3FCAA, F6CCBB left to right, and the gaps are FFDFFF.
 *
 * @tc Op_COPY_INVERTED
 *   NV097_SET_LOGIC_OP_V_COPY_INVERTED (0x150C). On hardware, each pixel becomes NOT src: the bottom halves are 0F3355,
 *   0F3355, 0F3355, 0F3355 left to right, and the gaps are 0F3355.
 *
 * @tc Op_OR_INVERTED
 *   NV097_SET_LOGIC_OP_V_OR_INVERTED (0x150D). On hardware, each pixel becomes NOT src OR dst: the bottom halves are
 *   0F3355, FFFFFF, 3F3F55, 9F33DD left to right, and the gaps are 2F3375.
 *
 * @tc Op_NAND
 *   NV097_SET_LOGIC_OP_V_NAND (0x150E). On hardware, each pixel becomes NOT (src AND dst): the bottom halves are
 *   FFFFFF, 0F3355, CFF3FF, 6FFF77 left to right, and the gaps are DFFFDF.
 *
 * @tc Op_SET
 *   NV097_SET_LOGIC_OP_V_SET (0x150F). On hardware, each pixel becomes all ones: the bottom halves are FFFFFF, FFFFFF,
 *   FFFFFF, FFFFFF left to right, and the gaps are FFFFFF.
 *
 * @tc BlendPrecedence
 *   Three columns with destination 0x3C0F55 in the top half. The source 0xF0CCAA is drawn over the bottom half with,
 *   left to right: blending (ONE, ONE, FUNC_ADD) only, the XOR logic op only, and both blending and the XOR logic op.
 *   On hardware, the bottom halves are FFDBFF, CCC3FF, and CCC3FF: when both are enabled, the logic op replaces
 *   blending.
 *
 * @tc BlendPrecedenceSignedAdd
 *   As BlendPrecedence, but blending uses the V_FUNC_ADD_SIGNED equation (factors ONE, ONE) and the source is 0x24FC33,
 *   whose red and blue are positive and green is negative as signed bytes. On hardware, the bottom halves are 600B88,
 *   18F366, and 18F366: the blend-only result treats green as -4 (0F + FC = 0B) rather than saturating, and when both
 *   are enabled, the logic op replaces blending just as it does for unsigned blends.
 *
 * @tc NoopDepthStencil
 *   Uses a Z24S8 depth buffer cleared to the maximum depth and stencil 0.
 *   Left: a red quad is drawn with the NOOP logic op, the depth test disabled, and the stencil func ALWAYS with a ZPASS
 *   operation of INCR. A green quad is then drawn over the bottom half of that area, wider than the red quad, with
 *   the logic op disabled and the stencil func EQUAL 1. The top half shows whether the NOOP draw wrote color; green in
 *   the bottom half marks pixels whose stencil was incremented.
 *   Right: a red quad is drawn with the NOOP logic op, the depth func ALWAYS, and depth writes enabled. A blue quad is
 *   then drawn at the same depth over the bottom half of that area, wider than the red quad, with the logic op
 *   disabled, the depth func LESS, and depth writes disabled. Blue is hidden where the NOOP draw wrote depth.
 *   On hardware, both top halves stay the 0x202020 background, the left bottom half is green, and blue appears only in
 *   the margins beside the right region: the NOOP draws write no color but still update stencil and depth.
 */
LogicOpTests::LogicOpTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Logic op", config) {
  for (const auto &op : kLogicOps) {
    std::string name = std::string("Op_") + op.name;
    tests_[name] = [this, name, &op]() { TestOp(name, op.op); };
  }
  tests_[kBlendPrecedenceTestName] = [this]() {
    TestBlendPrecedence(kBlendPrecedenceTestName, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, kSourceColor);
  };
  tests_[kBlendPrecedenceSignedAddTestName] = [this]() {
    TestBlendPrecedence(kBlendPrecedenceSignedAddTestName, NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED,
                        kSignedSourceColor);
  };
  tests_[kNoopDepthStencilTestName] = [this]() { TestNoopDepthStencil(kNoopDepthStencilTestName); };
}

void LogicOpTests::Initialize() {
  TestSuite::Initialize();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

void LogicOpTests::Deinitialize() {
  SetLogicOp(false);
  host_.SetBlend(false);
  host_.SetColorMask();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZPASS, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::End();

  TestSuite::Deinitialize();
}

static void SetupCommonState(TestHost &host) {
  SetLogicOp(false);
  host.SetBlend(false);
  host.SetColorMask();
  host.SetAlphaFunc(false, NV097_SET_ALPHA_FUNC_V_ALWAYS);
  host.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::End();
}

void LogicOpTests::TestOp(const std::string &name, uint32_t op) {
  host_.PrepareDraw(0xFF000000 | kBackgroundColor);
  SetupCommonState(host_);

  for (uint32_t i = 0; i < 4; ++i) {
    FillRect(host_, kDestinationColors[i], kColumnLeft[i], kTop, kColumnLeft[i] + kColumnWidth, kBottom);
  }

  host_.SetColorMask(kRGBWriteMask);
  SetLogicOp(true, op);
  FillRect(host_, kSourceColor, kColumnLeft[0] - 20.f, kMiddle, kColumnLeft[3] + kColumnWidth + 20.f, kBottom);
  SetLogicOp(false);
  host_.SetColorMask();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(2, 0, "Top: dst. Bottom: src F0CCAA with op.");
  for (uint32_t i = 0; i < 4; ++i) {
    pb_printat(15, kColumnTextColumn[i], "%06X", kDestinationColors[i]);
  }
  pb_draw_text_screen();

  FinishDraw(name);
}

void LogicOpTests::TestBlendPrecedence(const std::string &name, uint32_t equation, uint32_t source) {
  host_.PrepareDraw(0xFF000000 | kBackgroundColor);
  SetupCommonState(host_);

  static constexpr uint32_t kDestination = 0x3C0F55;
  for (uint32_t i = 0; i < 3; ++i) {
    FillRect(host_, kDestination, kColumnLeft[i], kTop, kColumnLeft[i] + kColumnWidth, kBottom);
  }

  host_.SetColorMask(kRGBWriteMask);
  auto draw_source = [this, equation, source](uint32_t column, bool blend, bool logic_op) {
    host_.SetBlend(blend, equation, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);
    SetLogicOp(logic_op, NV097_SET_LOGIC_OP_V_XOR);
    FillRect(host_, source, kColumnLeft[column], kMiddle, kColumnLeft[column] + kColumnWidth, kBottom);
  };
  draw_source(0, true, false);
  draw_source(1, false, true);
  draw_source(2, true, true);

  SetLogicOp(false);
  host_.SetBlend(false);
  host_.SetColorMask();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(2, 0, "Top: dst 3C0F55. Bottom: src %06X.", source);
  pb_printat(15, kColumnTextColumn[0], "Blend");
  pb_printat(15, kColumnTextColumn[1], "XOR");
  pb_printat(15, kColumnTextColumn[2], "Both");
  pb_draw_text_screen();

  FinishDraw(name);
}

void LogicOpTests::TestNoopDepthStencil(const std::string &name) {
  host_.SetSurfaceFormat(host_.GetColorBufferFormat(),
                         static_cast<TestHost::SurfaceZetaFormat>(NV097_SET_SURFACE_FORMAT_ZETA_Z24S8),
                         host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.PrepareDraw(0xFF000000 | kBackgroundColor, 0xFFFFFFFF, 0);

  // Disable color/zeta limit errors.
  auto crash_register = reinterpret_cast<volatile uint32_t *>(PGRAPH_REGISTER_BASE + 0x880);
  auto crash_register_pre_test = *crash_register;
  *crash_register = crash_register_pre_test & (~0x800);

  SetupCommonState(host_);

  static constexpr float kStencilLeft = 80.f;
  static constexpr float kDepthLeft = 360.f;
  static constexpr float kRegionWidth = 200.f;
  static constexpr float kOverlayMargin = 30.f;

  // Stencil.
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_REF, 0);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC, NV097_SET_STENCIL_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_FAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZFAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZPASS, NV097_SET_STENCIL_OP_V_INCR);
  Pushbuffer::End();

  SetLogicOp(true, NV097_SET_LOGIC_OP_V_NOOP);
  FillRect(host_, 0xFF0000, kStencilLeft, kTop, kStencilLeft + kRegionWidth, kBottom);
  SetLogicOp(false);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZPASS, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_REF, 1);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC, NV097_SET_STENCIL_FUNC_V_EQUAL);
  Pushbuffer::End();
  FillRect(host_, 0x00BF00, kStencilLeft - kOverlayMargin, kMiddle, kStencilLeft + kRegionWidth + kOverlayMargin,
           kBottom);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::End();

  // Depth.
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::End();

  SetLogicOp(true, NV097_SET_LOGIC_OP_V_NOOP);
  FillRect(host_, 0xFF0000, kDepthLeft, kTop, kDepthLeft + kRegionWidth, kBottom);
  SetLogicOp(false);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::End();
  FillRect(host_, 0x0000BF, kDepthLeft - kOverlayMargin, kMiddle, kDepthLeft + kRegionWidth + kOverlayMargin, kBottom);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::End();

  *crash_register = crash_register_pre_test;

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(2, 0, "Top: NOOP draw. Bottom: stencil/depth probe.");
  pb_printat(15, 6, "Stencil");
  pb_printat(15, 36, "Depth");
  pb_draw_text_screen();

  FinishDraw(name);
}
