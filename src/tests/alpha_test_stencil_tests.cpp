#include "alpha_test_stencil_tests.h"

#include <pbkit/pbkit.h>

#include "nxdk_ext.h"
#include "pbkit_ext.h"
#include "test_host.h"

static constexpr uint32_t kAlphaRef = 0x10;

struct AlphaTestPatch {
  const char *label;
  bool alpha_test_enabled;
  uint32_t alpha_func;
  uint32_t alpha;
};

static constexpr AlphaTestPatch kPatches[] = {
    {"Off a=00", false, NV097_SET_ALPHA_FUNC_V_ALWAYS, 0x00}, {"GT a=00", true, NV097_SET_ALPHA_FUNC_V_GREATER, 0x00},
    {"GT a=08", true, NV097_SET_ALPHA_FUNC_V_GREATER, 0x08},  {"GT a=40", true, NV097_SET_ALPHA_FUNC_V_GREATER, 0x40},
    {"Never", true, NV097_SET_ALPHA_FUNC_V_NEVER, 0xFF},
};

static constexpr float kPatchLeft = 40.f;
static constexpr float kPatchWidth = 100.f;
static constexpr float kPatchStride = 115.f;
static constexpr float kPatchTop = 150.f;
static constexpr float kPatchBottom = 330.f;
static constexpr int kPatchTextColumn[] = {2, 14, 25, 37, 48};

/**
 * Patches, left to right (alpha reference 0x10):
 *   Off a=00 - alpha test disabled, alpha 0x00.
 *   GT a=00 - alpha test GREATER, alpha 0x00.
 *   GT a=08 - alpha test GREATER, alpha 0x08.
 *   GT a=40 - alpha test GREATER, alpha 0x40.
 *   Never - alpha test NEVER, alpha 0xFF.
 *
 * @tc DepthOff_ZPass
 *   Depth test disabled. The stencil ZPASS operation is INCR. On hardware, Off a=00 and GT a=40 are green, while
 *   GT a=00, GT a=08, and Never are blue: fragments rejected by the alpha test write neither color nor stencil.
 *
 * @tc DepthPass_ZPass
 *   Depth test LEQUAL with depth writes disabled and the depth buffer cleared to the maximum value, so every patch
 *   passes the depth test. The stencil ZPASS operation is INCR. On hardware, Off a=00 and GT a=40 are green, while
 *   GT a=00, GT a=08, and Never are blue: fragments rejected by the alpha test write neither color nor stencil.
 *
 * @tc DepthFail_ZFail
 *   Depth test LEQUAL with depth writes disabled and the depth buffer cleared to 0, so every patch fails the depth
 *   test. The stencil ZFAIL operation is INCR. On hardware, Off a=00 and GT a=40 are green, while GT a=00, GT a=08,
 *   and Never are blue: fragments rejected by the alpha test do not apply the ZFAIL operation.
 */
AlphaTestStencilTests::AlphaTestStencilTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Alpha test stencil", config) {
  tests_["DepthOff_ZPass"] = [this]() { Test("DepthOff_ZPass", DepthMode::kOff); };
  tests_["DepthPass_ZPass"] = [this]() { Test("DepthPass_ZPass", DepthMode::kPass); };
  tests_["DepthFail_ZFail"] = [this]() { Test("DepthFail_ZFail", DepthMode::kFail); };
}

void AlphaTestStencilTests::Initialize() {
  TestSuite::Initialize();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

void AlphaTestStencilTests::Deinitialize() {
  host_.SetAlphaFunc(false, NV097_SET_ALPHA_FUNC_V_ALWAYS);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_FAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZFAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZPASS, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::End();

  TestSuite::Deinitialize();
}

void AlphaTestStencilTests::Test(const std::string &name, DepthMode depth_mode) {
  host_.SetSurfaceFormat(host_.GetColorBufferFormat(),
                         static_cast<TestHost::SurfaceZetaFormat>(NV097_SET_SURFACE_FORMAT_ZETA_Z24S8),
                         host_.GetFramebufferWidth(), host_.GetFramebufferHeight());

  const uint32_t depth_clear = depth_mode == DepthMode::kFail ? 0 : 0xFFFFFFFF;
  host_.PrepareDraw(0xFF000060, depth_clear, 0);

  // Disable color/zeta limit errors.
  auto crash_register = reinterpret_cast<volatile uint32_t *>(PGRAPH_REGISTER_BASE + 0x880);
  auto crash_register_pre_test = *crash_register;
  *crash_register = crash_register_pre_test & (~0x800);

  host_.SetBlend(false);
  host_.SetColorMask();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  const uint32_t zpass_op = depth_mode == DepthMode::kFail ? NV097_SET_STENCIL_OP_V_KEEP : NV097_SET_STENCIL_OP_V_INCR;
  const uint32_t zfail_op = depth_mode == DepthMode::kFail ? NV097_SET_STENCIL_OP_V_INCR : NV097_SET_STENCIL_OP_V_KEEP;

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, depth_mode != DepthMode::kOff);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LEQUAL);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_REF, 0);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC, NV097_SET_STENCIL_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_FAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZFAIL, zfail_op);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZPASS, zpass_op);
  Pushbuffer::Push(NV097_SET_ALPHA_REF, kAlphaRef);
  Pushbuffer::End();

  float left = kPatchLeft;
  for (const auto &patch : kPatches) {
    host_.SetAlphaFunc(patch.alpha_test_enabled, patch.alpha_func);
    host_.SetDiffuse(1.f, 0.f, 0.f, static_cast<float>(patch.alpha) / 255.f);
    host_.DrawScreenQuad(left, kPatchTop, left + kPatchWidth, kPatchBottom, 1.f);
    left += kPatchStride;
  }

  host_.SetAlphaFunc(false, NV097_SET_ALPHA_FUNC_V_ALWAYS);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZFAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZPASS, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_REF, 1);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC, NV097_SET_STENCIL_FUNC_V_EQUAL);
  Pushbuffer::End();

  host_.SetDiffuse(0.f, 0.75f, 0.f, 1.f);
  host_.DrawScreenQuad(kPatchLeft - 10.f, kPatchTop - 10.f, left - kPatchStride + kPatchWidth + 10.f,
                       kPatchBottom + 10.f, 1.f);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::End();

  *crash_register = crash_register_pre_test;

  pb_printat(0, 0, "%s", name.c_str());
  for (uint32_t i = 0; i < 5; ++i) {
    pb_printat(4, kPatchTextColumn[i], "%s", kPatches[i].label);
  }
  pb_printat(14, 2, "Green: stencil incremented. Blue: unchanged.");
  pb_draw_text_screen();

  FinishDraw(name);
}
