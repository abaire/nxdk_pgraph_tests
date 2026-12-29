#include "zpass_pixel_count_tests.h"

#include <pbkit/pbkit.h>

#include "debug_output.h"
#include "nxdk_ext.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_generator.h"
#include "vertex_buffer.h"

static constexpr char kTestName[] = "ZPass";

// PBKit initializes channel 12 as the DMA_REPORT context object.
// https://github.com/XboxDev/nxdk/blob/4171d5bfe5260c0dd2d42f4efeb9ec1d44788867/lib/pbkit/pbkit.c#L2828
const uint32_t kDefaultReportContextChannel = 12;

// https://github.com/XboxDev/nxdk/blob/4171d5bfe5260c0dd2d42f4efeb9ec1d44788867/lib/pbkit/pbkit.c#L2657
// https://github.com/XboxDev/nxdk/blob/4171d5bfe5260c0dd2d42f4efeb9ec1d44788867/lib/pbkit/nv_objects.h#L862
// https://github.com/XboxDev/nxdk/blob/4171d5bfe5260c0dd2d42f4efeb9ec1d44788867/lib/pbkit/nv_regs.h#L44

static constexpr char kSignedAddTestName[] = "ZPassSignedAdd";
static constexpr char kSignedAddDepthTestName[] = "ZPassSignedAddDepth";
static constexpr char kSignedReverseSubtractTestName[] = "ZPassSignedRevSub";
static constexpr char kSignedReverseSubtractDepthTestName[] = "ZPassSignedRevSubDepth";
static constexpr char kPointSpriteTestName[] = "ZPassPointSprite";
static constexpr char kPointSpriteAlphaTestTestName[] = "ZPassPointSpriteAlphaTest";
static constexpr char kClipBaselineTestName[] = "ZPassClipBaseline";
static constexpr char kClipSurfaceTestName[] = "ZPassClipSurface";
static constexpr char kClipWindowInclTestName[] = "ZPassClipWindowIncl";
static constexpr char kClipWindowExclTestName[] = "ZPassClipWindowExcl";

struct NamedSurfaceFormat {
  const char *name;
  TestHost::SurfaceColorFormat format;
};

// ARGB8 is the control: it has no forced alpha, so nothing about it should change the count.
static constexpr NamedSurfaceFormat kFixedAlphaFormats[] = {
    {"ARGB8", TestHost::SCF_A8R8G8B8},
    {"X_ZRGB8", TestHost::SCF_X8R8G8B8_Z8R8G8B8},
    {"X_ORGB8", TestHost::SCF_X8R8G8B8_O8R8G8B8},
};

static std::string MakeFixedAlphaTestName(const char *format_name, bool logic_op) {
  char buf[48];
  snprintf(buf, sizeof(buf), "ZPass%s_%s", logic_op ? "LogicOp" : "Surface", format_name);
  return buf;
}

static std::string MakePointSizeTestName(uint32_t point_size, bool programmable = false) {
  char buf[32];
  snprintf(buf, sizeof(buf), "ZPassPointSize%s-0x%04X", programmable ? "VS" : "", point_size);
  return buf;
}

// Widest line (in 1/8 pixels) for which the ZPassLineWidth tests also draw lines at various sub-pixel positions.
static constexpr uint32_t kMaxSubpixelLineWidth = 16;

static std::string MakeLineWidthTestName(uint32_t point_size) {
  char buf[32];
  snprintf(buf, sizeof(buf), "ZPassLineWidth-0x%04X", point_size);
  return buf;
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc ZPass
 *   Tests the basic behavior of ZPASS_PIXEL_COUNT reports.
 *   The counter is cleared via NV097_CLEAR_REPORT_VALUE and then four quads are rendered with depth testing enabled.
 *   The second quad is completely obscured by the first. The final quad is halfway offscreen. The expected pixel count
 *   is then compared to the report value. Next, without clearing the report, one final quad is rendered partially on
 *   top of the fourth quad and the report is fetched again, confirming that it now contains the result of the entire
 *   draw.
 *
 * @tc ZPassSurface_ARGB8
 *   Sets the framebuffer to NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 and clears it to 0xFF808080. Depth test (LESS)
 *   and depth writes are enabled with blending disabled. An unblended 32x64 quad is drawn at depth 0 over the left half
 *   of a 64x64 area without counting. The report is then cleared, counting is enabled and an unblended 64x64 quad is
 *   drawn at depth 1 over the whole area. The framebuffer format is set back to A8R8G8B8 and the report is printed.
 *   The report is 2048: only the unoccluded half passes, and each pixel is counted once.
 *
 * @tc ZPassSurface_X_ZRGB8
 *   As ZPassSurface_ARGB8 with the framebuffer in NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8. The report is
 *   2048. Every pixel of the saved image has alpha 0.
 *
 * @tc ZPassSurface_X_ORGB8
 *   As ZPassSurface_ARGB8 with the framebuffer in NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8. The report is
 *   2048.
 *
 * @tc ZPassLogicOp_ARGB8
 *   As ZPassSurface_ARGB8, but with NV097_SET_LOGIC_OP_ENABLE set and the logic op XOR applied to both the occluder
 *   and the counted quad. The report is 2048.
 *
 * @tc ZPassLogicOp_X_ZRGB8
 *   As ZPassLogicOp_ARGB8 with the framebuffer in NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8. The report is
 *   2048. Every pixel of the saved image has alpha 0.
 *
 * @tc ZPassLogicOp_X_ORGB8
 *   As ZPassLogicOp_ARGB8 with the framebuffer in NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8. The report is
 *   2048.
 *
 * @tc ZPassSignedAdd
 *   Fills the framebuffer with 0xFF808080 and disables depth test, stencil test and blending. The report is cleared and
 *   zpass pixel counting is enabled. A 64x64 quad (4096 pixels) with diffuse color 0x02FE02FE (A=0x02, R=0xFE,
 *   G=0x02, B=0xFE) is then drawn with blending enabled, equation V_FUNC_ADD_SIGNED and factors ONE/ONE. The report is
 *   fetched and printed along with the CPU-read framebuffer value at the center of each half of the quad. The report
 *   is 4096 and both halves read 0xFF7E827E: the signed source is applied while pixels are counted, and each pixel is
 *   counted once.
 *
 * @tc ZPassSignedAddDepth
 *   Like ZPassSignedAdd, but the depth test (LESS) and depth writes are enabled (stencil test remains disabled), and
 *   both stay enabled during the signed draw. Before the report is cleared and counting is enabled, an unblended 32x64
 *   quad with diffuse color 0xFF2040A0 is drawn at depth 0 over the left half of the signed quad's area. The signed
 *   quad (4096 pixels, 2048 of which are not covered by the occluder) is then drawn at depth 1 with blending enabled.
 *   The report and the CPU-read framebuffer values at the centers of the occluded and unoccluded halves are printed.
 *   The report is 2048. The occluded half reads 0xFFA04020 (the occluder) and the unoccluded half reads 0xFF7E827E.
 *
 * @tc ZPassSignedRevSub
 *   Identical to ZPassSignedAdd, except that the blend equation is V_FUNC_REVERSE_SUBTRACT_SIGNED. The report is 4096
 *   and both halves read 0xFD827E82.
 *
 * @tc ZPassSignedRevSubDepth
 *   Identical to ZPassSignedAddDepth, except that the blend equation is V_FUNC_REVERSE_SUBTRACT_SIGNED. The report is
 *   2048. The occluded half reads 0xFFA04020 and the unoccluded half reads 0xFD827E82.
 *
 * @tc ZPassLineWidth-0x0000
 *   Draws a 128x128 quad and two horizontal 64 pixel long lines with NV097_SET_LINE_WIDTH set to the value in the
 *   test name (in 1/8 pixels) while zpass pixel counting is enabled. The first line is behind the quad. The report
 *   contains the 16384 pixels of the quad and the visible pixels of the second line. The vertical position of the
 *   lines is 1/32 pixel from a pixel center.
 *   The table shows the reports of further lines, each counted on its own with the depth test set to ALWAYS: H (16,
 *   0), V (0, 16) and S (16, 8), with the multisample enable bit of NV097_SET_SMOOTHING_CONTROL off and on. The
 *   columns give the sub-pixel position in y (x for V) of the start of the line; 1/2 is a pixel center. The lines are
 *   visible at the bottom, multisample off in the upper row, in the order H, V, S and by position. A "!" after a
 *   report marks one that differs from the number of pixels drawn; no report has one.
 *   With a line width of 0 no line is drawn. The first report is 16384 and all reports in the table are 0.
 *
 * @tc ZPassLineWidth-0x0001
 *   As ZPassLineWidth-0x0000 with a line width of 1/8 pixel. The first report is 16448 (a one pixel thick line).
 *   Lines have no minimum thickness: pixels are only drawn and counted if their center is within the line, as
 *   described in UnsmoothedLineCoverage of the "Smoothing control" suite. Most lines in the table draw nothing and
 *   the S lines have gaps.
 *      MS     0  1/4  1/2  3/4
 *     off H  0    0   16    0
 *     off V  0    0   16    0
 *     off S  0    8    0    8
 *     on H   0    0   16    0
 *     on V   0    0   16    0
 *     on S   0    8    0    8
 *
 * @tc ZPassLineWidth-0x0004
 *   As ZPassLineWidth-0x0001 with a line width of 1/2 pixel. The first report is 16448.
 *      MS     0  1/4  1/2  3/4
 *     off H  0    0   16   16
 *     off V  0   16   16    0
 *     off S  8    8    8    8
 *     on H   0    0   16   16
 *     on V   0   16   16    0
 *     on S  16    8   16    8
 *
 * @tc ZPassLineWidth-0x0008
 *   As ZPassLineWidth-0x0001 with a line width of 1 pixel. The first report is 16448. Every report in the table is
 *   16, except for 24 in "on S" at 1/4 and 3/4.
 *
 * @tc ZPassLineWidth-0x000F
 *   As ZPassLineWidth-0x0001 with a line width of 1 7/8 pixels. The first report is 16448.
 *      MS     0  1/4  1/2  3/4
 *     off H 32   32   16   32
 *     off V 32   32   16   32
 *     off S 32   24   32   24
 *     on H  32   32   16   32
 *     on V  32   32   16   32
 *     on S  32   40   32   40
 *
 * @tc ZPassLineWidth-0x0010
 *   As ZPassLineWidth-0x0001 with a line width of 2 pixels. The first report is 16512. Every report in the table is
 *   32, except for "on S", where all are 40.
 *
 * @tc ZPassLineWidth-0x0040
 *   As ZPassLineWidth-0x0000 with a line width of 8 pixels and without the table. The report is 16896.
 *
 * @tc ZPassLineWidth-0x00FF
 *   As ZPassLineWidth-0x0000 with a line width of 31 7/8 pixels and without the table. The report is 18368.
 *
 * @tc ZPassLineWidth-0x01F8
 *   As ZPassLineWidth-0x0000 with a line width of 63 pixels and without the table. The report is 20416.
 *
 * @tc ZPassPointSprite
 *   Clears the framebuffer to 0xFF333333 and enables depth test (LESS) and depth writes. A 32x32 swizzled A8R8G8B8
 *   texture is bound to stage 3 containing a 2x2 checkerboard of 16x16 texel cells, alternating opaque white
 *   (0xFFFFFFFF) and fully transparent white (0x00FFFFFF), sampled with nearest filtering.
 *   NV097_SET_POINT_SMOOTH_ENABLE is set, point params are disabled and the point size is 32 pixels. The final
 *   combiner outputs texture 3 color and alpha, and blending is enabled with SRC_ALPHA / ONE_MINUS_SRC_ALPHA. The
 *   report is cleared, counting is enabled and a single point is drawn. The report is 1024: every pixel covered by the
 *   point is counted, including the 512 whose texels are fully transparent. The image shows a 32x32 sprite with white
 *   upper-left and lower-right quadrants, and the depth buffer is written across the entire 32x32 point.
 *
 * @tc ZPassPointSpriteAlphaTest
 *   As ZPassPointSprite, with alpha testing enabled (GREATER than 0x7F) so that fragments from transparent texels are
 *   discarded. The report is 512, and the depth buffer is only written in the upper-left and lower-right quadrants.
 *
 * @tc ZPassClipBaseline
 *   Clears the framebuffer to 0xFF333333, disables depth, stencil and logic op, resets the surface clip to the full
 *   framebuffer and sets window clip regions 0 and 1 to the full framebuffer in inclusive mode. The report is cleared,
 *   counting is enabled and a 64x64 quad (4096 pixels) with diffuse 0xFFE0A040 is drawn at 400,100. The report and
 *   the number of quad-area pixels holding the quad colour (read back as 0xFF40A0E0) are printed, along with pixel A
 *   (424,136) and pixel B (450,150). The report is 4096, 4096 pixels are written, and both A and B read 0xFF40A0E0.
 *   This is the control for the other ZPassClip pages.
 *
 * @tc ZPassClipSurface
 *   As ZPassClipBaseline, with NV097_SET_SURFACE_CLIP_HORIZONTAL / VERTICAL set to 416,120 16x32 during the counted
 *   draw. Only a 16x32 block of the quad is drawn. The report is 512 and 512 pixels are written. Pixel A reads
 *   0xFF40A0E0 and pixel B reads the 0xFF333333 background.
 *
 * @tc ZPassClipWindowIncl
 *   As ZPassClipBaseline, with NV097_SET_WINDOW_CLIP_TYPE inclusive and window clip regions 0 and 1 both set to left
 *   416, top 120, right 432, bottom 152 during the counted draw. Only a 17x33 block of the quad is drawn: the right and
 *   bottom coordinates are inclusive. The report is 561 and 561 pixels are written. Pixel A reads 0xFF40A0E0 and pixel
 *   B reads the 0xFF333333 background.
 *
 * @tc ZPassClipWindowExcl
 *   As ZPassClipWindowIncl, with NV097_SET_WINDOW_CLIP_TYPE exclusive. The quad is drawn with a 17x33 hole of
 *   background. The report is 3535 (4096 - 561) and 3535 pixels are written. Pixel A reads the 0xFF333333 background
 *   and pixel B reads 0xFF40A0E0.
 */
ZPassPixelCountTests::ZPassPixelCountTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "ZPass pixel count", config) {
  tests_[kTestName] = [this]() { Test(); };

  for (const auto &fmt : kFixedAlphaFormats) {
    for (auto logic_op : {false, true}) {
      auto name = MakeFixedAlphaTestName(fmt.name, logic_op);
      tests_[name] = [this, name, fmt, logic_op]() { TestFixedAlphaSurface(name, fmt.format, fmt.name, logic_op); };
    }
  }

  tests_[kSignedAddTestName] = [this]() {
    TestSignedBlend(kSignedAddTestName, NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED, "ADD_SIGNED", false);
  };
  tests_[kSignedAddDepthTestName] = [this]() {
    TestSignedBlend(kSignedAddDepthTestName, NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED, "ADD_SIGNED", true);
  };
  tests_[kSignedReverseSubtractTestName] = [this]() {
    TestSignedBlend(kSignedReverseSubtractTestName, NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED,
                    "REVERSE_SUBTRACT_SIGNED", false);
  };
  tests_[kSignedReverseSubtractDepthTestName] = [this]() {
    TestSignedBlend(kSignedReverseSubtractDepthTestName, NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED,
                    "REVERSE_SUBTRACT_SIGNED", true);
  };

  static constexpr uint32_t kPointSizeTests[] = {0, 1, 4, 7, 8, 9, 15, 16, 64, 255, 256, (63 << 3), ((63 << 3) + 7)};
  for (auto point_size : kPointSizeTests) {
    tests_[MakePointSizeTestName(point_size)] = [this, point_size]() { TestPointSize(point_size); };
    tests_[MakePointSizeTestName(point_size, true)] = [this, point_size]() { TestPointSizeProgrammable(point_size); };
  }

  tests_[kPointSpriteTestName] = [this]() { TestPointSprite(kPointSpriteTestName, false); };
  tests_[kPointSpriteAlphaTestTestName] = [this]() { TestPointSprite(kPointSpriteAlphaTestTestName, true); };

  tests_[kClipBaselineTestName] = [this]() { TestClipCount(kClipBaselineTestName, ClipKind::kNone); };
  tests_[kClipSurfaceTestName] = [this]() { TestClipCount(kClipSurfaceTestName, ClipKind::kSurface); };
  tests_[kClipWindowInclTestName] = [this]() { TestClipCount(kClipWindowInclTestName, ClipKind::kWindowInclusive); };
  tests_[kClipWindowExclTestName] = [this]() { TestClipCount(kClipWindowExclTestName, ClipKind::kWindowExclusive); };

  static constexpr uint32_t kLineWidthTests[] = {0, 1, 4, 8, 15, 16, 64, 255, 504};
  for (auto line_width : kLineWidthTests) {
    tests_[MakeLineWidthTestName(line_width)] = [this, line_width]() { TestLineWidth(line_width); };
  }
}

void ZPassPixelCountTests::Initialize() {
  TestSuite::Initialize();
  host_.SetVertexShaderProgram(nullptr);

  static constexpr auto kReportContextArraySize = sizeof(*report_context_object_) * 4;
  report_context_object_ =
      static_cast<ZPassReport *>(MmAllocateContiguousMemoryEx(kReportContextArraySize, 0, MAXRAM, 0, PAGE_READWRITE));
  memset(report_context_object_, 0, kReportContextArraySize);

  pb_create_dma_ctx(kNextContextChannel, DMA_CLASS_3D, reinterpret_cast<uint32_t>(report_context_object_),
                    kReportContextArraySize, &report_dma_ctx_);
  pb_bind_channel(&report_dma_ctx_);
}

void ZPassPixelCountTests::Deinitialize() {
  TestSuite::Deinitialize();

  if (report_context_object_) {
    MmFreeContiguousMemory(report_context_object_);
    report_context_object_ = nullptr;
  }
}

void ZPassPixelCountTests::Test() {
  host_.PrepareDraw(0xFF333333);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);

  Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);

  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::End();

  static constexpr auto kQuadSize = 128.f;
  static constexpr auto kFrontX = 32.f;
  static constexpr auto kFrontY = 240.f;
  static constexpr auto kFrontZ = 0.f;
  static constexpr auto kNonOverlapX = kFrontX + kQuadSize * 1.5f;

  // Draw a quad at Z = 0 to prime the depth buffer.
  host_.SetDiffuse(0xFF773377);
  host_.DrawScreenQuad(kFrontX, kFrontY, kFrontX + kQuadSize, kFrontY + kQuadSize, kFrontZ);

  // Draw another quad behind the first one, it should be entirely culled and not affect the pixel count.
  host_.SetDiffuse(0xFFFF0000);
  host_.DrawScreenQuad(kFrontX, kFrontY, kFrontX + kQuadSize, kFrontY + kQuadSize, kFrontZ + 1.f);

  // Draw a quad that is not occluded to establish the baseline count.
  host_.SetDiffuse(0xFF777733);
  host_.DrawScreenQuad(kNonOverlapX, kFrontY, kNonOverlapX + kQuadSize, kFrontY + kQuadSize, kFrontZ);

  // Draw a quad partially offscreen.
  const auto left = host_.GetFramebufferWidthF() - kQuadSize * 0.5f;
  host_.SetDiffuse(0xFFE0E0E0);
  host_.DrawScreenQuad(left, kFrontY, left + kQuadSize, kFrontY + kQuadSize, kFrontZ);

  // The number of pixels that should be written by the test quad.
  static constexpr uint32_t kQuadPixels = kQuadSize * kQuadSize;
  static constexpr uint32_t kHalfQuadPixels = kQuadPixels >> 1;

  // Expect 2 full quads and one half.
  static constexpr uint32_t kExpectedPassedPixels = kQuadPixels * 2 + kHalfQuadPixels;

  // Disable z-pass counting and request the report.
  static constexpr auto kReportOffset = 0;  // DMA context already points directly at the buffer.
  static constexpr auto kSemaphoreReleaseValue = 0xABC;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_GET_REPORT,
                   SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) | kReportOffset);
  Pushbuffer::End(true);

  // Draw an additional quad and save a second report.
  host_.SetDiffuse(0xFF33CC33);
  host_.DrawScreenQuad(left, kFrontY - kQuadSize * 0.5f, left + kQuadSize, kFrontY + kQuadSize * 0.5f, kFrontZ - 0.1f);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_GET_REPORT, SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) |
                                         kReportOffset + sizeof(ZPassReport));
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);

  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
  Pushbuffer::End(true);

  GPUFence::SignalAndWait(kSemaphoreReleaseValue, GPUFence::kDefaultTimeoutMilliseconds);

  pb_print("%s\n", kTestName);
  pb_print("\n");
  pb_print("SEMAPHORE 0x%X [%s]\n", GPUFence::Read(), GPUFence::Read() == kSemaphoreReleaseValue ? "PASS" : "FAIL");

  auto print_report = [this](uint32_t report_index, uint32_t expected_pixels) {
    const auto offset = kReportOffset + report_index * sizeof(ZPassReport);
    const auto &report = report_context_object_[report_index];
    pb_print("\n");
    pb_print("GET_REPORT at 0x%X\n", offset);
    // Timestamp is a 64-bit nanosecond counter. To avoid non-determinism, it is omitted.
    //    pb_print(".timestamp: 0x%llX\n", report.timestamp);
    pb_print(".report: 0x%X (%u) [%s]\n", report.report, report.report,
             (report.report == expected_pixels) ? "PASS" : "FAIL");
    pb_print(".reserved: 0x%X\n", report.reserved);
  };

  print_report(0, kExpectedPassedPixels);
  print_report(1, kExpectedPassedPixels + kHalfQuadPixels);

  pb_draw_text_screen();

  FinishDraw(kTestName, true);
}

void ZPassPixelCountTests::TestSignedBlend(const char *name, uint32_t blend_equation, const char *equation_name,
                                           bool depth_test) {
  static constexpr auto kQuadSize = 64.f;
  static constexpr auto kQuadX = 420.f;
  static constexpr auto kQuadY = 100.f;
  static constexpr uint32_t kQuadPixels = kQuadSize * kQuadSize;
  const uint32_t kVisiblePixels = depth_test ? kQuadPixels / 2 : kQuadPixels;
  static constexpr uint32_t kDestinationColor = 0xFF808080;

  host_.SetBlend(false);
  host_.PrepareDraw(kDestinationColor);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetColorMask();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, depth_test);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, depth_test);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::End();

  if (depth_test) {
    // Prime the depth buffer over the left half of the signed quad without counting.
    host_.SetDiffuse(0xFF2040A0);
    host_.DrawScreenQuad(kQuadX, kQuadY, kQuadX + kQuadSize * 0.5f, kQuadY + kQuadSize, 0.f);
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
  Pushbuffer::End();

  host_.SetBlend(true, blend_equation, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);
  host_.SetDiffuse(0x02FE02FE);
  host_.DrawScreenQuad(kQuadX, kQuadY, kQuadX + kQuadSize, kQuadY + kQuadSize, 1.f);
  host_.SetBlend(false);

  static constexpr auto kReportOffset = 0;
  static constexpr auto kSemaphoreReleaseValue = 0xDEF;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_GET_REPORT,
                   SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) | kReportOffset);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
  Pushbuffer::End(true);

  GPUFence::SignalAndWait(kSemaphoreReleaseValue, GPUFence::kDefaultTimeoutMilliseconds);

  auto read_pixel = [](float x, float y) {
    auto fb = reinterpret_cast<volatile uint8_t *>(pb_back_buffer());
    auto row = reinterpret_cast<volatile uint32_t *>(fb + static_cast<uint32_t>(y) * pb_back_buffer_pitch());
    return row[static_cast<uint32_t>(x)];
  };
  const uint32_t left_value = read_pixel(kQuadX + kQuadSize * 0.25f, kQuadY + kQuadSize * 0.5f);
  const uint32_t right_value = read_pixel(kQuadX + kQuadSize * 0.75f, kQuadY + kQuadSize * 0.5f);

  pb_printat(0, 0, "%s", name);
  pb_printat(1, 0, "%s ONE/ONE", equation_name);
  pb_printat(2, 0, "dst 0x%08X src 0x02FE02FE", kDestinationColor);
  pb_printat(3, 0, "Depth test: %s", depth_test ? "LESS" : "off");
  pb_printat(5, 0, "Quad area: %u", kQuadPixels);
  pb_printat(6, 0, "Unoccluded: %u", kVisiblePixels);
  pb_printat(7, 0, "Report: %u", report_context_object_[0].report);
  pb_printat(9, 0, "Left half:  0x%08X", left_value);
  pb_printat(10, 0, "Right half: 0x%08X", right_value);
  pb_draw_text_screen();

  FinishDraw(name, true);
}

void ZPassPixelCountTests::TestFixedAlphaSurface(const std::string &name, TestHost::SurfaceColorFormat surface_format,
                                                 const char *format_name, bool logic_op) {
  static constexpr auto kQuadSize = 64.f;
  static constexpr auto kQuadX = 420.f;
  static constexpr auto kQuadY = 100.f;
  static constexpr uint32_t kQuadPixels = kQuadSize * kQuadSize;
  static constexpr uint32_t kExpectedPixels = kQuadPixels / 2;
  static constexpr uint32_t kBackground = 0xFF808080;

  host_.SetBlend(false);
  host_.PrepareDraw(kBackground);

  const auto zeta_format = host_.GetDepthBufferFormat();
  const auto framebuffer_width = host_.GetFramebufferWidth();
  const auto framebuffer_height = host_.GetFramebufferHeight();
  host_.SetSurfaceFormatImmediate(surface_format, zeta_format, framebuffer_width, framebuffer_height);
  host_.ClearColorRegion(kBackground);

  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetColorMask();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, logic_op);
  Pushbuffer::Push(NV097_SET_LOGIC_OP, NV097_SET_LOGIC_OP_V_XOR);
  Pushbuffer::End();

  host_.SetDiffuse(0xFF2040A0);
  host_.DrawScreenQuad(kQuadX, kQuadY, kQuadX + kQuadSize * 0.5f, kQuadY + kQuadSize, 0.f);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
  Pushbuffer::End();

  host_.SetDiffuse(0xFFA04020);
  host_.DrawScreenQuad(kQuadX, kQuadY, kQuadX + kQuadSize, kQuadY + kQuadSize, 1.f);

  static constexpr auto kReportOffset = 0;
  static constexpr auto kSemaphoreReleaseValue = 0xDEF;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_GET_REPORT,
                   SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) | kReportOffset);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, false);
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
  Pushbuffer::End(true);

  GPUFence::SignalAndWait(kSemaphoreReleaseValue, GPUFence::kDefaultTimeoutMilliseconds);

  host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, zeta_format, framebuffer_width, framebuffer_height);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Framebuffer %s", format_name);
  pb_printat(2, 0, "Logic op: %s", logic_op ? "XOR" : "off");
  pb_printat(3, 0, "Depth test: LESS");
  pb_printat(5, 0, "Quad area: %u", kQuadPixels);
  pb_printat(6, 0, "Unoccluded: %u", kExpectedPixels);
  pb_printat(7, 0, "Report: %u", report_context_object_[0].report);
  pb_draw_text_screen();

  FinishDraw(name, true);
}

void ZPassPixelCountTests::TestPointSize(uint32_t point_size) {
  host_.PrepareDraw(0xFF333333);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);

  Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);

  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);

  Pushbuffer::Push(NV097_SET_POINT_SIZE, point_size);
  Pushbuffer::End();

  static constexpr auto kQuadSize = 128.f;
  static constexpr auto kFrontX = 32.f;
  static constexpr auto kFrontY = 240.f;
  static constexpr auto kFrontZ = 0.f;

  static constexpr auto kNonOverlapX = kFrontX + kQuadSize * 2;

  // Draw a quad at Z = 0 to prime the depth buffer.
  host_.SetDiffuse(0xFF773377);
  host_.DrawScreenQuad(kFrontX, kFrontY, kFrontX + kQuadSize, kFrontY + kQuadSize, kFrontZ);

  // Draw a point at the center of the quad and another point in a fresh location.
  host_.Begin(TestHost::PRIMITIVE_POINTS);
  host_.SetDiffuse(0xFFFFFFFF);
  host_.SetScreenVertex(kFrontX + kQuadSize * 0.5f, kFrontY + kQuadSize * 0.5f, kFrontZ + 1.5f);

  host_.SetScreenVertex(kNonOverlapX, kFrontY + kQuadSize * 0.5f, kFrontZ);
  host_.End();

  // The number of pixels that should be written by the test quad.
  static constexpr uint32_t kQuadPixels = kQuadSize * kQuadSize;

  // Expect 1 full quad and one pixel.
  const auto fractional_point_size = static_cast<float>(point_size) / 8.f;
  uint32_t point_pixels;
  if (fractional_point_size < 1.f) {
    point_pixels = 1.f;
  } else {
    point_pixels = static_cast<uint32_t>(fractional_point_size);
    point_pixels *= point_pixels;
  }
  const uint32_t expected_pass_pixels = kQuadPixels + point_pixels;

  // Disable z-pass counting and request the report.
  static constexpr auto kReportOffset = 0;  // DMA context already points directly at the buffer.
  static constexpr auto kSemaphoreReleaseValue = 0xCBA;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_GET_REPORT,
                   SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) | kReportOffset);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);

  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
  Pushbuffer::End(true);

  GPUFence::SignalAndWait(kSemaphoreReleaseValue, GPUFence::kDefaultTimeoutMilliseconds);

  const std::string test_name = MakePointSizeTestName(point_size);
  pb_print("%s\n", test_name.c_str());
  pb_print("\n");
  pb_print("SEMAPHORE = 0x%X [%s]\n", GPUFence::Read(), GPUFence::Read() == kSemaphoreReleaseValue ? "PASS" : "FAIL");

  const auto offset = kReportOffset;
  const auto &report = report_context_object_[0];
  pb_print("\n");
  pb_print("GET_REPORT at 0x%X\n", offset);
  // Timestamp is a 64-bit nanosecond counter. To avoid non-determinism, it is omitted.
  //    pb_print(".timestamp: 0x%llX\n", report.timestamp);
  pb_print(".report: 0x%X (%u) =? %d [%s]\n", report.report, report.report, expected_pass_pixels,
           (report.report == expected_pass_pixels) ? "PASS" : "FAIL");
  pb_print(".reserved: 0x%X\n", report.reserved);

  pb_draw_text_screen();

  FinishDraw(test_name, true);
}

void ZPassPixelCountTests::TestPointSizeProgrammable(uint32_t point_size) {
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  host_.PrepareDraw(0xFF333333);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);

  Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);

  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);

  Pushbuffer::Push(NV097_SET_POINT_SIZE, point_size);
  Pushbuffer::End();

  static constexpr auto kQuadSize = 128.f;
  static constexpr auto kFrontX = 32.f;
  static constexpr auto kFrontY = 240.f;
  static constexpr auto kFrontZ = 0.f;

  static constexpr auto kNonOverlapX = kFrontX + kQuadSize * 2;

  // Draw a quad at Z = 0 to prime the depth buffer.
  host_.SetDiffuse(0xFF773377);
  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetVertex(kFrontX, kFrontY, kFrontZ);
  host_.SetVertex(kFrontX + kQuadSize, kFrontY, kFrontZ);
  host_.SetVertex(kFrontX + kQuadSize, kFrontY + kQuadSize, kFrontZ);
  host_.SetVertex(kFrontX, kFrontY + kQuadSize, kFrontZ);
  host_.End();

  // Draw a point at the center of the quad and another point in a fresh location.
  host_.Begin(TestHost::PRIMITIVE_POINTS);
  host_.SetDiffuse(0xFFFFFFFF);
  host_.SetVertex(kFrontX + kQuadSize * 0.5f, kFrontY + kQuadSize * 0.5f, kFrontZ + 1.5f);

  host_.SetVertex(kNonOverlapX, kFrontY + kQuadSize * 0.5f, kFrontZ);
  host_.End();

  // The number of pixels that should be written by the test quad.
  static constexpr uint32_t kQuadPixels = kQuadSize * kQuadSize;

  // Expect 1 full quad and one pixel.
  const auto fractional_point_size = static_cast<float>(point_size) / 8.f;
  uint32_t point_pixels;
  if (point_size == 0) {
    // Point size 0 is special cased by the HW to be 1 pixel.
    point_pixels = 1;
  } else if (fractional_point_size < 1.f) {
    point_pixels = 0;
  } else if (fractional_point_size == 63.f) {
    // 63 is rounded up to 64, unlike all the other whole numbers which remain the same.
    point_pixels = 64 * 64;
  } else {
    // The fractional point size provides the size of one side of a quad.
    point_pixels = static_cast<uint32_t>(ceilf(fractional_point_size));
    point_pixels *= point_pixels;
  }
  const uint32_t expected_pass_pixels = kQuadPixels + point_pixels;

  // Disable z-pass counting and request the report.
  static constexpr auto kReportOffset = 0;  // DMA context already points directly at the buffer.
  static constexpr auto kSemaphoreReleaseValue = 0xCBA;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_GET_REPORT,
                   SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) | kReportOffset);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);

  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
  Pushbuffer::End(true);

  GPUFence::SignalAndWait(kSemaphoreReleaseValue, GPUFence::kDefaultTimeoutMilliseconds);

  const std::string test_name = MakePointSizeTestName(point_size, true);
  pb_print("%s\n", test_name.c_str());
  pb_print("\n");
  pb_print("SEMAPHORE = 0x%X [%s]\n", GPUFence::Read(), GPUFence::Read() == kSemaphoreReleaseValue ? "PASS" : "FAIL");

  const auto &report = report_context_object_[0];
  pb_print("\n");
  // Timestamp is a 64-bit nanosecond counter. To avoid non-determinism, it is omitted.
  //    pb_print(".timestamp: 0x%llX\n", report.timestamp);
  pb_print(".report: 0x%X (%u) =? %d [%s]\n", report.report, report.report, expected_pass_pixels,
           (report.report == expected_pass_pixels) ? "PASS" : "FAIL");
  pb_print(".reserved: 0x%X\n", report.reserved);

  pb_draw_text_screen();

  FinishDraw(test_name, true);

  host_.SetVertexShaderProgram(nullptr);
}

void ZPassPixelCountTests::TestLineWidth(uint32_t line_width) {
  host_.PrepareDraw(0xFF333333);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);

  Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);

  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);

  Pushbuffer::Push(NV097_SET_LINE_WIDTH, line_width);
  Pushbuffer::End();

  static constexpr auto kQuadSize = 128.f;
  static constexpr auto kHalfQuadSize = kQuadSize * 0.5f;
  static constexpr auto kFrontX = 32.f;
  static constexpr auto kFrontY = 240.f;
  static constexpr auto kFrontZ = 0.f;

  static constexpr auto kNonOverlapX = kFrontX + kQuadSize * 2;

  // Draw a quad at Z = 0 to prime the depth buffer.
  host_.SetDiffuse(0xFF773377);
  host_.DrawScreenQuad(kFrontX, kFrontY, kFrontX + kQuadSize, kFrontY + kQuadSize, kFrontZ);

  // Draw a point at the center of the quad and another point in a fresh location.
  host_.Begin(TestHost::PRIMITIVE_LINES);
  host_.SetDiffuse(0xFFFFFFFF);

  host_.SetScreenVertex(kFrontX, kFrontY + kHalfQuadSize, kFrontZ + 1.5f);
  host_.SetScreenVertex(kFrontX + kHalfQuadSize, kFrontY + kHalfQuadSize, kFrontZ + 1.5f);

  host_.SetScreenVertex(kNonOverlapX, kFrontY + kHalfQuadSize, kFrontZ + 1.5f);
  host_.SetScreenVertex(kNonOverlapX + kHalfQuadSize, kFrontY + kHalfQuadSize, kFrontZ + 1.5f);
  host_.End();

  // The number of pixels that should be written by the test quad.
  static constexpr uint32_t kQuadPixels = kQuadSize * kQuadSize;

  // Convert fixed point line width to whole pixels. Widths below 1 count as 1 only because the line is within 1/16
  // pixel of a pixel center; see DrawSubpixelLines for lines that are not.
  auto pixel_line_width = static_cast<float>(line_width) / 8.f;
  if (pixel_line_width > 0.f && pixel_line_width < 1.f) {
    pixel_line_width = 1.f;
  } else {
    pixel_line_width = floorf(pixel_line_width);
  }
  const auto line_pixel_area = kHalfQuadSize * floorf(pixel_line_width);

  // Expect 1 full quad and one line of pixels.
  const auto expected_pass_pixels = static_cast<uint32_t>(kQuadPixels) + static_cast<uint32_t>(line_pixel_area);

  // Disable z-pass counting and request the report.
  static constexpr auto kReportOffset = 0;  // DMA context already points directly at the buffer.
  static constexpr auto kSemaphoreReleaseValue = 0xCBA;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_GET_REPORT,
                   SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) | kReportOffset);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);

  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
  Pushbuffer::End(true);

  GPUFence::SignalAndWait(kSemaphoreReleaseValue, GPUFence::kDefaultTimeoutMilliseconds);

  const std::string test_name = MakeLineWidthTestName(line_width);
  pb_print("%s\n", test_name.c_str());
  pb_print("\n");
  pb_print("SEMAPHORE = 0x%X [%s]\n", GPUFence::Read(), GPUFence::Read() == kSemaphoreReleaseValue ? "PASS" : "FAIL");

  const auto &report = report_context_object_[0];
  pb_print("\n");
  // Timestamp is a 64-bit nanosecond counter. To avoid non-determinism, it is omitted.
  //    pb_print(".timestamp: 0x%llX\n", report.timestamp);
  pb_print(".report: 0x%X (%u) =? %d [%s]\n", report.report, report.report, expected_pass_pixels,
           (report.report == expected_pass_pixels) ? "PASS" : "FAIL");
  pb_print(".reserved: 0x%X\n", report.reserved);

  if (line_width <= kMaxSubpixelLineWidth) {
    DrawSubpixelLines(line_width);
  }

  pb_draw_text_screen();

  FinishDraw(test_name, true);
}

void ZPassPixelCountTests::DrawSubpixelLines(uint32_t line_width) {
  struct Direction {
    const char *label;
    float dx;
    float dy;
    // Whether the sub-pixel offset is applied to x instead of y.
    bool offset_x;
  };
  static constexpr Direction kDirections[] = {
      {"H", 16.f, 0.f, false},
      {"V", 0.f, 16.f, true},
      {"S", 16.f, 8.f, false},
  };
  static constexpr uint32_t kNumDirections = std::size(kDirections);
  static constexpr float kOffsets[] = {0.f, 0.25f, 0.5f, 0.75f};
  static constexpr uint32_t kNumOffsets = std::size(kOffsets);

  // Each line is drawn in its own cell below the other content, one row of cells per multisample setting.
  static constexpr uint32_t kLeft = 20;
  static constexpr uint32_t kTop = 392;
  static constexpr uint32_t kCellWidth = 50;
  static constexpr uint32_t kCellHeight = 40;
  static constexpr uint32_t kLineInset = 10;

  static constexpr int kTextRow = 7;
  static constexpr int kTextColumn = 35;

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::Push(NV097_SET_LINE_WIDTH, line_width);
  Pushbuffer::End();

  pb_printat(kTextRow, kTextColumn, "MS     0 1/4 1/2 3/4");
  uint32_t fence_value = 0x5100;
  for (uint32_t multisample = 0; multisample < 2; ++multisample) {
    host_.SetSmoothingControl(multisample != 0);
    for (uint32_t d = 0; d < kNumDirections; ++d) {
      const auto &direction = kDirections[d];
      const int text_row = kTextRow + 1 + static_cast<int>(multisample * kNumDirections + d);
      pb_printat(text_row, kTextColumn, "%s %s", multisample ? "on" : "off", direction.label);

      for (uint32_t o = 0; o < kNumOffsets; ++o) {
        const uint32_t cell_left = kLeft + (d * kNumOffsets + o) * kCellWidth;
        const uint32_t cell_top = kTop + multisample * kCellHeight;
        const float x = static_cast<float>(cell_left + kLineInset) + (direction.offset_x ? kOffsets[o] : 0.f);
        const float y = static_cast<float>(cell_top + kLineInset) + (direction.offset_x ? 0.f : kOffsets[o]);

        Pushbuffer::Begin();
        Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);
        Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
        Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
        Pushbuffer::End();

        host_.Begin(TestHost::PRIMITIVE_LINES);
        host_.SetDiffuse(0xFFFFFFFF);
        host_.SetVertex(x, y, 1.f, 1.f);
        host_.SetVertex(x + direction.dx, y + direction.dy, 1.f, 1.f);
        host_.End();

        Pushbuffer::Begin();
        Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
        Pushbuffer::Push(NV097_GET_REPORT, SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT));
        Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
        Pushbuffer::End(true);
        GPUFence::SignalAndWait(++fence_value, GPUFence::kDefaultTimeoutMilliseconds);
        host_.PBKitBusyWait();

        uint32_t drawn = 0;
        auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
        const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
        for (uint32_t py = cell_top; py < cell_top + kCellHeight; ++py) {
          for (uint32_t px = cell_left; px < cell_left + kCellWidth; ++px) {
            drawn += (fb[py * pitch_pixels + px] & 0x00FFFFFF) == 0x00FFFFFF;
          }
        }

        const uint32_t report = report_context_object_[0].report;
        pb_printat(text_row, kTextColumn + 6 + 4 * static_cast<int>(o), "%2u%s", report, report == drawn ? "" : "!");
      }
    }
  }

  host_.SetSmoothingControl(true);
  host_.SetVertexShaderProgram(nullptr);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::End();
}

void ZPassPixelCountTests::TestPointSprite(const char *name, bool alpha_test) {
  static constexpr uint32_t kTextureSize = 32;
  static constexpr uint32_t kCheckerSize = kTextureSize / 2;
  static constexpr uint32_t kPointSize = kTextureSize;

  GenerateSwizzledRGBACheckerboard(host_.GetTextureMemoryForStage(3), 0, 0, kTextureSize, kTextureSize,
                                   kTextureSize * 4, 0xFFFFFFFF, 0x00FFFFFF, kCheckerSize);

  host_.PrepareDraw(0xFF333333);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  // Only stage 3 receives generated point sprite texture coordinates.
  auto &texture_stage = host_.GetTextureStage(3);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  texture_stage.SetEnabled(true);
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  texture_stage.SetUWrap(TextureStage::WRAP_CLAMP_TO_EDGE, false);
  texture_stage.SetVWrap(TextureStage::WRAP_CLAMP_TO_EDGE, false);
  texture_stage.SetFilter();
  host_.SetupTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_NONE, TestHost::STAGE_NONE,
                              TestHost::STAGE_2D_PROJECTIVE);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX3);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX3, true);

  host_.SetPointSize(static_cast<float>(kPointSize));

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, true);
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);

  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);

  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::End();

  host_.SetBlend(true);
  if (alpha_test) {
    host_.SetAlphaFunc(true, NV097_SET_ALPHA_FUNC_V_GREATER);
    host_.SetAlphaReference(0x7F);
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
  Pushbuffer::End();

  host_.SetDiffuse(0xFFFFFFFF);
  host_.Begin(TestHost::PRIMITIVE_POINTS);
  host_.SetScreenVertex(host_.GetFramebufferWidthF() * 0.5f, 380.f, 0.f);
  host_.End();

  static constexpr auto kReportOffset = 0;
  static constexpr auto kSemaphoreReleaseValue = 0xCBA;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_GET_REPORT,
                   SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) | kReportOffset);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);

  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
  Pushbuffer::End(true);

  GPUFence::SignalAndWait(kSemaphoreReleaseValue, GPUFence::kDefaultTimeoutMilliseconds);

  host_.SetBlend(false);
  host_.SetAlphaFunc(false);
  host_.SetPointSize(1.f);
  texture_stage.SetEnabled(false);
  host_.SetupTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  static constexpr uint32_t kAllPixels = kPointSize * kPointSize;
  static constexpr uint32_t kOpaquePixels = kAllPixels / 2;

  // Without alpha testing, fragments from fully transparent texels still pass and are counted.
  const uint32_t expected_pass_pixels = alpha_test ? kOpaquePixels : kAllPixels;

  const auto &report = report_context_object_[0];
  pb_print("%s\n", name);
  pb_print("\n");
  pb_print("SEMAPHORE = 0x%X [%s]\n", GPUFence::Read(), GPUFence::Read() == kSemaphoreReleaseValue ? "PASS" : "FAIL");
  pb_print("\n");
  pb_print("All point pixels: %u\n", kAllPixels);
  pb_print("Opaque texel pixels: %u\n", kOpaquePixels);
  pb_print(".report: 0x%X (%u) =? %u [%s]\n", report.report, report.report, expected_pass_pixels,
           (report.report == expected_pass_pixels) ? "PASS" : "FAIL");

  pb_draw_text_screen();

  FinishDraw(name, true);
}

void ZPassPixelCountTests::TestClipCount(const char *name, ClipKind kind) {
  // The clip rectangle lies inside the quad and touches none of its edges, so the quad straddles every clip edge.
  static constexpr uint32_t kQuadX = 400;
  static constexpr uint32_t kQuadY = 100;
  static constexpr uint32_t kQuadSize = 64;
  static constexpr uint32_t kQuadPixels = kQuadSize * kQuadSize;
  static constexpr uint32_t kClipX = 416;
  static constexpr uint32_t kClipY = 120;
  static constexpr uint32_t kClipWidth = 16;
  static constexpr uint32_t kClipHeight = 32;
  static constexpr uint32_t kClipPixels = kClipWidth * kClipHeight;
  // Size of the window clip rectangle if its right and bottom coordinates are inclusive.
  static constexpr uint32_t kClipPixelsEdgeIncl = (kClipWidth + 1) * (kClipHeight + 1);
  static constexpr uint32_t kPixelAX = 424;
  static constexpr uint32_t kPixelAY = 136;
  static constexpr uint32_t kPixelBX = 450;
  static constexpr uint32_t kPixelBY = 150;
  static constexpr uint32_t kBackground = 0xFF333333;
  static constexpr uint32_t kQuadColor = 0xFFE0A040;

  const bool surface_clip = kind == ClipKind::kSurface;
  const bool window_clip = kind == ClipKind::kWindowInclusive || kind == ClipKind::kWindowExclusive;

  const auto zeta_format = host_.GetDepthBufferFormat();
  const uint32_t fb_width = host_.GetFramebufferWidth();
  const uint32_t fb_height = host_.GetFramebufferHeight();

  host_.SetWindowClipExclusive(false);
  host_.SetWindowClip(fb_width, fb_height, 0, 0, 0);
  host_.SetWindowClip(fb_width, fb_height, 0, 0, 1);
  host_.SetBlend(false);
  host_.PrepareDraw(kBackground);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetColorMask();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, false);
  Pushbuffer::End();

  if (surface_clip) {
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, zeta_format, fb_width, fb_height, false, kClipX, kClipY,
                                    kClipWidth, kClipHeight);
  }

  if (window_clip) {
    host_.SetWindowClipExclusive(kind == ClipKind::kWindowExclusive);
    host_.SetWindowClip(kClipX + kClipWidth, kClipY + kClipHeight, kClipX, kClipY, 0);
    host_.SetWindowClip(kClipX + kClipWidth, kClipY + kClipHeight, kClipX, kClipY, 1);
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
  Pushbuffer::End();

  host_.SetDiffuse(kQuadColor);
  host_.DrawScreenQuad(kQuadX, kQuadY, kQuadX + kQuadSize, kQuadY + kQuadSize, 0.f);

  static constexpr auto kReportOffset = 0;
  static constexpr auto kSemaphoreReleaseValue = 0xE1A;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_GET_REPORT,
                   SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) | kReportOffset);
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
  Pushbuffer::End(true);

  GPUFence::SignalAndWait(kSemaphoreReleaseValue, GPUFence::kDefaultTimeoutMilliseconds);

  if (surface_clip) {
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, zeta_format, fb_width, fb_height);
  }
  if (window_clip) {
    host_.SetWindowClipExclusive(false);
    host_.SetWindowClip(fb_width, fb_height, 0, 0, 0);
    host_.SetWindowClip(fb_width, fb_height, 0, 0, 1);
  }

  auto read_pixel = [](uint32_t x, uint32_t y) {
    auto fb = reinterpret_cast<volatile uint8_t *>(pb_back_buffer());
    auto row = reinterpret_cast<volatile uint32_t *>(fb + y * pb_back_buffer_pitch());
    return row[x];
  };
  const uint32_t pixel_a = read_pixel(kPixelAX, kPixelAY);
  const uint32_t pixel_b = read_pixel(kPixelBX, kPixelBY);
  const uint32_t measured = report_context_object_[0].report;

  // Both channel orders are accepted; neither collides with the background.
  uint32_t written = 0;
  for (uint32_t y = kQuadY; y < kQuadY + kQuadSize; ++y) {
    for (uint32_t x = kQuadX; x < kQuadX + kQuadSize; ++x) {
      const uint32_t pixel = read_pixel(x, y);
      if (pixel == kQuadColor || pixel == 0xFF40A0E0) {
        ++written;
      }
    }
  }

  struct Hypothesis {
    const char *label;
    uint32_t count;
  };
  Hypothesis hypotheses[4] = {};
  int hypothesis_count = 0;
  auto add = [&](const char *label, uint32_t count) { hypotheses[hypothesis_count++] = {label, count}; };

  pb_printat(0, 0, "%s", name);
  pb_printat(1, 0, "Quad 64x64 at 400,100 = %u px", kQuadPixels);
  switch (kind) {
    case ClipKind::kNone:
      pb_printat(2, 0, "No surface or window clip");
      add("all quad pixels", kQuadPixels);
      break;
    case ClipKind::kSurface:
      pb_printat(2, 0, "Surface clip 416,120 16x32 = %u", kClipPixels);
      add("written only", kClipPixels);
      add("clip ignored (quad)", kQuadPixels);
      break;
    case ClipKind::kWindowInclusive:
      pb_printat(2, 0, "Window clip incl 416,120 - 432,152");
      add("written, edges excl", kClipPixels);
      add("written, edges incl", kClipPixelsEdgeIncl);
      add("clip ignored (quad)", kQuadPixels);
      break;
    case ClipKind::kWindowExclusive:
      pb_printat(2, 0, "Window clip excl 416,120 - 432,152");
      add("written, edges excl", kQuadPixels - kClipPixels);
      add("written, edges incl", kQuadPixels - kClipPixelsEdgeIncl);
      add("clip ignored (quad)", kQuadPixels);
      add("excl read as incl", kClipPixels);
      break;
  }
  pb_printat(3, 0, "Depth test off");
  pb_printat(5, 0, "Report %u, written px %u", measured, written);
  for (int i = 0; i < hypothesis_count; ++i) {
    pb_printat(6 + i, 0, "%-26s %5u%s", hypotheses[i].label, hypotheses[i].count,
               hypotheses[i].count == measured ? "  <- match" : "");
  }
  pb_printat(11, 0, "Px A (424,136) inside clip: 0x%08X", pixel_a);
  pb_printat(12, 0, "Px B (450,150) outside clip: 0x%08X", pixel_b);
  pb_draw_text_screen();

  FinishDraw(name);
}
