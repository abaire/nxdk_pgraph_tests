#include "surface_alpha_tests.h"

#include "nxdk_ext.h"
#include "texture_format.h"

struct NamedSurfaceFormat {
  const char *name;
  TestHost::SurfaceColorFormat format;
};

static constexpr NamedSurfaceFormat kSurfaceFormats[] = {
    {"X_Z1RGB5", TestHost::SCF_X1R5G5B5_Z1R5G5B5},
    {"X_O1RGB5", TestHost::SCF_X1R5G5B5_O1R5G5B5},
    {"R5G6B5", TestHost::SCF_R5G6B5},
    {"X_ZRGB8", TestHost::SCF_X8R8G8B8_Z8R8G8B8},
    {"X_ORGB8", TestHost::SCF_X8R8G8B8_O8R8G8B8},
    {"XA_Z1A7RGB8", TestHost::SCF_X1A7R8G8B8_Z1A7R8G8B8},
    {"XA_O1A7RGB8", TestHost::SCF_X1A7R8G8B8_O1A7R8G8B8},
    {"ARGB8", TestHost::SCF_A8R8G8B8},
};

struct StoredTest {
  const char *name;
  TestHost::SurfaceColorFormat format;
  //! The pixel word written into the whole surface by the CPU before drawing.
  uint32_t fill_word;
};

// RGB is 0x203040 (5-bit fields 4, 6, 8). The alpha or X bits are the opposite of what the format's name suggests it
// writes: set for Z formats, clear for O formats, and 0x5A for formats with alpha bits.
static constexpr StoredTest kStoredTests[] = {
    {"X_Z1RGB5", TestHost::SCF_X1R5G5B5_Z1R5G5B5, 0x90C8},
    {"X_O1RGB5", TestHost::SCF_X1R5G5B5_O1R5G5B5, 0x10C8},
    {"X_ZRGB8", TestHost::SCF_X8R8G8B8_Z8R8G8B8, 0x5A203040},
    {"X_ORGB8", TestHost::SCF_X8R8G8B8_O8R8G8B8, 0x5A203040},
    {"XA_Z1A7RGB8", TestHost::SCF_X1A7R8G8B8_Z1A7R8G8B8, 0xDA203040},
    {"XA_O1A7RGB8", TestHost::SCF_X1A7R8G8B8_O1A7R8G8B8, 0x5A203040},
    {"ARGB8", TestHost::SCF_A8R8G8B8, 0x5A203040},
};

struct PartialClearTest {
  const char *name;
  TestHost::SurfaceColorFormat format;
  uint32_t fill_word;
  //! NV097_SET_COLOR_CLEAR_VALUE, in the surface's own pixel layout. The X bits are the opposite of what the format
  //! forces.
  uint32_t clear_value;
};

// Clear RGB is 0xFF8040. Only 32-bit formats are covered: on 16-bit color surfaces NV097_CLEAR_SURFACE raises an
// exception unless the color channel bits are all set or all clear.
static constexpr PartialClearTest kPartialClearTests[] = {
    {"X_ZRGB8", TestHost::SCF_X8R8G8B8_Z8R8G8B8, 0x5A203040, 0x80FF8040},
    {"X_ORGB8", TestHost::SCF_X8R8G8B8_O8R8G8B8, 0x5A203040, 0x40FF8040},
    {"XA_Z1A7RGB8", TestHost::SCF_X1A7R8G8B8_Z1A7R8G8B8, 0xDA203040, 0xC0FF8040},
    {"XA_O1A7RGB8", TestHost::SCF_X1A7R8G8B8_O1A7R8G8B8, 0x5A203040, 0x40FF8040},
    {"ARGB8", TestHost::SCF_A8R8G8B8, 0x5A203040, 0x80FF8040},
};

struct NamedClearMask {
  const char *name;
  uint32_t mask;
};

static constexpr NamedClearMask kClearMasks[] = {
    {"RGB", NV097_CLEAR_SURFACE_R | NV097_CLEAR_SURFACE_G | NV097_CLEAR_SURFACE_B},
    {"R", NV097_CLEAR_SURFACE_R},
    {"A", NV097_CLEAR_SURFACE_A},
    {"RGBA", NV097_CLEAR_SURFACE_COLOR},
};

static constexpr StoredTest kDepthStencilTests[] = {
    {"X_ZRGB8", TestHost::SCF_X8R8G8B8_Z8R8G8B8, 0x5A203040},
    {"X_ORGB8", TestHost::SCF_X8R8G8B8_O8R8G8B8, 0x5A203040},
    {"ARGB8", TestHost::SCF_A8R8G8B8, 0x5A203040},
};

static constexpr NamedSurfaceFormat kAlphaRampFormats[] = {
    {"XA_Z1A7RGB8", TestHost::SCF_X1A7R8G8B8_Z1A7R8G8B8},
    {"XA_O1A7RGB8", TestHost::SCF_X1A7R8G8B8_O1A7R8G8B8},
    {"ARGB8", TestHost::SCF_A8R8G8B8},
};

static constexpr NamedSurfaceFormat kBackbufferFormats[] = {
    {"X_ZRGB8", TestHost::SCF_X8R8G8B8_Z8R8G8B8},
    {"X_ORGB8", TestHost::SCF_X8R8G8B8_O8R8G8B8},
};

struct NamedLogicOp {
  const char *name;
  uint32_t op;
};

static constexpr NamedLogicOp kLogicOps[] = {
    {"COPY", NV097_SET_LOGIC_OP_V_COPY},
    {"XOR", NV097_SET_LOGIC_OP_V_XOR},
    {"NOOP", NV097_SET_LOGIC_OP_V_NOOP},
    {"SET", NV097_SET_LOGIC_OP_V_SET},
};

static constexpr char kFormatSwitchTestName[] = "FormatSwitch";
static constexpr char kReinterpretTestName[] = "Reinterpret";

//! Packs a color into the ABGR byte order taken by NV097_SET_DIFFUSE_COLOR4I.
static constexpr uint32_t PackABGR(uint32_t alpha, uint32_t red, uint32_t green, uint32_t blue) {
  return (alpha << 24) | (blue << 16) | (green << 8) | red;
}

//! Fills the space between cells of multi-cell surfaces.
static constexpr uint32_t kGapColor = PackABGR(0xFF, 0x30, 0x30, 0x30);

//! Rounds a surface width up so that its pitch is a multiple of 64 bytes in every color format used here.
static constexpr uint32_t AlignSurfaceWidth(uint32_t width) { return (width + 31) & ~31u; }

static uint32_t BytesPerPixel(TestHost::SurfaceColorFormat format) { return TestHost::GetSurfaceColorPitch(format, 1); }

static uint32_t ReadPixel(const uint8_t *surface, TestHost::SurfaceColorFormat format, uint32_t width, uint32_t x,
                          uint32_t y) {
  const uint32_t pitch = TestHost::GetSurfaceColorPitch(format, width);
  const uint8_t *row = surface + y * pitch;
  if (BytesPerPixel(format) == 2) {
    return reinterpret_cast<const uint16_t *>(row)[x];
  }
  return reinterpret_cast<const uint32_t *>(row)[x];
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc 1-DstAlphaAsDst_ARGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 surface. Each cell is first filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white quad is
 *   then blended over each cell with blend equation ADD, sfactor ZERO and dfactor ONE_MINUS_DST_ALPHA, so each cell's
 *   color is the background RGB multiplied by one minus the destination alpha that the blend unit reads. The surface
 *   is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, the cells are 0xFFFF00, 0xBFBF00, 0x7F7F00 and 0x000000.
 *
 * @tc 1-DstAlphaAsDst_R5G6B5
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_R5G6B5 surface. Each cell is first filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white quad is
 *   then blended over each cell with blend equation ADD, sfactor ZERO and dfactor ONE_MINUS_DST_ALPHA, so each cell's
 *   color is the background RGB multiplied by one minus the destination alpha that the blend unit reads. The surface
 *   is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black regardless of Ad.
 *
 * @tc 1-DstAlphaAsDst_XA_O1A7RGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_O1A7R8G8B8 surface. Each cell is
 *   first filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque
 *   white quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor ONE_MINUS_DST_ALPHA,
 *   so each cell's color is the background RGB multiplied by one minus the destination alpha that the blend unit
 *   reads. The surface is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown.
 *   Cells are separated by opaque dark grey.
 *   On hardware, the cells are 0xFFFF00, 0xBFBF00, 0x7E7E00 and 0x000000.
 *
 * @tc 1-DstAlphaAsDst_XA_Z1A7RGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_Z1A7R8G8B8 surface. Each cell is
 *   first filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque
 *   white quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor ONE_MINUS_DST_ALPHA,
 *   so each cell's color is the background RGB multiplied by one minus the destination alpha that the blend unit
 *   reads. The surface is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown.
 *   Cells are separated by opaque dark grey.
 *   On hardware, the cells are 0xFFFF00, 0xBFBF00, 0x7E7E00 and 0x000000.
 *
 * @tc 1-DstAlphaAsDst_X_O1RGB5
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_O1R5G5B5 surface. Each cell is first
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor ONE_MINUS_DST_ALPHA, so
 *   each cell's color is the background RGB multiplied by one minus the destination alpha that the blend unit reads.
 *   The surface is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are
 *   separated by opaque dark grey.
 *   On hardware, every cell is black regardless of Ad.
 *
 * @tc 1-DstAlphaAsDst_X_ORGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8 surface. Each cell is first
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor ONE_MINUS_DST_ALPHA, so
 *   each cell's color is the background RGB multiplied by one minus the destination alpha that the blend unit reads.
 *   The surface is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are
 *   separated by opaque dark grey.
 *   On hardware, every cell is black regardless of Ad.
 *
 * @tc 1-DstAlphaAsDst_X_Z1RGB5
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_Z1R5G5B5 surface. Each cell is first
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor ONE_MINUS_DST_ALPHA, so
 *   each cell's color is the background RGB multiplied by one minus the destination alpha that the blend unit reads.
 *   The surface is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are
 *   separated by opaque dark grey.
 *   On hardware, every cell is black regardless of Ad.
 *
 * @tc 1-DstAlphaAsDst_X_ZRGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8 surface. Each cell is first
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor ONE_MINUS_DST_ALPHA, so
 *   each cell's color is the background RGB multiplied by one minus the destination alpha that the blend unit reads.
 *   The surface is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are
 *   separated by opaque dark grey.
 *   On hardware, every cell is black regardless of Ad.
 *
 * @tc AlphaRamp_ARGB8
 *   Renders 16 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 surface. Each cell is filled with blending
 *   disabled with RGB 0x000000 and the background alpha printed as A next to it. After the GPU is idle, the CPU reads
 *   the stored alpha byte (the top byte of the pixel word) of each cell and prints it as S. An opaque white quad is
 *   then blended over each cell with blend equation ADD, sfactor DST_ALPHA and dfactor ZERO, and the stored alpha
 *   byte is read again and printed as B. The surface is drawn to the backbuffer with alpha forced to 1.0, so each
 *   cell's grey level is the destination alpha used by the blend.
 *   On hardware, S and B equal A in every cell, and each cell's grey level is A.
 *
 * @tc AlphaRamp_XA_O1A7RGB8
 *   Renders 16 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_O1A7R8G8B8 surface. Each cell is filled with
 *   blending disabled with RGB 0x000000 and the background alpha printed as A next to it. After the GPU is idle, the
 *   CPU reads the stored alpha byte (the top byte of the pixel word) of each cell and prints it as S. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor DST_ALPHA and dfactor ZERO, and the stored
 *   alpha byte is read again and printed as B. The surface is drawn to the backbuffer with alpha forced to 1.0, so
 *   each cell's grey level is the destination alpha used by the blend.
 *   On hardware, S is 0x80 ORed with A shifted right by one bit (0x00 is 0x80, 0x80 is 0xC0) and B equals S. The cell
 *   grey levels are identical to AlphaRamp_XA_Z1A7RGB8, so the set top bit does not change the destination alpha used
 *   by the blend.
 *
 * @tc AlphaRamp_XA_Z1A7RGB8
 *   Renders 16 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_Z1A7R8G8B8 surface. Each cell is filled with
 *   blending disabled with RGB 0x000000 and the background alpha printed as A next to it. After the GPU is idle, the
 *   CPU reads the stored alpha byte (the top byte of the pixel word) of each cell and prints it as S. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor DST_ALPHA and dfactor ZERO, and the stored
 *   alpha byte is read again and printed as B. The surface is drawn to the backbuffer with alpha forced to 1.0, so
 *   each cell's grey level is the destination alpha used by the blend.
 *   On hardware, S is A shifted right by one bit (0x80 is 0x40, 0xFF is 0x7F) and B equals S. The cell grey levels, in
 *   A order, are 0x00, 0x00, 0x02, 0x02, 0x3E, 0x40, 0x40, 0x7E, 0x7E, 0x81, 0x81, 0xBF, 0xC1, 0xFD, 0xFF and 0xFF: the
 *   stored 7-bit value shifted left by one with its top bit copied into bit 0.
 *
 * @tc Backbuffer_X_ORGB8
 *   Sets the framebuffer's own surface format to NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8 and clears its
 *   color with CLEAR_SURFACE to 0x80404040. A band across the lower part of the screen is drawn with blending
 *   disabled, alpha 0x80 and RGB 0x2040C0. Vertical bars with RGB 0xFFFF00 are then blended over the cleared area and
 *   the band with blend equation ADD, SRC_ALPHA, DST_ALPHA: one pass each with the source alpha printed above the
 *   bar, and a fifth bar drawn four times with source alpha 0x00. The framebuffer format is set back to A8R8G8B8
 *   before the text is drawn. The saved image holds the alpha byte stored in the framebuffer.
 *   On hardware, outside the bars the cleared area is 0x404040 and the band is 0x2040C0. The A 0x00 bar and the bar
 *   drawn four times with A 0x00 leave both unchanged. The other bars add the bar color scaled by As to the unchanged
 *   destination: over the cleared area they are 0x808040, 0xC0C040 and 0xFFFF40, and over the band 0x6080C0, 0xA0C0C0
 *   and 0xFFFFC0. Every pixel of the saved image has alpha 0xFF.
 *
 * @tc Backbuffer_X_ZRGB8
 *   Sets the framebuffer's own surface format to NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8 and clears its
 *   color with CLEAR_SURFACE to 0x80404040. A band across the lower part of the screen is drawn with blending
 *   disabled, alpha 0x80 and RGB 0x2040C0. Vertical bars with RGB 0xFFFF00 are then blended over the cleared area and
 *   the band with blend equation ADD, SRC_ALPHA, DST_ALPHA: one pass each with the source alpha printed above the
 *   bar, and a fifth bar drawn four times with source alpha 0x00. The framebuffer format is set back to A8R8G8B8
 *   before the text is drawn. The saved image holds the alpha byte stored in the framebuffer.
 *   On hardware, apart from the title text the color channels match Backbuffer_X_ORGB8. Outside the bars the cleared
 *   area is 0x404040 and the band is 0x2040C0. The A 0x00 bar and the bar drawn four times with A 0x00 leave both
 *   unchanged. The other bars add the bar color scaled by As to the unchanged destination: over the cleared area they
 *   are 0x808040, 0xC0C040 and 0xFFFF40, and over the band 0x6080C0, 0xA0C0C0 and 0xFFFFC0. Every pixel of the saved
 *   image has alpha 0x00.
 *
 * @tc DepthStencil_ARGB8
 *   The CPU fills a 256x64 NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 surface with the pixel word 0x5A203040 and its
 *   own Z24S8 zeta surface with 0xFFFFFF00 (depth maximum, stencil 0). Stencil test ALWAYS with ZPASS INCR and write
 *   mask 0xFF is enabled. A red quad with alpha 0x80 is drawn at depth 0 over each 64x64 quarter. From left to right:
 *   depth test LESS with depth writes and logic ops disabled; depth test LESS with depth writes and logic op XOR; depth
 *   test disabled and logic ops disabled; depth test disabled and logic op XOR. After the GPU is idle, the CPU reads
 *   the color and zeta words at the center of each quarter and prints them in hex. The left image shows the surface's
 *   color channels with alpha forced to 1.0, the right image is a greyscale map of the stored alpha byte.
 *   On hardware, the color words are 0x80FF0000, 0xDADF3040, 0x80FF0000 and 0xDADF3040, and the zeta words are
 *   0xDC87FC01 where the depth test is enabled and 0xFFFFFF01 where it is not. The stencil is incremented exactly once
 * in every quarter.
 *
 * @tc DepthStencil_X_ORGB8
 *   The CPU fills a 256x64 NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8 surface with the pixel word 0x5A203040
 * and its own Z24S8 zeta surface with 0xFFFFFF00 (depth maximum, stencil 0). Stencil test ALWAYS with ZPASS INCR and
 * write mask 0xFF is enabled. A red quad with alpha 0x80 is drawn at depth 0 over each 64x64 quarter. From left to
 * right: depth test LESS with depth writes and logic ops disabled; depth test LESS with depth writes and logic op XOR;
 * depth test disabled and logic ops disabled; depth test disabled and logic op XOR. After the GPU is idle, the CPU
 * reads the color and zeta words at the center of each quarter and prints them in hex. The left image shows the
 * surface's color channels with alpha forced to 1.0, the right image is a greyscale map of the stored alpha byte.
 *   On hardware, the color words are 0xFFFF0000, 0xFFDF3040, 0xFFFF0000 and 0xFFDF3040: the RGB bytes follow the
 *   logic op and the top byte is 0xFF in every quarter. The zeta words are 0xDC87FC01 where the depth test is enabled
 *   and 0xFFFFFF01 where it is not. The stencil is incremented exactly once in every quarter.
 *
 * @tc DepthStencil_X_ZRGB8
 *   The CPU fills a 256x64 NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8 surface with the pixel word 0x5A203040
 * and its own Z24S8 zeta surface with 0xFFFFFF00 (depth maximum, stencil 0). Stencil test ALWAYS with ZPASS INCR and
 * write mask 0xFF is enabled. A red quad with alpha 0x80 is drawn at depth 0 over each 64x64 quarter. From left to
 * right: depth test LESS with depth writes and logic ops disabled; depth test LESS with depth writes and logic op XOR;
 * depth test disabled and logic ops disabled; depth test disabled and logic op XOR. After the GPU is idle, the CPU
 * reads the color and zeta words at the center of each quarter and prints them in hex. The left image shows the
 * surface's color channels with alpha forced to 1.0, the right image is a greyscale map of the stored alpha byte.
 *   On hardware, the color words are 0x00FF0000, 0x00DF3040, 0x00FF0000 and 0x00DF3040: the RGB bytes follow the
 *   logic op and the top byte is 0x00 in every quarter. The zeta words are 0xDC87FC01 where the depth test is enabled
 *   and 0xFFFFFF01 where it is not. The stencil is incremented exactly once in every quarter.
 *
 * @tc DstAlphaAsDst_ARGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 surface. Each cell is first filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white quad is
 *   then blended over each cell with blend equation ADD, sfactor ZERO and dfactor DST_ALPHA, so each cell's color is
 *   the background RGB multiplied by the destination alpha that the blend unit reads. The surface is drawn to the
 *   backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by opaque dark
 *   grey.
 *   On hardware, the cells are 0x000000, 0x404000, 0x808000 and 0xFFFF00.
 *
 * @tc DstAlphaAsDst_R5G6B5
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_R5G6B5 surface. Each cell is first filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white quad is
 *   then blended over each cell with blend equation ADD, sfactor ZERO and dfactor DST_ALPHA, so each cell's color is
 *   the background RGB multiplied by the destination alpha that the blend unit reads. The surface is drawn to the
 *   backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by opaque dark
 *   grey.
 *   On hardware, every cell is the full background color 0xFFFF00 regardless of Ad: the blend unit reads a destination
 *   alpha of 1.0.
 *
 * @tc DstAlphaAsDst_XA_O1A7RGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_O1A7R8G8B8 surface. Each cell is
 *   first filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque
 *   white quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor DST_ALPHA, so each
 *   cell's color is the background RGB multiplied by the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, the cells are 0x000000, 0x404000, 0x818100 and 0xFFFF00. For Ad 0x80 the factor is 0x81, one more than
 *   with A8R8G8B8.
 *
 * @tc DstAlphaAsDst_XA_Z1A7RGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_Z1A7R8G8B8 surface. Each cell is
 *   first filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque
 *   white quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor DST_ALPHA, so each
 *   cell's color is the background RGB multiplied by the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, the cells are 0x000000, 0x404000, 0x818100 and 0xFFFF00. For Ad 0x80 the factor is 0x81, one more than
 *   with A8R8G8B8.
 *
 * @tc DstAlphaAsDst_X_O1RGB5
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_O1R5G5B5 surface. Each cell is first
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor DST_ALPHA, so each cell's
 *   color is the background RGB multiplied by the destination alpha that the blend unit reads. The surface is drawn
 *   to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by opaque
 *   dark grey.
 *   On hardware, every cell is the full background color 0xFFFF00 regardless of Ad: the blend unit reads a destination
 *   alpha of 1.0.
 *
 * @tc DstAlphaAsDst_X_ORGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8 surface. Each cell is first
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor DST_ALPHA, so each cell's
 *   color is the background RGB multiplied by the destination alpha that the blend unit reads. The surface is drawn
 *   to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by opaque
 *   dark grey.
 *   On hardware, every cell is the full background color 0xFFFF00 regardless of Ad: the blend unit reads a destination
 *   alpha of 1.0.
 *
 * @tc DstAlphaAsDst_X_Z1RGB5
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_Z1R5G5B5 surface. Each cell is first
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor DST_ALPHA, so each cell's
 *   color is the background RGB multiplied by the destination alpha that the blend unit reads. The surface is drawn
 *   to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by opaque
 *   dark grey.
 *   On hardware, every cell is the full background color 0xFFFF00 regardless of Ad: the blend unit reads a destination
 *   alpha of 1.0.
 *
 * @tc DstAlphaAsDst_X_ZRGB8
 *   Renders four 128x128 cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8 surface. Each cell is first
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed above it. An opaque white
 *   quad is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor DST_ALPHA, so each cell's
 *   color is the background RGB multiplied by the destination alpha that the blend unit reads. The surface is drawn
 *   to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by opaque
 *   dark grey.
 *   On hardware, every cell is the full background color 0xFFFF00 regardless of Ad: the blend unit reads a destination
 *   alpha of 1.0.
 *
 * @tc FormatSwitch
 *   Renders the same draw into three 128x128 surfaces: A8R8G8B8, then X8R8G8B8_Z8R8G8B8, then A8R8G8B8 again, with no
 *   compositing between them. Each surface is filled with blending disabled with alpha 0x80 and RGB 0x2040C0, then an
 *   inset quad with alpha 0x80 and RGB 0xFFFF00 is blended with blend equation ADD, SRC_ALPHA, DST_ALPHA. The three
 *   surfaces are drawn left to right in that order with alpha forced to 1.0.
 *   On hardware, the inset of both A8R8G8B8 surfaces is 0x90A060 and the inset of the X8R8G8B8_Z8R8G8B8 surface is
 *   0xA0C0C0, the inset color at half weight plus the full background color.
 *
 * @tc LogicOp_ARGB8
 *   The CPU fills a 256x128 NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 surface with the pixel word
 *   0x5A203040. Blending is disabled. Each 64x64 cell is drawn red with alpha 0x80 and the logic op enabled, with
 *   the ops COPY, XOR, NOOP and SET from left to right. The top row is drawn with all four channels in the color write
 *   mask, the bottom row with only R, G and B. After the GPU is idle, the CPU reads the stored word at the center of
 *   each cell and prints it in hex at the bottom of the screen, alpha writes enabled on the left and disabled on the
 *   right. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples the
 *   surface as a linear A8R8G8B8 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, the words are COPY 0x80FF0000, XOR 0xDADF3040, NOOP 0x5A203040 and SET 0xFFFFFFFF with alpha
 *   writes enabled, and COPY 0x5AFF0000, XOR 0x5ADF3040, NOOP 0x5A203040 and SET 0x5AFFFFFF with alpha writes
 *   disabled. The logic op applies to the alpha byte like the color bytes, and the alpha write mask keeps the
 *   CPU-written 0x5A. The alpha map's grey levels are the printed top bytes.
 *
 * @tc LogicOp_XA_O1A7RGB8
 *   The CPU fills a 256x128 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_O1A7R8G8B8 surface with the pixel word
 *   0x5A203040 (X bit clear, A7 0x5A). Blending is disabled. Each 64x64 cell is drawn red with alpha 0x80 and the logic
 * op enabled, with the ops COPY, XOR, NOOP and SET from left to right. The top row is drawn with all four channels in
 * the color write mask, the bottom row with only R, G and B. After the GPU is idle, the CPU reads the stored word at
 * the center of each cell and prints it in hex at the bottom of the screen, alpha writes enabled on the left and
 * disabled on the right. The left image shows the surface's color channels with alpha forced to 1.0. The right image
 * samples the surface as a linear A8R8G8B8 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, the words are COPY 0xC0FF0000, XOR 0x9ADF3040, NOOP 0xDA203040 and SET 0xFFFFFFFF with alpha
 *   writes enabled, and COPY 0xDAFF0000, XOR 0xDADF3040, NOOP 0xDA203040 and SET 0xDAFFFFFF with alpha writes
 *   disabled. The top bit is 1 in every cell, including NOOP and the cells drawn with alpha writes disabled. Where
 *   alpha is written, the low 7 bits are the logic op applied to the source alpha shifted right by one (0x40) and
 *   the stored 7 bits (0x5A). The alpha map's grey levels are the printed top bytes.
 *
 * @tc LogicOp_XA_Z1A7RGB8
 *   The CPU fills a 256x128 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_Z1A7R8G8B8 surface with the pixel word
 *   0xDA203040 (X bit set, A7 0x5A). Blending is disabled. Each 64x64 cell is drawn red with alpha 0x80 and the logic
 * op enabled, with the ops COPY, XOR, NOOP and SET from left to right. The top row is drawn with all four channels in
 * the color write mask, the bottom row with only R, G and B. After the GPU is idle, the CPU reads the stored word at
 * the center of each cell and prints it in hex at the bottom of the screen, alpha writes enabled on the left and
 * disabled on the right. The left image shows the surface's color channels with alpha forced to 1.0. The right image
 * samples the surface as a linear A8R8G8B8 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, the words are COPY 0x40FF0000, XOR 0x1ADF3040, NOOP 0x5A203040 and SET 0x7FFFFFFF with alpha
 *   writes enabled, and COPY 0x5AFF0000, XOR 0x5ADF3040, NOOP 0x5A203040 and SET 0x5AFFFFFF with alpha writes
 *   disabled. The top bit is 0 in every cell, including NOOP and the cells drawn with alpha writes disabled. Where
 *   alpha is written, the low 7 bits are the logic op applied to the source alpha shifted right by one (0x40) and
 *   the stored 7 bits (0x5A). The alpha map's grey levels are the printed top bytes.
 *
 * @tc LogicOp_X_O1RGB5
 *   The CPU fills a 256x128 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_O1R5G5B5 surface with the pixel word
 *   0x10C8 (X bit clear). Blending is disabled. Each 64x64 cell is drawn red with alpha 0x80 and the logic op enabled,
 * with the ops COPY, XOR, NOOP and SET from left to right. The top row is drawn with all four channels in the color
 * write mask, the bottom row with only R, G and B. After the GPU is idle, the CPU reads the stored word at the center
 * of each cell and prints it in hex at the bottom of the screen, alpha writes enabled on the left and disabled on the
 *   right. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples the
 *   surface as a linear A1R5G5B5 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, both rows store COPY 0xFC00, XOR 0xECC8, NOOP 0x90C8 and SET 0xFFFF. The X bit is 1 in every
 *   cell, including NOOP and the cells drawn with alpha writes disabled, while the RGB bits follow the logic op. The
 *   alpha map is white.
 *
 * @tc LogicOp_X_ORGB8
 *   The CPU fills a 256x128 NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8 surface with the pixel word
 *   0x5A203040. Blending is disabled. Each 64x64 cell is drawn red with alpha 0x80 and the logic op enabled, with
 *   the ops COPY, XOR, NOOP and SET from left to right. The top row is drawn with all four channels in the color write
 *   mask, the bottom row with only R, G and B. After the GPU is idle, the CPU reads the stored word at the center of
 *   each cell and prints it in hex at the bottom of the screen, alpha writes enabled on the left and disabled on the
 *   right. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples the
 *   surface as a linear A8R8G8B8 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, both rows store COPY 0xFFFF0000, XOR 0xFFDF3040, NOOP 0xFF203040 and SET 0xFFFFFFFF. The top
 *   byte is 0xFF in every cell, including NOOP and the cells drawn with alpha writes disabled, while the RGB bytes
 *   follow the logic op. The alpha map is white.
 *
 * @tc LogicOp_X_Z1RGB5
 *   The CPU fills a 256x128 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_Z1R5G5B5 surface with the pixel word
 *   0x90C8 (X bit set). Blending is disabled. Each 64x64 cell is drawn red with alpha 0x80 and the logic op enabled,
 * with the ops COPY, XOR, NOOP and SET from left to right. The top row is drawn with all four channels in the color
 * write mask, the bottom row with only R, G and B. After the GPU is idle, the CPU reads the stored word at the center
 * of each cell and prints it in hex at the bottom of the screen, alpha writes enabled on the left and disabled on the
 *   right. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples the
 *   surface as a linear A1R5G5B5 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, both rows store COPY 0x7C00, XOR 0x6CC8, NOOP 0x10C8 and SET 0x7FFF. The X bit is 0 in every
 *   cell, including NOOP and the cells drawn with alpha writes disabled, while the RGB bits follow the logic op. The
 *   alpha map is black.
 *
 * @tc LogicOp_X_ZRGB8
 *   The CPU fills a 256x128 NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8 surface with the pixel word
 *   0x5A203040. Blending is disabled. Each 64x64 cell is drawn red with alpha 0x80 and the logic op enabled, with
 *   the ops COPY, XOR, NOOP and SET from left to right. The top row is drawn with all four channels in the color write
 *   mask, the bottom row with only R, G and B. After the GPU is idle, the CPU reads the stored word at the center of
 *   each cell and prints it in hex at the bottom of the screen, alpha writes enabled on the left and disabled on the
 *   right. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples the
 *   surface as a linear A8R8G8B8 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, both rows store COPY 0x00FF0000, XOR 0x00DF3040, NOOP 0x00203040 and SET 0x00FFFFFF. The top
 *   byte is 0x00 in every cell, including NOOP and the cells drawn with alpha writes disabled, while the RGB bytes
 *   follow the logic op. The alpha map is black.
 *
 * @tc PartialClear_ARGB8
 *   The CPU fills a 256x64 NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 surface with the pixel word 0x5A203040. The color
 *   clear value is set to 0x80FF8040 and each 64x64 quarter is cleared with NV097_CLEAR_SURFACE using, from left to
 * right, the channel masks R|G|B, R, A and R|G|B|A. After the GPU is idle, the CPU reads the stored word at the center
 * of each quarter and prints it in hex. The left image shows the surface's color channels with alpha forced to 1.0, the
 *   right image is a greyscale map of the stored alpha byte.
 *   On hardware, the words are RGB 0x5AFF8040, R 0x5AFF3040, A 0x80203040 and RGBA 0x80FF8040. Each mask changes
 * exactly the channels it names.
 *
 * @tc PartialClear_XA_O1A7RGB8
 *   The CPU fills a 256x64 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_O1A7R8G8B8 surface with the pixel word
 * 0x5A203040. The color clear value is set to 0x40FF8040 and each 64x64 quarter is cleared with NV097_CLEAR_SURFACE
 * using, from left to right, the channel masks R|G|B, R, A and R|G|B|A. After the GPU is idle, the CPU reads the stored
 * word at the center of each quarter and prints it in hex. The left image shows the surface's color channels with alpha
 * forced to 1.0, the right image is a greyscale map of the stored alpha byte. On hardware, the words are RGB
 * 0x5AFF8040, R 0x5AFF3040, A 0xC0203040 and RGBA 0xC0FF8040. The X bit is set only by the masks that include A, which
 * also store the A7 bits of the clear value. Without A the top byte keeps the CPU-written 0x5A.
 *
 * @tc PartialClear_XA_Z1A7RGB8
 *   The CPU fills a 256x64 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_Z1A7R8G8B8 surface with the pixel word
 * 0xDA203040. The color clear value is set to 0xC0FF8040 and each 64x64 quarter is cleared with NV097_CLEAR_SURFACE
 * using, from left to right, the channel masks R|G|B, R, A and R|G|B|A. After the GPU is idle, the CPU reads the stored
 * word at the center of each quarter and prints it in hex. The left image shows the surface's color channels with alpha
 * forced to 1.0, the right image is a greyscale map of the stored alpha byte. On hardware, the words are RGB
 * 0xDAFF8040, R 0xDAFF3040, A 0x40203040 and RGBA 0x40FF8040. The X bit is cleared only by the masks that include A,
 * which also store the A7 bits of the clear value. Without A the top byte keeps the CPU-written 0xDA.
 *
 * @tc PartialClear_X_ORGB8
 *   The CPU fills a 256x64 NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8 surface with the pixel word 0x5A203040.
 * The color clear value is set to 0x40FF8040 and each 64x64 quarter is cleared with NV097_CLEAR_SURFACE using, from
 * left to right, the channel masks R|G|B, R, A and R|G|B|A. After the GPU is idle, the CPU reads the stored word at the
 * center of each quarter and prints it in hex. The left image shows the surface's color channels with alpha forced
 * to 1.0, the right image is a greyscale map of the stored alpha byte. On hardware, the words are RGB 0x5AFF8040, R
 * 0x5AFF3040, A 0xFF203040 and RGBA 0xFFFF8040. The masks that include A set the top byte to 0xFF regardless of the
 * clear value. Without A the top byte keeps the CPU-written 0x5A.
 *
 * @tc PartialClear_X_ZRGB8
 *   The CPU fills a 256x64 NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8 surface with the pixel word 0x5A203040.
 * The color clear value is set to 0x80FF8040 and each 64x64 quarter is cleared with NV097_CLEAR_SURFACE using, from
 * left to right, the channel masks R|G|B, R, A and R|G|B|A. After the GPU is idle, the CPU reads the stored word at the
 * center of each quarter and prints it in hex. The left image shows the surface's color channels with alpha forced
 * to 1.0, the right image is a greyscale map of the stored alpha byte. On hardware, the words are RGB 0x5AFF8040, R
 * 0x5AFF3040, A 0x00203040 and RGBA 0x00FF8040. The masks that include A set the top byte to 0x00 regardless of the
 * clear value. Without A the top byte keeps the CPU-written 0x5A.
 *
 * @tc Reinterpret
 *   For each of X8R8G8B8_Z8R8G8B8 (left) and X8R8G8B8_O8R8G8B8 (right), a 128x128 surface with that format is filled
 *   with blending disabled with alpha 0x80 and RGB 0x2040C0. The same memory, untouched by the CPU, is then bound as
 *   an A8R8G8B8 surface and an inset opaque white quad is blended with blend equation ADD, DST_ALPHA, ZERO. Each
 *   surface is drawn with alpha forced to 1.0.
 *   On hardware, the X8R8G8B8_Z8R8G8B8 inset is black and the X8R8G8B8_O8R8G8B8 inset is white. The border keeps the
 *   background color 0x2040C0.
 *
 * @tc SatAsDst_ARGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 surface. Each row is filled with
 *   blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor ZERO
 *   and dfactor SRC_ALPHA_SATURATE, so each cell's color is the background color (RGB 0xFFFF00) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, the Ad 0x00 row is 0x000000, 0x404000, 0x808000 and 0xFFFF00; the Ad 0x80 row is 0x000000, 0x404000,
 *   0x7F7F00 and 0x7F7F00; the Ad 0xFF row is black.
 *
 * @tc SatAsDst_R5G6B5
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_R5G6B5 surface. Each row is filled with blending
 *   disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the source alpha
 *   (As) printed above each column is then blended over each cell with blend equation ADD, sfactor ZERO and dfactor
 *   SRC_ALPHA_SATURATE, so each cell's color is the background color (RGB 0xFFFF00) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc SatAsDst_XA_O1A7RGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_O1A7R8G8B8 surface. Each row is
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad
 *   with the source alpha (As) printed above each column is then blended over each cell with blend equation ADD,
 *   sfactor ZERO and dfactor SRC_ALPHA_SATURATE, so each cell's color is the background color (RGB 0xFFFF00)
 *   multiplied by the SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads.
 *   The surface is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are
 *   separated by opaque dark grey.
 *   On hardware, the Ad 0x00 row is 0x000000, 0x404000, 0x808000 and 0xFFFF00; the Ad 0x80 row is 0x000000, 0x404000,
 *   0x7E7E00 and 0x7E7E00; the Ad 0xFF row is black.
 *
 * @tc SatAsDst_XA_Z1A7RGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_Z1A7R8G8B8 surface. Each row is
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad
 *   with the source alpha (As) printed above each column is then blended over each cell with blend equation ADD,
 *   sfactor ZERO and dfactor SRC_ALPHA_SATURATE, so each cell's color is the background color (RGB 0xFFFF00)
 *   multiplied by the SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads.
 *   The surface is drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are
 *   separated by opaque dark grey.
 *   On hardware, the Ad 0x00 row is 0x000000, 0x404000, 0x808000 and 0xFFFF00; the Ad 0x80 row is 0x000000, 0x404000,
 *   0x7E7E00 and 0x7E7E00; the Ad 0xFF row is black.
 *
 * @tc SatAsDst_X_O1RGB5
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_O1R5G5B5 surface. Each row is filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor ZERO
 *   and dfactor SRC_ALPHA_SATURATE, so each cell's color is the background color (RGB 0xFFFF00) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc SatAsDst_X_ORGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8 surface. Each row is filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor ZERO
 *   and dfactor SRC_ALPHA_SATURATE, so each cell's color is the background color (RGB 0xFFFF00) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc SatAsDst_X_Z1RGB5
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_Z1R5G5B5 surface. Each row is filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor ZERO
 *   and dfactor SRC_ALPHA_SATURATE, so each cell's color is the background color (RGB 0xFFFF00) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc SatAsDst_X_ZRGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8 surface. Each row is filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor ZERO
 *   and dfactor SRC_ALPHA_SATURATE, so each cell's color is the background color (RGB 0xFFFF00) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc SatAsSrc_ARGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 surface. Each row is filled with
 *   blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor
 *   SRC_ALPHA_SATURATE and dfactor ZERO, so each cell's color is the source color (white) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, the Ad 0x00 row is 0x000000, 0x404040, 0x808080 and 0xFFFFFF; the Ad 0x80 row is 0x000000, 0x404040,
 *   0x7F7F7F and 0x7F7F7F; the Ad 0xFF row is black.
 *
 * @tc SatAsSrc_R5G6B5
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_R5G6B5 surface. Each row is filled with blending
 *   disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the source alpha
 *   (As) printed above each column is then blended over each cell with blend equation ADD, sfactor SRC_ALPHA_SATURATE
 *   and dfactor ZERO, so each cell's color is the source color (white) multiplied by the SRC_ALPHA_SATURATE factor
 *   computed from As and the destination alpha that the blend unit reads. The surface is drawn to the backbuffer with
 *   alpha forced to 1.0, so only the color channels are shown. Cells are separated by opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc SatAsSrc_XA_O1A7RGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_O1A7R8G8B8 surface. Each row is
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad
 *   with the source alpha (As) printed above each column is then blended over each cell with blend equation ADD,
 *   sfactor SRC_ALPHA_SATURATE and dfactor ZERO, so each cell's color is the source color (white) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, the Ad 0x00 row is 0x000000, 0x404040, 0x808080 and 0xFFFFFF; the Ad 0x80 row is 0x000000, 0x404040,
 *   0x7E7E7E and 0x7E7E7E; the Ad 0xFF row is black.
 *
 * @tc SatAsSrc_XA_Z1A7RGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_Z1A7R8G8B8 surface. Each row is
 *   filled with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad
 *   with the source alpha (As) printed above each column is then blended over each cell with blend equation ADD,
 *   sfactor SRC_ALPHA_SATURATE and dfactor ZERO, so each cell's color is the source color (white) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, the Ad 0x00 row is 0x000000, 0x404040, 0x808080 and 0xFFFFFF; the Ad 0x80 row is 0x000000, 0x404040,
 *   0x7E7E7E and 0x7E7E7E; the Ad 0xFF row is black.
 *
 * @tc SatAsSrc_X_O1RGB5
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_O1R5G5B5 surface. Each row is filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor
 *   SRC_ALPHA_SATURATE and dfactor ZERO, so each cell's color is the source color (white) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc SatAsSrc_X_ORGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8 surface. Each row is filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor
 *   SRC_ALPHA_SATURATE and dfactor ZERO, so each cell's color is the source color (white) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc SatAsSrc_X_Z1RGB5
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_Z1R5G5B5 surface. Each row is filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor
 *   SRC_ALPHA_SATURATE and dfactor ZERO, so each cell's color is the source color (white) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc SatAsSrc_X_ZRGB8
 *   Renders a grid of cells into a NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8 surface. Each row is filled
 *   with blending disabled with RGB 0xFFFF00 and the background alpha (Ad) printed to its left. A white quad with the
 *   source alpha (As) printed above each column is then blended over each cell with blend equation ADD, sfactor
 *   SRC_ALPHA_SATURATE and dfactor ZERO, so each cell's color is the source color (white) multiplied by the
 *   SRC_ALPHA_SATURATE factor computed from As and the destination alpha that the blend unit reads. The surface is
 *   drawn to the backbuffer with alpha forced to 1.0, so only the color channels are shown. Cells are separated by
 *   opaque dark grey.
 *   On hardware, every cell is black for every As and Ad.
 *
 * @tc Stored_ARGB8
 *   The CPU fills a 160x160 NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8 surface with the pixel word 0x5A203040. Four
 *   80x80 regions are then processed: top left is drawn red with alpha 0x80 and blending disabled; top right is drawn
 *   green with alpha 0x80 and blend equation ADD, SRC_ALPHA, ONE_MINUS_SRC_ALPHA; bottom left is drawn blue with
 *   alpha 0x80, blending disabled and the alpha write mask disabled; bottom right is not drawn. After the GPU is
 *   idle, the CPU reads the stored word at the center of each region and prints it in hex at the bottom of the
 *   screen. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples the
 *   surface as a linear A8R8G8B8 texture and writes the texture's alpha to the color channels, so it is a greyscale
 *   map of the stored alpha bits.
 *   On hardware, the words are TL 0x80FF0000, TR 0x6D109820, BL 0x5A0000FF and BR 0x5A203040. With alpha writes
 *   disabled the alpha byte keeps the CPU-written 0x5A. The alpha map's grey levels are the printed top bytes.
 *
 * @tc Stored_XA_O1A7RGB8
 *   The CPU fills a 160x160 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_O1A7R8G8B8 surface with the pixel word
 *   0x5A203040 (X bit clear, A7 0x5A). Four 80x80 regions are then processed: top left is drawn red with alpha 0x80
 *   and blending disabled; top right is drawn green with alpha 0x80 and blend equation ADD, SRC_ALPHA,
 *   ONE_MINUS_SRC_ALPHA; bottom left is drawn blue with alpha 0x80, blending disabled and the alpha write mask
 *   disabled; bottom right is not drawn. After the GPU is idle, the CPU reads the stored word at the center of each
 *   region and prints it in hex at the bottom of the screen. The left image shows the surface's color channels with
 *   alpha forced to 1.0. The right image samples the surface as a linear A8R8G8B8 texture and writes the texture's
 *   alpha to the color channels, so it is a greyscale map of the stored alpha bits.
 *   On hardware, the words are TL 0xC0FF0000, TR 0xCD109820, BL 0xDA0000FF and BR 0x5A203040. In every drawn region the
 *   top bit is 1. Where alpha is written, the low 7 bits hold the 8-bit alpha shifted right by one (0x80 is stored as
 *   0x40). With alpha writes disabled the low 7 bits keep the CPU-written 0x5A while the top bit is still set. The
 *   undrawn region keeps the CPU-written word. The alpha map's grey levels are the printed top bytes.
 *
 * @tc Stored_XA_Z1A7RGB8
 *   The CPU fills a 160x160 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1A7R8G8B8_Z1A7R8G8B8 surface with the pixel word
 *   0xDA203040 (X bit set, A7 0x5A). Four 80x80 regions are then processed: top left is drawn red with alpha 0x80 and
 *   blending disabled; top right is drawn green with alpha 0x80 and blend equation ADD, SRC_ALPHA,
 *   ONE_MINUS_SRC_ALPHA; bottom left is drawn blue with alpha 0x80, blending disabled and the alpha write mask
 *   disabled; bottom right is not drawn. After the GPU is idle, the CPU reads the stored word at the center of each
 *   region and prints it in hex at the bottom of the screen. The left image shows the surface's color channels with
 *   alpha forced to 1.0. The right image samples the surface as a linear A8R8G8B8 texture and writes the texture's
 *   alpha to the color channels, so it is a greyscale map of the stored alpha bits.
 *   On hardware, the words are TL 0x40FF0000, TR 0x4D109820, BL 0x5A0000FF and BR 0xDA203040. In every drawn region the
 *   top bit is 0. Where alpha is written, the low 7 bits hold the 8-bit alpha shifted right by one (0x80 is stored as
 *   0x40). With alpha writes disabled the low 7 bits keep the CPU-written 0x5A while the top bit is still cleared. The
 *   undrawn region keeps the CPU-written word. The alpha map's grey levels are the printed top bytes.
 *
 * @tc Stored_X_O1RGB5
 *   The CPU fills a 160x160 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_O1R5G5B5 surface with the pixel word 0x10C8 (X
 *   bit clear). Four 80x80 regions are then processed: top left is drawn red with alpha 0x80 and blending disabled;
 *   top right is drawn green with alpha 0x80 and blend equation ADD, SRC_ALPHA, ONE_MINUS_SRC_ALPHA; bottom left is
 *   drawn blue with alpha 0x80, blending disabled and the alpha write mask disabled; bottom right is not drawn. After
 *   the GPU is idle, the CPU reads the stored word at the center of each region and prints it in hex at the bottom of
 *   the screen. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples
 *   the surface as a linear A1R5G5B5 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, the words are TL 0xFC00, TR 0x8A44, BL 0x801F and BR 0x10C8. The X bit is 1 in every drawn region,
 *   including the one drawn with alpha writes disabled, and the undrawn region keeps the CPU-written word. The alpha
 *   map is white except for the undrawn region, which is black.
 *
 * @tc Stored_X_ORGB8
 *   The CPU fills a 160x160 NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_O8R8G8B8 surface with the pixel word
 *   0x5A203040. Four 80x80 regions are then processed: top left is drawn red with alpha 0x80 and blending disabled;
 *   top right is drawn green with alpha 0x80 and blend equation ADD, SRC_ALPHA, ONE_MINUS_SRC_ALPHA; bottom left is
 *   drawn blue with alpha 0x80, blending disabled and the alpha write mask disabled; bottom right is not drawn. After
 *   the GPU is idle, the CPU reads the stored word at the center of each region and prints it in hex at the bottom of
 *   the screen. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples
 *   the surface as a linear A8R8G8B8 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, the words are TL 0xFFFF0000, TR 0xFF109820, BL 0xFF0000FF and BR 0x5A203040. The top byte is 0xFF in
 *   every drawn region, including the one drawn with alpha writes disabled, and the undrawn region keeps the
 *   CPU-written word. The alpha map is white except for the undrawn region, which is grey 0x5A.
 *
 * @tc Stored_X_Z1RGB5
 *   The CPU fills a 160x160 NV097_SET_SURFACE_FORMAT_COLOR_LE_X1R5G5B5_Z1R5G5B5 surface with the pixel word 0x90C8 (X
 *   bit set). Four 80x80 regions are then processed: top left is drawn red with alpha 0x80 and blending disabled; top
 *   right is drawn green with alpha 0x80 and blend equation ADD, SRC_ALPHA, ONE_MINUS_SRC_ALPHA; bottom left is drawn
 *   blue with alpha 0x80, blending disabled and the alpha write mask disabled; bottom right is not drawn. After the
 *   GPU is idle, the CPU reads the stored word at the center of each region and prints it in hex at the bottom of the
 *   screen. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples the
 *   surface as a linear A1R5G5B5 texture and writes the texture's alpha to the color channels, so it is a greyscale
 *   map of the stored alpha bits.
 *   On hardware, the words are TL 0x7C00, TR 0x0A44, BL 0x001F and BR 0x90C8. The X bit is 0 in every drawn region,
 *   including the one drawn with alpha writes disabled, and the undrawn region keeps the CPU-written word. The alpha
 *   map is black except for the undrawn region, which is white.
 *
 * @tc Stored_X_ZRGB8
 *   The CPU fills a 160x160 NV097_SET_SURFACE_FORMAT_COLOR_LE_X8R8G8B8_Z8R8G8B8 surface with the pixel word
 *   0x5A203040. Four 80x80 regions are then processed: top left is drawn red with alpha 0x80 and blending disabled;
 *   top right is drawn green with alpha 0x80 and blend equation ADD, SRC_ALPHA, ONE_MINUS_SRC_ALPHA; bottom left is
 *   drawn blue with alpha 0x80, blending disabled and the alpha write mask disabled; bottom right is not drawn. After
 *   the GPU is idle, the CPU reads the stored word at the center of each region and prints it in hex at the bottom of
 *   the screen. The left image shows the surface's color channels with alpha forced to 1.0. The right image samples
 *   the surface as a linear A8R8G8B8 texture and writes the texture's alpha to the color channels, so it is a
 *   greyscale map of the stored alpha bits.
 *   On hardware, the words are TL 0x00FF0000, TR 0x00109820, BL 0x000000FF and BR 0x5A203040. The top byte is 0x00 in
 *   every drawn region, including the one drawn with alpha writes disabled, and the undrawn region keeps the
 *   CPU-written word. The alpha map is black except for the undrawn region, which is grey 0x5A.
 *
 */
SurfaceAlphaTests::SurfaceAlphaTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Surface alpha", config) {
  for (const auto &test : kSurfaceFormats) {
    std::string name = std::string("DstAlphaAsDst_") + test.name;
    tests_[name] = [this, name, &test] {
      TestDstAlphaAsDestination(name, test.format, NV097_SET_BLEND_FUNC_DFACTOR_V_DST_ALPHA);
    };

    name = std::string("1-DstAlphaAsDst_") + test.name;
    tests_[name] = [this, name, &test] {
      TestDstAlphaAsDestination(name, test.format, NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_DST_ALPHA);
    };

    name = std::string("SatAsSrc_") + test.name;
    tests_[name] = [this, name, &test] {
      TestSaturate(name, test.format, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA_SATURATE,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_ZERO);
    };

    name = std::string("SatAsDst_") + test.name;
    tests_[name] = [this, name, &test] {
      TestSaturate(name, test.format, NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_SRC_ALPHA_SATURATE);
    };
  }

  for (const auto &test : kStoredTests) {
    std::string name = std::string("Stored_") + test.name;
    tests_[name] = [this, name, &test] { TestStored(name, test.format, test.fill_word); };
  }

  for (const auto &test : kStoredTests) {
    std::string name = std::string("LogicOp_") + test.name;
    tests_[name] = [this, name, &test] { TestLogicOp(name, test.format, test.fill_word); };
  }

  for (const auto &test : kPartialClearTests) {
    std::string name = std::string("PartialClear_") + test.name;
    tests_[name] = [this, name, &test] { TestPartialClear(name, test.format, test.fill_word, test.clear_value); };
  }

  for (const auto &test : kDepthStencilTests) {
    std::string name = std::string("DepthStencil_") + test.name;
    tests_[name] = [this, name, &test] { TestDepthStencil(name, test.format, test.fill_word); };
  }

  for (const auto &test : kAlphaRampFormats) {
    std::string name = std::string("AlphaRamp_") + test.name;
    tests_[name] = [this, name, &test] { TestAlphaRamp(name, test.format); };
  }

  for (const auto &test : kBackbufferFormats) {
    std::string name = std::string("Backbuffer_") + test.name;
    tests_[name] = [this, name, &test] { TestBackbuffer(name, test.format); };
  }

  tests_[kFormatSwitchTestName] = [this] { TestFormatSwitch(kFormatSwitchTestName); };
  tests_[kReinterpretTestName] = [this] { TestReinterpret(kReinterpretTestName); };
}

void SurfaceAlphaTests::Initialize() {
  TestSuite::Initialize();

  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ALPHA_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();
}

void SurfaceAlphaTests::ResetState() {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LOGIC_OP, NV097_SET_LOGIC_OP_V_COPY);
  Pushbuffer::End();
  host_.SetBlend(false);
  host_.SetColorMask();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  for (uint32_t stage = 0; stage < 4; ++stage) {
    host_.SetTextureStageEnabled(stage, false);
  }
  host_.SetupTextureStages();
}

void SurfaceAlphaTests::FillRect(uint32_t abgr, float left, float top, float right, float bottom) const {
  host_.SetDiffuse(abgr);
  host_.DrawScreenQuad(left, top, right, bottom, 1.f);
}

void SurfaceAlphaTests::DrawSurface(uint32_t stage, uint32_t texture_format, uint32_t width, uint32_t height,
                                    float left, float top, bool alpha_as_rgb) {
  const auto source = static_cast<TestHost::CombinerSource>(TestHost::SRC_TEX0 + stage);

  host_.SetBlend(false);
  host_.SetFinalCombiner0Just(source, alpha_as_rgb);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  TestHost::ShaderStageProgram programs[4] = {TestHost::STAGE_NONE, TestHost::STAGE_NONE, TestHost::STAGE_NONE,
                                              TestHost::STAGE_NONE};
  programs[stage] = TestHost::STAGE_2D_PROJECTIVE;
  host_.SetShaderStageProgram(programs[0], programs[1], programs[2], programs[3]);

  auto &texture_stage = host_.GetTextureStage(stage);
  texture_stage.SetEnabled();
  texture_stage.SetFormat(GetTextureFormatInfo(texture_format));
  texture_stage.SetImageDimensions(width, height);
  host_.SetupTextureStages();

  host_.DrawTexturedScreenQuad(left, top, left + static_cast<float>(width), top + static_cast<float>(height), 0.f,
                               width, height);

  texture_stage.SetEnabled(false);
  host_.SetupTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void SurfaceAlphaTests::TestDstAlphaAsDestination(const std::string &name, TestHost::SurfaceColorFormat surface_format,
                                                  uint32_t dfactor) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  static constexpr uint32_t kBackgroundAlphas[] = {0x00, 0x40, 0x80, 0xFF};
  static constexpr uint32_t kNumCells = sizeof(kBackgroundAlphas) / sizeof(kBackgroundAlphas[0]);
  static constexpr uint32_t kCellSize = 128;
  static constexpr uint32_t kCellPitch = 150;
  static constexpr uint32_t kSurfaceWidth = AlignSurfaceWidth(kCellPitch * (kNumCells - 1) + kCellSize);
  static constexpr uint32_t kSurfaceHeight = kCellSize;
  static constexpr float kLeft = 30.f;
  static constexpr float kTop = 100.f;

  host_.RenderToSurfaceStart(host_.GetTextureMemoryForStage(0), surface_format, kSurfaceWidth, kSurfaceHeight);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  host_.SetBlend(false);
  FillRect(kGapColor, 0.f, 0.f, kSurfaceWidth, kSurfaceHeight);
  for (uint32_t i = 0; i < kNumCells; ++i) {
    const auto left = static_cast<float>(i * kCellPitch);
    FillRect(PackABGR(kBackgroundAlphas[i], 0xFF, 0xFF, 0x00), left, 0.f, left + kCellSize, kCellSize);
  }

  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO, dfactor);
  for (uint32_t i = 0; i < kNumCells; ++i) {
    const auto left = static_cast<float>(i * kCellPitch);
    FillRect(0xFFFFFFFF, left, 0.f, left + kCellSize, kCellSize);
  }
  host_.SetBlend(false);
  host_.RenderToSurfaceEnd();

  DrawSurface(0, TextureFormatForSurfaceFormat(surface_format, true), kSurfaceWidth, kSurfaceHeight, kLeft, kTop);

  for (uint32_t i = 0; i < kNumCells; ++i) {
    pb_printat(2, 1 + 15 * i, "Ad 0x%02X", kBackgroundAlphas[i]);
  }
  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Bg RGB FFFF00, ADD ZERO + %s",
             dfactor == NV097_SET_BLEND_FUNC_DFACTOR_V_DST_ALPHA ? "DstA" : "1-DstA");
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceAlphaTests::TestSaturate(const std::string &name, TestHost::SurfaceColorFormat surface_format,
                                     uint32_t sfactor, uint32_t dfactor) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  static constexpr uint32_t kSourceAlphas[] = {0x00, 0x40, 0x80, 0xFF};
  static constexpr uint32_t kNumColumns = sizeof(kSourceAlphas) / sizeof(kSourceAlphas[0]);
  static constexpr uint32_t kBackgroundAlphas[] = {0x00, 0x80, 0xFF};
  static constexpr uint32_t kNumRows = sizeof(kBackgroundAlphas) / sizeof(kBackgroundAlphas[0]);
  static constexpr uint32_t kCellSize = 92;
  static constexpr uint32_t kCellPitch = 100;
  static constexpr uint32_t kSurfaceWidth = AlignSurfaceWidth(kCellPitch * (kNumColumns - 1) + kCellSize);
  static constexpr uint32_t kSurfaceHeight = kCellPitch * (kNumRows - 1) + kCellSize;
  static constexpr float kLeft = 100.f;
  static constexpr float kTop = 100.f;

  host_.RenderToSurfaceStart(host_.GetTextureMemoryForStage(0), surface_format, kSurfaceWidth, kSurfaceHeight);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  host_.SetBlend(false);
  FillRect(kGapColor, 0.f, 0.f, kSurfaceWidth, kSurfaceHeight);
  for (uint32_t row = 0; row < kNumRows; ++row) {
    const auto top = static_cast<float>(row * kCellPitch);
    for (uint32_t column = 0; column < kNumColumns; ++column) {
      const auto left = static_cast<float>(column * kCellPitch);
      FillRect(PackABGR(kBackgroundAlphas[row], 0xFF, 0xFF, 0x00), left, top, left + kCellSize, top + kCellSize);
    }
  }

  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, sfactor, dfactor);
  for (uint32_t row = 0; row < kNumRows; ++row) {
    const auto top = static_cast<float>(row * kCellPitch);
    for (uint32_t column = 0; column < kNumColumns; ++column) {
      const auto left = static_cast<float>(column * kCellPitch);
      FillRect(PackABGR(kSourceAlphas[column], 0xFF, 0xFF, 0xFF), left, top, left + kCellSize, top + kCellSize);
    }
  }
  host_.SetBlend(false);
  host_.RenderToSurfaceEnd();

  DrawSurface(0, TextureFormatForSurfaceFormat(surface_format, true), kSurfaceWidth, kSurfaceHeight, kLeft, kTop);

  for (uint32_t column = 0; column < kNumColumns; ++column) {
    pb_printat(2, 8 + 10 * column, "As 0x%02X", kSourceAlphas[column]);
  }
  for (uint32_t row = 0; row < kNumRows; ++row) {
    pb_printat(4 + 4 * row, 0, "Ad 0x%02X", kBackgroundAlphas[row]);
  }
  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Bg RGB FFFF00, src RGB FFFFFF, ADD %s",
             sfactor == NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO ? "ZERO + SAT" : "SAT + ZERO");
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceAlphaTests::TestStored(const std::string &name, TestHost::SurfaceColorFormat surface_format,
                                   uint32_t fill_word) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  static constexpr uint32_t kSurfaceSize = 160;
  static constexpr uint32_t kRegionSize = kSurfaceSize / 2;
  static constexpr float kRegion = kRegionSize;
  static constexpr float kSurface = kSurfaceSize;

  const bool is_16_bit = BytesPerPixel(surface_format) == 2;
  auto *surface = host_.GetTextureMemoryForStage(0);
  const uint32_t pitch = TestHost::GetSurfaceColorPitch(surface_format, kSurfaceSize);
  for (uint32_t y = 0; y < kSurfaceSize; ++y) {
    auto *row = surface + y * pitch;
    for (uint32_t x = 0; x < kSurfaceSize; ++x) {
      if (is_16_bit) {
        reinterpret_cast<uint16_t *>(row)[x] = static_cast<uint16_t>(fill_word);
      } else {
        reinterpret_cast<uint32_t *>(row)[x] = fill_word;
      }
    }
  }

  host_.RenderToSurfaceStart(surface, surface_format, kSurfaceSize, kSurfaceSize);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  // Top left: blending disabled.
  host_.SetBlend(false);
  FillRect(PackABGR(0x80, 0xFF, 0x00, 0x00), 0.f, 0.f, kRegion, kRegion);

  // Top right: blended with SRC_ALPHA, ONE_MINUS_SRC_ALPHA.
  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
                 NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_SRC_ALPHA);
  FillRect(PackABGR(0x80, 0x00, 0xFF, 0x00), kRegion, 0.f, kSurface, kRegion);

  // Bottom left: blending disabled, alpha writes disabled.
  host_.SetBlend(false);
  host_.SetColorMask(NV097_SET_COLOR_MASK_BLUE_WRITE_ENABLE | NV097_SET_COLOR_MASK_GREEN_WRITE_ENABLE |
                     NV097_SET_COLOR_MASK_RED_WRITE_ENABLE);
  FillRect(PackABGR(0x80, 0x00, 0x00, 0xFF), 0.f, kRegion, kRegion, kSurface);
  host_.SetColorMask();

  host_.RenderToSurfaceEnd();
  host_.WaitForGPU();
  host_.PBKitBusyWait();

  static constexpr uint32_t kCenter = kRegionSize / 2;
  const uint32_t top_left = ReadPixel(surface, surface_format, kSurfaceSize, kCenter, kCenter);
  const uint32_t top_right = ReadPixel(surface, surface_format, kSurfaceSize, kRegionSize + kCenter, kCenter);
  const uint32_t bottom_left = ReadPixel(surface, surface_format, kSurfaceSize, kCenter, kRegionSize + kCenter);
  const uint32_t bottom_right =
      ReadPixel(surface, surface_format, kSurfaceSize, kRegionSize + kCenter, kRegionSize + kCenter);

  static constexpr float kTop = 100.f;
  static constexpr float kColorLeft = 40.f;
  static constexpr float kAlphaLeft = 240.f;
  DrawSurface(0, TextureFormatForSurfaceFormat(surface_format, true), kSurfaceSize, kSurfaceSize, kColorLeft, kTop);
  const uint32_t raw_format =
      is_16_bit ? NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A1R5G5B5 : NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8;
  DrawSurface(0, raw_format, kSurfaceSize, kSurfaceSize, kAlphaLeft, kTop, true);

  const char *word_format = is_16_bit ? "0x%04X" : "0x%08X";
  auto print_word = [word_format](int row, int col, uint32_t word) { pb_printat(row, col, word_format, word); };

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "CPU fill ");
  print_word(1, 9, fill_word);
  pb_printat(2, 2, "RGB");
  pb_printat(2, 22, is_16_bit ? "A1R5G5B5 alpha" : "A8R8G8B8 alpha");

  pb_printat(11, 0, "TL red A80, blend off:");
  print_word(11, 40, top_left);
  pb_printat(12, 0, "TR green A80, SrcA + 1-SrcA:");
  print_word(12, 40, top_right);
  pb_printat(13, 0, "BL blue A80, blend off, no alpha write:");
  print_word(13, 40, bottom_left);
  pb_printat(14, 0, "BR not drawn:");
  print_word(14, 40, bottom_right);
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceAlphaTests::TestLogicOp(const std::string &name, TestHost::SurfaceColorFormat surface_format,
                                    uint32_t fill_word) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  static constexpr uint32_t kNumOps = sizeof(kLogicOps) / sizeof(kLogicOps[0]);
  static constexpr uint32_t kCellSize = 64;
  static constexpr uint32_t kSurfaceWidth = kCellSize * kNumOps;
  static constexpr uint32_t kSurfaceHeight = kCellSize * 2;
  static constexpr float kCell = kCellSize;
  static constexpr uint32_t kRGBWriteMask = NV097_SET_COLOR_MASK_RED_WRITE_ENABLE |
                                            NV097_SET_COLOR_MASK_GREEN_WRITE_ENABLE |
                                            NV097_SET_COLOR_MASK_BLUE_WRITE_ENABLE;

  const bool is_16_bit = BytesPerPixel(surface_format) == 2;
  auto *surface = host_.GetTextureMemoryForStage(0);
  const uint32_t pitch = TestHost::GetSurfaceColorPitch(surface_format, kSurfaceWidth);
  for (uint32_t y = 0; y < kSurfaceHeight; ++y) {
    auto *row = surface + y * pitch;
    for (uint32_t x = 0; x < kSurfaceWidth; ++x) {
      if (is_16_bit) {
        reinterpret_cast<uint16_t *>(row)[x] = static_cast<uint16_t>(fill_word);
      } else {
        reinterpret_cast<uint32_t *>(row)[x] = fill_word;
      }
    }
  }

  host_.RenderToSurfaceStart(surface, surface_format, kSurfaceWidth, kSurfaceHeight);
  host_.SetBlend(false);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  for (uint32_t row = 0; row < 2; ++row) {
    host_.SetColorMask(row ? kRGBWriteMask : kRGBWriteMask | NV097_SET_COLOR_MASK_ALPHA_WRITE_ENABLE);
    for (uint32_t i = 0; i < kNumOps; ++i) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, true);
      Pushbuffer::Push(NV097_SET_LOGIC_OP, kLogicOps[i].op);
      Pushbuffer::End();
      const float left = kCell * static_cast<float>(i);
      const float top = kCell * static_cast<float>(row);
      FillRect(PackABGR(0x80, 0xFF, 0x00, 0x00), left, top, left + kCell, top + kCell);
    }
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LOGIC_OP, NV097_SET_LOGIC_OP_V_COPY);
  Pushbuffer::End();
  host_.SetColorMask();

  host_.RenderToSurfaceEnd();
  host_.WaitForGPU();
  host_.PBKitBusyWait();

  static constexpr uint32_t kCenter = kCellSize / 2;
  uint32_t words[2][kNumOps];
  for (uint32_t row = 0; row < 2; ++row) {
    for (uint32_t i = 0; i < kNumOps; ++i) {
      words[row][i] =
          ReadPixel(surface, surface_format, kSurfaceWidth, kCellSize * i + kCenter, kCellSize * row + kCenter);
    }
  }

  static constexpr float kTop = 125.f;
  static constexpr float kColorLeft = 40.f;
  static constexpr float kAlphaLeft = 340.f;
  DrawSurface(0, TextureFormatForSurfaceFormat(surface_format, true), kSurfaceWidth, kSurfaceHeight, kColorLeft, kTop);
  const uint32_t raw_format =
      is_16_bit ? NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A1R5G5B5 : NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8;
  DrawSurface(0, raw_format, kSurfaceWidth, kSurfaceHeight, kAlphaLeft, kTop, true);

  const char *word_format = is_16_bit ? "0x%04X" : "0x%08X";

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "CPU fill ");
  pb_printat(1, 9, word_format, fill_word);
  pb_printat(1, 21, "src red A80. Top: RGBA, bottom: RGB");
  pb_printat(2, 2, "RGB");
  pb_printat(2, 32, is_16_bit ? "A1R5G5B5 alpha" : "A8R8G8B8 alpha");
  for (uint32_t i = 0; i < kNumOps; ++i) {
    const auto label_col = static_cast<int>(2 + (kCellSize * i) / 10);
    pb_printat(3, label_col, "%s", kLogicOps[i].name);
    pb_printat(3, label_col + 30, "%s", kLogicOps[i].name);
  }

  pb_printat(10, 6, "RGBA write");
  pb_printat(10, 34, "RGB write");
  for (uint32_t i = 0; i < kNumOps; ++i) {
    const auto text_row = static_cast<int>(11 + i);
    pb_printat(text_row, 0, "%s", kLogicOps[i].name);
    pb_printat(text_row, 6, word_format, words[0][i]);
    pb_printat(text_row, 34, word_format, words[1][i]);
  }
  pb_draw_text_screen();

  FinishDraw(name);
}

//! Fills the first height rows of a surface of the given width with fill_word.
static void FillSurface(uint8_t *surface, TestHost::SurfaceColorFormat format, uint32_t width, uint32_t height,
                        uint32_t fill_word) {
  const bool is_16_bit = BytesPerPixel(format) == 2;
  const uint32_t pitch = TestHost::GetSurfaceColorPitch(format, width);
  for (uint32_t y = 0; y < height; ++y) {
    auto *row = surface + y * pitch;
    for (uint32_t x = 0; x < width; ++x) {
      if (is_16_bit) {
        reinterpret_cast<uint16_t *>(row)[x] = static_cast<uint16_t>(fill_word);
      } else {
        reinterpret_cast<uint32_t *>(row)[x] = fill_word;
      }
    }
  }
}

void SurfaceAlphaTests::TestPartialClear(const std::string &name, TestHost::SurfaceColorFormat surface_format,
                                         uint32_t fill_word, uint32_t clear_value) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  static constexpr uint32_t kNumMasks = sizeof(kClearMasks) / sizeof(kClearMasks[0]);
  static constexpr uint32_t kCellSize = 64;
  static constexpr uint32_t kSurfaceWidth = kCellSize * kNumMasks;
  static constexpr uint32_t kSurfaceHeight = kCellSize;

  auto *surface = host_.GetTextureMemoryForStage(0);
  FillSurface(surface, surface_format, kSurfaceWidth, kSurfaceHeight, fill_word);

  host_.RenderToSurfaceStart(surface, surface_format, kSurfaceWidth, kSurfaceHeight);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_COLOR_CLEAR_VALUE, clear_value);
  Pushbuffer::Push(NV097_SET_CLEAR_RECT_VERTICAL, (kSurfaceHeight - 1) << 16);
  Pushbuffer::End();
  for (uint32_t i = 0; i < kNumMasks; ++i) {
    const uint32_t left = kCellSize * i;
    const uint32_t right = left + kCellSize;
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CLEAR_RECT_HORIZONTAL, ((right - 1) << 16) | left);
    Pushbuffer::Push(NV097_CLEAR_SURFACE, kClearMasks[i].mask);
    Pushbuffer::End();
  }

  host_.RenderToSurfaceEnd();
  host_.WaitForGPU();
  host_.PBKitBusyWait();

  static constexpr uint32_t kCenter = kCellSize / 2;
  uint32_t words[kNumMasks];
  for (uint32_t i = 0; i < kNumMasks; ++i) {
    words[i] = ReadPixel(surface, surface_format, kSurfaceWidth, kCellSize * i + kCenter, kCenter);
  }

  static constexpr float kColorLeft = 40.f;
  static constexpr float kAlphaLeft = 340.f;
  static constexpr float kTop = 125.f;
  DrawSurface(0, TextureFormatForSurfaceFormat(surface_format, true), kSurfaceWidth, kSurfaceHeight, kColorLeft, kTop);
  DrawSurface(0, NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8, kSurfaceWidth, kSurfaceHeight, kAlphaLeft, kTop,
              true);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "CPU fill 0x%08X, clear value 0x%08X", fill_word, clear_value);
  pb_printat(2, 2, "RGB");
  pb_printat(2, 32, "A8R8G8B8 alpha");
  for (uint32_t i = 0; i < kNumMasks; ++i) {
    const auto label_col = static_cast<int>(2 + (kCellSize * i) / 10);
    pb_printat(3, label_col, "%s", kClearMasks[i].name);
    pb_printat(3, label_col + 30, "%s", kClearMasks[i].name);
  }

  for (uint32_t i = 0; i < kNumMasks; ++i) {
    const auto text_row = static_cast<int>(11 + i);
    pb_printat(text_row, 0, "Clear %s:", kClearMasks[i].name);
    pb_printat(text_row, 12, "0x%08X", words[i]);
  }
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceAlphaTests::TestDepthStencil(const std::string &name, TestHost::SurfaceColorFormat surface_format,
                                         uint32_t fill_word) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  struct Cell {
    const char *label;
    bool depth_test;
    bool logic_op;
  };
  static constexpr Cell kCells[] = {
      {"Z LESS:", true, false},
      {"Z LESS, XOR:", true, true},
      {"No Z:", false, false},
      {"No Z, XOR:", false, true},
  };
  static constexpr uint32_t kNumCells = sizeof(kCells) / sizeof(kCells[0]);
  static constexpr uint32_t kCellSize = 64;
  static constexpr uint32_t kSurfaceWidth = kCellSize * kNumCells;
  static constexpr uint32_t kSurfaceHeight = kCellSize;
  static constexpr uint32_t kZetaFill = 0xFFFFFF00;

  auto *surface = host_.GetTextureMemoryForStage(0);
  auto *zeta = host_.GetTextureMemoryForStage(1);
  FillSurface(surface, surface_format, kSurfaceWidth, kSurfaceHeight, fill_word);
  FillSurface(zeta, TestHost::SCF_A8R8G8B8, kSurfaceWidth, kSurfaceHeight, kZetaFill);

  // The zeta overload of RenderToSurfaceStart leaves Z24S8 as the host's depth format, which no longer matches the
  // framebuffer's zeta buffer once RenderToSurfaceEnd rebinds it.
  const auto framebuffer_color_format = host_.GetColorBufferFormat();
  const auto framebuffer_zeta_format = host_.GetDepthBufferFormat();
  host_.RenderToSurfaceStart(surface, surface_format, zeta, TestHost::SZF_Z24S8, kSurfaceWidth, kSurfaceHeight);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetBlend(false);
  host_.SetColorMask();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC_REF, 0);
  Pushbuffer::Push(NV097_SET_STENCIL_FUNC, NV097_SET_STENCIL_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_FAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZFAIL, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZPASS, NV097_SET_STENCIL_OP_V_INCR);
  Pushbuffer::Push(NV097_SET_LOGIC_OP, NV097_SET_LOGIC_OP_V_XOR);
  Pushbuffer::End();

  host_.SetDiffuse(PackABGR(0x80, 0xFF, 0x00, 0x00));
  for (uint32_t i = 0; i < kNumCells; ++i) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, kCells[i].depth_test);
    Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, kCells[i].logic_op);
    Pushbuffer::End();
    const float left = static_cast<float>(kCellSize * i);
    host_.DrawScreenQuad(left, 0.f, left + kCellSize, kSurfaceHeight, 0.f);
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LOGIC_OP_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LOGIC_OP, NV097_SET_LOGIC_OP_V_COPY);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_OP_ZPASS, NV097_SET_STENCIL_OP_V_KEEP);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();

  host_.RenderToSurfaceEnd();
  host_.SetSurfaceFormatImmediate(framebuffer_color_format, framebuffer_zeta_format, host_.GetFramebufferWidth(),
                                  host_.GetFramebufferHeight());
  host_.WaitForGPU();
  host_.PBKitBusyWait();

  static constexpr uint32_t kCenter = kCellSize / 2;
  uint32_t color_words[kNumCells];
  uint32_t zeta_words[kNumCells];
  for (uint32_t i = 0; i < kNumCells; ++i) {
    color_words[i] = ReadPixel(surface, surface_format, kSurfaceWidth, kCellSize * i + kCenter, kCenter);
    zeta_words[i] = ReadPixel(zeta, TestHost::SCF_A8R8G8B8, kSurfaceWidth, kCellSize * i + kCenter, kCenter);
  }

  static constexpr float kColorLeft = 40.f;
  static constexpr float kAlphaLeft = 340.f;
  static constexpr float kTop = 125.f;
  DrawSurface(0, TextureFormatForSurfaceFormat(surface_format, true), kSurfaceWidth, kSurfaceHeight, kColorLeft, kTop);
  DrawSurface(0, NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8, kSurfaceWidth, kSurfaceHeight, kAlphaLeft, kTop,
              true);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "CPU fill 0x%08X, zeta 0x%08X", fill_word, kZetaFill);
  pb_printat(2, 2, "RGB");
  pb_printat(2, 32, "A8R8G8B8 alpha");
  for (uint32_t i = 0; i < kNumCells; ++i) {
    const auto label_col = static_cast<int>(2 + (kCellSize * i) / 10);
    pb_printat(3, label_col, "%u", i + 1);
    pb_printat(3, label_col + 30, "%u", i + 1);
  }

  pb_printat(10, 0, "red A80, Z write, stencil ALWAYS ZPASS INCR");
  pb_printat(11, 18, "color");
  pb_printat(11, 32, "zeta");
  for (uint32_t i = 0; i < kNumCells; ++i) {
    const auto text_row = static_cast<int>(12 + i);
    pb_printat(text_row, 0, "%u %s", i + 1, kCells[i].label);
    pb_printat(text_row, 16, "0x%08X", color_words[i]);
    pb_printat(text_row, 30, "0x%08X", zeta_words[i]);
  }
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceAlphaTests::TestAlphaRamp(const std::string &name, TestHost::SurfaceColorFormat surface_format) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  static constexpr uint32_t kBackgroundAlphas[] = {0x00, 0x01, 0x02, 0x03, 0x3F, 0x40, 0x41, 0x7E,
                                                   0x7F, 0x80, 0x81, 0xBF, 0xC0, 0xFD, 0xFE, 0xFF};
  static constexpr uint32_t kNumCells = sizeof(kBackgroundAlphas) / sizeof(kBackgroundAlphas[0]);
  static constexpr uint32_t kNumColumns = 4;
  static constexpr uint32_t kNumRows = kNumCells / kNumColumns;
  static constexpr uint32_t kCellWidth = 60;
  static constexpr uint32_t kCellHeight = 64;
  // Cells are aligned to the text grid: 15 columns and 3 rows per cell.
  static constexpr uint32_t kCellPitchX = 150;
  static constexpr uint32_t kCellPitchY = 75;
  static constexpr uint32_t kSurfaceWidth = AlignSurfaceWidth(kCellPitchX * (kNumColumns - 1) + kCellWidth);
  static constexpr uint32_t kSurfaceHeight = kCellPitchY * (kNumRows - 1) + kCellHeight;
  static constexpr float kLeft = 20.f;
  static constexpr float kTop = 75.f;

  auto cell_left = [](uint32_t index) { return static_cast<float>((index % kNumColumns) * kCellPitchX); };
  auto cell_top = [](uint32_t index) { return static_cast<float>((index / kNumColumns) * kCellPitchY); };

  auto *surface = host_.GetTextureMemoryForStage(0);
  auto read_alpha = [surface, surface_format, &cell_left, &cell_top](uint32_t index) {
    const auto x = static_cast<uint32_t>(cell_left(index)) + kCellWidth / 2;
    const auto y = static_cast<uint32_t>(cell_top(index)) + kCellHeight / 2;
    return ReadPixel(surface, surface_format, kSurfaceWidth, x, y) >> 24;
  };

  uint32_t stored_background[kNumCells];
  uint32_t stored_blended[kNumCells];

  host_.RenderToSurfaceStart(surface, surface_format, kSurfaceWidth, kSurfaceHeight);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  host_.SetBlend(false);
  FillRect(kGapColor, 0.f, 0.f, kSurfaceWidth, kSurfaceHeight);
  for (uint32_t i = 0; i < kNumCells; ++i) {
    FillRect(PackABGR(kBackgroundAlphas[i], 0x00, 0x00, 0x00), cell_left(i), cell_top(i), cell_left(i) + kCellWidth,
             cell_top(i) + kCellHeight);
  }

  host_.WaitForGPU();
  host_.PBKitBusyWait();
  for (uint32_t i = 0; i < kNumCells; ++i) {
    stored_background[i] = read_alpha(i);
  }

  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_DST_ALPHA,
                 NV097_SET_BLEND_FUNC_DFACTOR_V_ZERO);
  for (uint32_t i = 0; i < kNumCells; ++i) {
    FillRect(0xFFFFFFFF, cell_left(i), cell_top(i), cell_left(i) + kCellWidth, cell_top(i) + kCellHeight);
  }
  host_.SetBlend(false);
  host_.RenderToSurfaceEnd();

  host_.WaitForGPU();
  host_.PBKitBusyWait();
  for (uint32_t i = 0; i < kNumCells; ++i) {
    stored_blended[i] = read_alpha(i);
  }

  DrawSurface(0, TextureFormatForSurfaceFormat(surface_format, true), kSurfaceWidth, kSurfaceHeight, kLeft, kTop);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Bg RGB 000000, src FFFFFFFF, ADD DstA + ZERO");
  for (uint32_t i = 0; i < kNumCells; ++i) {
    const int row = 2 + 3 * static_cast<int>(i / kNumColumns);
    const int col = 7 + 15 * static_cast<int>(i % kNumColumns);
    pb_printat(row, col, "A 0x%02X", kBackgroundAlphas[i]);
    pb_printat(row + 1, col, "S 0x%02X", stored_background[i]);
    pb_printat(row + 2, col, "B 0x%02X", stored_blended[i]);
  }
  pb_printat(14, 0, "A: bg alpha  S: stored after bg  B: stored after blend");
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceAlphaTests::TestBackbuffer(const std::string &name, TestHost::SurfaceColorFormat surface_format) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  const auto zeta_format = host_.GetDepthBufferFormat();
  const auto framebuffer_width = host_.GetFramebufferWidth();
  const auto framebuffer_height = host_.GetFramebufferHeight();

  static constexpr uint32_t kSourceAlphas[] = {0x00, 0x40, 0x80, 0xFF};
  static constexpr uint32_t kNumSingleBars = sizeof(kSourceAlphas) / sizeof(kSourceAlphas[0]);
  static constexpr uint32_t kRepeatedPasses = 4;
  static constexpr float kBarLeft = 40.f;
  static constexpr float kBarPitch = 110.f;
  static constexpr float kBarWidth = 96.f;
  static constexpr float kBarTop = 150.f;
  static constexpr float kBarBottom = 410.f;
  static constexpr float kBandTop = 280.f;

  host_.SetSurfaceFormatImmediate(surface_format, zeta_format, framebuffer_width, framebuffer_height);
  host_.ClearColorRegion(0x80404040);

  host_.SetBlend(false);
  FillRect(PackABGR(0x80, 0x20, 0x40, 0xC0), 20.f, kBandTop, 620.f, kBarBottom);

  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
                 NV097_SET_BLEND_FUNC_DFACTOR_V_DST_ALPHA);
  float left = kBarLeft;
  for (auto alpha : kSourceAlphas) {
    FillRect(PackABGR(alpha, 0xFF, 0xFF, 0x00), left, kBarTop, left + kBarWidth, kBarBottom);
    left += kBarPitch;
  }
  for (uint32_t i = 0; i < kRepeatedPasses; ++i) {
    FillRect(PackABGR(0x00, 0xFF, 0xFF, 0x00), left, kBarTop, left + kBarWidth, kBarBottom);
  }
  host_.SetBlend(false);

  host_.SetSurfaceFormatImmediate(TestHost::SCF_A8R8G8B8, zeta_format, framebuffer_width, framebuffer_height);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Framebuffer %s, clear 0x80404040",
             surface_format == TestHost::SCF_X8R8G8B8_Z8R8G8B8 ? "X8R8G8B8_Z8R8G8B8" : "X8R8G8B8_O8R8G8B8");
  pb_printat(2, 0, "Lower band A80 RGB 2040C0, blend off");
  pb_printat(3, 0, "Bars RGB FFFF00, ADD SrcA + DstA");
  for (uint32_t i = 0; i < kNumSingleBars; ++i) {
    pb_printat(4, 2 + 11 * static_cast<int>(i), "A 0x%02X", kSourceAlphas[i]);
  }
  pb_printat(4, 2 + 11 * kNumSingleBars, "%ux A 0x00", kRepeatedPasses);
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceAlphaTests::TestFormatSwitch(const std::string &name) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  static constexpr uint32_t kSurfaceSize = 128;
  static constexpr float kSurface = kSurfaceSize;
  static constexpr float kInset = 16.f;
  static constexpr TestHost::SurfaceColorFormat kFormats[] = {
      TestHost::SCF_A8R8G8B8,
      TestHost::SCF_X8R8G8B8_Z8R8G8B8,
      TestHost::SCF_A8R8G8B8,
  };
  static constexpr const char *kFormatNames[] = {"A8R8G8B8", "X8R8G8B8_Z8R8G8B8", "A8R8G8B8"};
  static constexpr uint32_t kNumSurfaces = sizeof(kFormats) / sizeof(kFormats[0]);

  for (uint32_t i = 0; i < kNumSurfaces; ++i) {
    host_.RenderToSurfaceStart(host_.GetTextureMemoryForStage(i), kFormats[i], kSurfaceSize, kSurfaceSize);
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

    host_.SetBlend(false);
    FillRect(PackABGR(0x80, 0x20, 0x40, 0xC0), 0.f, 0.f, kSurface, kSurface);

    host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_DST_ALPHA);
    FillRect(PackABGR(0x80, 0xFF, 0xFF, 0x00), kInset, kInset, kSurface - kInset, kSurface - kInset);
    host_.SetBlend(false);

    host_.RenderToSurfaceEnd();
  }

  for (uint32_t i = 0; i < kNumSurfaces; ++i) {
    const auto left = 70.f + 200.f * static_cast<float>(i);
    DrawSurface(i, NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8, kSurfaceSize, kSurfaceSize, left, 100.f);
    pb_printat(2, 5 + 20 * static_cast<int>(i), "%s", kFormatNames[i]);
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Bg A80 RGB 2040C0, src A80 RGB FFFF00, ADD SrcA + DstA");
  pb_draw_text_screen();

  FinishDraw(name);
}

void SurfaceAlphaTests::TestReinterpret(const std::string &name) {
  ResetState();
  host_.PrepareDraw(0xFF555555);

  static constexpr uint32_t kSurfaceSize = 128;
  static constexpr float kSurface = kSurfaceSize;
  static constexpr float kInset = 16.f;
  static constexpr NamedSurfaceFormat kFormats[] = {
      {"X8R8G8B8_Z8R8G8B8", TestHost::SCF_X8R8G8B8_Z8R8G8B8},
      {"X8R8G8B8_O8R8G8B8", TestHost::SCF_X8R8G8B8_O8R8G8B8},
  };
  static constexpr uint32_t kNumFormats = sizeof(kFormats) / sizeof(kFormats[0]);

  for (uint32_t i = 0; i < kNumFormats; ++i) {
    auto *surface = host_.GetTextureMemoryForStage(i);

    host_.RenderToSurfaceStart(surface, kFormats[i].format, kSurfaceSize, kSurfaceSize);
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
    host_.SetBlend(false);
    FillRect(PackABGR(0x80, 0x20, 0x40, 0xC0), 0.f, 0.f, kSurface, kSurface);
    host_.RenderToSurfaceEnd();

    host_.RenderToSurfaceStart(surface, TestHost::SCF_A8R8G8B8, kSurfaceSize, kSurfaceSize);
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
    host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_DST_ALPHA,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_ZERO);
    FillRect(0xFFFFFFFF, kInset, kInset, kSurface - kInset, kSurface - kInset);
    host_.SetBlend(false);
    host_.RenderToSurfaceEnd();
  }

  for (uint32_t i = 0; i < kNumFormats; ++i) {
    const auto left = 120.f + 250.f * static_cast<float>(i);
    DrawSurface(i, NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8, kSurfaceSize, kSurfaceSize, left, 125.f);
    pb_printat(2, 10 + 25 * static_cast<int>(i), "%s", kFormats[i].name);
    pb_printat(3, 10 + 25 * static_cast<int>(i), "then A8R8G8B8");
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Bg A80 RGB 2040C0, then src FFFFFFFF ADD DstA + ZERO");
  pb_draw_text_screen();

  FinishDraw(name);
}
