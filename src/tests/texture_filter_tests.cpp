#include "texture_filter_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <iterator>
#include <memory>
#include <utility>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_format.h"
#include "xbox-swizzle/swizzle.h"

using TexelPair = TextureFilterTests::TexelPair;
using FormatTest = TextureFilterTests::FormatTest;

// Every texture is kTextureWidth x kTextureHeight texels. Each texel pair occupies a band of kBandHeight rows in which
// the left half of every row holds the left texel and the right half holds the right texel. The width keeps the
// linear pitch a multiple of 64 bytes for every texel size.
static constexpr uint32_t kTextureWidth = 64;
static constexpr uint32_t kBandHeight = 4;
static constexpr uint32_t kMaxPairs = 8;
static constexpr uint32_t kTextureHeight = kMaxPairs * kBandHeight;

// Texel-space coordinates of the centers of the last left texel and the first right texel.
static constexpr float kLeftU = 31.5f;
static constexpr float kRightU = 32.5f;
// Offset of the sampled row within a band, chosen so that vertical filtering only mixes rows within the band.
static constexpr float kBandV = 2.f;

static constexpr int kLabelCol = 0;
static constexpr int kFirstBarCol = 18;
static constexpr int kBarColStep = 10;
static constexpr float kBarWidth = 90.f;
static constexpr float kBarHeight = 20.f;
//! Name and white texel position of each Convolution2DKernel test.
struct ConvolutionKernelTest {
  const char *name;
  uint32_t texel_x;
  uint32_t texel_y;
};
static constexpr ConvolutionKernelTest kConvolutionKernelTests[] = {
    {"Convolution2DKernel", 8, 8},
    {"Convolution2DKernel_X9Y8", 9, 8},
    {"Convolution2DKernel_X8Y9", 8, 9},
    {"Convolution2DKernel_X9Y9", 9, 9},
};

// Each FilterTie_ patch samples u = kTieU + k / kTieOffsetDivisor texels for k in kTieOffsets.
static constexpr float kTieU = 32.f;
static constexpr int kTieOffsets[] = {-2, -1, 0, 1, 2};
static constexpr float kTieOffsetDivisor = 256.f;
// Row offsets sampled within a band: on the boundary between its two middle rows, and on the center of the upper one.
static constexpr float kTieBandVEdge = kBandV;
static constexpr float kTieBandVCenter = 1.5f;
static constexpr int kTieGroupCols[] = {18, 40};
static constexpr int kTiePatchColStep = 4;
static constexpr float kTiePatchWidth = 30.f;
static constexpr float kTiePatchHeight = 20.f;
static constexpr int kTieOffsetRow = 3;
static constexpr int kTieFirstPairRow = kTieOffsetRow + 1;

static constexpr int kHeaderRow = 2;
static constexpr int kFirstPairRow = kHeaderRow + 1;

static constexpr float TextRowY(int row) { return 25.f + 25.f * static_cast<float>(row); }
static constexpr float TextColX(int col) { return 20.f + 10.f * static_cast<float>(col); }

static constexpr uint32_t PackARGB(uint32_t a, uint32_t r, uint32_t g, uint32_t b) {
  return (a << 24) | (r << 16) | (g << 8) | b;
}

// Expands an n-bit field to 8 bits by replicating its high bits into the low bits.
static constexpr uint32_t Expand4(uint32_t v) { return (v << 4) | v; }
static constexpr uint32_t Expand5(uint32_t v) { return (v << 3) | (v >> 2); }
static constexpr uint32_t Expand6(uint32_t v) { return (v << 2) | (v >> 4); }

static uint32_t Identity(uint32_t texel) { return texel; }

static uint32_t DecodeA8B8G8R8(uint32_t t) { return PackARGB(t >> 24, t & 0xFF, (t >> 8) & 0xFF, (t >> 16) & 0xFF); }
static uint32_t DecodeR8G8B8A8(uint32_t t) { return PackARGB(t & 0xFF, t >> 24, (t >> 16) & 0xFF, (t >> 8) & 0xFF); }
static uint32_t DecodeB8G8R8A8(uint32_t t) { return PackARGB(t & 0xFF, (t >> 8) & 0xFF, (t >> 16) & 0xFF, t >> 24); }
static uint32_t DecodeX8R8G8B8(uint32_t t) { return 0xFF000000 | (t & 0x00FFFFFF); }

static uint32_t DecodeR5G6B5(uint32_t t) {
  return PackARGB(0xFF, Expand5((t >> 11) & 0x1F), Expand6((t >> 5) & 0x3F), Expand5(t & 0x1F));
}
static uint32_t DecodeA1R5G5B5(uint32_t t) {
  return PackARGB((t & 0x8000) ? 0xFF : 0x00, Expand5((t >> 10) & 0x1F), Expand5((t >> 5) & 0x1F), Expand5(t & 0x1F));
}
static uint32_t DecodeX1R5G5B5(uint32_t t) { return 0xFF000000 | (DecodeA1R5G5B5(t) & 0x00FFFFFF); }
static uint32_t DecodeA4R4G4B4(uint32_t t) {
  return PackARGB(Expand4((t >> 12) & 0xF), Expand4((t >> 8) & 0xF), Expand4((t >> 4) & 0xF), Expand4(t & 0xF));
}
static uint32_t DecodeR6G5B5(uint32_t t) {
  return PackARGB(0xFF, Expand6((t >> 10) & 0x3F), Expand5((t >> 5) & 0x1F), Expand5(t & 0x1F));
}
static uint32_t DecodeG8B8(uint32_t t) {
  const uint32_t lo = t & 0xFF;
  const uint32_t hi = (t >> 8) & 0xFF;
  return PackARGB(hi, lo, hi, lo);
}
static uint32_t DecodeR8B8(uint32_t t) {
  const uint32_t lo = t & 0xFF;
  const uint32_t hi = (t >> 8) & 0xFF;
  return PackARGB(hi, hi, lo, lo);
}
static uint32_t DecodeA8Y8(uint32_t t) {
  const uint32_t lo = t & 0xFF;
  const uint32_t hi = (t >> 8) & 0xFF;
  return PackARGB(hi, lo, lo, lo);
}
static uint32_t DecodeY16(uint32_t t) {
  const uint32_t lo = t & 0xFF;
  const uint32_t hi = (t >> 8) & 0xFF;
  return PackARGB(0xFF, 0xFF, hi, lo);
}
static uint32_t DecodeY8(uint32_t t) {
  const uint32_t v = t & 0xFF;
  return PackARGB(0xFF, v, v, v);
}
static uint32_t DecodeAY8(uint32_t t) {
  const uint32_t v = t & 0xFF;
  return PackARGB(v, v, v, v);
}
static uint32_t DecodeA8(uint32_t t) { return PackARGB(t & 0xFF, 0xFF, 0xFF, 0xFF); }

static constexpr TexelPair k32BitPairs[] = {
    {0x00000000, 0xFFFFFFFF}, {0x00FF00FF, 0x01000100}, {0xFF00FF00, 0x00FF00FF},
    {0x10305070, 0x70503010}, {0x5A3C96C3, 0x5A3C96C3},
};

static constexpr TexelPair kYB16YA16Pairs[] = {
    {0x00FF00FF, 0x01000100}, {0x01000100, 0x00FF00FF}, {0x80FF80FF, 0x81008100}, {0x00000000, 0xFFFFFFFF},
    {0xFF00FF00, 0x00FF00FF}, {0x00000000, 0x01000100}, {0x7FFF7FFF, 0x80008000}, {0x5A3C5A3C, 0x5A3C5A3C},
};

static constexpr TexelPair kR5G6B5Pairs[] = {
    {0x0000, 0xFFFF}, {0x7BEF, 0x8410}, {0x0000, 0x0821}, {0xF800, 0x07FF}, {0x8C51, 0x8C51},
};

static constexpr TexelPair kX1R5G5B5Pairs[] = {
    {0x0000, 0xFFFF}, {0x7FFF, 0x8000}, {0x001F, 0x801F}, {0x3DEF, 0x4210}, {0x0000, 0x0421}, {0xC631, 0xC631},
};

static constexpr TexelPair kA4R4G4B4Pairs[] = {
    {0x0000, 0xFFFF}, {0x7777, 0x8888}, {0x0000, 0x1111}, {0xF0F0, 0x0F0F}, {0x5A3C, 0x5A3C},
};

static constexpr TexelPair kR6G5B5Pairs[] = {
    {0x0000, 0xFFFF}, {0x7DEF, 0x8210}, {0x0000, 0x0421}, {0xFC00, 0x03FF}, {0x8C51, 0x8C51},
};

static constexpr TexelPair k16BitBytePairs[] = {
    {0x00FF, 0x0100}, {0x0100, 0x00FF}, {0x80FF, 0x8100}, {0x0000, 0xFFFF},
    {0xFF00, 0x00FF}, {0x0000, 0x0100}, {0x7FFF, 0x8000}, {0x5A3C, 0x5A3C},
};

static constexpr TexelPair k8BitPairs[] = {
    {0x00, 0xFF}, {0x7F, 0x80}, {0x00, 0x01}, {0x40, 0xC0}, {0x5A, 0x5A},
};

#define PAIRS(p) p, std::size(p)

static constexpr FormatTest kTests[] = {
    {"Filter_A8B8G8R8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8, PAIRS(k32BitPairs), DecodeA8B8G8R8},
    {"Filter_R8G8B8A8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R8G8B8A8, PAIRS(k32BitPairs), DecodeR8G8B8A8},
    {"Filter_B8G8R8A8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_B8G8R8A8, PAIRS(k32BitPairs), DecodeB8G8R8A8},
    {"Filter_X8R8G8B8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8, PAIRS(k32BitPairs), DecodeX8R8G8B8},
    {"Filter_YB16YA16", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16, PAIRS(kYB16YA16Pairs), Identity},
    {"Filter_YB16YA16_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_YB16YA16, PAIRS(kYB16YA16Pairs), Identity},
    {"Filter_R5G6B5", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R5G6B5, PAIRS(kR5G6B5Pairs), DecodeR5G6B5},
    {"Filter_R5G6B5_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_R5G6B5, PAIRS(kR5G6B5Pairs), DecodeR5G6B5},
    {"Filter_A1R5G5B5", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A1R5G5B5, PAIRS(kX1R5G5B5Pairs), DecodeA1R5G5B5},
    {"Filter_A1R5G5B5_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A1R5G5B5, PAIRS(kX1R5G5B5Pairs), DecodeA1R5G5B5},
    {"Filter_X1R5G5B5", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X1R5G5B5, PAIRS(kX1R5G5B5Pairs), DecodeX1R5G5B5},
    {"Filter_X1R5G5B5_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_X1R5G5B5, PAIRS(kX1R5G5B5Pairs), DecodeX1R5G5B5},
    {"Filter_A4R4G4B4", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A4R4G4B4, PAIRS(kA4R4G4B4Pairs), DecodeA4R4G4B4},
    {"Filter_A4R4G4B4_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A4R4G4B4, PAIRS(kA4R4G4B4Pairs), DecodeA4R4G4B4},
    {"Filter_R6G5B5", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R6G5B5, PAIRS(kR6G5B5Pairs), DecodeR6G5B5},
    {"Filter_G8B8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_G8B8, PAIRS(k16BitBytePairs), DecodeG8B8},
    {"Filter_G8B8_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_G8B8, PAIRS(k16BitBytePairs), DecodeG8B8},
    {"Filter_R8B8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R8B8, PAIRS(k16BitBytePairs), DecodeR8B8},
    {"Filter_A8Y8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8Y8, PAIRS(k16BitBytePairs), DecodeA8Y8},
    {"Filter_Y16", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y16, PAIRS(k16BitBytePairs), DecodeY16},
    {"Filter_Y16_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_Y16, PAIRS(k16BitBytePairs), DecodeY16},
    {"Filter_Y8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y8, PAIRS(k8BitPairs), DecodeY8},
    {"Filter_Y8_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_Y8, PAIRS(k8BitPairs), DecodeY8},
    {"Filter_AY8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_AY8, PAIRS(k8BitPairs), DecodeAY8},
    {"Filter_AY8_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_AY8, PAIRS(k8BitPairs), DecodeAY8},
    {"Filter_A8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8, PAIRS(k8BitPairs), DecodeA8},
    {"Filter_A8_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8, PAIRS(k8BitPairs), DecodeA8},
};

// Pairs whose exact equally weighted blend lies halfway between two representable values in every channel.
static constexpr TexelPair kA8R8G8B8TiePairs[] = {
    {0xFF007FFE, 0xFF0180FF}, {0xFF0180FF, 0xFF007FFE}, {0xFF01803F, 0xFF028140},
    {0xFF028140, 0xFF01803F}, {0xFF7FFE00, 0xFF80FF01}, {0xFF80FF01, 0xFF7FFE00},
};

static constexpr TexelPair kA8R8G8B8SignedTiePairs[] = {
    {0xFF80FEFF, 0xFF81FF00}, {0xFF81FF00, 0xFF80FEFF}, {0xFF007F01, 0xFF018002},
    {0xFF018002, 0xFF007F01}, {0xFFC0813F, 0xFFC18240}, {0xFFC18240, 0xFFC0813F},
};

static constexpr TexelPair kY16TiePairs[] = {
    {0x0000, 0x0001}, {0x0001, 0x0002}, {0x00FF, 0x0100}, {0x7FFF, 0x8000},
    {0xFFFE, 0xFFFF}, {0x0001, 0x0000}, {0x0100, 0x00FF}, {0x8000, 0x7FFF},
};

static constexpr TexelPair kYB16YA16TiePairs[] = {
    {0x00000000, 0x00010001}, {0x00010001, 0x00020002}, {0x00FF00FF, 0x01000100}, {0x7FFF7FFF, 0x80008000},
    {0xFFFEFFFE, 0xFFFFFFFF}, {0x00010001, 0x00000000}, {0x01000100, 0x00FF00FF}, {0x80008000, 0x7FFF7FFF},
};

static constexpr TexelPair kYB16YA16SignedTiePairs[] = {
    {0x00000000, 0x00010001}, {0x80008000, 0x80018001}, {0xFFFEFFFE, 0xFFFFFFFF}, {0xFFFFFFFF, 0x00000000},
    {0x7FFF7FFF, 0x80008000}, {0x00010001, 0x00000000}, {0x80018001, 0x80008000}, {0x00000000, 0xFFFFFFFF},
};

static constexpr TextureFilterTests::TieTest kTieTests[] = {
    {"FilterTie_A8R8G8B8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8, PAIRS(kA8R8G8B8TiePairs), false},
    {"FilterTie_A8R8G8B8_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8, PAIRS(kA8R8G8B8TiePairs), false},
    {"FilterTie_YB16YA16", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16, PAIRS(kYB16YA16TiePairs), false},
    {"FilterTie_YB16YA16_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_YB16YA16, PAIRS(kYB16YA16TiePairs), false},
    {"FilterTie_Y16", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y16, PAIRS(kY16TiePairs), false},
    {"FilterTie_Y16_L", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_Y16, PAIRS(kY16TiePairs), false},
    {"FilterTie_A8R8G8B8_Signed", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8, PAIRS(kA8R8G8B8SignedTiePairs), true},
    {"FilterTie_YB16YA16_Signed", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16, PAIRS(kYB16YA16SignedTiePairs), true},
};

#undef PAIRS

/**
 * @brief Constructs the TextureFilterTests test suite and creates test cases.
 *
 * Every test uses a passthrough vertex shader with only texture stage 0 enabled, using the 2D projective shader stage
 * program. Stage 0 uses no signed channels, anisotropy 1, CLAMP_TO_EDGE addressing on U, V, and P, and alpha kill and
 * color key disabled. Blending, alpha test, depth test, and stencil test are disabled, all general combiners are
 * cleared, and the final combiner outputs either the texture RGB or the texture alpha replicated to RGB, with output
 * alpha forced to 1.
 *
 * The Filter_ tests use MIN_TENT_LOD0/MAG_TENT_LOD0 filtering. Each Filter_ test's texture is 64x32 texels and holds up
 * to eight texel pairs. Each pair occupies a band of four rows; within a band the left 32 columns hold the left texel
 * and the right 32 columns hold the right texel. Each pair is drawn as a row of four 90x20 pixel bars whose texture
 * coordinates run horizontally from the center of the last left texel (u = 31.5 texels) to the center of the first
 * right texel (u = 32.5 texels), at the vertical center of the pair's band. Swizzled textures use the equivalent
 * normalized coordinates. The raw texel values of each pair (left|right) are printed at the start of the row. From left
 * to right the columns are: Fmt rgb: the texture in the format under test, final combiner outputs texture RGB. Fmt a:
 * the texture in the format under test, final combiner outputs texture alpha as grey. Ref rgb and Ref a: the same, but
 * sampling a reference texture of the same size and layout in A8R8G8B8 (swizzled SZ_A8R8G8B8 for swizzled formats,
 * LU_IMAGE_A8R8G8B8 for linear formats) holding, for each texel, the channel values described in that test's entry.
 * Unless the entry says otherwise, each field of the texel is placed in the channel it names, fields narrower than 8
 * bits are expanded by replicating their high bits into the low bits, a 1-bit alpha of 1 becomes 0xFF, and channels the
 * format lacks are 0xFF.
 *
 * @tc Filter_A8B8G8R8
 *  SZ_A8B8G8R8 (0x3A). Pairs: 00000000|FFFFFFFF, 00FF00FF|01000100, FF00FF00|00FF00FF, 10305070|70503010,
 *  5A3C96C3|5A3C96C3. The reference holds each texel's bytes reordered to A8R8G8B8.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_R8G8B8A8
 *  SZ_R8G8B8A8 (0x3C). Pairs as in Filter_A8B8G8R8. The reference holds each texel's bytes reordered to A8R8G8B8.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_B8G8R8A8
 *  SZ_B8G8R8A8 (0x3B). Pairs as in Filter_A8B8G8R8. The reference holds each texel's bytes reordered to A8R8G8B8.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_X8R8G8B8
 *  SZ_X8R8G8B8 (0x07). Pairs as in Filter_A8B8G8R8. The reference holds each texel with its top byte set to 0xFF.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_YB16YA16
 *  SZ_YB_16_YA_16 (0x33). Every texel word holds the same 16-bit value in YA (bits 0-15) and YB (bits 16-31). Pairs
 *  of 16-bit values: 00FF|0100, 0100|00FF, 80FF|8100, 0000|FFFF, FF00|00FF, 0000|0100, 7FFF|8000, 5A3C|5A3C; the row
 *  labels print the full 32-bit words. The reference holds the identical texel words, so it reads the same memory
 *  contents as SZ_A8R8G8B8.
 *  On hardware the Fmt bars do not match the Ref bars: each 16-bit value is filtered as a whole and its bytes are
 *  then shown in the channels. The Ref bars ramp each byte independently. In the Fmt bars:
 *  00FF|0100, 0100|00FF, 80FF|8100, and 7FFF|8000 show no ramp in any channel: B and R hold the left value's low
 *  byte and G and A its high byte up to the middle of the bar, then all four step to the right value's bytes.
 *  0000|FFFF: G and A ramp from 00 to FF as in the Ref bars, while B and R are 00 on the left half and FF on the
 *  right half.
 *  FF00|00FF: G and A ramp from F8 to 05 as in the Ref bars, while B and R ramp from about 0E to C4 over the left
 *  half, wrap to about 01 at the middle, and ramp to about F5.
 *  0000|0100: B and R ramp from 07 to FB across the bar while G and A stay 00. In the Ref bars B and R stay 00 and
 *  G and A step from 00 to 01 at the middle.
 *  The 5A3C|5A3C row matches the Ref bars.
 *
 * @tc Filter_YB16YA16_L
 *  As Filter_YB16YA16, using LU_IMAGE_YB16YA16 (0x36) and an LU_IMAGE_A8R8G8B8 reference.
 *  On hardware the result is identical to Filter_YB16YA16.
 *
 * @tc Filter_R5G6B5
 *  SZ_R5G6B5 (0x05). Pairs: 0000|FFFF (all fields minimum to maximum), 7BEF|8410 (R and B 15 to 16, G 31 to 32),
 *  0000|0821 (all fields 0 to 1), F800|07FF (R maximum to 0 while G and B go 0 to maximum), 8C51|8C51.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *  The 7BEF|8410 row ramps smoothly from 7B to 84 in R and B and from 7D to 82 in G, and the 0000|0821 row ramps
 *  smoothly from 00 to 08 in R and B and from 00 to 04 in G.
 *
 * @tc Filter_R5G6B5_L
 *  As Filter_R5G6B5, using LU_IMAGE_R5G6B5 (0x11).
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_A1R5G5B5
 *  SZ_A1R5G5B5 (0x02). Pairs: 0000|FFFF (all fields minimum to maximum), 7FFF|8000 (A 0 to 1 while R, G, and B go 31
 *  to 0), 001F|801F (only A changes, 0 to 1, with B 31), 3DEF|4210 (R, G, and B 15 to 16), 0000|0421 (R, G, and B 0
 *  to 1), C631|C631.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *  The 1-bit alpha ramps smoothly from 00 to FF across the 0000|FFFF, 7FFF|8000, and 001F|801F rows, and the
 *  3DEF|4210 row ramps smoothly from 7B to 84 in R, G, and B.
 *
 * @tc Filter_A1R5G5B5_L
 *  As Filter_A1R5G5B5, using LU_IMAGE_A1R5G5B5 (0x10).
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_X1R5G5B5
 *  SZ_X1R5G5B5 (0x03). Pairs as in Filter_A1R5G5B5. The reference alpha is 0xFF for every texel.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_X1R5G5B5_L
 *  As Filter_X1R5G5B5, using LU_IMAGE_X1R5G5B5 (0x1C).
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_A4R4G4B4
 *  SZ_A4R4G4B4 (0x04). Pairs: 0000|FFFF, 7777|8888, 0000|1111, F0F0|0F0F, 5A3C|5A3C.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_A4R4G4B4_L
 *  As Filter_A4R4G4B4, using LU_IMAGE_A4R4G4B4 (0x1D).
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_R6G5B5
 *  SZ_R6G5B5 (0x27), with R in bits 10-15, G in bits 5-9, and B in bits 0-4. Pairs: 0000|FFFF, 7DEF|8210 (R 31 to
 *  32, G and B 15 to 16), 0000|0421 (all fields 0 to 1), FC00|03FF, 8C51|8C51. The reference alpha is 0xFF.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_G8B8
 *  SZ_G8B8 (0x28). Pairs of 16-bit texels: 00FF|0100, 0100|00FF, 80FF|8100, 0000|FFFF, FF00|00FF, 0000|0100,
 *  7FFF|8000, 5A3C|5A3C. The reference places the low byte in R and B and the high byte in G and A.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_G8B8_L
 *  As Filter_G8B8, using LU_IMAGE_G8B8 (0x17).
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_R8B8
 *  SZ_R8B8 (0x29). Pairs as in Filter_G8B8. The reference places the high byte in R and A and the low byte in G and
 *  B.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_A8Y8
 *  SZ_A8Y8 (0x1A). Pairs as in Filter_G8B8. The reference places the low byte in R, G, and B and the high byte in A.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_Y16
 *  SZ_Y16 (0x32). Pairs as in Filter_G8B8. The reference holds 0xFF in R and A, the high byte in G, and the low byte
 *  in B.
 *  On hardware the Fmt bars do not match the Ref bars: the 16-bit texel is filtered as a whole and its bytes are
 *  then shown in G (high byte) and B (low byte), with R and A 0xFF. The rows behave as the G and B channels of
 *  Filter_YB16YA16: 00FF|0100, 0100|00FF, 80FF|8100, and 7FFF|8000 step at the middle of the bar with no ramp;
 *  0000|FFFF ramps G while B is 00 then FF; FF00|00FF ramps G while B ramps, wraps at the middle, and ramps again;
 *  0000|0100 ramps B from 07 to FB while G stays 00. The 5A3C|5A3C row matches the Ref bars.
 *
 * @tc Filter_Y16_L
 *  As Filter_Y16, using LU_IMAGE_Y16 (0x35).
 *  On hardware the result is identical to Filter_Y16.
 *
 * @tc Filter_Y8
 *  SZ_Y8 (0x00). Pairs: 00|FF, 7F|80, 00|01, 40|C0, 5A|5A. The reference holds the texel in R, G, and B and 0xFF in A.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_Y8_L
 *  As Filter_Y8, using LU_IMAGE_Y8 (0x13).
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_AY8
 *  SZ_AY8 (0x01). Pairs as in Filter_Y8. The reference holds the texel in R, G, B, and A.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_AY8_L
 *  As Filter_AY8, using LU_IMAGE_AY8 (0x1B).
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_A8
 *  SZ_A8 (0x19). Pairs as in Filter_Y8. The reference holds 0xFF in R, G, and B and the texel in A.
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * @tc Filter_A8_L
 *  As Filter_A8, using LU_IMAGE_A8 (0x1F).
 *  On hardware the Fmt bars match the Ref bars on every row.
 *
 * The FilterTie_ tests use the Filter_ texture layout and MIN_TENT_LOD0/MAG_TENT_LOD0 filtering, but draw each pair as
 * two groups of five 30x20 pixel patches instead of bars. Every patch samples a single constant texture coordinate.
 * Within a group the patches sample u = 32 + k/256 texels for k = -2, -1, 0, +1, +2 (labeled above each patch), so
 * k = 0 lies exactly on the boundary between the last left texel and the first right texel and weights both equally;
 * each step of k moves the weight of the right texel by 1/256. The left group samples v = 4n + 2.0 texels (the
 * boundary between the two middle rows of pair n's band, as in the Filter_ tests) and the right group v = 4n + 1.5
 * texels (the center of the upper middle row). Swizzled textures use the equivalent normalized coordinates, which are
 * exactly representable. The raw texel values of each pair (left|right) are printed at the start of the row. Every
 * pair's two values differ by an odd amount in each channel shown, so the exact blend at k = 0 is halfway between two
 * representable values. Unless the test says otherwise, no channel is signed and the final combiner outputs texture
 * RGB with output alpha forced to 1.
 *
 * @tc FilterTie_A8R8G8B8
 *  SZ_A8R8G8B8 (0x06). Every texel's alpha is FF. Pairs, as R G B: 00|01 7F|80 FE|FF; 01|00 80|7F FF|FE;
 *  01|02 80|81 3F|40; 02|01 81|80 40|3F; 7F|80 FE|FF 00|01; 80|7F FF|FE 01|00.
 *  On hardware every patch is a single flat color and the two groups are identical. At k = -2 and -1 every channel
 *  reads the left texel and at k = +1 and +2 the right texel. At k = 0 every channel reads the larger of its two
 *  values regardless of which texel holds it: 00|01 and 01|00 both read 01, 7F|80 and 80|7F both read 80, and FE|FF
 *  and FF|FE both read FF, so an exact halfway blend rounds up.
 *
 * @tc FilterTie_A8R8G8B8_L
 *  As FilterTie_A8R8G8B8, using LU_IMAGE_A8R8G8B8 (0x12).
 *  On hardware the result is identical to FilterTie_A8R8G8B8.
 *
 * @tc FilterTie_YB16YA16
 *  SZ_YB_16_YA_16 (0x33). Every texel word holds the same 16-bit value in YA (bits 0-15) and YB (bits 16-31). Pairs of
 *  16-bit values: 0000|0001, 0001|0002, 00FF|0100, 7FFF|8000, FFFE|FFFF, 0001|0000, 0100|00FF, 8000|7FFF; the row
 *  labels print the full 32-bit words.
 *  On hardware every patch is a single flat color and the two groups are identical. B and R show the low byte and G
 *  the high byte of one 16-bit value. At k = -2 and -1 every patch reads the left value and at k = +1 and +2 the right
 *  value. At k = 0 every patch reads the larger 16-bit value regardless of which texel holds it: 0000|0001 and
 *  0001|0000 both read 0001, 00FF|0100 and 0100|00FF both read 0100, 7FFF|8000 and 8000|7FFF both read 8000, 0001|0002
 *  reads 0002, and FFFE|FFFF reads FFFF, so an exact halfway blend of the 16-bit values rounds up.
 *
 * @tc FilterTie_YB16YA16_L
 *  As FilterTie_YB16YA16, using LU_IMAGE_YB16YA16 (0x36).
 *  On hardware the result is identical to FilterTie_YB16YA16.
 *
 * @tc FilterTie_Y16
 *  SZ_Y16 (0x32). Pairs of 16-bit texels as in FilterTie_YB16YA16.
 *  On hardware R is FF and G and B show the high and low bytes of the filtered 16-bit value, which reads the same as
 *  in FilterTie_YB16YA16 for every patch: the left value at k = -2 and -1, the right value at k = +1 and +2, and the
 *  larger value at k = 0.
 *
 * @tc FilterTie_Y16_L
 *  As FilterTie_Y16, using LU_IMAGE_Y16 (0x35).
 *  On hardware the result is identical to FilterTie_Y16.
 *
 * @tc FilterTie_A8R8G8B8_Signed
 *  SZ_A8R8G8B8 (0x06) with the A, R, G, and B channels marked signed. Every texel's alpha is FF. Pairs, as R G B
 *  (two's complement bytes): 80|81 FE|FF FF|00; 81|80 FF|FE 00|FF; 00|01 7F|80 01|02; 01|00 80|7F 02|01;
 *  C0|C1 81|82 3F|40; C1|C0 82|81 40|3F. Combiner stage 0 computes (t + 1) / 2 from the texture RGB t as
 *  t * 0.5 + 0.5, using SIGNED_IDENTITY for t and ZERO with HALFBIAS_NEGATE for both 0.5 constants, and writes R0.
 *  The final combiner outputs R0 with output alpha forced to 1.
 *  On hardware every patch is a single flat color and the two groups are identical. Each channel is filtered as a
 *  signed byte s and shown as (s + 1) / 2, so 80, 81, FE, FF, 00, 01, 7F show as 00, 01, 7E, 7F, 80, 81, FF. At k = 0
 *  every channel reads the larger signed value regardless of which texel holds it: 80|81 reads 81 (shown 01), FE|FF
 *  reads FF (7F), FF|00 reads 00 (80), C0|C1 reads C1 (41), 81|82 reads 82 (02), and 3F|40 reads 40 (C0), with the
 *  same results for the reversed pairs. The 7F|80 channel (+127 to -128) ramps through zero: for k = -2 to +2 it reads
 *  01, 00, 00, FF, FE (shown 81, 80, 80, 7F, 7E), so the exact blend of -0.5 at k = 0 reads 00; 80|7F reads the same
 *  values in reverse order. An exact halfway blend of signed values rounds toward positive.
 *
 * @tc FilterTie_YB16YA16_Signed
 *  SZ_YB_16_YA_16 (0x33) with the A, R, G, and B channels marked signed. Every texel word holds the same 16-bit value
 *  in YA and YB. Pairs of 16-bit values: 0000|0001, 8000|8001, FFFE|FFFF, FFFF|0000, 7FFF|8000, 0001|0000,
 *  8001|8000, 0000|FFFF. The combiners are set up as in FilterTie_A8R8G8B8_Signed.
 *  On hardware every patch is a single flat color and the two groups are identical. B and R show the low byte and G
 *  the high byte of the filtered 16-bit value, each through the (s + 1) / 2 readout of FilterTie_A8R8G8B8_Signed.
 *  Each 16-bit value is filtered as a whole, as a signed number: at k = 0 every pair reads the larger signed value
 *  regardless of which texel holds it: 0000|0001 reads 0001, 8000|8001 reads 8001, FFFE|FFFF reads FFFF, and
 *  FFFF|0000 and 0000|FFFF read 0000 (FFFF at k = -2 and -1, 0000 at k = +1 and +2 for FFFF|0000). The 7FFF|8000
 *  pair (+32767 to -32768) reads 01FF, 00FF, 0000, FF00, FE00 for k = -2 to +2: the exact blends of -0.5 at k = 0 and
 *  -256.5 at k = +1 read 0000 and FF00, so an exact halfway blend of signed 16-bit values rounds toward positive.
 *
 * @tc Convolution2DKernel
 *  Tests the footprint and weights of MIN_CONVOLUTION_2D_LOD0 / MAG_CONVOLUTION_2D_LOD0 at sample points other than a
 *  texel corner. A 16x16 swizzled A8B8G8R8 texture is black except for a single white texel at (8, 8). Each 20x20
 *  pixel quad samples one constant texture coordinate, offset from the center of that texel by (dx, dy) texels with dx
 *  and dy in {-1.5, -1, -0.5, -0.25, 0, 0.25, 0.5, 1, 1.5} (columns: dx, rows: dy, increasing to the right and
 *  downwards). The labels above the columns and left of the rows give the offsets in quarter texels. The left grid
 *  uses K_QUINCUNX, the right grid K_GAUSSIAN_3. The final combiner outputs texture RGB.
 *  On hardware every quad is a flat grey and neither kernel's footprint moves with the fractional part of the
 *  coordinate. Each sample is centered on the texel that contains the sample point: offsets -0.5 through 0.25 select
 *  texel 8 and 0.5 through 1 select texel 9, so a coordinate exactly on a texel edge selects the texel to its right
 *  or below. With (x, y) the position of the white texel relative to the selected texel (+x right, +y down), the
 *  quads read:
 *  K_QUINCUNX: 128 at (0, 0); 32 at (-1, 0), (1, 0), (-1, 1), and (1, 1); 0 everywhere else, including (0, 1) and
 *  the whole row y = -1.
 *  K_GAUSSIAN_3: 64 at (0, 0); 32 at (-1, 0), (1, 0), (0, -1), and (0, 1); 16 at the four diagonal neighbors; 0
 *  outside that 3x3 block.
 *
 * @tc Convolution2DKernel_X9Y8
 *  As Convolution2DKernel, with the white texel at (9, 8). The offsets are measured from the center of that texel.
 *  On hardware both grids read exactly as in Convolution2DKernel.
 *
 * @tc Convolution2DKernel_X8Y9
 *  As Convolution2DKernel, with the white texel at (8, 9). The offsets are measured from the center of that texel.
 *  On hardware both grids read exactly as in Convolution2DKernel.
 *
 * @tc Convolution2DKernel_X9Y9
 *  As Convolution2DKernel, with the white texel at (9, 9). The offsets are measured from the center of that texel.
 *  On hardware both grids read exactly as in Convolution2DKernel.
 */
TextureFilterTests::TextureFilterTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Texture filter", config) {
  for (const auto &test : kTests) {
    tests_[test.name] = [this, &test]() { Test(test); };
  }
  for (const auto &test : kTieTests) {
    tests_[test.name] = [this, &test]() { TestTie(test); };
  }
  for (const auto &test : kConvolutionKernelTests) {
    tests_[test.name] = [this, &test]() { TestConvolution2DKernel(test.name, test.texel_x, test.texel_y); };
  }
  tests_["TallCopyRows"] = [this]() { TestTallCopyRows(); };
}

void TextureFilterTests::Initialize() { TestSuite::Initialize(); }

void TextureFilterTests::SetCommonState() {
  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());

  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetTextureStageEnabled(3, false);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);

  host_.SetDefaultTextureParams(0);
  auto &stage = host_.GetTextureStage(0);
  stage.SetAnisotropy(1);
  stage.SetUWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
  stage.SetVWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
  stage.SetPWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
  stage.SetAlphaKillEnable(false);
  stage.SetColorKeyMode(TextureStage::CKM_DISABLE);

  host_.ClearInputColorCombiners();
  host_.ClearInputAlphaCombiners();
  host_.ClearOutputColorCombiners();
  host_.ClearOutputAlphaCombiners();
  host_.SetCombinerControl(1);
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  host_.SetBlend(false);
  host_.SetAlphaFunc(false, NV097_SET_ALPHA_FUNC_V_ALWAYS);
  host_.SetColorMask();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::End();
}

void TextureFilterTests::WriteTexture(const TextureFormatInfo &format, const TexelPair *pairs, uint32_t num_pairs,
                                      uint32_t (*transform)(uint32_t)) {
  const uint32_t bytes_per_texel = format.xbox_bpp / 8;
  const uint32_t pitch = kTextureWidth * bytes_per_texel;

  static uint8_t texels[kTextureWidth * kTextureHeight * 4];
  memset(texels, 0, sizeof(texels));

  for (uint32_t pair_index = 0; pair_index < num_pairs; ++pair_index) {
    const uint32_t left = transform(pairs[pair_index].left);
    const uint32_t right = transform(pairs[pair_index].right);
    for (uint32_t y = pair_index * kBandHeight; y < (pair_index + 1) * kBandHeight; ++y) {
      uint8_t *row = texels + y * pitch;
      for (uint32_t x = 0; x < kTextureWidth; ++x) {
        const uint32_t value = x < kTextureWidth / 2 ? left : right;
        memcpy(row + x * bytes_per_texel, &value, bytes_per_texel);
      }
    }
  }

  // Wait for any pending draws that may reference the current texture contents.
  host_.PBKitBusyWait();

  uint8_t *texture_memory = host_.GetTextureMemoryForStage(0);
  if (format.xbox_swizzled) {
    swizzle_rect(texels, kTextureWidth, kTextureHeight, texture_memory, pitch, bytes_per_texel);
  } else {
    memcpy(texture_memory, texels, pitch * kTextureHeight);
  }
}

void TextureFilterTests::DrawColumn(const TextureFormatInfo &format, uint32_t num_pairs, int column_index, bool alpha) {
  static constexpr float kZ = 0.f;

  auto &stage = host_.GetTextureStage(0);
  stage.SetFormat(format);
  host_.SetupTextureStages();
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0, alpha);

  // Linear textures are addressed in texels, swizzled textures in normalized coordinates.
  const float u_scale = format.xbox_linear ? 1.f : 1.f / static_cast<float>(kTextureWidth);
  const float v_scale = format.xbox_linear ? 1.f : 1.f / static_cast<float>(kTextureHeight);
  const float u0 = kLeftU * u_scale;
  const float u1 = kRightU * u_scale;

  const float left = TextColX(kFirstBarCol + kBarColStep * column_index);
  const float right = left + kBarWidth;

  for (uint32_t pair_index = 0; pair_index < num_pairs; ++pair_index) {
    const float top = TextRowY(kFirstPairRow + static_cast<int>(pair_index));
    const float bottom = top + kBarHeight;
    const float v = (static_cast<float>(pair_index * kBandHeight) + kBandV) * v_scale;

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(u0, v);
    host_.SetVertex(left, top, kZ);
    host_.SetTexCoord0(u1, v);
    host_.SetVertex(right, top, kZ);
    host_.SetTexCoord0(u1, v);
    host_.SetVertex(right, bottom, kZ);
    host_.SetTexCoord0(u0, v);
    host_.SetVertex(left, bottom, kZ);
    host_.End();
  }
}

void TextureFilterTests::Test(const FormatTest &test) {
  ASSERT(test.num_pairs <= kMaxPairs && "Too many texel pairs");

  const TextureFormatInfo &texture_format = GetTextureFormatInfo(test.format);
  const TextureFormatInfo &reference_format =
      GetTextureFormatInfo(texture_format.xbox_swizzled ? NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8
                                                        : NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8);

  SetCommonState();

  auto &stage = host_.GetTextureStage(0);
  stage.SetFormat(texture_format);
  stage.SetTextureDimensions(kTextureWidth, kTextureHeight);
  stage.SetImageDimensions(kTextureWidth, kTextureHeight);
  stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);

  WriteTexture(texture_format, test.pairs, test.num_pairs, Identity);
  host_.PrepareDraw(0xFF202020);

  DrawColumn(texture_format, test.num_pairs, 0, false);
  DrawColumn(texture_format, test.num_pairs, 1, true);

  WriteTexture(reference_format, test.pairs, test.num_pairs, test.decode);
  DrawColumn(reference_format, test.num_pairs, 2, false);
  DrawColumn(reference_format, test.num_pairs, 3, true);

  static constexpr const char *kColumnLabels[] = {"Fmt rgb", "Fmt a", "Ref rgb", "Ref a"};
  for (int i = 0; i < static_cast<int>(std::size(kColumnLabels)); ++i) {
    pb_printat(kHeaderRow, kFirstBarCol + kBarColStep * i, (char *)"%s", kColumnLabels[i]);
  }

  pb_printat(0, 0, (char *)"%s", test.name);
  pb_printat(1, 0, (char *)"TENT, CLAMP_TO_EDGE. Bar: u from texel 31.5 to 32.5");
  pb_printat(kHeaderRow, kLabelCol, (char *)"Texels L|R");
  for (uint32_t pair_index = 0; pair_index < test.num_pairs; ++pair_index) {
    const auto &pair = test.pairs[pair_index];
    const int row = kFirstPairRow + static_cast<int>(pair_index);
    switch (texture_format.xbox_bpp) {
      case 8:
        pb_printat(row, kLabelCol, (char *)"%02X|%02X", pair.left, pair.right);
        break;
      case 16:
        pb_printat(row, kLabelCol, (char *)"%04X|%04X", pair.left, pair.right);
        break;
      default:
        pb_printat(row, kLabelCol, (char *)"%08X|%08X", pair.left, pair.right);
        break;
    }
  }
  pb_printat(12, 0, (char *)"Fmt: 0x%02X %s (%s)", texture_format.xbox_format, texture_format.name,
             texture_format.xbox_linear ? "Linear" : "Swizzled");
  pb_printat(13, 0, (char *)"Ref: 0x%02X A8R8G8B8 (%s), decoded texels", reference_format.xbox_format,
             reference_format.xbox_linear ? "Linear" : "Swizzled");
  pb_printat(14, 0, (char *)"rgb: tex.rgb  a: tex.a as grey  out alpha: 1");
  pb_draw_text_screen();

  FinishDraw(test.name);
}

void TextureFilterTests::DrawTieGroup(const TextureFormatInfo &format, uint32_t num_pairs, int first_text_col,
                                      float band_v) {
  static constexpr float kZ = 0.f;

  // Linear textures are addressed in texels, swizzled textures in normalized coordinates.
  const float u_scale = format.xbox_linear ? 1.f : 1.f / static_cast<float>(kTextureWidth);
  const float v_scale = format.xbox_linear ? 1.f : 1.f / static_cast<float>(kTextureHeight);

  for (uint32_t pair_index = 0; pair_index < num_pairs; ++pair_index) {
    const float top = TextRowY(kTieFirstPairRow + static_cast<int>(pair_index));
    const float bottom = top + kTiePatchHeight;
    const float v = (static_cast<float>(pair_index * kBandHeight) + band_v) * v_scale;

    for (uint32_t i = 0; i < std::size(kTieOffsets); ++i) {
      const float u = (kTieU + static_cast<float>(kTieOffsets[i]) / kTieOffsetDivisor) * u_scale;
      const float left = TextColX(first_text_col + kTiePatchColStep * static_cast<int>(i));
      const float right = left + kTiePatchWidth;

      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetTexCoord0(u, v);
      host_.SetVertex(left, top, kZ);
      host_.SetVertex(right, top, kZ);
      host_.SetVertex(right, bottom, kZ);
      host_.SetVertex(left, bottom, kZ);
      host_.End();
    }
  }
}

void TextureFilterTests::TestTie(const TieTest &test) {
  ASSERT(test.num_pairs <= kMaxPairs && "Too many texel pairs");

  const TextureFormatInfo &texture_format = GetTextureFormatInfo(test.format);

  SetCommonState();

  auto &stage = host_.GetTextureStage(0);
  stage.SetFormat(texture_format);
  stage.SetTextureDimensions(kTextureWidth, kTextureHeight);
  stage.SetImageDimensions(kTextureWidth, kTextureHeight);
  stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0, test.is_signed,
                  test.is_signed, test.is_signed, test.is_signed);
  host_.SetupTextureStages();

  if (test.is_signed) {
    // Output (t + 1) / 2 so that the full signed range of each channel is visible.
    const TestHost::ColorInput half(TestHost::SRC_ZERO, TestHost::MAP_HALFBIAS_NEGATE);
    host_.SetInputColorCombiner(0, TestHost::ColorInput(TestHost::SRC_TEX0, TestHost::MAP_SIGNED_IDENTITY), half, half,
                                TestHost::OneInput());
    host_.SetOutputColorCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
    host_.SetInputAlphaCombiner(0, TestHost::ZeroInput());
    host_.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_DISCARD);
    host_.SetFinalCombiner0Just(TestHost::SRC_R0);
    host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  }

  WriteTexture(texture_format, test.pairs, test.num_pairs, Identity);
  host_.PrepareDraw(0xFF202020);

  DrawTieGroup(texture_format, test.num_pairs, kTieGroupCols[0], kTieBandVEdge);
  DrawTieGroup(texture_format, test.num_pairs, kTieGroupCols[1], kTieBandVCenter);

  pb_printat(0, 0, (char *)"%s", test.name);
  pb_printat(1, 0, (char *)"TENT, CLAMP_TO_EDGE. Patch: u = 32 + k/256 texels");
  pb_printat(2, kTieGroupCols[0], (char *)"v=4n+2.0 (edge)");
  pb_printat(2, kTieGroupCols[1], (char *)"v=4n+1.5 (center)");
  pb_printat(kTieOffsetRow, kLabelCol, (char *)"Texels L|R   k:");
  for (int col : kTieGroupCols) {
    for (uint32_t i = 0; i < std::size(kTieOffsets); ++i) {
      const int offset = kTieOffsets[i];
      pb_printat(kTieOffsetRow, col + kTiePatchColStep * static_cast<int>(i), (char *)"%c%d",
                 offset < 0 ? '-' : (offset > 0 ? '+' : ' '), offset < 0 ? -offset : offset);
    }
  }
  for (uint32_t pair_index = 0; pair_index < test.num_pairs; ++pair_index) {
    const auto &pair = test.pairs[pair_index];
    const int row = kTieFirstPairRow + static_cast<int>(pair_index);
    if (texture_format.xbox_bpp == 16) {
      pb_printat(row, kLabelCol, (char *)"%04X|%04X", pair.left, pair.right);
    } else {
      pb_printat(row, kLabelCol, (char *)"%08X|%08X", pair.left, pair.right);
    }
  }
  pb_printat(12, 0, (char *)"Fmt: 0x%02X %s (%s)", texture_format.xbox_format, texture_format.name,
             texture_format.xbox_linear ? "Linear" : "Swizzled");
  pb_printat(13, 0, (char *)"Signed channels: %s", test.is_signed ? "A R G B" : "none");
  if (test.is_signed) {
    pb_printat(14, 0, (char *)"rgb: (tex.rgb + 1) / 2  out alpha: 1");
  } else {
    pb_printat(14, 0, (char *)"rgb: tex.rgb  out alpha: 1");
  }
  pb_printat(15, 0, (char *)"n: pair index. k=0: both texels weighted 1/2");
  pb_draw_text_screen();

  FinishDraw(test.name);
}

void TextureFilterTests::TestConvolution2DKernel(const char *name, uint32_t texel_x, uint32_t texel_y) {
  static constexpr uint32_t kSize = 16;
  // Sample offsets from the center of the impulse texel, in quarter texels.
  static constexpr int kOffsets[] = {-6, -4, -2, -1, 0, 1, 2, 4, 6};
  static constexpr float kQuadSize = 20.f;
  // Each grid column spans three text columns so that its label sits directly above it.
  static constexpr int kTextColumnsPerQuad = 3;
  static constexpr int kGridFirstTextRow = 3;
  static constexpr int kGridTextColumns[] = {4, 34};
  static constexpr int kRowLabelTextColumns[] = {0, 31};
  static constexpr const char *kKernelLabels[] = {"K_QUINCUNX", "K_GAUSSIAN_3"};
  static constexpr TextureStage::ConvolutionKernel kKernels[] = {TextureStage::K_QUINCUNX, TextureStage::K_GAUSSIAN_3};
  static constexpr float kZ = 0.f;

  SetCommonState();

  auto &stage = host_.GetTextureStage(0);
  stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
  stage.SetTextureDimensions(kSize, kSize);
  stage.SetImageDimensions(kSize, kSize);

  {
    static uint32_t texels[kSize * kSize];
    for (auto &texel : texels) {
      texel = 0xFF000000;
    }
    texels[texel_y * kSize + texel_x] = 0xFFFFFFFF;

    // Wait for any pending draws that may reference the current texture contents.
    host_.PBKitBusyWait();
    swizzle_rect(reinterpret_cast<const uint8_t *>(texels), kSize, kSize, host_.GetTextureMemoryForStage(0), kSize * 4,
                 4);
  }

  host_.PrepareDraw(0xFE303030);

  auto texel_coordinate = [](uint32_t texel, int offset) {
    return (static_cast<float>(texel) + 0.5f + static_cast<float>(offset) / 4.f) / static_cast<float>(kSize);
  };

  for (uint32_t k = 0; k < std::size(kKernels); ++k) {
    stage.SetFilter(0, kKernels[k], TextureStage::MIN_CONVOLUTION_2D_LOD0, TextureStage::MAG_CONVOLUTION_2D_LOD0);
    host_.SetupTextureStages();

    for (uint32_t row = 0; row < std::size(kOffsets); ++row) {
      const float t = texel_coordinate(texel_y, kOffsets[row]);
      const float top = TextRowY(kGridFirstTextRow + static_cast<int>(row));
      for (uint32_t col = 0; col < std::size(kOffsets); ++col) {
        const float s = texel_coordinate(texel_x, kOffsets[col]);
        const float left = TextColX(kGridTextColumns[k] + kTextColumnsPerQuad * static_cast<int>(col));
        host_.Begin(TestHost::PRIMITIVE_QUADS);
        host_.SetTexCoord0(s, t);
        host_.SetVertex(left, top, kZ);
        host_.SetVertex(left + kQuadSize, top, kZ);
        host_.SetVertex(left + kQuadSize, top + kQuadSize, kZ);
        host_.SetVertex(left, top + kQuadSize, kZ);
        host_.End();
      }
    }
  }

  pb_printat(0, 0, (char *)"%s", name);
  for (uint32_t k = 0; k < std::size(kKernels); ++k) {
    pb_printat(1, kGridTextColumns[k], (char *)"%s", kKernelLabels[k]);
    for (uint32_t i = 0; i < std::size(kOffsets); ++i) {
      pb_printat(2, kGridTextColumns[k] + kTextColumnsPerQuad * static_cast<int>(i), (char *)"%2d", kOffsets[i]);
      pb_printat(kGridFirstTextRow + static_cast<int>(i), kRowLabelTextColumns[k], (char *)"%2d", kOffsets[i]);
    }
  }
  pb_printat(13, 0, (char *)"One white texel; quad = its weight at offset dx,dy");
  pb_printat(14, 0, (char *)"dx (columns), dy (rows) from the texel center");
  pb_printat(15, 0, (char *)"Offsets in 1/4 texels");
  pb_draw_text_screen();

  FinishDraw(name);
}

/**
 * @tc TallCopyRows
 *   Copies a 64 x 480 linear A8R8G8B8 texture to the screen one texel per pixel, in six 64-pixel wide columns that
 *   cover every screen row (y 0 to 480). Each texel encodes its row: red = row & 0xFF, green = row >> 8, blue = 255 on
 *   odd rows and 0 on even rows. Each column draws one quad whose top edge has texture coordinate v = v0 (so v = y + v0
 *   + 0.5 at the centre of screen row y) and whose bottom edge has v = v0 + 480. The first five columns point sample
 *   (MAG_BOX_LOD0) with v0 = 0 (sample points on texel centres), -0.5 + 1/16 and -0.5 + 1/64 (1/16 and 1/64 of a texel
 *   below the top edge of texel y, so any upward error moves them into texel y - 1), and +0.5 - 1/16 and +0.5 - 1/64
 *   (1/16 and 1/64 of a texel above the bottom edge, so any downward error moves them into texel y + 1). The sixth
 *   column filters bilinearly (MAG_TENT_LOD0) with v0 = 0, where an error of e texels shows as a blue value about
 *   255 * e away from 0 or 255. The labels give v0. The image is read back after drawing; below each label the page
 *   prints the first screen row ("y") whose pixel at the column centre sampled a row other than y (point sampled
 *   columns, with "r" the row it sampled) or whose blue is more than 2 away from 0 or 255 (bilinear, with "b" the blue
 *   value there), or "none". The text covers screen rows 25 to 115 of the image.
 *   On hardware every column reads "none". Every pixel of the five point sampled columns holds exactly the texel of
 *   its own row, so the sample point never moves by 1/64 of a texel in either direction over the 480 rows. In the
 *   bilinear column red and green always match the row, and blue is 0 or 255 or at most 1 away from it (even rows 1,
 *   odd rows 254): such pixels fill most of rows 1 to about 230, become sparse below that, and do not occur below
 *   row 345, where every pixel is exact.
 */
void TextureFilterTests::TestTallCopyRows() {
  static constexpr uint32_t kWidth = 64;
  static constexpr uint32_t kHeight = 480;
  struct Column {
    float v_offset;
    bool bilinear;
    const char *label;
  };
  static constexpr Column kColumns[] = {
      {0.f, false, "0"},
      {-0.5f + 1.f / 16.f, false, "-.5+1/16"},
      {-0.5f + 1.f / 64.f, false, "-.5+1/64"},
      {0.5f - 1.f / 16.f, false, "+.5-1/16"},
      {0.5f - 1.f / 64.f, false, "+.5-1/64"},
      {0.f, true, "bilin 0"},
  };

  SetCommonState();
  host_.PrepareDraw(0xFF000000);

  host_.PBKitBusyWait();
  auto texels = reinterpret_cast<uint32_t *>(host_.GetTextureMemoryForStage(0));
  for (uint32_t y = 0; y < kHeight; ++y) {
    for (uint32_t x = 0; x < kWidth; ++x) {
      texels[y * kWidth + x] = 0xFF000000 | ((y & 0xFF) << 16) | ((y >> 8) << 8) | ((y & 1) ? 0xFF : 0x00);
    }
  }

  auto &stage = host_.GetTextureStage(0);
  stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  stage.SetImageDimensions(kWidth, kHeight);

  static constexpr uint32_t kNumColumns = sizeof(kColumns) / sizeof(kColumns[0]);
  const float gap = (host_.GetFramebufferWidthF() - kWidth * kNumColumns) / static_cast<float>(kNumColumns + 1);
  auto column_left = [gap](uint32_t c) { return gap + (gap + kWidth) * static_cast<float>(c); };
  for (uint32_t c = 0; c < kNumColumns; ++c) {
    stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0,
                    kColumns[c].bilinear ? TextureStage::MAG_TENT_LOD0 : TextureStage::MAG_BOX_LOD0);
    host_.SetupTextureStages();
    const float left = column_left(c);
    const float v0 = kColumns[c].v_offset;
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.f, v0);
    host_.SetVertex(left, 0.f, 0.f, 1.f);
    host_.SetTexCoord0(kWidth, v0);
    host_.SetVertex(left + kWidth, 0.f, 0.f, 1.f);
    host_.SetTexCoord0(kWidth, v0 + kHeight);
    host_.SetVertex(left + kWidth, kHeight, 0.f, 1.f);
    host_.SetTexCoord0(0.f, v0 + kHeight);
    host_.SetVertex(left, kHeight, 0.f, 1.f);
    host_.End();
  }

  host_.PBKitBusyWait();
  auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  for (uint32_t c = 0; c < kNumColumns; ++c) {
    const uint32_t x = static_cast<uint32_t>(column_left(c)) + kWidth / 2;
    int first = -1;
    uint32_t row = 0;
    uint32_t blue = 0;
    for (uint32_t y = 0; y < kHeight && first < 0; ++y) {
      const uint32_t pixel = fb[y * pitch_pixels + x];
      row = ((pixel >> 16) & 0xFF) | (((pixel >> 8) & 0xFF) << 8);
      blue = pixel & 0xFF;
      const int blue_error = static_cast<int>(blue) - static_cast<int>((y & 1) ? 0xFFu : 0u);
      const bool expected = kColumns[c].bilinear ? blue_error >= -2 && blue_error <= 2 : row == y;
      if (!expected) {
        first = static_cast<int>(y);
      }
    }
    const int text_col = static_cast<int>((column_left(c) - 20.f) / 10.f);
    pb_printat(1, text_col, (char *)"%s", kColumns[c].label);
    if (first < 0) {
      pb_printat(2, text_col, (char *)"none");
    } else {
      pb_printat(2, text_col, (char *)"y %d", first);
      if (kColumns[c].bilinear) {
        pb_printat(3, text_col, (char *)"b %u", static_cast<unsigned>(blue));
      } else {
        pb_printat(3, text_col, (char *)"r %u", static_cast<unsigned>(row));
      }
    }
  }

  pb_printat(0, 0, (char *)"TallCopyRows: first wrong row y per column (v0)");
  pb_draw_text_screen();
  FinishDraw("TallCopyRows");
}
