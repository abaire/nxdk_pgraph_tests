#include "zpass_clip_count_tests.h"

#include <pbkit/pbkit.h>

#include "debug_output.h"
#include "nxdk_ext.h"
#include "pbkit_ext.h"
#include "test_host.h"

static constexpr char kTestNameBaseline[] = "ZPassClipBaseline";
static constexpr char kTestNameSurface[] = "ZPassClipSurface";
static constexpr char kTestNameWindowIncl[] = "ZPassClipWindowIncl";
static constexpr char kTestNameWindowExcl[] = "ZPassClipWindowExcl";
static constexpr char kTestNameDepthFail[] = "ZPassClipDepthFail";

// PBKit initializes channel 12 as the DMA_REPORT context object.
// https://github.com/XboxDev/nxdk/blob/4171d5bfe5260c0dd2d42f4efeb9ec1d44788867/lib/pbkit/pbkit.c#L2828
static const uint32_t kDefaultReportContextChannel = 12;

// The quad and clip rectangle shared by all pages. The quad covers 64x64 pixels. The clip rectangle lies inside the
// quad and touches none of its edges, so the quad straddles every edge of the clip: 512 of its 4096 pixels are inside
// it.
static constexpr uint32_t kQuadX = 400;
static constexpr uint32_t kQuadY = 100;
static constexpr uint32_t kQuadSize = 64;
static constexpr uint32_t kQuadPixels = kQuadSize * kQuadSize;

static constexpr uint32_t kClipX = 416;
static constexpr uint32_t kClipY = 120;
static constexpr uint32_t kClipWidth = 16;
static constexpr uint32_t kClipHeight = 32;
static constexpr uint32_t kClipPixels = kClipWidth * kClipHeight;
// The window clip takes right and bottom coordinates; if they are inclusive, the rectangle covers 17x33 pixels.
static constexpr uint32_t kClipPixelsEdgeIncl = (kClipWidth + 1) * (kClipHeight + 1);

// Sample points for the read-back. A lies inside the clip rectangle (and inside the primed depth area for the depth
// page). B lies inside the quad but outside the clip rectangle.
static constexpr uint32_t kPixelAX = 424;
static constexpr uint32_t kPixelAY = 136;
static constexpr uint32_t kPixelBX = 450;
static constexpr uint32_t kPixelBY = 150;

/**
 * Initializes the test suite and creates test cases.
 *
 * Every page draws one 64x64 quad at (400, 100) of 4096 pixels with a 0xFF333333 background. Each page sets all state
 * it depends on, resets the surface clip, the window clip (both regions) and the report counter itself, and prints
 * the count for each competing hypothesis next to the measured report. The hypotheses are:
 *   written only: only pixels that pass the surface clip, window clip and depth test are counted;
 *   clip ignored: the whole quad is counted, regardless of the clip rectangle;
 *   exclusive read as inclusive: the window clip inside pixels are counted instead of the outside pixels.
 * For the window clip, written only is listed twice: with the right and bottom edges exclusive (16x32 = 512) and
 * inclusive (17x33 = 561). The page also scans the quad area of the framebuffer and prints how many pixels hold the
 * quad colour, so the report can be compared with the pixels actually written without relying on either edge rule.
 *
 * The clip rectangle is 416,120 to 432,152 (16x32 = 512 pixels). Pixel A (424,136) lies inside it and pixel B
 * (450,150) lies inside the quad but outside it. The read-back colours show which of the two pixels was written. The
 * quad colour is 0xFFE0A040 and the primed colour 0xFF2040A0; the framebuffer scan accepts the quad colour with the R
 * and B channels in either order (0xFF40A0E0).
 *
 * @tc ZPassClipBaseline
 *   No surface clip, no window clip (both regions cover the framebuffer, inclusive) and depth test off. The report
 *   is 4096, which is the same under every hypothesis. Both read-back pixels hold the quad colour. This is the control
 *   for the other pages.
 *
 * @tc ZPassClipSurface
 *   The surface clip is set to 416,120 with a 16x32 size using NV097_SET_SURFACE_CLIP_HORIZONTAL / VERTICAL, and the
 *   window clip is set to the full framebuffer. Depth test is off. Under the written-only hypothesis the report is 512;
 *   if the clip is ignored, it is 4096. If the surface clip limits writes, pixel A reads the quad colour and pixel B
 *   reads the 0xFF333333 background.
 *
 * @tc ZPassClipWindowIncl
 *   The window clip is set to 416,120 - 432,152 in NV097_SET_WINDOW_CLIP_TYPE inclusive mode in both regions
 *   (regions 0 and 1 hold the same rectangle), and the surface clip is the full framebuffer. Depth test is off. The
 *   written-only report is 512 (edges exclusive) or 561 (edges inclusive) and the clip-ignored report is 4096. Pixel A
 * reads the quad colour and pixel B the background if the window clip limits writes.
 *
 * @tc ZPassClipWindowExcl
 *   As ZPassClipWindowIncl, but with NV097_SET_WINDOW_CLIP_TYPE set to exclusive. The written-only report is 3584
 * (edges exclusive) or 3535 (edges inclusive), the clip-ignored report is 4096, and reading the exclusive rectangle as
 *   inclusive gives 512 or 561. Pixel A reads the
 *   background and pixel B reads the quad colour if the window clip limits writes.
 *
 * @tc ZPassClipDepthFail
 *   Control for the depth test. A 32x64 quad at 400,100 with diffuse 0xFF2040A0 is drawn at depth 0 without
 *   counting, so the left half of the quad is occluded. The counted quad is drawn at depth 1 with depth test LESS. The
 *   written-only (depth-passed) report is 2048, and the report counted before the depth test is 4096. Pixel A (under
 *   the primed quad) reads the primed colour and pixel B reads the quad colour.
 */
ZPassClipCountTests::ZPassClipCountTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "ZPass clip count", config) {
  tests_[kTestNameBaseline] = [this]() { TestClipCount(kTestNameBaseline, ClipKind::kNone); };
  tests_[kTestNameSurface] = [this]() { TestClipCount(kTestNameSurface, ClipKind::kSurface); };
  tests_[kTestNameWindowIncl] = [this]() { TestClipCount(kTestNameWindowIncl, ClipKind::kWindowInclusive); };
  tests_[kTestNameWindowExcl] = [this]() { TestClipCount(kTestNameWindowExcl, ClipKind::kWindowExclusive); };
  tests_[kTestNameDepthFail] = [this]() { TestClipCount(kTestNameDepthFail, ClipKind::kDepthFail); };
}

void ZPassClipCountTests::Initialize() {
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

void ZPassClipCountTests::Deinitialize() {
  TestSuite::Deinitialize();

  if (report_context_object_) {
    MmFreeContiguousMemory(report_context_object_);
    report_context_object_ = nullptr;
  }
}

void ZPassClipCountTests::TestClipCount(const std::string &name, ClipKind kind) {
  static constexpr uint32_t kBackground = 0xFF333333;
  static constexpr uint32_t kQuadColor = 0xFFE0A040;
  static constexpr uint32_t kPrimeColor = 0xFF2040A0;
  static constexpr uint32_t kPrimeWidth = kQuadSize / 2;

  const bool surface_clip = kind == ClipKind::kSurface;
  const bool window_clip = kind == ClipKind::kWindowInclusive || kind == ClipKind::kWindowExclusive;
  const bool exclusive = kind == ClipKind::kWindowExclusive;
  const bool depth_fail = kind == ClipKind::kDepthFail;

  const uint32_t fb_width = host_.GetFramebufferWidth();
  const uint32_t fb_height = host_.GetFramebufferHeight();

  // Start unclipped. PrepareDraw re-commits the surface format, so the surface clip must be reset before it.
  host_.SetWindowClipExclusive(false);
  host_.SetWindowClip(fb_width, fb_height, 0, 0, 0);
  host_.SetWindowClip(fb_width, fb_height, 0, 0, 1);
  host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, fb_width, fb_height);
  host_.SetBlend(false);
  host_.PrepareDraw(kBackground);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetColorMask();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, report_dma_ctx_.ChannelID);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, depth_fail);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, depth_fail);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, false);
  Pushbuffer::End();

  if (depth_fail) {
    // Prime the left half of the quad at depth 0 without counting.
    host_.SetDiffuse(kPrimeColor);
    host_.DrawScreenQuad(kQuadX, kQuadY, kQuadX + kPrimeWidth, kQuadY + kQuadSize, 0.f);
  }

  if (surface_clip) {
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, fb_width, fb_height, false, kClipX,
                                    kClipY, kClipWidth, kClipHeight);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_CLIP_HORIZONTAL, (kClipWidth << 16) + kClipX);
    Pushbuffer::Push(NV097_SET_SURFACE_CLIP_VERTICAL, (kClipHeight << 16) + kClipY);
    Pushbuffer::End();
  }

  if (window_clip) {
    host_.SetWindowClipExclusive(exclusive);
    host_.SetWindowClip(kClipX + kClipWidth, kClipY + kClipHeight, kClipX, kClipY, 0);
    host_.SetWindowClip(kClipX + kClipWidth, kClipY + kClipHeight, kClipX, kClipY, 1);
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT);
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, true);
  Pushbuffer::End();

  host_.SetDiffuse(kQuadColor);
  host_.DrawScreenQuad(kQuadX, kQuadY, kQuadX + kQuadSize, kQuadY + kQuadSize, depth_fail ? 1.f : 0.f);

  static constexpr auto kReportOffset = 0;  // DMA context already points directly at the buffer.
  static constexpr auto kSemaphoreReleaseValue = 0xE1A;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, false);
  Pushbuffer::Push(NV097_GET_REPORT,
                   SET_MASK(NV097_GET_REPORT_TYPE, NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT) | kReportOffset);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_REPORT, kDefaultReportContextChannel);
  Pushbuffer::End(true);

  GPUFence::SignalAndWait(kSemaphoreReleaseValue, GPUFence::kDefaultTimeoutMilliseconds);

  // Restore the clips. The counter has already been fetched, so the restore does not affect the report.
  if (surface_clip) {
    host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, fb_width, fb_height);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_CLIP_HORIZONTAL, (fb_width << 16) + 0);
    Pushbuffer::Push(NV097_SET_SURFACE_CLIP_VERTICAL, (fb_height << 16) + 0);
    Pushbuffer::End();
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

  // Count the quad-area pixels that hold the quad colour. Both channel orders are accepted, as neither collides with
  // the background or the primed colour.
  uint32_t written = 0;
  for (uint32_t y = kQuadY; y < kQuadY + kQuadSize; ++y) {
    for (uint32_t x = kQuadX; x < kQuadX + kQuadSize; ++x) {
      const uint32_t pixel = read_pixel(x, y);
      if (pixel == kQuadColor || pixel == 0xFF40A0E0) {
        ++written;
      }
    }
  }

  // Hypotheses for the count and the labels of the clip setup.
  struct Hypothesis {
    const char *label;
    uint32_t count;
  };
  Hypothesis hypotheses[4] = {};
  int hypothesis_count = 0;
  auto add = [&](const char *label, uint32_t count) { hypotheses[hypothesis_count++] = {label, count}; };

  switch (kind) {
    case ClipKind::kNone:
      add("all quad pixels", kQuadPixels);
      break;
    case ClipKind::kSurface:
      add("written only", kClipPixels);
      add("clip ignored (quad)", kQuadPixels);
      break;
    case ClipKind::kWindowInclusive:
      add("written, edges excl", kClipPixels);
      add("written, edges incl", kClipPixelsEdgeIncl);
      add("clip ignored (quad)", kQuadPixels);
      break;
    case ClipKind::kWindowExclusive:
      add("written, edges excl", kQuadPixels - kClipPixels);
      add("written, edges incl", kQuadPixels - kClipPixelsEdgeIncl);
      add("clip ignored (quad)", kQuadPixels);
      add("excl read as incl", kClipPixels);
      break;
    case ClipKind::kDepthFail:
      add("depth-passed only", kQuadPixels - kPrimeWidth * kQuadSize);
      add("before depth test (quad)", kQuadPixels);
      break;
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Quad 64x64 at 400,100 = %u px", kQuadPixels);
  switch (kind) {
    case ClipKind::kNone:
      pb_printat(2, 0, "No surface or window clip");
      pb_printat(3, 0, "Depth test off");
      break;
    case ClipKind::kSurface:
      pb_printat(2, 0, "Surface clip 416,120 16x32 = %u", kClipPixels);
      pb_printat(3, 0, "Window clip off, depth test off");
      break;
    case ClipKind::kWindowInclusive:
      pb_printat(2, 0, "Window clip incl 416,120 - 432,152");
      pb_printat(3, 0, "Surface clip off, depth test off");
      break;
    case ClipKind::kWindowExclusive:
      pb_printat(2, 0, "Window clip excl 416,120 - 432,152");
      pb_printat(3, 0, "Surface clip off, depth test off");
      break;
    case ClipKind::kDepthFail:
      pb_printat(2, 0, "Primed depth 400,100 32x64 (LESS)");
      pb_printat(3, 0, "No clips");
      break;
  }
  pb_printat(5, 0, "Report %u, written px %u", measured, written);
  for (int i = 0; i < hypothesis_count; ++i) {
    pb_printat(6 + i, 0, "%-26s %5u%s", hypotheses[i].label, hypotheses[i].count,
               hypotheses[i].count == measured ? "  <- match" : "");
  }
  pb_printat(11, 0, "Px A (424,136): 0x%08X", pixel_a);
  pb_printat(12, 0, "Px B (450,150): 0x%08X", pixel_b);
  pb_printat(13, 0, "A: inside clip or primed area");
  pb_printat(14, 0, "B: inside quad, outside clip");
  pb_draw_text_screen();

  FinishDraw(name, depth_fail);
}
