#include "image_blit_tests.h"

#include <SDL_image.h>
#include <pbkit/pbkit.h>
#include <texture_generator.h>

#include "debug_output.h"
#include "nxdk_ext.h"
#include "pbkit_ext.h"
#include "test_host.h"
#include "vertex_buffer.h"

// #define ENABLE_OVERLAP_FIFO_TEST

// See pb_init in pbkit.c, where the channel contexts are set up.
// SUBCH_3 == GR_CLASS_9F, which contains the IMAGE_BLIT commands.
#define SUBCH_CLASS_9F SUBCH_3
// SUBCH_4 == GR_CLASS_62, which contains the NV10 2D surface commands.
#define SUBCH_CLASS_62 SUBCH_4

// Subchannel reserved for interaction with the class 19 channel.
static constexpr uint32_t SUBCH_CLASS_19 = kNextSubchannel;

// Subchannel reserved for interaction with the class 12 channel.
static constexpr uint32_t SUBCH_CLASS_12 = SUBCH_CLASS_19 + 1;

// Subchannel reserved for interaction with the class 72 channel.
static constexpr uint32_t SUBCH_CLASS_72 = SUBCH_CLASS_12 + 1;

static constexpr char kDirtyOverlappedDestSurfaceTest[] = "DirtyOverlappedDestSurf";
static constexpr char kBlitRenderBlitTest[] = "BlitRenderBlit";
#ifdef ENABLE_OVERLAP_FIFO_TEST
static constexpr char kOverlapFIFOTest[] = "OverlapFIFO";
#endif
static constexpr char kBlitPastWidthTest[] = "BlitBeyondWidth";
static constexpr char kPremultChannelsTest[] = "PremultBeta4Channels";

#define SOURCE_X 8
#define SOURCE_Y 8
#define SOURCE_WIDTH 128
#define SOURCE_HEIGHT 128
#define DESTINATION_X 256
#define DESTINATION_Y 176

static std::string OperationName(uint32_t operation);

//! Beta values for the BLEND_AND sweep pages; beta is the NV012 1.31 value, so 0x00800000 is one LSB of the 8 bit
//! factor and values with bit 31 set are negative.
static constexpr uint32_t kBlendAndXRGBBetas[] = {
    0x80000000, 0x8FFFFFFF, 0x00000000, 0x007FFFFF, 0x00800000, 0x03300000,
    0x00D00000, 0x44400000, 0x444FFFFF, 0x66800000, 0x7F800000, 0x7FFFFFFF,
};
static constexpr uint32_t kBlendAndZRGBBetas[] = {
    0x007FFFFF, 0x00800000, 0x00D00000, 0x03300000, 0x44400000, 0x444FFFFF, 0x66800000, 0x7F800000,
};

//! BLEND_AND beta for the per-operation pages (factor 0x80).
static constexpr uint32_t kOperationBlendAndBeta = 0x40000000;
//! NV072 beta4 (ARGB) for the per-operation PREMULT pages.
static constexpr uint32_t kOperationPremultBeta = 0x80808080;

struct SurfaceFormat {
  uint32_t format;
  const char* name;
  uint32_t bytes_per_pixel;
};

static constexpr SurfaceFormat kSurfaceFormats[] = {
    {NV04_SURFACE_2D_FORMAT_Y8, "Y8", 1},
    {NV04_SURFACE_2D_FORMAT_X1R5G5B5_Z1R5G5B5, "Z1R5G5B5", 2},
    {NV04_SURFACE_2D_FORMAT_X1R5G5B5_X1R5G5B5, "X1R5G5B5", 2},
    {NV04_SURFACE_2D_FORMAT_R5G6B5, "R5G6B5", 2},
    {NV04_SURFACE_2D_FORMAT_Y16, "Y16", 2},
    {NV04_SURFACE_2D_FORMAT_X8R8G8B8_Z8R8G8B8, "Z8R8G8B8", 4},
    {NV04_SURFACE_2D_FORMAT_X8R8G8B8_X8R8G8B8, "X8R8G8B8", 4},
    {NV04_SURFACE_2D_FORMAT_X1A7R8G8B8_Z1A7R8G8B8, "Z1A7R8G8B8", 4},
    {NV04_SURFACE_2D_FORMAT_X1A7R8G8B8_X1A7R8G8B8, "X1A7R8G8B8", 4},
    {NV04_SURFACE_2D_FORMAT_A8R8G8B8, "A8R8G8B8", 4},
    {NV04_SURFACE_2D_FORMAT_Y32, "Y32", 4},
};

struct UnsupportedCombination {
  uint32_t operation;
  uint32_t format;
};

//! NV09F operation / NV062 format combinations that raise a PGRAPH format exception when the blit is launched
//! (reported at NV09F_SIZE), determined on hardware. These cannot be exercised without hanging the test run.
static constexpr UnsupportedCombination kUnsupportedCombinations[] = {
    {NV09F_SET_OPERATION_BLEND_AND, NV04_SURFACE_2D_FORMAT_Y8},
    {NV09F_SET_OPERATION_BLEND_AND, NV04_SURFACE_2D_FORMAT_Y16},
    {NV09F_SET_OPERATION_BLEND_AND, NV04_SURFACE_2D_FORMAT_X1A7R8G8B8_Z1A7R8G8B8},
    {NV09F_SET_OPERATION_BLEND_AND, NV04_SURFACE_2D_FORMAT_X1A7R8G8B8_X1A7R8G8B8},
    {NV09F_SET_OPERATION_BLEND_AND, NV04_SURFACE_2D_FORMAT_A8R8G8B8},
    {NV09F_SET_OPERATION_BLEND_AND, NV04_SURFACE_2D_FORMAT_Y32},
    {NV09F_SET_OPERATION_SRCCOPY_PREMULT, NV04_SURFACE_2D_FORMAT_Y8},
    {NV09F_SET_OPERATION_SRCCOPY_PREMULT, NV04_SURFACE_2D_FORMAT_Y16},
    {NV09F_SET_OPERATION_SRCCOPY_PREMULT, NV04_SURFACE_2D_FORMAT_Y32},
    {NV09F_SET_OPERATION_BLEND_AND_PREMULT, NV04_SURFACE_2D_FORMAT_Y8},
    {NV09F_SET_OPERATION_BLEND_AND_PREMULT, NV04_SURFACE_2D_FORMAT_Y16},
    {NV09F_SET_OPERATION_BLEND_AND_PREMULT, NV04_SURFACE_2D_FORMAT_X1A7R8G8B8_Z1A7R8G8B8},
    {NV09F_SET_OPERATION_BLEND_AND_PREMULT, NV04_SURFACE_2D_FORMAT_X1A7R8G8B8_X1A7R8G8B8},
    {NV09F_SET_OPERATION_BLEND_AND_PREMULT, NV04_SURFACE_2D_FORMAT_A8R8G8B8},
    {NV09F_SET_OPERATION_BLEND_AND_PREMULT, NV04_SURFACE_2D_FORMAT_Y32},
};

static bool IsSupported(uint32_t operation, uint32_t format) {
  for (auto& combination : kUnsupportedCombinations) {
    if (combination.operation == operation && combination.format == format) {
      return false;
    }
  }
  return true;
}

static constexpr uint32_t kOperations[] = {
    NV09F_SET_OPERATION_SRCCOPY,
    NV09F_SET_OPERATION_BLEND_AND,
    NV09F_SET_OPERATION_SRCCOPY_PREMULT,
    NV09F_SET_OPERATION_BLEND_AND_PREMULT,
};

struct ClipRegion {
  uint32_t x;
  uint32_t y;
  int32_t width;
  int32_t height;
};

//! Clip rectangles relative to the top left of the blit destination.
static constexpr ClipRegion kClipRegions[] = {
    {0, 0, 640, 480}, {64, 64, 64, 40}, {64, 64, 640, 480}, {44, 24, 16, 24},
    {64, 64, 0, 0},   {64, 64, 1, 1},   {64, 64, 0, 10},
};

static constexpr char kClipTest[] = "Clip";
static constexpr char kBlendAndBetasXRGBTest[] = "BlendAndBetas_X8R8G8B8";
static constexpr char kBlendAndBetasZRGBTest[] = "BlendAndBetas_Z8R8G8B8";

static std::string MakeOperationTestName(uint32_t operation) { return "Op_" + OperationName(operation); }

// pbkit draws text row r at y = 25 + 25 * r and column c at x = 20 + 10 * c. Cells are laid out four to a row on that
// grid, each with a one line label directly above the blitted image.
static constexpr uint32_t kTextOriginX = 20;
static constexpr uint32_t kTextOriginY = 25;
static constexpr uint32_t kTextColumnWidth = 10;
static constexpr uint32_t kTextRowHeight = 25;
static constexpr uint32_t kCellsPerRow = 4;
static constexpr uint32_t kTextColumnsPerCell = 15;
static constexpr uint32_t kFirstCellTextRow = 2;

static constexpr uint32_t kCellWidth = 128;
static constexpr uint32_t kShortCellHeight = 96;
static constexpr uint32_t kShortCellTextRows = 5;
static constexpr uint32_t kTallCellHeight = 128;
static constexpr uint32_t kTallCellTextRows = 7;

struct Cell {
  uint32_t x;
  uint32_t y;
  int label_row;
  int label_column;
};

static Cell GetCell(uint32_t index, uint32_t text_rows_per_cell) {
  const uint32_t column = 1 + (index % kCellsPerRow) * kTextColumnsPerCell;
  const uint32_t label_row = kFirstCellTextRow + (index / kCellsPerRow) * text_rows_per_cell;
  return {kTextOriginX + column * kTextColumnWidth, kTextOriginY + (label_row + 1) * kTextRowHeight,
          static_cast<int>(label_row), static_cast<int>(column)};
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc DirtyOverlappedDestSurf
 *   Performs a 3d render into the backbuffer, then a 2D srccopy that completely overwrites it. Finally performs another
 *   3d render, demonstrating incorrect behavior in various versions of xemu.
 *
 * @tc BlitRenderBlit
 *   Blits an image into a render surface, then performs a 3d render on top of the surface, then another blit on top of
 *   the composited two. Finally does a srccopy to blit the finished composition to the framebuffer. Demonstrates
 *   apparent incorrect ordering in various versions of xemu.
 *
 * @tc Clip
 *   SRCCOPY A8R8G8B8 blits of a 128x128 region of the test image, each through a different contextual clip rectangle
 *   (class 0x19). Each cell's label gives the clip rectangle as x,y wxh relative to the top left of that cell's
 *   destination; only the part of the image inside the rectangle is written. 0x0, 0x10 and 1x1 rectangles write
 * nothing, nothing and a single pixel respectively, and rectangles extending past the destination leave the blit
 * unclipped on that side.
 *
 * @tc BlendAndBetas_X8R8G8B8
 *   BLEND_AND blits of the test image onto the cleared framebuffer with the X8R8G8B8 surface format, one cell per
 *   contextual beta (class 0x12) value given in the label. Only bits 30..23 of beta are used as the blend factor
 *   (0x007FFFFF blends as 0, 0x7F800000 and 0x7FFFFFFF give the unmodified source) and negative values blend as 0,
 *   keeping the destination colour. The X byte of every pixel in the blit rectangle is written as 0xFF.
 *
 * @tc BlendAndBetas_Z8R8G8B8
 *   As BlendAndBetas_X8R8G8B8, with the Z8R8G8B8 surface format; the X byte of every written pixel is 0x00.
 *
 * @tc Op_SRCCOPY
 *   SRCCOPY blits of the test image into the framebuffer, one cell per NV062 surface format. The source and the
 *   destination are both interpreted in the cell's format, so each cell covers the same 128 framebuffer pixels (512
 *   bytes) per row, i.e. 512 Y8 pixels, 256 16 bit pixels or 128 32 bit pixels. Formats that raise a format exception
 *   with this operation are labelled "n/a" and are not blitted.
 *
 * @tc Op_BLENDAND
 *   As Op_SRCCOPY, using BLEND_AND with a beta of 0x40000000 (factor 0x80) onto the cleared framebuffer.
 *
 * @tc Op_SRCCOPYPRE
 *   As Op_SRCCOPY, using SRCCOPY_PREMULT with a beta4 (class 0x72) of 0x80808080.
 *
 * @tc Op_BLENDANDPRE
 *   As Op_SRCCOPY, using BLEND_AND_PREMULT with a beta4 (class 0x72) of 0x80808080 onto the cleared framebuffer.
 *
 * @tc PremultBeta4Channels
 *   Asks which beta4 (class 0x72) channel scales which channel in SRCCOPY_PREMULT and BLEND_AND_PREMULT, which weight
 *   the destination gets in BLEND_AND_PREMULT, and what SRCCOPY_PREMULT stores in the alpha byte of A8R8G8B8.
 *   Op_SRCCOPYPRE and Op_BLENDANDPRE use beta4 0x80808080, where every channel has the same factor, so none of this
 *   can be read from them.
 *   Each row first sets 4 framebuffer pixels at (560, 440 + row) to 80C0C0C0 with an A8R8G8B8 SRCCOPY, then blits 4
 *   source pixels from a system memory buffer, FFFFFFFF, 80FFFFFF, 00FFFFFF and FF000000 (A R G B), onto them with
 *   the operation, NV062 surface format and beta4 (A R G B) given in its label, and the page prints the 4
 *   framebuffer words read back.
 *   Only operation / format pairs that do not raise a format exception are used (BLEND_AND_PREMULT does with
 *   A8R8G8B8).
 *   SRCCOPY_PREMULT scales each colour channel by the beta4 byte of the same channel, ignoring the source alpha:
 *   every source column with white colour stores 4080C0 for beta4 204080C0 and 804020 for C0804020, and the black
 *   column stores 000000. With A8R8G8B8 the alpha byte is the source alpha times the beta4 alpha (20, 10, 00, 20 for
 *   beta4 204080C0; C0, 60, 00, C0 for C0804020). With X8R8G8B8 the alpha byte is written as FF.
 *   BLEND_AND_PREMULT adds the same per channel source term to the destination weighted by (1 - beta4 alpha) in every
 *   channel, again ignoring the source alpha: the FF000000 column stores A8A8A8 (C0 x (1 - 20/FF)) for beta4
 *   204080C0 and 2F2F2F (C0 x (1 - C0/FF)) for C0804020, and the white columns store E8FFFF (G and B saturate) and
 *   AF6F4F respectively. The alpha byte is written as FF.
 *
 * @tc OverlapFIFO
 *   Demonstrates that image blits overlapping the pushbuffer are performed without issue on HW. A blit copying the test
 *   image over the current pushbuffer write address is queued, followed by a blit copying the data from there to the
 *   screen. This is flushed to the HW, along with a wait until the pushbuffer is fully consumed. Failure to wait
 *   demonstrates a race between the blits and subsequent instructions, generally leading to some corruption near the
 *   top of the image.
 *
 * @tc BlitBeyondWidth
 *   Demonstrates the interaction between 0x9F image blit operations and assigned GPU tiles. A blit operation is
 *   configured with a target smaller than the source. The target address is set within an active GPU tile such that the
 *   blit would extend beyond the end of the tile and a guard value is tested to prove that the blit is clipped to stay
 *   within the tile. A similar blit is performed outside of the tile, demonstrating that unprotected blits may overdraw
 *   the target region.
 *
 * @tc Overlap_TL_Outside
 *   Tests the boundary condition of xemu's 2D blit overlap detection by performing a 1x1 pixel blit just outside the
 *   top-left corner of a 3D render surface.
 *
 * @tc Overlap_TL_Inside
 *   Tests the boundary condition of xemu's 2D blit overlap detection by performing a 1x1 pixel blit exactly inside the
 *   top-left corner of a 3D render surface.
 *
 * @tc Overlap_TR_Outside
 *   Tests the boundary condition of xemu's 2D blit overlap detection by performing a 1x1 pixel blit just outside the
 *   top-right corner of a 3D render surface.
 *
 * @tc Overlap_TR_Inside
 *   Tests the boundary condition of xemu's 2D blit overlap detection by performing a 1x1 pixel blit exactly inside the
 *   top-right corner of a 3D render surface.
 *
 * @tc Overlap_BL_Outside
 *   Tests the boundary condition of xemu's 2D blit overlap detection by performing a 1x1 pixel blit just outside the
 *   bottom-left corner of a 3D render surface.
 *
 * @tc Overlap_BL_Inside
 *   Tests the boundary condition of xemu's 2D blit overlap detection by performing a 1x1 pixel blit exactly inside the
 *   bottom-left corner of a 3D render surface.
 *
 * @tc Overlap_BR_Outside
 *   Tests the boundary condition of xemu's 2D blit overlap detection by performing a 1x1 pixel blit just outside the
 *   bottom-right corner of a 3D render surface.
 *
 * @tc Overlap_BR_Inside
 *   Tests the boundary condition of xemu's 2D blit overlap detection by performing a 1x1 pixel blit exactly inside the
 *   bottom-right corner of a 3D render surface.
 */
ImageBlitTests::ImageBlitTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Image blit", config) {
  tests_[kClipTest] = [this]() { TestClipRegions(kClipTest); };
  tests_[kBlendAndBetasXRGBTest] = [this]() {
    TestBlendAndBetas(kBlendAndBetasXRGBTest, NV04_SURFACE_2D_FORMAT_X8R8G8B8_X8R8G8B8, kBlendAndXRGBBetas,
                      sizeof(kBlendAndXRGBBetas) / sizeof(kBlendAndXRGBBetas[0]));
  };
  tests_[kBlendAndBetasZRGBTest] = [this]() {
    TestBlendAndBetas(kBlendAndBetasZRGBTest, NV04_SURFACE_2D_FORMAT_X8R8G8B8_Z8R8G8B8, kBlendAndZRGBBetas,
                      sizeof(kBlendAndZRGBBetas) / sizeof(kBlendAndZRGBBetas[0]));
  };
  for (auto operation : kOperations) {
    std::string name = MakeOperationTestName(operation);
    tests_[name] = [this, name, operation]() { TestOperation(name, operation); };
  }

#ifdef ENABLE_OVERLAP_FIFO_TEST
  {
    ImageBlitTests::BlitTest blit_setup{NV09F_SET_OPERATION_SRCCOPY, NV04_SURFACE_2D_FORMAT_A8R8G8B8, 0};
    // This is a contrived test that demonstrates the behavior of the PFIFO DMA -> CACHE1 submission process. It will
    // exercise a problem in xemu 0.8.131 (and possibly forever into the future) due to fact that the FIFO emulation
    // runs directly from the pushbuffer in system RAM. In practice this is unlikely to ever happen in a real title as
    // it'd either be a programming error that has generated a race condition or overdraw that should be protected by
    // clipping / GPU tiling.
    tests_[kOverlapFIFOTest] = [this, blit_setup] { TestBlitOverPushbuffer(kOverlapFIFOTest, blit_setup); };
  }
#endif

  tests_["Overlap_TL_Outside"] = [this]() {
    TestOverlapBarelyInclusive("Overlap_TL_Outside", OverlapCorner::TopLeft, false);
  };
  tests_["Overlap_TL_Inside"] = [this]() {
    TestOverlapBarelyInclusive("Overlap_TL_Inside", OverlapCorner::TopLeft, true);
  };
  tests_["Overlap_TR_Outside"] = [this]() {
    TestOverlapBarelyInclusive("Overlap_TR_Outside", OverlapCorner::TopRight, false);
  };
  tests_["Overlap_TR_Inside"] = [this]() {
    TestOverlapBarelyInclusive("Overlap_TR_Inside", OverlapCorner::TopRight, true);
  };
  tests_["Overlap_BL_Outside"] = [this]() {
    TestOverlapBarelyInclusive("Overlap_BL_Outside", OverlapCorner::BottomLeft, false);
  };
  tests_["Overlap_BL_Inside"] = [this]() {
    TestOverlapBarelyInclusive("Overlap_BL_Inside", OverlapCorner::BottomLeft, true);
  };
  tests_["Overlap_BR_Outside"] = [this]() {
    TestOverlapBarelyInclusive("Overlap_BR_Outside", OverlapCorner::BottomRight, false);
  };
  tests_["Overlap_BR_Inside"] = [this]() {
    TestOverlapBarelyInclusive("Overlap_BR_Inside", OverlapCorner::BottomRight, true);
  };

  tests_[kDirtyOverlappedDestSurfaceTest] = [this]() { TestDirtyOverlappedDestinationSurface(); };
  tests_[kBlitRenderBlitTest] = [this]() { TestBlitRenderBlit(); };
  tests_[kBlitPastWidthTest] = [this]() { TestBlitPastWidth(kBlitPastWidthTest); };
  tests_[kPremultChannelsTest] = [this]() { TestPremultChannels(kPremultChannelsTest); };
}

void ImageBlitTests::Initialize() {
  TestSuite::Initialize();
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  SetDefaultTextureFormat();

  SDL_Surface* temp = IMG_Load("D:\\image_blit\\TestImage.png");
  ASSERT(temp);
  SDL_Surface* test_image = SDL_ConvertSurfaceFormat(temp, SDL_PIXELFORMAT_BGRA32, 0);
  SDL_FreeSurface(temp);

  image_pitch_ = test_image->pitch;
  image_width_ = test_image->w;
  image_height_ = test_image->h;
  uint32_t image_bytes = image_pitch_ * image_height_;

  source_image_ = static_cast<uint8_t*>(
      MmAllocateContiguousMemoryEx(image_bytes, 0, MAXRAM, 0x1000, PAGE_WRITECOMBINE | PAGE_READWRITE));
  memcpy(source_image_, test_image->pixels, image_bytes);
  SDL_FreeSurface(test_image);

  // TODO: Provide a mechanism to find the next unused channel.
  auto channel = kNextContextChannel;

  pb_create_dma_ctx(channel++, DMA_CLASS_3D, 0, MAXRAM, &image_src_dma_ctx_);
  pb_bind_channel(&image_src_dma_ctx_);

  pb_create_gr_ctx(channel++, GR_CLASS_30, &null_ctx_);
  pb_bind_channel(&null_ctx_);

  pb_create_gr_ctx(channel++, GR_CLASS_19, &clip_rect_ctx_);
  pb_bind_channel(&clip_rect_ctx_);
  // TODO: Provide a mechanism to find the next unused subchannel.
  pb_bind_subchannel(SUBCH_CLASS_19, &clip_rect_ctx_);

  pb_create_gr_ctx(channel++, GR_CLASS_12, &beta_ctx_);
  pb_bind_channel(&beta_ctx_);
  pb_bind_subchannel(SUBCH_CLASS_12, &beta_ctx_);

  pb_create_gr_ctx(channel++, GR_CLASS_72, &beta4_ctx_);
  pb_bind_channel(&beta4_ctx_);
  pb_bind_subchannel(SUBCH_CLASS_72, &beta4_ctx_);

  pb_create_dma_ctx(channel++, DMA_CLASS_3D, 0, MAXRAM, &render_target_dma_ctx_);
  pb_bind_channel(&render_target_dma_ctx_);
}

void ImageBlitTests::Deinitialize() {
  if (source_image_) {
    MmFreeContiguousMemory(source_image_);
    source_image_ = nullptr;
  }
  TestSuite::Deinitialize();
}

void ImageBlitTests::ImageBlitWithinPushBlock(uint32_t operation, uint32_t beta, uint32_t source_channel,
                                              uint32_t destination_channel, uint32_t surface_format,
                                              uint32_t source_pitch, uint32_t destination_pitch, uint32_t source_offset,
                                              uint32_t source_x, uint32_t source_y, uint32_t destination_offset,
                                              uint32_t destination_x, uint32_t destination_y, uint32_t width,
                                              uint32_t height, uint32_t clip_x, uint32_t clip_y, int32_t clip_width,
                                              int32_t clip_height) const {
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_OPERATION, operation);
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_CONTEXT_DMA_IMAGE_SOURCE, source_channel);
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_CONTEXT_DMA_IMAGE_DESTIN, destination_channel);

  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_COLOR_FORMAT, surface_format);

  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_PITCH, source_pitch | (destination_pitch << 16));
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_OFFSET_SOURCE, source_offset);
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_OFFSET_DESTIN, destination_offset);

  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_CONTEXT_COLOR_KEY, null_ctx_.ChannelID);
  if (clip_width >= 0 || clip_height >= 0) {
    Pushbuffer::PushTo(SUBCH_CLASS_19, NV01_CONTEXT_CLIP_RECTANGLE_SET_POINT, clip_x | (clip_y << 16));
    Pushbuffer::PushTo(SUBCH_CLASS_19, NV01_CONTEXT_CLIP_RECTANGLE_SET_SIZE, clip_width | (clip_height << 16));
    Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_CONTEXT_CLIP_RECTANGLE, clip_rect_ctx_.ChannelID);
  } else {
    Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_CONTEXT_CLIP_RECTANGLE, null_ctx_.ChannelID);
  }
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_CONTEXT_PATTERN, null_ctx_.ChannelID);
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_CONTEXT_ROP, null_ctx_.ChannelID);

  if (operation != NV09F_SET_OPERATION_BLEND_AND) {
    Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_CONTEXT_BETA1, null_ctx_.ChannelID);
  } else {
    Pushbuffer::PushTo(SUBCH_CLASS_12, NV012_SET_BETA, beta);
    Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_CONTEXT_BETA1, beta_ctx_.ChannelID);
  }

  if (operation != NV09F_SET_OPERATION_SRCCOPY_PREMULT && operation != NV09F_SET_OPERATION_BLEND_AND_PREMULT) {
    Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_CONTEXT_BETA4, null_ctx_.ChannelID);
  } else {
    // beta is ARGB
    Pushbuffer::PushTo(SUBCH_CLASS_72, NV072_SET_BETA, beta);
    Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SET_CONTEXT_BETA4, beta4_ctx_.ChannelID);
  }

  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_CONTROL_POINT_IN, source_x | (source_y << 16));
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_CONTROL_POINT_OUT, destination_x | (destination_y << 16));
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SIZE, width | (height << 16));
}

void ImageBlitTests::ImageBlit(uint32_t operation, uint32_t beta, uint32_t source_channel, uint32_t destination_channel,
                               uint32_t surface_format, uint32_t source_pitch, uint32_t destination_pitch,
                               uint32_t source_offset, uint32_t source_x, uint32_t source_y,
                               uint32_t destination_offset, uint32_t destination_x, uint32_t destination_y,
                               uint32_t width, uint32_t height, uint32_t clip_x, uint32_t clip_y, int32_t clip_width,
                               int32_t clip_height) const {
  PrintMsg("ImageBlit: %d beta: 0x%08X src: %d dest: %d\n", operation, beta, source_channel, destination_channel);
  Pushbuffer::Begin();

  ImageBlitWithinPushBlock(operation, beta, source_channel, destination_channel, surface_format, source_pitch,
                           destination_pitch, source_offset, source_x, source_y, destination_offset, destination_x,
                           destination_y, width, height, clip_x, clip_y, clip_width, clip_height);
  Pushbuffer::End();
}

void ImageBlitTests::BlitTestImageToCell(uint32_t operation, uint32_t beta, const SurfaceFormat& format,
                                         const Cell& cell, uint32_t height, const ClipRegion* clip) const {
  // Positions and sizes are given in 32 bit framebuffer pixels and converted to pixels of the surface format so that
  // every format covers the same bytes of the framebuffer.
  const uint32_t scale = 4 / format.bytes_per_pixel;
  const uint32_t framebuffer_width = host_.GetFramebufferWidth() * scale;
  const uint32_t destination_x = cell.x * scale;

  uint32_t clip_x = 0;
  uint32_t clip_y = 0;
  int32_t clip_width = static_cast<int32_t>(framebuffer_width);
  int32_t clip_height = static_cast<int32_t>(host_.GetFramebufferHeight());
  if (clip) {
    clip_x = destination_x + clip->x * scale;
    clip_y = cell.y + clip->y;
    clip_width = clip->width * static_cast<int32_t>(scale);
    clip_height = clip->height;
  }

  ImageBlit(operation, beta, image_src_dma_ctx_.ChannelID,
            DMA_CHANNEL_BITBLT_IMAGES,  // DMA channel 11 - 0x1117
            format.format, image_pitch_, 4 * host_.GetFramebufferWidth(), 0, SOURCE_X * scale, SOURCE_Y, 0,
            destination_x, cell.y, kCellWidth * scale, height, clip_x, clip_y, clip_width, clip_height);
}

void ImageBlitTests::TestClipRegions(const std::string& name) {
  host_.PrepareDraw(0xF0440011);

  uint32_t image_bytes = image_pitch_ * image_height_;
  pb_set_dma_address(&image_src_dma_ctx_, source_image_, image_bytes - 1);

  static constexpr SurfaceFormat kFormat{NV04_SURFACE_2D_FORMAT_A8R8G8B8, "A8R8G8B8", 4};
  pb_printat(0, 0, "%s SRCCOPY A8R8G8B8 clip x,y wxh", name.c_str());

  uint32_t index = 0;
  for (auto& clip : kClipRegions) {
    auto cell = GetCell(index++, kTallCellTextRows);
    BlitTestImageToCell(NV09F_SET_OPERATION_SRCCOPY, 0, kFormat, cell, kTallCellHeight, &clip);
    pb_printat(cell.label_row, cell.label_column, "%u,%u %dx%d", clip.x, clip.y, clip.width, clip.height);
  }

  pb_draw_text_screen();
  FinishDraw(name);
}

void ImageBlitTests::TestBlendAndBetas(const std::string& name, uint32_t surface_format, const uint32_t* betas,
                                       uint32_t num_betas) {
  host_.PrepareDraw(0xF0440011);

  uint32_t image_bytes = image_pitch_ * image_height_;
  pb_set_dma_address(&image_src_dma_ctx_, source_image_, image_bytes - 1);

  const SurfaceFormat* format = nullptr;
  for (auto& candidate : kSurfaceFormats) {
    if (candidate.format == surface_format) {
      format = &candidate;
    }
  }
  ASSERT(format);
  pb_printat(0, 0, "%s BLENDAND %s", name.c_str(), format->name);

  for (uint32_t i = 0; i < num_betas; ++i) {
    auto cell = GetCell(i, kShortCellTextRows);
    BlitTestImageToCell(NV09F_SET_OPERATION_BLEND_AND, betas[i], *format, cell, kShortCellHeight);
    pb_printat(cell.label_row, cell.label_column, "B%08X", betas[i]);
  }

  pb_draw_text_screen();
  FinishDraw(name);
}

void ImageBlitTests::TestOperation(const std::string& name, uint32_t operation) {
  host_.PrepareDraw(0xF0440011);

  uint32_t image_bytes = image_pitch_ * image_height_;
  pb_set_dma_address(&image_src_dma_ctx_, source_image_, image_bytes - 1);

  uint32_t beta = 0;
  if (operation == NV09F_SET_OPERATION_BLEND_AND) {
    beta = kOperationBlendAndBeta;
    pb_printat(0, 0, "%s beta %08X", name.c_str(), beta);
  } else if (operation == NV09F_SET_OPERATION_SRCCOPY_PREMULT || operation == NV09F_SET_OPERATION_BLEND_AND_PREMULT) {
    beta = kOperationPremultBeta;
    pb_printat(0, 0, "%s beta4 %08X", name.c_str(), beta);
  } else {
    pb_printat(0, 0, "%s", name.c_str());
  }

  uint32_t index = 0;
  for (auto& format : kSurfaceFormats) {
    auto cell = GetCell(index++, kShortCellTextRows);
    if (!IsSupported(operation, format.format)) {
      pb_printat(cell.label_row, cell.label_column, "%s n/a", format.name);
      continue;
    }
    BlitTestImageToCell(operation, beta, format, cell, kShortCellHeight);
    pb_printat(cell.label_row, cell.label_column, "%s", format.name);
  }

  pb_draw_text_screen();
  FinishDraw(name);
}

void ImageBlitTests::TestBlitOverPushbuffer(const std::string& name, const BlitTest& test) {
  host_.PrepareDraw(0xF0450015);
#ifdef ENABLE_OVERLAP_FIFO_TEST

  uint32_t image_bytes = image_pitch_ * image_height_;
  pb_set_dma_address(&image_src_dma_ctx_, source_image_, image_bytes - 1);

  uint32_t clip_x = 0;
  uint32_t clip_y = 0;
  uint32_t clip_w = host_.GetFramebufferWidth();
  uint32_t clip_h = host_.GetFramebufferHeight();

  uint32_t* pushbuffer_address = pb_begin();
  pb_end(pushbuffer_address);

  static constexpr uint32_t rt_width = 256;
  static constexpr uint32_t rt_height = 256;
  static constexpr uint32_t rt_pitch = rt_width * 4;

  pb_set_dma_address(&render_target_dma_ctx_, pushbuffer_address, MAXRAM);

  Pushbuffer::Begin();

  // 1) Blit an image over the pushbuffer
  ImageBlitWithinPushBlock(test.blit_operation, test.beta, image_src_dma_ctx_.ChannelID,
                           render_target_dma_ctx_.ChannelID, test.buffer_color_format, image_pitch_, rt_pitch,
                           0,              // source_offset
                           0,              // source_x
                           0,              // source_y
                           0,              // destination_offset
                           0,              // destination_x
                           0,              // destination_y
                           image_width_,   // width
                           image_height_,  // height
                           0,              // clip_x
                           0,              // clip_y
                           rt_width,       // clip_width
                           rt_height       // clip_height
  );

  // 2) Blit from the render target to the backbuffer.
  ImageBlitWithinPushBlock(test.blit_operation, test.beta, render_target_dma_ctx_.ChannelID,
                           DMA_CHANNEL_BITBLT_IMAGES,  // DMA channel 11 - 0x1117
                           test.buffer_color_format, image_pitch_, 4 * host_.GetFramebufferWidth(), 0, 0, 0, 0,
                           DESTINATION_X, DESTINATION_Y, SOURCE_WIDTH, SOURCE_HEIGHT, clip_x, clip_y, clip_w, clip_h);

  // If this is not flushed, new entries added to the pushbuffer from the pb_print/etc... below will race the image blit
  // and corrupt the top of the image.
  Pushbuffer::End(true);

  pb_print("%s\n", name.c_str());
  pb_print("srccopy is queued to overlap the pushbuffer head\n");
  pb_print("then srccopy from there to screen.\n");
  pb_draw_text_screen();
#else   // ! #ifdef ENABLE_OVERLAP_FIFO_TEST
  pb_print("%s\n", name.c_str());
  pb_print("NOT IMPLEMENTED - define ENABLE_OVERLAP_FIFO_TEST\n");
#endif  // #ifdef ENABLE_OVERLAP_FIFO_TEST
  FinishDraw(name);
}

void ImageBlitTests::TestBlitPastWidth(const std::string& name) {
  host_.PrepareDraw(0xF0332211);

  DWORD framebuffer_tile_base;
  DWORD framebuffer_allocation_size;
  DWORD framebuffer_tile_pitch;
  pb_get_framebuffer_tile_info(&framebuffer_tile_base, &framebuffer_allocation_size, &framebuffer_tile_pitch);

  auto source_image = host_.GetTextureMemoryForStage(0);
  static constexpr auto kSourceWidth = 1024;
  static constexpr auto kSourceHeight = 512;
  static constexpr auto kSourcePitch = kSourceWidth * 4;
  static constexpr auto kSourceSize = kSourcePitch * kSourceHeight;
  GenerateRGBTestPattern(source_image, kSourceWidth, kSourceHeight, 0xFF);
  pb_set_dma_address(&image_src_dma_ctx_, nullptr, MAXRAM);

  static constexpr auto kBlitTargetWidth = 640;
  static constexpr auto kBlitTargetHeight = 480;
  static constexpr auto kBlitTargetPitch = kBlitTargetWidth * 4;
  static constexpr auto kBlitTargetSize = kBlitTargetPitch * kBlitTargetHeight;
  static constexpr auto kBlitTargetGuardSize = 4096;
  static constexpr auto kBlitTargetTotalSize = kBlitTargetSize + kBlitTargetGuardSize;
  static constexpr auto kBlitTargetAlignedSize = (kBlitTargetTotalSize + 0x3FFF) & 0xFFFFC000;

  auto target_buffer =
      static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(kBlitTargetAlignedSize, 0, 0x03FFB000, 0x4000, 0x404));
  assert(target_buffer);
  pb_set_dma_address(&render_target_dma_ctx_, nullptr, MAXRAM);
  pb_assign_tile(0, VRAM_ADDR(target_buffer), kBlitTargetSize, kBlitTargetPitch, 0, 0, 1);

  auto guard_buffer = target_buffer + kBlitTargetSize;
  memset(guard_buffer, 0xCC, kBlitTargetGuardSize);

  host_.PBKitBusyWait();

  auto set_crash_register = [](uint32_t reg, uint32_t value) -> uint32_t {
    auto crash_register = reinterpret_cast<volatile uint32_t*>(PGRAPH_REGISTER_BASE + reg);
    auto ret = *crash_register;
    *crash_register = value;
    return ret;
  };

  // Disable interrupts for tile limit violations to allow blit attempts beyond the end of the tile.
  // The value comes from observing Direct3D settings, the key values being bits 10 and 11, which disable the GPU error
  // interrupt.
  auto old_crash_register_value = set_crash_register(0x880, 0x28c3ff);

  // 1) Blit beyond the end of the target buffer
  ImageBlit(NV09F_SET_OPERATION_SRCCOPY, 0, image_src_dma_ctx_.ChannelID, render_target_dma_ctx_.ChannelID,
            NV04_SURFACE_2D_FORMAT_A8R8G8B8, kSourcePitch, 4 * host_.GetFramebufferWidth(),
            reinterpret_cast<uintptr_t>(source_image) & 0x03FFFFFF, 0, 0,
            reinterpret_cast<uintptr_t>(target_buffer) & 0x03FFFFFF, 0, 0, kSourceWidth, kSourceHeight);

  // Verify that the guard values are still untouched.

  // 2) Blit someplace completely unrelated to the tile.
  static constexpr auto kUnmappedTargetWidth = 128;
  static constexpr auto kUnmappedTargetHeight = 128;
  static constexpr auto kUnmappedTargetPitch = kUnmappedTargetWidth * 4;
  static constexpr auto kUnmappedTargetSize = kUnmappedTargetPitch * kUnmappedTargetHeight;
  static constexpr auto kUnmappedTargetGuardSize = 128;
  auto unmapped_target = source_image + kSourceSize;
  auto unmapped_guard_buffer = unmapped_target + kUnmappedTargetSize;
  memset(unmapped_guard_buffer, 0xCC, kUnmappedTargetGuardSize);

  ImageBlit(NV09F_SET_OPERATION_SRCCOPY, 0, image_src_dma_ctx_.ChannelID, render_target_dma_ctx_.ChannelID,
            NV04_SURFACE_2D_FORMAT_A8R8G8B8, kSourcePitch, kUnmappedTargetPitch,
            reinterpret_cast<uintptr_t>(source_image) & 0x03FFFFFF, 0, 0,
            reinterpret_cast<uintptr_t>(unmapped_target) & 0x03FFFFFF, 0, 0, 256, 256);

  // Verify that the guard value past the end of the 128x128 destination buffer is overwritten

  // Restore the original tile. The flags are intentionally incorrect to match pbkit, keep in sync in case pbkit
  // changes.
  pb_assign_tile(0, framebuffer_tile_base & 0x03FFFFFF, framebuffer_allocation_size, framebuffer_tile_pitch, 0, 0, 0);

  // Blit from the target_buffer + kBlitTargetGuardSize to the backbuffer so there's a result to be displayed.
  ImageBlit(NV09F_SET_OPERATION_SRCCOPY, 0, render_target_dma_ctx_.ChannelID,
            DMA_CHANNEL_BITBLT_IMAGES,  // DMA channel 11 - 0x1117
            NV04_SURFACE_2D_FORMAT_A8R8G8B8, kBlitTargetPitch, 4 * host_.GetFramebufferWidth(),
            reinterpret_cast<uintptr_t>(target_buffer + kBlitTargetGuardSize) & 0x03FFFFFF, 0, 0, 0, 0, 0,
            kBlitTargetWidth, kBlitTargetHeight);

  pb_print("%s\n", name.c_str());
  pb_print("srccopy with width & height > destination tile.\n");

  DWORD tile_guard_content;
  memcpy(&tile_guard_content, guard_buffer, 4);
  DWORD unmapped_guard_content;
  memcpy(&unmapped_guard_content, unmapped_guard_buffer, 4);

  pb_print("Displayed image is a tile offset by %d bytes\n", kBlitTargetGuardSize);
  pb_print("Image is tile-swizzled\n");
  pb_print("Final pixels will be 0xCCCCCCCC from guard\n");
  pb_print("Tile guard: 0x%08X (%s)\n", tile_guard_content, tile_guard_content == 0xCCCCCCCC ? "PASS" : "FAIL");
  pb_print("\n");
  pb_print("Non-tile blit was performed offscreen\n");
  pb_print("without a tile, there is no overdraw protection\n");
  pb_print("Unmapped guard: 0x%08X (%s)\n", unmapped_guard_content,
           unmapped_guard_content == 0xFFC0003F ? "PASS" : "FAIL");

  pb_draw_text_screen();

  FinishDraw(name);

  host_.PBKitBusyWait();
  set_crash_register(0x880, old_crash_register_value);

  MmFreeContiguousMemory(target_buffer);
}

void ImageBlitTests::TestDirtyOverlappedDestinationSurface() {
  host_.PrepareDraw(0xFF111111);

  uint32_t image_bytes = image_pitch_ * image_height_;
  pb_set_dma_address(&image_src_dma_ctx_, source_image_, image_bytes - 1);

  // Do a 3D render to a surface render target within the destination blit area.
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  auto subtexture = reinterpret_cast<uint8_t*>(pb_back_buffer()) + 64 + 64 * pb_back_buffer_pitch();
  host_.RenderToSurfaceStart(subtexture, TestHost::SCF_A8R8G8B8, host_.GetFramebufferWidth(),
                             host_.GetFramebufferHeight());
  host_.Begin(TestHost::PRIMITIVE_QUADS);

  host_.SetDiffuse(1.f, 0.f, 0.f);
  host_.SetScreenVertex(0.f, 0.f, 0.f);

  host_.SetDiffuse(0.f, 1.f, 0.f);
  host_.SetScreenVertex(128.f, 0.f, 0.f);

  host_.SetDiffuse(0.f, 0.f, 1.f);
  host_.SetScreenVertex(128.f, 128.f, 0.f);

  host_.SetDiffuse(0.75f, 0.65f, 0.55f);
  host_.SetScreenVertex(0.f, 128.f, 0.f);

  host_.End();
  host_.RenderToSurfaceEnd();

  // 2) Do a 2D image srccopy that completely overwrites the destination area.
  ImageBlit(NV09F_SET_OPERATION_SRCCOPY, 0, image_src_dma_ctx_.ChannelID,
            DMA_CHANNEL_BITBLT_IMAGES,  // DMA channel 11 - 0x1117
            NV04_SURFACE_2D_FORMAT_A8R8G8B8, image_pitch_, 4 * host_.GetFramebufferWidth(),
            0,    // source_offset
            0,    // source_x
            0,    // source_y
            0,    // destination_offset
            0,    // destination_x
            0,    // destination_y
            256,  // width
            256,  // height
            0,    // clip_x
            0,    // clip_y
            256,  // clip_width
            256   // clip_height
  );

  // 3) Draw an unrelated quad to force the 3D hardware to wait on the 2D blit completion.
  host_.Begin(TestHost::PRIMITIVE_QUADS);

  host_.SetDiffuse(1.f, 0.f, 0.f);
  host_.SetScreenVertex(320.f, 240.f, 0.f);

  host_.SetDiffuse(0.f, 1.f, 0.f);
  host_.SetScreenVertex(324.f, 240.f, 0.f);

  host_.SetDiffuse(0.f, 0.f, 1.f);
  host_.SetScreenVertex(324.f, 244.f, 0.f);

  host_.SetDiffuse(0.75, 0.65f, 0.55f);
  host_.SetScreenVertex(320.f, 244.f, 0.f);

  host_.End();

  FinishDraw(kDirtyOverlappedDestSurfaceTest);
}

void ImageBlitTests::TestOverlapBarelyInclusive(const std::string& name, OverlapCorner corner, bool overlap) {
  host_.PrepareDraw(0xFF111111);

  uint32_t image_bytes = image_pitch_ * image_height_;
  pb_set_dma_address(&image_src_dma_ctx_, source_image_, image_bytes - 1);

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  constexpr uint32_t kSurfW = 128;
  constexpr uint32_t kSurfH = 128;
  constexpr uint32_t kSurfX = 64;
  constexpr uint32_t kSurfY = 64;
  const uint32_t kBackbufferPitch = host_.GetFramebufferWidth() * 4;

  auto subtexture = reinterpret_cast<uint8_t*>(pb_back_buffer()) + kSurfY * kBackbufferPitch + kSurfX * 4;

  host_.RenderToSurfaceStart(subtexture, TestHost::SCF_A8R8G8B8, host_.GetFramebufferWidth(), kSurfH);
  host_.Begin(TestHost::PRIMITIVE_QUADS);

  host_.SetDiffuse(1.f, 0.f, 0.f);
  host_.SetScreenVertex(0.f, 0.f, 0.f);
  host_.SetDiffuse(0.f, 1.f, 0.f);
  host_.SetScreenVertex(128.f, 0.f, 0.f);
  host_.SetDiffuse(0.f, 0.f, 1.f);
  host_.SetScreenVertex(128.f, 128.f, 0.f);
  host_.SetDiffuse(0.75f, 0.65f, 0.55f);
  host_.SetScreenVertex(0.f, 128.f, 0.f);

  host_.End();
  host_.RenderToSurfaceEnd();

  uint32_t blit_x = kSurfX;
  uint32_t blit_y = kSurfY;

  switch (corner) {
    case OverlapCorner::TopLeft:
      blit_x = kSurfX - (overlap ? 0 : 1);
      blit_y = kSurfY;
      break;
    case OverlapCorner::TopRight:
      blit_x = kSurfX + kSurfW - 1 + (overlap ? 0 : 1);
      blit_y = kSurfY;
      break;
    case OverlapCorner::BottomLeft:
      blit_x = kSurfX - (overlap ? 0 : 1);
      blit_y = kSurfY + kSurfH - 1;
      break;
    case OverlapCorner::BottomRight:
      blit_x = kSurfX + kSurfW - 1 + (overlap ? 0 : 1);
      blit_y = kSurfY + kSurfH - 1;
      break;
  }

  ImageBlit(NV09F_SET_OPERATION_SRCCOPY, 0, image_src_dma_ctx_.ChannelID,
            DMA_CHANNEL_BITBLT_IMAGES,  // DMA channel 11 - 0x1117
            NV04_SURFACE_2D_FORMAT_A8R8G8B8, image_pitch_, kBackbufferPitch,
            0,                            // source_offset
            0,                            // source_x
            0,                            // source_y
            0,                            // destination_offset
            blit_x,                       // destination_x
            blit_y,                       // destination_y
            1,                            // width
            1,                            // height
            0,                            // clip_x
            0,                            // clip_y
            host_.GetFramebufferWidth(),  // clip_width
            host_.GetFramebufferHeight()  // clip_height
  );

  // 3) Draw an unrelated quad to force the 3D hardware to wait on the 2D blit completion.
  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetDiffuse(1.f, 0.f, 0.f);
  host_.SetScreenVertex(320.f, 240.f, 0.f);
  host_.SetDiffuse(0.f, 1.f, 0.f);
  host_.SetScreenVertex(324.f, 240.f, 0.f);
  host_.SetDiffuse(0.f, 0.f, 1.f);
  host_.SetScreenVertex(324.f, 244.f, 0.f);
  host_.SetDiffuse(0.75f, 0.65f, 0.55f);
  host_.SetScreenVertex(320.f, 244.f, 0.f);
  host_.End();

  FinishDraw(name);
}

void ImageBlitTests::TestBlitRenderBlit() {
  host_.PrepareDraw(0xFF112233);

  uint32_t image_bytes = image_pitch_ * image_height_;
  pb_set_dma_address(&image_src_dma_ctx_, source_image_, image_bytes - 1);

  // Allocate a render target in texture memory.
  int32_t rt_width = 256;
  int32_t rt_height = 256;
  uint32_t rt_pitch = rt_width * 4;
  uint32_t rt_size = rt_pitch * rt_height;
  auto render_target = host_.GetTextureMemoryForStage(0);
  memset(render_target, 0, rt_size);
  pb_set_dma_address(&render_target_dma_ctx_, render_target, rt_size - 1);

  // 1) Blit an image to the render target.
  ImageBlit(NV09F_SET_OPERATION_BLEND_AND, 0x444fffff, image_src_dma_ctx_.ChannelID, render_target_dma_ctx_.ChannelID,
            NV04_SURFACE_2D_FORMAT_X8R8G8B8_X8R8G8B8, image_pitch_, rt_pitch,
            0,         // source_offset
            0,         // source_x
            0,         // source_y
            0,         // destination_offset
            0,         // destination_x
            0,         // destination_y
            128,       // width
            128,       // height
            0,         // clip_x
            0,         // clip_y
            rt_width,  // clip_width
            rt_height  // clip_height
  );

  // 2) Render a quad to a region of the render target.
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  host_.RenderToSurfaceStart(render_target, TestHost::SCF_A8R8G8B8, rt_width, rt_height, false, 64, 64, 128, 128);
  host_.Begin(TestHost::PRIMITIVE_QUADS);

  host_.SetDiffuse(1.f, 0.f, 0.f);
  host_.SetScreenVertex(64.f, 64.f, 0.f);

  host_.SetDiffuse(0.f, 1.f, 0.f);
  host_.SetScreenVertex(192.f, 64.f, 0.f);

  host_.SetDiffuse(0.f, 0.f, 1.f);
  host_.SetScreenVertex(192.f, 192.f, 0.f);

  host_.SetDiffuse(0.75f, 0.65f, 0.55f);
  host_.SetScreenVertex(64.f, 192.f, 0.f);

  host_.End();
  host_.RenderToSurfaceEnd();

  // 3) Blit again to the render target.
  ImageBlit(NV09F_SET_OPERATION_BLEND_AND, 0x66800000, image_src_dma_ctx_.ChannelID, render_target_dma_ctx_.ChannelID,
            NV04_SURFACE_2D_FORMAT_X8R8G8B8_X8R8G8B8, image_pitch_, rt_pitch,
            0,         // source_offset
            0,         // source_x
            0,         // source_y
            0,         // destination_offset
            128,       // destination_x
            128,       // destination_y
            128,       // width
            128,       // height
            0,         // clip_x
            0,         // clip_y
            rt_width,  // clip_width
            rt_height  // clip_height
  );

  // 4) Blit the render target to the screen to show the result.
  static constexpr auto y_offset = 72;
  ImageBlit(NV09F_SET_OPERATION_SRCCOPY, 0, render_target_dma_ctx_.ChannelID,
            DMA_CHANNEL_BITBLT_IMAGES,  // DMA channel 11 - 0x1117
            NV04_SURFACE_2D_FORMAT_A8R8G8B8, rt_pitch, 4 * host_.GetFramebufferWidth(),
            0,                                                                     // source_offset
            0,                                                                     // source_x
            0,                                                                     // source_y
            0,                                                                     // destination_offset
            (host_.GetFramebufferWidth() - rt_width) / 2,                          // destination_x
            y_offset + (host_.GetFramebufferHeight() - y_offset - rt_height) / 2,  // destination_y
            rt_width,                                                              // width
            rt_height,                                                             // height
            0,                                                                     // clip_x
            0,                                                                     // clip_y
            host_.GetFramebufferWidth(),                                           // clip_width
            host_.GetFramebufferHeight()                                           // clip_height
  );

  pb_print("%s\n", kBlitRenderBlitTest);
  pb_print("  Test image is rendered with low alpha to UL\n");
  pb_print("  Quad is rendered to LL\n");
  pb_print("  Test image is rendered with high alpha to LR\n");
  pb_print("  Surface is blit via SRCCOPY to framebuffer\n");
  pb_draw_text_screen();

  FinishDraw(kBlitRenderBlitTest);
}

static std::string OperationName(uint32_t operation) {
  if (operation == NV09F_SET_OPERATION_BLEND_AND) {
    return "BLENDAND";
  }
  if (operation == NV09F_SET_OPERATION_SRCCOPY) {
    return "SRCCOPY";
  }
  if (operation == NV09F_SET_OPERATION_SRCCOPY_PREMULT) {
    return "SRCCOPYPRE";
  }
  if (operation == NV09F_SET_OPERATION_BLEND_AND_PREMULT) {
    return "BLENDANDPRE";
  }

  char buf[16] = {0};
  snprintf(buf, 15, "%X", operation);
  return buf;
}

void ImageBlitTests::TestPremultChannels(const std::string& name) {
  static constexpr uint32_t kDestination = 0x80C0C0C0;
  static constexpr uint32_t kSourcePixels[] = {0xFFFFFFFF, 0x80FFFFFF, 0x00FFFFFF, 0xFF000000};
  static constexpr uint32_t kNumPixels = sizeof(kSourcePixels) / sizeof(kSourcePixels[0]);
  static constexpr uint32_t kSourcePitch = 64;
  static constexpr uint32_t kSourceBytes = kSourcePitch * 2;
  static constexpr uint32_t kDestinationX = 560;
  static constexpr uint32_t kDestinationY = 440;

  struct Row {
    const char* label;
    uint32_t operation;
    uint32_t format;
    uint32_t beta4;
  };
  static constexpr Row kRows[] = {
      {"SRCCOPY_PREMULT   A8R8G8B8", NV09F_SET_OPERATION_SRCCOPY_PREMULT, NV04_SURFACE_2D_FORMAT_A8R8G8B8, 0x204080C0},
      {"SRCCOPY_PREMULT   A8R8G8B8", NV09F_SET_OPERATION_SRCCOPY_PREMULT, NV04_SURFACE_2D_FORMAT_A8R8G8B8, 0xC0804020},
      {"SRCCOPY_PREMULT   X8R8G8B8", NV09F_SET_OPERATION_SRCCOPY_PREMULT, NV04_SURFACE_2D_FORMAT_X8R8G8B8_X8R8G8B8,
       0x204080C0},
      {"BLEND_AND_PREMULT X8R8G8B8", NV09F_SET_OPERATION_BLEND_AND_PREMULT, NV04_SURFACE_2D_FORMAT_X8R8G8B8_X8R8G8B8,
       0x204080C0},
      {"BLEND_AND_PREMULT X8R8G8B8", NV09F_SET_OPERATION_BLEND_AND_PREMULT, NV04_SURFACE_2D_FORMAT_X8R8G8B8_X8R8G8B8,
       0xC0804020},
  };
  static constexpr uint32_t kNumRows = sizeof(kRows) / sizeof(kRows[0]);

  host_.PrepareDraw(0xFF202020);

  auto source = static_cast<uint32_t*>(
      MmAllocateContiguousMemoryEx(kSourceBytes, 0, MAXRAM, 0x1000, PAGE_READWRITE | PAGE_NOCACHE));
  ASSERT(source && "Failed to allocate source buffer");
  memset(source, 0, kSourceBytes);
  memcpy(source, kSourcePixels, sizeof(kSourcePixels));
  // Row 1 of the source holds the destination value that every row is prefilled with.
  for (uint32_t i = 0; i < kNumPixels; ++i) {
    source[kSourcePitch / 4 + i] = kDestination;
  }
  pb_set_dma_address(&image_src_dma_ctx_, source, kSourceBytes - 1);

  const uint32_t framebuffer_width = host_.GetFramebufferWidth();
  const uint32_t framebuffer_height = host_.GetFramebufferHeight();
  for (uint32_t row = 0; row < kNumRows; ++row) {
    const auto& r = kRows[row];
    ASSERT(IsSupported(r.operation, r.format));
    ImageBlit(NV09F_SET_OPERATION_SRCCOPY, 0, image_src_dma_ctx_.ChannelID, DMA_CHANNEL_BITBLT_IMAGES,
              NV04_SURFACE_2D_FORMAT_A8R8G8B8, kSourcePitch, 4 * framebuffer_width, 0, 0, 1, 0, kDestinationX,
              kDestinationY + row, kNumPixels, 1, 0, 0, static_cast<int32_t>(framebuffer_width),
              static_cast<int32_t>(framebuffer_height));
    ImageBlit(r.operation, r.beta4, image_src_dma_ctx_.ChannelID, DMA_CHANNEL_BITBLT_IMAGES, r.format, kSourcePitch,
              4 * framebuffer_width, 0, 0, 0, 0, kDestinationX, kDestinationY + row, kNumPixels, 1, 0, 0,
              static_cast<int32_t>(framebuffer_width), static_cast<int32_t>(framebuffer_height));
  }
  host_.PBKitBusyWait();
  MmFreeContiguousMemory(source);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Dst %08X; src FFFFFFFF 80FFFFFF 00FFFFFF FF000000", kDestination);
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    for (uint32_t row = 0; row < kNumRows; ++row) {
      const auto& r = kRows[row];
      const uint32_t* words = fb + (kDestinationY + row) * pitch_pixels + kDestinationX;
      const int text_row = 3 + static_cast<int>(row) * 2;
      pb_printat(text_row, 0, "%s beta4 %08X", r.label, r.beta4);
      pb_printat(text_row + 1, 2, "%08X %08X %08X %08X", words[0], words[1], words[2], words[3]);
    }
  }
  pb_draw_text_screen();
  FinishDraw(name);
}
