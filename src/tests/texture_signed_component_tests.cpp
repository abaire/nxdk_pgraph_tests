#include "texture_signed_component_tests.h"

#include <SDL.h>
#include <pbkit/pbkit.h>

#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "shaders/perspective_vertex_shader_no_lighting.h"
#include "test_host.h"
#include "texture_format.h"
#include "texture_generator.h"
#include "vertex_buffer.h"
#include "xbox-swizzle/swizzle.h"

static int GenerateBlockTestSurface(SDL_Surface **surface, int width, int height);

struct BlendOp {
  const char *name;
  uint32_t value;
};

static constexpr struct BlendOp kBlendOps[] = {
    {"ADD", NV097_SET_BLEND_EQUATION_V_FUNC_ADD},
    {"SADD", NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED},
    {"SREVSUB", NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED},
};

static constexpr char kNegativeEncodingTest[] = "NegativeEncoding";
static constexpr char kFilterDomainTest[] = "FilterDomain";
static constexpr char kAlphaKillTest[] = "AlphaKill";
static constexpr char kColorKeyTest[] = "ColorKey";
static constexpr char kDotSTTest[] = "DotST";
static constexpr char kDotSTHiLoHemiTest[] = "DotSTHiLoHemi";
static constexpr char kDotSTHiLoHemiSignedTest[] = "DotSTHiLoHemiSigned";
static constexpr char kAlphaKillFilteredTest[] = "AlphaKillFiltered";
static constexpr char kColorKeyFilteredTest[] = "ColorKeyFiltered";
static constexpr char kBorderSignedTest[] = "BorderSigned";
static constexpr char kConvolutionDomainTest[] = "ConvolutionDomain";
static constexpr char kMipmapDomainTest[] = "MipmapDomain";
static constexpr char kPaletteSignedTest[] = "PaletteSigned";
static constexpr char kRenderToTextureTest[] = "RenderToTexture";
static constexpr char kBumpEnvDecodeTest[] = "BumpEnvDecode";
static constexpr char kBumpEnvFilteredTest[] = "BumpEnvFiltered";
static constexpr char kBumpEnvLuminanceTest[] = "BumpEnvLuminance";
static constexpr char kBumpEnvLuminanceYB16YA16Test[] = "BumpEnvLuminanceYB16YA16";
static constexpr char kFormatTestPrefix[] = "Fmt_";
static constexpr char kSigned16FilterTestPrefix[] = "SignedFilter_";

//! Formats exercised by TestFormat.
static constexpr uint32_t kSignedFormatTests[] = {
    NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y8,           NV097_SET_TEXTURE_FORMAT_COLOR_SZ_AY8,
    NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8,           NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8Y8,
    NV097_SET_TEXTURE_FORMAT_COLOR_SZ_G8B8,         NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R8B8,
    NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8,     NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R5G6B5,
    NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A1R5G5B5,     NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A4R4G4B4,
    NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5, NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y16,
    NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16,
};

//! Linear 16-bit-field formats exercised by TestSigned16Filter.
static constexpr uint32_t kSigned16FilterTests[] = {
    NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_Y16,
    NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_YB16YA16,
};

//! Width and height of the textures created by SetSolidTexture.
static constexpr uint32_t kSolidTextureSize = 16;

//! Color used to clear the framebuffer in tests where a killed texel must be distinguishable from any grey patch.
static constexpr uint32_t kKilledBackgroundColor = 0xFF00A000;

struct SignFlags {
  bool alpha;
  bool red;
  bool green;
  bool blue;
};

static constexpr SignFlags kNoSignFlags{false, false, false, false};
static constexpr SignFlags kRGBSignFlags{false, true, true, true};
static constexpr SignFlags kAlphaSignFlags{true, false, false, false};
static constexpr SignFlags kARGBSignFlags{true, true, true, true};

//! Returns the screen-space Y coordinate of the top of the given pbkit text row.
static constexpr float TextRowY(int row) { return 25.f + 25.f * static_cast<float>(row); }

//! Returns the screen-space X coordinate of the left of the given pbkit text column.
static constexpr float TextColX(int col) { return 20.f + 10.f * static_cast<float>(col); }

static void SetStageFilter(TextureStage &stage, const SignFlags &flags,
                           TextureStage::MinFilter min = TextureStage::MIN_BOX_LOD0,
                           TextureStage::MagFilter mag = TextureStage::MAG_BOX_LOD0,
                           TextureStage::ConvolutionKernel kernel = TextureStage::K_QUINCUNX) {
  stage.SetFilter(0, kernel, min, mag, flags.alpha, flags.red, flags.green, flags.blue);
}

/**
 * Initializes the test suite and creates test cases.
 *
 * Unless otherwise noted, the tests below render screen-space quads ("patches") using a passthrough vertex shader with
 * blending and alpha test disabled. Each patch samples a 16x16 texture on stage 0 in which every texel holds the same
 * raw value, using MIN_BOX_LOD0/MAG_BOX_LOD0 filtering. Combiner stage 0 reads the texture value `t` and writes R0
 * which is passed directly to the final combiner with alpha forced to 1. Three readouts are used:
 *   "h": (t + 1) / 2, computed as t * 0.5 + 0.5 using SIGNED_IDENTITY for t and ZERO with HALFBIAS_NEGATE for the
 *        0.5 constants.
 *   "+": max(0, t), computed using UNSIGNED_IDENTITY for t.
 *   "-": max(0, -t), computed using SIGNED_NEGATE for t.
 * When an alpha readout is used, t is the texel alpha replicated into RGB.
 *
 * @tc NegativeEncoding
 *   Renders a grid of patches. Each column uses an A8R8G8B8 texture whose four bytes all hold the value printed above
 *   the column (00, 01, 40, 7F, 80, 81, C0, FE, FF). Each row sets different sign flags and readout:
 *   U+: no channels signed, RGB "+" readout.
 *   S+, S-, Sh: R, G, and B signed, RGB "+", "-", and "h" readouts respectively.
 *   A+, A-, Ah: only alpha signed, alpha "+", "-", and "h" readouts respectively.
 *   A signed byte reads as its two's complement value times 2/255, and alpha behaves the same as RGB. The "+"
 *   readout gives 0, 2, 128, and 254 for 00, 01, 40, and 7F, and 0 for 80 through FF. The "-" readout gives 255, 254,
 *   128, 4, and 2 for 80, 81, C0, FE, and FF, and 0 for 00 through 7F. The "h" readout gives 128, 129, 192, 255, 0, 1,
 *   64, 126, and 127 across the columns. U+ reads each byte unchanged.
 *
 * @tc FilterDomain
 *   Renders horizontal bars that magnify two adjacent texels using MIN_TENT_LOD0/MAG_TENT_LOD0 filtering. The texture
 *   is a 16x4 LU_IMAGE_A8R8G8B8 texture whose left 8 columns hold the left value of the pair in all four bytes and
 *   whose right 8 columns hold the right value. Each bar spans u = 7.5 (center of the last left texel) at its left
 *   edge to u = 8.5 (center of the first right texel) at its right edge with v = 2.0. Four value pairs are drawn
 *   (7F/81, FF/01, 80/7F, C0/40), each with three bars:
 *   U: no channels signed, RGB "h" readout.
 *   S: R, G, and B signed, RGB "h" readout.
 *   A: only alpha signed, alpha "h" readout.
 *   The S and A bars are identical, and each is a linear ramp between the signed values of its two texels: 7F/81 runs
 *   from 253 to 4, 80/7F from 2 to 252, C0/40 from 65 to 191, and FF/01 stays at 127-129 across the whole bar. The U
 *   bars are linear ramps between the unsigned values (e.g. C0/40 runs from 224 to 161).
 *
 * @tc AlphaKill
 *   Renders a grid of patches on a green background with texture alpha kill enabled or disabled. Each column uses an
 *   A8R8G8B8 texture with R, G, and B bytes of 0x40 and the alpha byte printed above the column (00, 01, 7F, 80, 81,
 *   FF). Every patch uses the alpha "h" readout. Rows:
 *   AK0 S: alpha kill disabled, alpha signed.
 *   AK1 U: alpha kill enabled, no channels signed.
 *   AK1 S: alpha kill enabled, alpha signed.
 *   Only the 00 column is killed, in both AK1 rows. Signed alpha bytes 80, 81, and FF, which read as negative, are not
 *   killed. With alpha kill disabled, the 00 patch is drawn.
 *
 * @tc ColorKey
 *   Renders a grid of patches on a green background with the stage 0 color key mode set to CKM_KILL_TEXEL. Each column
 *   is labeled TT/KK: the A8R8G8B8 texture holds TT in all four bytes and NV097_SET_COLOR_KEY_COLOR for stage 0 is set
 *   to KK in all four bytes (80/80, 7F/7F, FF/FF, 01/01, 80/00, FF/7F, 7F/FF, 80/81). Every patch uses the RGB "h"
 *   readout. Rows:
 *   U: no channels signed.
 *   RGB: R, G, and B signed.
 *   ARGB: all channels signed.
 *   In every row the texels whose bytes equal the key bytes (80/80, 7F/7F, FF/FF, 01/01) are killed and the others are
 *   drawn, so the sign flags do not change which texels match the key.
 *
 * @tc DotST
 *   Renders a grid of patches using PS_TEXTUREMODES_DOT_ST. Stage 0 is a 2D_PROJECTIVE A8R8G8B8 texture with red set
 *   to the value printed above the column (00, 01, 40, 7F, 80, 81, C0, FF), green and blue set to 0 and alpha set to
 *   FF. Stage 1 is DOT_PRODUCT with constant texture coordinates (1, 0, 0, 1). Stage 2 is DOT_ST with constant texture
 *   coordinates (-1, 0, 0, 1) and samples a 256x256 swizzled A8R8G8B8 texture whose texel (x, y) has red = x,
 *   green = y, blue = 0, using point sampling and clamp to edge. The final combiner outputs stage 2's RGB. Rows pair
 *   each NV097_SET_DOT_RGBMAPPING value applied to all stages (01 = 0x000 zero_to_one, D3 = 0x111 minus1_to_1_d3d,
 *   GL = 0x222 minus1_to_1_gl, -1 = 0x333 minus1_to_1) with RSIGNED clear (U) or set (S) on stage 0.
 *   For every mapping the U and S rows are identical, so RSIGNED on stage 0 does not change the dot product input. For
 *   example, with zero_to_one both rows read red 0, 1, 64, 127, 128, 129, 192, and 255.
 *
 * @tc DotSTHiLoHemi
 *   Renders a grid of patches using PS_TEXTUREMODES_DOT_ST with NV097_SET_DOT_RGBMAPPING 0x077
 *   (dotmap_hilo_hemisphere for stages 1, 2, and 3). Stage 0 is a 2D_PROJECTIVE 16x16 texture whose texels are all the
 *   32-bit word HHHHLLLL, with HHHH and LLLL printed above each column (0000/0000, 1234/5678, EDCC/A988, 4000/C000,
 *   7FFF/0000, 0000/8001, 8000/8000, FFFF/FFFF). Rows 3-6 use a swizzled A8R8G8B8 texture (HHHH in the alpha and red
 *   bytes, LLLL in the green and blue bytes) and rows 7-10 use SZ_YB_16_YA_16 (HHHH in YB, LLLL in YA). No sign flags
 *   are set on stage 0. Stage 2 is DOT_ST and samples a 256x256 swizzled A8R8G8B8 texture whose texel (x, y) has
 *   red = x, green = y, blue = 0, using point sampling and clamp to edge. The final combiner outputs stage 2's RGB.
 *   Stage 2's texture coordinates are (0, 0, 1, 1), so green shows the third component of the dot-mapped texel (Z).
 *   Stage 1's texture coordinates are (1, 0, 0, 1) for +H, (-1, 0, 0, 1) for -H, (0, 1, 0, 1) for +L, and
 *   (0, -1, 0, 1) for -L, so red shows the first (H) or second (L) component of the dot-mapped texel, or its negation.
 *   The ARGB and YBYA rows are identical. Green reads 255 for 0000/0000 and FFFF/FFFF, 185 for 1234/5678 and
 *   EDCC/A988, 181 for 4000/C000, 2 for 7FFF/0000 and 0000/8001, and 0 for 8000/8000. Red reads 36 for +H and 172 for
 *   +L with 1234/5678, and the same values for -H and -L with EDCC/A988; 128 for +H and -L with 4000/C000; 255 for +H
 *   with 7FFF/0000, -L with 0000/8001, and -H and -L with 8000/8000; and 0 elsewhere. HI and LO are read as signed
 *   16-bit values scaled to [-1, 1], and Z matches sqrt(1 - HI^2 - LO^2) except where one component is +-1 and the
 *   other is 0, which reads 2 rather than 0.
 *
 * @tc DotSTHiLoHemiSigned
 *   As DotSTHiLoHemi with ASIGNED, RSIGNED, GSIGNED, and BSIGNED set on stage 0. Every patch matches DotSTHiLoHemi:
 *   the sign flags do not change the HILO hemisphere input.
 *
 * @tc Fmt_Y8
 *   Renders a grid of patches using a swizzled 16x16 texture of the named format. Each column group uses texels in
 *   which every channel field holds one bit pattern, written MSB first for the field width: Z = all 0, P = 0 followed
 *   by all 1, N = 1 followed by all 0, Q = 11 followed by all 0, F = all 1. The raw field values for each field width
 *   are printed at the bottom of the screen. Each group has two patches: the RGB "h" readout and the alpha "h"
 *   readout. Rows set no sign flags (none), only alpha (A), only red (R), only green (G), only blue (B), or all four
 *   (ARGB).
 *   Each flag changes only its own output channel: with only R, G, or B signed, the replicated luminance reads signed
 *   in that channel and unsigned in the other two (e.g. N reads 0,192,192 in the R row). The ARGB row reads 128, 255,
 *   0, 64, and 127 for Z, P, N, Q, and F. The texture's alpha is 1.0 and reads 255 unsigned and 127 with alpha
 *   signed, matching a signed FF byte.
 *
 * @tc Fmt_AY8
 *   As Fmt_Y8 with SZ_AY8.
 *   As in Fmt_Y8, each flag changes only its own channel. The alpha patches read 128, 192, 192, 224, and 255 unsigned
 *   and 128, 255, 0, 64, and 127 with alpha signed.
 *
 * @tc Fmt_A8
 *   As Fmt_Y8 with SZ_A8.
 *   The texture's RGB is 1.0 and reads 255 unsigned and 127 in each signed channel, matching a signed FF byte. The
 *   alpha patches read 128, 255, 0, 64, and 127 with alpha signed.
 *
 * @tc Fmt_A8Y8
 *   As Fmt_Y8 with SZ_A8Y8. Both bytes of each texel hold the same 8-bit pattern.
 *   Each flag changes only its own channel, and signed channels read as in Fmt_AY8.
 *
 * @tc Fmt_G8B8
 *   As Fmt_Y8 with SZ_G8B8. Both bytes of each texel hold the same 8-bit pattern.
 *   Each flag changes only its own channel, and signed channels read as in Fmt_AY8.
 *
 * @tc Fmt_R8B8
 *   As Fmt_Y8 with SZ_R8B8. Both bytes of each texel hold the same 8-bit pattern.
 *   Each flag changes only its own channel, and signed channels read as in Fmt_AY8.
 *
 * @tc Fmt_X8R8G8B8
 *   As Fmt_Y8 with SZ_X8R8G8B8. All four bytes of each texel, including the X byte, hold the same 8-bit pattern.
 *   RGB reads as in Fmt_Y8. The alpha patches read 255 unsigned and 127 with alpha signed for every pattern.
 *
 * @tc Fmt_R5G6B5
 *   As Fmt_Y8 with SZ_R5G6B5. The 5-bit and 6-bit fields each hold the pattern for their own width.
 *   Each flag changes only its own channel. A signed field reads as the field expanded to 8 bits by repeating its high
 *   bits, taken as a signed byte: in the ARGB row, red and blue read 251, 4, and 70 for P, N, and Q (bytes 7B, 84,
 *   C6) and green reads 253, 2, and 67 (bytes 7D, 82, C3). Z reads 128 and F reads 127. Alpha reads 255 unsigned and
 *   127 with alpha signed.
 *
 * @tc Fmt_A1R5G5B5
 *   As Fmt_Y8 with SZ_A1R5G5B5. The 1-bit alpha field holds 0 for Z and P and 1 for N, Q, and F.
 *   RGB reads as the red and blue channels of Fmt_R5G6B5. Signed alpha reads 128 for a 0 bit and 127 for a 1 bit,
 *   matching signed 00 and FF bytes.
 *
 * @tc Fmt_A4R4G4B4
 *   As Fmt_Y8 with SZ_A4R4G4B4.
 *   Each flag changes only its own channel. Signed channels, including alpha, read 128, 247, 8, 76, and 127 for Z, P,
 *   N, Q, and F, matching the 4-bit field repeated into a byte (00, 77, 88, CC, FF) taken as a signed byte.
 *
 * @tc Fmt_DXT1
 *   As Fmt_Y8 with L_DXT1_A1R5G5B5. Every 4x4 block has color0 set to an R5G6B5 value built as in Fmt_R5G6B5, color1
 *   set to 0, and all indices set to 0.
 *   Each flag changes only its own channel. The ARGB row reads 251,252,250 for P, 3,0,2 for N, and 67,68,66 for Q,
 *   within 4 of Fmt_R5G6B5. Alpha reads 255 unsigned and 127 with alpha signed.
 *
 * @tc Fmt_Y16
 *   As Fmt_Y8 with SZ_Y16. Each texel holds the 16-bit pattern (Z = 0000, P = 7FFF, N = 8000, Q = C000, F = FFFF).
 *   Unsigned, red and alpha read 1.0, green reads the high byte and blue reads the low byte (e.g. P reads
 *   255,192,255). Each flag changes only its own channel and treats that channel as a signed byte: with G signed,
 *   green reads 128, 255, 0, 64, and 127 for Z, P, N, Q, and F; with B signed, blue reads 127 for P and F. Signed red
 *   and alpha read 127, matching a signed FF byte.
 *
 * @tc Fmt_R16B16
 *   As Fmt_Y8 with SZ_YB_16_YA_16. Both 16-bit fields of each texel hold the same 16-bit pattern as in Fmt_Y16.
 *   Unsigned, red and blue read the low byte and green and alpha read the high byte (e.g. P reads 255,192,255 with
 *   alpha 192). Each flag changes only its own channel and treats that channel as a signed byte: with ARGB signed, P
 *   reads 127,255,127 with alpha 255, N reads 128,0,128 with alpha 0, and Q reads 128,64,128 with alpha 64.
 *
 * @tc SignedFilter_Y16
 *   Renders horizontal bars that magnify two adjacent texels using MIN_TENT_LOD0/MAG_TENT_LOD0 filtering, as in
 *   FilterDomain, with a 32x4 LU_IMAGE_Y16 (0x35) texture. The left 16 columns hold the left 16-bit value of the pair
 *   and the right 16 columns hold the right value. Each bar spans u = 15.5 (center of the last left texel) at its left
 *   edge to u = 16.5 (center of the first right texel) at its right edge with v = 2.0. Five 16-bit value pairs are
 *   drawn (0000|0100, 0000|FFFF, 7FFF|8000, C000|4000, 5A3C|5A3C), each with three bars:
 *   U: no channels signed, RGB "h" readout.
 *   S: R, G, and B signed, RGB "h" readout.
 *   A: only alpha signed, alpha "h" readout.
 *   Green shows the high byte and blue the low byte. Red and alpha are constant: 255 in the U bars, 127 when signed.
 *   The U bars filter the unsigned 16-bit value, as in the Texture filter suite's Filter_Y16: in 0000|0100 blue ramps
 *   from 128 to 255 while green stays 128, and in C000|4000 green ramps from 224 to 161 while blue alternates between
 *   128 and 192.
 *   The S bars filter the 16-bit value as a signed 16-bit integer, then read each of its bytes as a signed byte:
 *   0000|0100: green stays 128; blue ramps from 129 to 255 over the left half, drops to 1 at the middle, and ramps to
 *   126.
 *   0000|FFFF (0 to -1): green and blue are 128 on the left half and 127 on the right half.
 *   7FFF|8000 (32767 to -32768): green ramps smoothly from 254 to 2 through 128 at the middle; blue is 127 on the left
 *   half and 128 on the right half.
 *   C000|4000 (-16384 to 16384): green ramps smoothly from 64 to 191 through 127-128 at the middle; blue alternates
 *   between 0 and 128 along the bar.
 *   5A3C|5A3C: constant 127, 218, 188.
 *   The A bars are constant 127.
 *
 * @tc SignedFilter_R16B16
 *   As SignedFilter_Y16, with a 32x4 LU_IMAGE_YB16YA16 (0x36) texture in which every texel holds the 16-bit value in
 *   both YA (bits 0-15) and YB (bits 16-31).
 *   Red and blue show the low byte and green and alpha the high byte. The U and S bars match the green and blue
 *   channels of SignedFilter_Y16 in every channel, with red equal to blue. The A bars, with only alpha signed, match
 *   the S bars' green channel: YB is filtered as a signed 16-bit integer with only its high byte's flag set (e.g.
 *   0000|FFFF is 128 then 127, and 7FFF|8000 ramps smoothly from 254 to 2).
 *
 * @tc AlphaKillFiltered
 *   Renders horizontal bars on a green background with texture alpha kill enabled and MIN_TENT_LOD0/MAG_TENT_LOD0
 *   filtering that magnify two adjacent texels as in FilterDomain. The texture is a 16x4 LU_IMAGE_A8R8G8B8 texture
 *   whose left 8 columns hold the left alpha of the pair in the alpha byte and whose right 8 columns hold the right
 *   alpha, with 40 in the R, G, and B bytes. Each bar is 400 pixels wide starting at x = 100 and spans u = 7.5 at its
 *   left edge to u = 8.5 at its right edge with v = 2.0, so the pixel at x = 100 + i samples u = 7.5 + (i + 0.5) / 400.
 *   Every bar uses the alpha "h" readout. Six alpha pairs are drawn (01/FF, 7F/81, 00/00, 00/80, 80/00, 00/7F), each
 *   with two bars:
 *   U: no channels signed.
 *   S: only alpha signed.
 *   Tick labels below the bars mark 0, 25, 50, 75, and 100 percent of the bar width.
 *   Both 00/00 bars are fully killed. 01/FF U is not killed; 01/FF S is killed from x = 202 to 401, the middle half
 *   of the bar. 7F/81 U is not killed; 7F/81 S is killed at x = 300 and 301. 00/80 is killed at x = 100-101 (U) and
 *   100-102 (S), 00/7F at x = 100-102 in both bars, and 80/00 only at x = 498-499 in the S bar. The surviving pixels
 *   show the filtered alpha.
 *
 * @tc ColorKeyFiltered
 *   Renders horizontal bars on a green background with the stage 0 color key mode set to CKM_KILL_TEXEL and
 *   MIN_TENT_LOD0/MAG_TENT_LOD0 filtering that magnify two adjacent texels as in FilterDomain. The texture is a 16x4
 *   LU_IMAGE_A8R8G8B8 texture whose left 8 columns hold the left value of the case in all four bytes and whose right 8
 *   columns hold the right value. NV097_SET_COLOR_KEY_COLOR for stage 0 is set to the key of the case in all four
 *   bytes. Each bar is 400 pixels wide starting at x = 170 and spans u = 7.5 at its left edge to u = 8.5 at its right
 *   edge with v = 2.0. Every bar uses the RGB "h" readout. Four cases are drawn, labeled LL/RR Kkk (80/40 K80,
 *   40/80 K80, 00/FF K80, FF/01 K00), each with three bars:
 *   U: no channels signed.
 *   RGB: R, G, and B signed.
 *   ARGB: all channels signed.
 *   Tick labels below the bars mark 0, 25, 50, 75, and 100 percent of the bar width.
 *   The result is the same for all three sign settings. The 80/40 K80 bars are fully killed. The 40/80 K80 bars are
 *   killed except at x = 170 and 171. The 00/FF K80 and FF/01 K00 bars are not killed anywhere, although their
 *   filtered values pass through the key (U rows run from 128 to 255 and from 255 to 129).
 *
 * @tc BorderSigned
 *   Renders horizontal bars magnifying the left edge of a 16x4 LU_IMAGE_A8R8G8B8 texture whose texels all hold 40 in
 *   every byte, using the address mode BORDER for U and V and NV097_SET_TEXTURE_BORDER_COLOR as the border source. The
 *   border color holds the value printed at the left of each bar (00, 7F, 80, FF) in all four bytes. Each bar spans
 *   u = -1.5 at its left edge to u = 1.5 at its right edge with v = 2.0, so the texture edge is at the middle of the
 *   bar. The bars in the left group are 240 pixels wide starting at x = 70 and use MIN_BOX_LOD0/MAG_BOX_LOD0. The bars
 *   in the right group are 240 pixels wide starting at x = 380 and use MIN_TENT_LOD0/MAG_TENT_LOD0. Rows per border
 *   value:
 *   U: no channels signed, RGB "h" readout.
 *   S: R, G, and B signed, RGB "h" readout.
 *   A: only alpha signed, alpha "h" readout.
 *   The texel side reads 160 (U) and 192 (S, A). The border side reads as follows, with S and A identical:
 *   border 00: 128 (U), 0 (S, A); border 7F: 192 (U), 127 (S, A); border 80: 192 (U), 128 (S, A); border FF: 255 in
 *   all rows. With TENT the bars ramp linearly between the border and texel values over the middle 100 pixels (e.g.
 *   border 00 S reads 0, 37, 97, 157, 192 at x = 450, 475, 500, 525, 550).
 *
 * @tc ConvolutionDomain
 *   Renders horizontal bars magnifying the edge between two halves of a 16x16 swizzled SZ_A8R8G8B8 texture whose left
 *   8 columns hold the left value of the pair in all four bytes and whose right 8 columns hold the right value. Each
 *   bar is 400 pixels wide starting at x = 120 and spans u = 5.5 / 16 at its left edge to u = 10.5 / 16 at its right
 *   edge with v = 0.5. Every bar uses the RGB "h" readout. Two value pairs are drawn (7F/81, C0/40), each with five
 *   bars:
 *   Q U: MIN_CONVOLUTION_2D_LOD0 and MAG_CONVOLUTION_2D_LOD0 with K_QUINCUNX, no channels signed.
 *   Q S: as Q U with R, G, and B signed.
 *   G U: as Q U with K_GAUSSIAN_3.
 *   G S: as G U with R, G, and B signed.
 *   T S: MIN_TENT_LOD0 and MAG_TENT_LOD0 with R, G, and B signed.
 *   Tick labels below the bars mark u = 5.5, 7.5, 8.0, and 10.5.
 *   The quincunx and gaussian bars are identical. Each shows four flat 80 pixel steps; reading at x = 160, 280, 360,
 *   and 480: 7F/81 U 192, 192, 193, 193; 7F/81 S 255, 192, 65, 1; C0/40 U 224, 208, 176, 160; C0/40 S 64, 96, 160,
 *   192. The T S bars switch between the two signed texel values around x = 320 (7F/81: 255 to 1; C0/40: 64 to 192).
 *
 * @tc MipmapDomain
 *   Renders a grid of 64x44 pixel patches sampling a 64x64 swizzled A8R8G8B8 texture with 7 mip levels, using
 *   MIN_TENT_TENT_LOD and MAG_TENT_LOD0. Every texel of a level holds one value in all four bytes: C0 for level 0
 *   (64x64), 40 for level 1, 7F for level 2, 81 for level 3, and 00 for levels 4 through 6. The texture coordinates
 *   map texels to pixels 1:1 (u = 0 to 1 across the patch, v = 0 to 44 / 64 down the patch). Each column sets the LOD
 *   bias to the value printed above it (0, 0.25, 0.5, 0.75, 1). Rows:
 *   U: no channels signed, RGB "h" readout.
 *   S: R, G, and B signed, RGB "h" readout.
 *   A: only alpha signed, alpha "h" readout.
 *   Across the LOD bias columns, U reads 224, 208, 192, 176, and 160 and both S and A read 64, 96, 128, 160, and 192.
 *
 * @tc PaletteSigned
 *   Renders patches using a swizzled 16x16 SZ_I8_A8R8G8B8 texture with a 32 entry palette. Palette entries 0 through 7
 *   hold 00, 01, 40, 7F, 80, 81, C0, and FF in all four bytes and the remaining entries are 0. In the top grid each
 *   column uses a texture in which every texel is the index of the entry printed above the column. The rows set no sign
 *   flags (U), R, G, and B signed (S), or only alpha signed (A), using the RGB "h" readout for U and S and the alpha
 *   "h" readout for A. The three bars at the bottom magnify two adjacent texels as in FilterDomain using
 *   MIN_TENT_LOD0/MAG_TENT_LOD0 and the same sign flags and readouts as the grid rows. The texture holds index 3 (7F)
 *   in its left 8 columns and index 5 (81) in its right 8 columns. Each bar is 400 pixels wide starting at x = 100 and
 *   spans u = 7.5 / 16 at its left edge to u = 8.5 / 16 at its right edge with v = 0.5.
 *   The grid matches NegativeEncoding for the same values: U reads 128, 129, 160, 192, 192, 193, 224, and 255 and both
 *   S and A read 128, 129, 192, 255, 0, 1, 64, and 127. The U bar stays at 192-193. The S and A bars are linear ramps
 *   from 254 to 2, reading 254, 192, 128, 65, and 2 at x = 102, 200, 300, 400, and 498.
 *
 * @tc RenderToTexture
 *   Renders horizontal bars magnifying two adjacent texels of a 32x16 texture whose left 16 columns hold 7F in all four
 *   bytes and whose right 16 columns hold 81, using MIN_TENT_LOD0/MAG_TENT_LOD0. Each bar is 400 pixels wide starting
 *   at x = 120 and spans the centers of the last left texel and the first right texel at the vertical center of the
 *   texture. The texture memory is cleared to 0 before each render. The texture is produced in one of three ways,
 *   with three bars per way:
 *   CPU L: written by the CPU to a linear LU_IMAGE_A8R8G8B8 texture.
 *   RTT L: two flat colored quads rendered with blending disabled into a linear A8R8G8B8 surface that is then sampled
 *   as an LU_IMAGE_A8R8G8B8 texture.
 *   RTT S: as RTT L rendered into a swizzled A8R8G8B8 surface with a Z24S8 zeta buffer, sampled as an SZ_A8R8G8B8
 *   texture.
 *   Rows per way:
 *   U: no channels signed, RGB "h" readout.
 *   S: R, G, and B signed, RGB "h" readout.
 *   A: only alpha signed, alpha "h" readout.
 *   All three ways give the same bars. U stays at 192-193; S and A are linear ramps reading 254, 192, 128, 65, and 2 at
 *   x = 122, 220, 320, 420, and 518.
 *
 * @tc BumpEnvDecode
 *   Renders patches using PS_TEXTUREMODES_BUMPENVMAP on stage 1 with a constant texture coordinate of
 *   (128.5, 128.5) / 256, NV097_SET_TEXTURE_SET_BUMP_ENV_SCALE of 1 and NV097_SET_TEXTURE_SET_BUMP_ENV_OFFSET of 0.
 *   Stage 0 is a swizzled 16x16 A8R8G8B8 texture in which one byte holds a test value, the other color bytes are 0 and
 *   alpha is FF, using point sampling. Stage 1 is a 256x256 swizzled A8R8G8B8 texture whose texel (x, y) has red = x,
 *   green = y, blue = 0, using point sampling and clamp to edge. Every patch outputs stage 1 unmodified.
 *   NV097_SET_TEXTURE_SET_BUMP_ENV_MAT is 0.25 on the diagonal (mat00 and mat11) and 0 elsewhere.
 *   Each column uses the value printed above it (00, 01, 40, 7F, 80, 81, C0, FF). Rows:
 *   B u: value in B, no channels signed.
 *   B s: value in B, only B signed.
 *   G u: value in G, no channels signed.
 *   G s: value in G, only G signed.
 *   Green reads 128 in every patch. The B u, B s, G u, and G s rows are identical, with red reading 128, 129, 160, 192,
 *   64, 65, 96, and 128 across the columns, so the lookup moves along x by half the column value taken as a signed
 *   byte, whether or not the channel is signed.
 *
 * @tc BumpEnvFiltered
 *   Renders horizontal bars using PS_TEXTUREMODES_BUMPENVMAP on stage 1 with a constant stage 1 texture coordinate of
 *   (128.5, 128.5) / 256, NV097_SET_TEXTURE_SET_BUMP_ENV_SCALE of 1 and NV097_SET_TEXTURE_SET_BUMP_ENV_OFFSET of 0.
 *   Stage 0 is a 16x4 LU_IMAGE_A8R8G8B8 texture using MIN_TENT_LOD0/MAG_TENT_LOD0 whose left 8 columns hold the left
 *   value of the pair and whose right 8 columns hold the right value, in one byte, with the other color bytes 0 and
 *   alpha FF. Each bar is 240 pixels wide and spans u = 7.5 (center of the last left texel) at its left edge to
 *   u = 8.5 (center of the first right texel) at its right edge with v = 2.0, so the pixel at x = left + i samples
 *   u = 7.5 + (i + 0.5) / 240. Stage 1 is a 256x256 swizzled A8R8G8B8 texture whose texel (x, y) has red = x,
 *   green = y, blue = 0, using point sampling and clamp to edge. Every bar outputs stage 1 unmodified.
 *   Bars in the left column start at x = 100, hold the pair in B, and set only mat00 of
 *   NV097_SET_TEXTURE_SET_BUMP_ENV_MAT (m00 as passed to TextureStage::SetBumpEnv) to 0.25. Bars in the right column
 *   start at x = 360, hold the pair in G, and set only mat10 (m10) to 0.25. Six pairs are drawn (00/40, 7F/81, FF/01,
 *   80/7F, C0/40, 00/80), each with two rows:
 *   u: no channels signed.
 *   s: only B signed (left column) or only G signed (right column).
 *   The left column's red and the right column's green read the same values. The 00/40 rows ramp from 128 to 160 in
 *   both u and s. The s rows are linear ramps between the two values taken as signed bytes: 7F/81 runs from 192 to
 *   65, 80/7F from 64 to 191, C0/40 from 96 to 160, 00/80 from 128 down to 65, and FF/01 stays at 128-129. The u rows
 *   ramp between the two values taken as unsigned bytes and wrap where the ramp crosses 80: 7F/81 reads 192 at the
 *   left end and 64-65 from about a quarter of the way along; FF/01 falls from 128 to 64 at the middle, then reads 176
 *   and falls to 129; 80/7F reads 64 for the left half and 192 for the right half; C0/40 falls from 96 to 64 at the
 *   middle, then reads 184 and falls to 161; 00/80 rises from 128 to 184 and reads 64 at the right end.
 *
 * @tc BumpEnvLuminance
 *   Renders a grid of patches using PS_TEXTUREMODES_BUMPENVMAP_LUM on stage 1 with a constant texture coordinate of
 *   (0.5, 0.5), a bump environment matrix of all zeros, and stage 1 sampling a solid white 256x256 A8R8G8B8 texture.
 *   Stage 0 is a swizzled A8R8G8B8 texture with R set to the value printed above the column (00, 01, 40, 7F, 80, 81,
 *   C0, FF), B and G set to 0 and alpha set to FF. Every patch outputs stage 1 unmodified. Rows set the stage 1
 *   NV097_SET_TEXTURE_SET_BUMP_ENV_SCALE and NV097_SET_TEXTURE_SET_BUMP_ENV_OFFSET to 1 and 0 (s1 o0) or 0.5 and 0.5
 *   (s.5 o.5) with no sign flags (U) or only RSIGNED (R) set on stage 0.
 *   The U and R rows are identical. s1 o0 reads 0, 1, 64, 127, 128, 129, 192, and 255 across the columns, and s.5 o.5
 *   reads 127, 128, 159, 191, 191, 192, 223, and 255.
 *
 * @tc BumpEnvLuminanceYB16YA16
 *   Renders a grid of patches using PS_TEXTUREMODES_BUMPENVMAP_LUM on stage 1 with a constant texture coordinate of
 *   (0.5, 0.5) for both stages and a bump environment matrix of all zeros. Stage 1 samples a solid 16x16 texture whose
 *   every 32-bit texel is 0xE15A7B26 (YB = E15A in the high 16 bits, YA = 7B26 in the low 16 bits; bytes 26, 7B, 5A,
 *   E1 in memory), using point sampling, clamp to edge, and no sign flags. Stage 0 is a swizzled 16x16 A8R8G8B8
 *   texture with no sign flags, R set to the value printed above the column group (00, 80, FF), B and G set to 0 and
 *   alpha set to FF. Each column group has two patches: stage 1's RGB ("RGB") and stage 1's alpha replicated into RGB
 *   ("A"), both read with UNSIGNED_IDENTITY and output alpha forced to 1. Rows:
 *   SZ s1 o0: stage 1 is SZ_YB_16_YA_16, NV097_SET_TEXTURE_SET_BUMP_ENV_SCALE 1 and
 *   NV097_SET_TEXTURE_SET_BUMP_ENV_OFFSET 0.
 *   SZ s.5 o.5: as SZ s1 o0 with scale 0.5 and offset 0.5.
 *   LU s1 o0: as SZ s1 o0 with stage 1 LU_IMAGE_YB16YA16.
 *   LU s.5 o.5: as LU s1 o0 with scale 0.5 and offset 0.5.
 *   The SZ and LU rows are identical. The A patches read E1 in every row and column. The RGB patches read 5A7B26
 *   (R = YB low byte, G = YA high byte, B = YA low byte) wherever scale * L + offset is 1 (FF column, and s.5 o.5 with
 *   L FF). Elsewhere each RGB byte is scaled individually: s1 o0 reads 000000 at L 00 and 2D3D13 at L 80; s.5 o.5 reads
 *   2D3D13 at L 00 and 435C1C at L 80.
 */
TextureSignedComponentTests::TextureSignedComponentTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Texture signed component tests", config) {
  auto add_test = [this](uint32_t texture_format, uint32_t signed_flags) {
    const TextureFormatInfo &texture_format_info = GetTextureFormatInfo(texture_format);
    std::string name = MakeTestName(texture_format_info, signed_flags);
    tests_[name] = [this, texture_format_info, signed_flags, name]() { Test(texture_format_info, signed_flags, name); };
  };

  for (auto i = 0; i <= 0x0F; ++i) {
    add_test(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8, i);
  }

  for (const auto &test_op : kBlendOps) {
    const TextureFormatInfo &texture_format_info = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8);
    std::string name = "txt_";
    name += texture_format_info.name;
    name += "_";
    name += test_op.name;
    tests_[name] = [this, name, texture_format_info, &test_op]() {
      TestGradients(name, texture_format_info, test_op.value);
    };
  }

  tests_[kNegativeEncodingTest] = [this]() { TestNegativeEncoding(kNegativeEncodingTest); };
  tests_[kFilterDomainTest] = [this]() { TestFilterDomain(kFilterDomainTest); };
  tests_[kAlphaKillTest] = [this]() { TestAlphaKill(kAlphaKillTest); };
  tests_[kColorKeyTest] = [this]() { TestColorKey(kColorKeyTest); };
  tests_[kDotSTTest] = [this]() { TestDotST(kDotSTTest); };
  tests_[kDotSTHiLoHemiTest] = [this]() { TestDotSTHiLoHemi(kDotSTHiLoHemiTest, false); };
  tests_[kDotSTHiLoHemiSignedTest] = [this]() { TestDotSTHiLoHemi(kDotSTHiLoHemiSignedTest, true); };
  tests_[kAlphaKillFilteredTest] = [this]() { TestAlphaKillFiltered(kAlphaKillFilteredTest); };
  tests_[kColorKeyFilteredTest] = [this]() { TestColorKeyFiltered(kColorKeyFilteredTest); };
  tests_[kBorderSignedTest] = [this]() { TestBorderSigned(kBorderSignedTest); };
  tests_[kConvolutionDomainTest] = [this]() { TestConvolutionDomain(kConvolutionDomainTest); };
  tests_[kMipmapDomainTest] = [this]() { TestMipmapDomain(kMipmapDomainTest); };
  tests_[kPaletteSignedTest] = [this]() { TestPaletteSigned(kPaletteSignedTest); };
  tests_[kRenderToTextureTest] = [this]() { TestRenderToTexture(kRenderToTextureTest); };
  tests_[kBumpEnvDecodeTest] = [this]() { TestBumpEnvDecode(kBumpEnvDecodeTest); };
  tests_[kBumpEnvFilteredTest] = [this]() { TestBumpEnvFiltered(kBumpEnvFilteredTest); };
  tests_[kBumpEnvLuminanceTest] = [this]() { TestBumpEnvLuminance(kBumpEnvLuminanceTest); };
  tests_[kBumpEnvLuminanceYB16YA16Test] = [this]() { TestBumpEnvLuminanceYB16YA16(kBumpEnvLuminanceYB16YA16Test); };

  for (auto format : kSignedFormatTests) {
    const TextureFormatInfo &texture_format_info = GetTextureFormatInfo(format);
    std::string name = kFormatTestPrefix;
    name += texture_format_info.name;
    tests_[name] = [this, name, texture_format_info]() { TestFormat(name, texture_format_info); };
  }

  for (auto format : kSigned16FilterTests) {
    const TextureFormatInfo &texture_format_info = GetTextureFormatInfo(format);
    std::string name = kSigned16FilterTestPrefix;
    name += texture_format_info.name;
    tests_[name] = [this, name, texture_format_info]() { TestSigned16Filter(name, texture_format_info); };
  }
}

void TextureSignedComponentTests::Initialize() {
  TestSuite::Initialize();
  CreateGeometry();
}

void TextureSignedComponentTests::ConfigureCommonState() {
  SetDefaultTextureFormat();
  for (auto i = 0; i < 4; ++i) {
    auto &stage = host_.GetTextureStage(i);
    stage.SetAlphaKillEnable(false);
    stage.SetColorKeyMode(TextureStage::CKM_DISABLE);
    host_.SetTextureStageEnabled(i, i == 0);
  }
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetShaderStageInput(0, 0);

  host_.ClearInputColorCombiners();
  host_.ClearInputAlphaCombiners();
  host_.ClearOutputColorCombiners();
  host_.ClearOutputAlphaCombiners();
  host_.SetCombinerControl(1);
  host_.SetInputColorCombiner(0, TestHost::SRC_TEX0, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_DIFFUSE,
                              false, TestHost::MAP_UNSIGNED_IDENTITY);
  host_.SetInputAlphaCombiner(0, TestHost::SRC_TEX0, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_DIFFUSE, true,
                              TestHost::MAP_UNSIGNED_IDENTITY);
  host_.SetOutputColorCombiner(0, TestHost::DST_R0);
  host_.SetOutputAlphaCombiner(0, TestHost::DST_R0);
  host_.SetFinalCombiner0Just(TestHost::SRC_R0);
  host_.SetFinalCombiner1Just(TestHost::SRC_R0, true);

  host_.SetBlend();
  host_.SetAlphaFunc(false, NV097_SET_ALPHA_FUNC_V_ALWAYS);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, 0);
  Pushbuffer::Push(NV097_SET_COLOR_KEY_COLOR, 0, 0, 0, 0);
  Pushbuffer::End();
}

void TextureSignedComponentTests::ConfigurePatchTestState() {
  ConfigureCommonState();
  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.SetBlend(false);
}

void TextureSignedComponentTests::CreateGeometry() {
  std::shared_ptr<VertexBuffer> buffer = host_.AllocateVertexBuffer(6);
  buffer->DefineBiTri(0, -0.75, 0.75, 0.75, -0.75, 0.1f);
  buffer->Linearize(static_cast<float>(host_.GetMaxTextureWidth()), static_cast<float>(host_.GetMaxTextureHeight()));
}

void TextureSignedComponentTests::Test(const TextureFormatInfo &texture_format, uint32_t signed_flags,
                                       const std::string &test_name) {
  ConfigureCommonState();

  auto shader =
      std::make_shared<PerspectiveVertexShaderNoLighting>(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetVertexShaderProgram(shader);

  host_.SetTextureFormat(texture_format);

  SDL_Surface *test_surface;
  int update_texture_result =
      GenerateBlockTestSurface(&test_surface, (int)host_.GetMaxTextureWidth(), (int)host_.GetMaxTextureHeight());
  ASSERT(!update_texture_result && "Failed to generate SDL surface");

  const bool signed_alpha = signed_flags & 0x01;
  const bool signed_red = signed_flags & 0x02;
  const bool signed_green = signed_flags & 0x04;
  const bool signed_blue = signed_flags & 0x08;

  auto &stage = host_.GetTextureStage(0);
  stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0, signed_alpha,
                  signed_red, signed_green, signed_blue);

  update_texture_result = host_.SetTexture(test_surface);
  SDL_FreeSurface(test_surface);
  ASSERT(!update_texture_result && "Failed to set texture");

  host_.PrepareDraw(0xFE202020);
  host_.DrawArrays();

  pb_print("%s    Signed: %s%s%s%s\n", test_name.c_str(), signed_alpha ? "A" : "", signed_red ? "R" : "",
           signed_green ? "G" : "", signed_blue ? "B" : "");
  pb_draw_text_screen();

  FinishDraw(test_name);
}

void TextureSignedComponentTests::TestGradients(const std::string &name, const TextureFormatInfo &texture_format,
                                                uint32_t blend_op) {
  ConfigureCommonState();

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  host_.SetTextureFormat(texture_format);

  static constexpr uint32_t kTextureSize = 256;
  auto setup_texture = [this](uint32_t mask, uint32_t alpha) {
    SDL_Surface *test_surface =
        SDL_CreateRGBSurfaceWithFormat(0, kTextureSize, kTextureSize, 32, SDL_PIXELFORMAT_ABGR8888);
    ASSERT(test_surface);
    ASSERT(!SDL_LockSurface(test_surface));

    auto texture_memory = reinterpret_cast<uint8_t *>(test_surface->pixels);
    uint32_t row[kTextureSize];
    for (uint32_t x = 0; x < kTextureSize; ++x) {
      uint32_t val = (x & 0xFF);
      uint32_t texture_value;
      if (mask == 0xFF000000) {
        texture_value = (val << 24) | 0xFFFFFF;
      } else {
        texture_value = ((alpha & 0xFF) << 24) | (((val << 16) | (val << 8) | val) & mask);
      }
      row[x] = texture_value;
    }

    for (uint32_t y = 0; y < kTextureSize; ++y) {
      memcpy(texture_memory, row, sizeof(row));
      texture_memory += sizeof(row);
    }
    SDL_UnlockSurface(test_surface);

    int update_texture_result = host_.SetTexture(test_surface);
    SDL_FreeSurface(test_surface);
    ASSERT(!update_texture_result && "Failed to set texture");
  };

  auto &stage = host_.GetTextureStage(0);

  host_.SetBlend(true, blend_op);
  host_.PrepareDraw(0xFF000000);
  GenerateRGBACheckerboard(pb_back_buffer(), 0, 0, host_.GetFramebufferWidth(), host_.GetFramebufferHeight(),
                           host_.GetFramebufferWidth() * 4, 0xFFFFFFFF, 0xFF7F7F7F, 12);
  constexpr uint32_t kMasks[] = {
      0xFF0000FF,
      0xFF00FF00,
      0xFFFF0000,
      0xFF000000,
  };

  auto draw = [this](float left, float top, float right, float bottom) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetDiffuse(1.0f, 1.0f, 1.0f, 1.0f);
    host_.SetVertex(left, top, 1.0f);

    host_.SetTexCoord0(1.0f, 0.0f);
    host_.SetVertex(right, top, 1.0f);

    host_.SetTexCoord0(1.0f, 1.0f);
    host_.SetVertex(right, bottom, 1.0f);

    host_.SetTexCoord0(0.0f, 1.0f);
    host_.SetVertex(left, bottom, 1.0f);
    host_.End();
  };

  const float h_start = floorf(static_cast<float>(host_.GetFramebufferWidth() % kTextureSize) * 0.5f);
  float left = h_start;
  float x_inc = kTextureSize;
  float top = 0.0f;
  float y_inc = host_.GetFramebufferHeightF() / 2.0f;
  const float row_inc = y_inc / 4.0f;

  for (auto mask : kMasks) {
    float right = left + x_inc;
    float bottom = top + row_inc;
    float section_top = top;
    float section_bottom = top + y_inc;

    for (auto alpha : {0xFF, 0x7F}) {
      setup_texture(mask, alpha);
      stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0);
      host_.SetupTextureStages();
      draw(left, top, right, bottom);

      top = bottom;
      bottom += row_inc;

      stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0,
                      mask == 0xFF000000, (mask & 0xFF) != 0, (mask & 0xFF00) != 0, (mask & 0xFF0000) != 0);
      host_.SetupTextureStages();
      draw(left, top, right, bottom);

      top = bottom;
      bottom += row_inc;
    }

    if (right >= host_.GetFramebufferWidthF() - h_start) {
      top = section_bottom;
      left = h_start;
    } else {
      left = right;
      top = section_top;
    }
  }

  pb_print("          %s\n", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);

  host_.SetBlend();
}

static TestHost::CombinerInput TextureInput(TestHost::CombinerSource source, bool alpha,
                                            TestHost::CombinerMapping mapping) {
  if (alpha) {
    return TestHost::AlphaInput(source, mapping);
  }
  return TestHost::ColorInput(source, mapping);
}

void TextureSignedComponentTests::SetReadoutCombiner(TestHost::CombinerSource source, bool alpha, Readout readout) {
  host_.SetCombinerControl(1);

  switch (readout) {
    case Readout::kHalfBias: {
      const TestHost::ColorInput half(TestHost::SRC_ZERO, TestHost::MAP_HALFBIAS_NEGATE);
      host_.SetInputColorCombiner(0, TextureInput(source, alpha, TestHost::MAP_SIGNED_IDENTITY), half, half,
                                  TestHost::OneInput());
    } break;

    case Readout::kPositive:
      host_.SetInputColorCombiner(0, TextureInput(source, alpha, TestHost::MAP_UNSIGNED_IDENTITY),
                                  TestHost::OneInput());
      break;

    case Readout::kNegative:
      host_.SetInputColorCombiner(0, TextureInput(source, alpha, TestHost::MAP_SIGNED_NEGATE), TestHost::OneInput());
      break;
  }

  host_.SetOutputColorCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
  host_.SetInputAlphaCombiner(0, TestHost::ZeroInput());
  host_.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_DISCARD);

  host_.SetFinalCombiner0Just(TestHost::SRC_R0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
}

void TextureSignedComponentTests::SetSolidTexture(const TextureFormatInfo &texture_format, const uint8_t *texel,
                                                  uint32_t texel_size) {
  // Wait for any pending draws that may reference the current texture contents.
  host_.PBKitBusyWait();

  const uint32_t total_bytes = kSolidTextureSize * kSolidTextureSize * texture_format.xbox_bpp / 8;
  auto texture_memory = host_.GetTextureMemoryForStage(0);
  for (uint32_t offset = 0; offset < total_bytes; offset += texel_size) {
    memcpy(texture_memory + offset, texel, texel_size);
  }

  auto &stage = host_.GetTextureStage(0);
  stage.SetFormat(texture_format);
  stage.SetTextureDimensions(kSolidTextureSize, kSolidTextureSize);
  stage.SetImageDimensions(kSolidTextureSize, kSolidTextureSize);
}

void TextureSignedComponentTests::SetEdgeTexture(uint32_t left_texel, uint32_t right_texel, uint32_t width,
                                                 uint32_t height) {
  // Wait for any pending draws that may reference the current texture contents.
  host_.PBKitBusyWait();

  auto texels = reinterpret_cast<uint32_t *>(host_.GetTextureMemoryForStage(0));
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      *texels++ = x < width / 2 ? left_texel : right_texel;
    }
  }

  auto &stage = host_.GetTextureStage(0);
  stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  stage.SetTextureDimensions(width, height);
  stage.SetImageDimensions(width, height);
}

void TextureSignedComponentTests::SetXYLookupTexture(uint32_t stage_index) {
  static constexpr uint32_t kLookupTextureSize = 256;

  host_.PBKitBusyWait();

  auto &stage = host_.GetTextureStage(stage_index);
  stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  stage.SetTextureDimensions(kLookupTextureSize, kLookupTextureSize);
  stage.SetImageDimensions(kLookupTextureSize, kLookupTextureSize);

  std::vector<uint32_t> lookup(kLookupTextureSize * kLookupTextureSize);
  auto texel = lookup.begin();
  for (uint32_t y = 0; y < kLookupTextureSize; ++y) {
    for (uint32_t x = 0; x < kLookupTextureSize; ++x) {
      *texel++ = 0xFF000000 | (x << 16) | (y << 8);
    }
  }
  swizzle_rect(reinterpret_cast<const uint8_t *>(lookup.data()), kLookupTextureSize, kLookupTextureSize,
               host_.GetTextureMemoryForStage(stage_index), kLookupTextureSize * 4, 4);
}

void TextureSignedComponentTests::DrawQuad(float left, float top, float right, float bottom, float u0, float v0,
                                           float u1, float v1) const {
  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetDiffuse(0xFFFFFFFF);
  host_.SetTexCoord0(u0, v0);
  host_.SetVertex(left, top, 1.f);
  host_.SetTexCoord0(u1, v0);
  host_.SetVertex(right, top, 1.f);
  host_.SetTexCoord0(u1, v1);
  host_.SetVertex(right, bottom, 1.f);
  host_.SetTexCoord0(u0, v1);
  host_.SetVertex(left, bottom, 1.f);
  host_.End();
}

void TextureSignedComponentTests::TestNegativeEncoding(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint8_t kValues[] = {0x00, 0x01, 0x40, 0x7F, 0x80, 0x81, 0xC0, 0xFE, 0xFF};

  struct Row {
    const char *label;
    SignFlags flags;
    bool alpha_readout;
    Readout readout;
  };
  static constexpr Row kRows[] = {
      {"U+", kNoSignFlags, false, Readout::kPositive},   {"S+", kRGBSignFlags, false, Readout::kPositive},
      {"S-", kRGBSignFlags, false, Readout::kNegative},  {"Sh", kRGBSignFlags, false, Readout::kHalfBias},
      {"A+", kAlphaSignFlags, true, Readout::kPositive}, {"A-", kAlphaSignFlags, true, Readout::kNegative},
      {"Ah", kAlphaSignFlags, true, Readout::kHalfBias},
  };

  static constexpr int kFirstPatchCol = 4;
  static constexpr int kColStride = 6;
  static constexpr float kPatchWidth = 52.f;
  static constexpr int kFirstPatchRow = 3;
  static constexpr int kRowStride = 2;
  static constexpr float kPatchHeight = 44.f;

  const auto &texture_format = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8);
  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  int col = kFirstPatchCol;
  for (auto value : kValues) {
    const uint8_t texel[4] = {value, value, value, value};
    SetSolidTexture(texture_format, texel, sizeof(texel));

    const float left = TextColX(col);
    int text_row = kFirstPatchRow;
    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, row.alpha_readout, row.readout);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kPatchWidth, top + kPatchHeight);
      text_row += kRowStride;
    }

    pb_printat(kFirstPatchRow - 1, col + 2, "%02X", value);
    col += kColStride;
  }

  int text_row = kFirstPatchRow;
  for (const auto &row : kRows) {
    pb_printat(text_row, 0, "%s", row.label);
    text_row += kRowStride;
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "U:no sign S:RGB A:A  +:max(0,t) -:max(0,-t) h:(t+1)/2");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestFilterDomain(const std::string &name) {
  ConfigurePatchTestState();

  struct Pair {
    uint8_t left;
    uint8_t right;
  };
  static constexpr Pair kPairs[] = {{0x7F, 0x81}, {0xFF, 0x01}, {0x80, 0x7F}, {0xC0, 0x40}};

  struct Row {
    const char *label;
    SignFlags flags;
    bool alpha_readout;
  };
  static constexpr Row kRows[] = {
      {"U", kNoSignFlags, false},
      {"S", kRGBSignFlags, false},
      {"A", kAlphaSignFlags, true},
  };

  static constexpr uint32_t kTextureWidth = 16;
  static constexpr uint32_t kTextureHeight = 4;
  static constexpr float kBarWidth = 250.f;
  static constexpr float kBarHeight = 20.f;
  // Texel-space coordinates of the centers of the last left texel and the first right texel.
  static constexpr float kLeftU = 7.5f;
  static constexpr float kRightU = 8.5f;
  static constexpr float kV = 2.f;

  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  for (uint32_t pair_index = 0; pair_index < sizeof(kPairs) / sizeof(kPairs[0]); ++pair_index) {
    const auto &pair = kPairs[pair_index];

    SetEdgeTexture(pair.left * 0x01010101, pair.right * 0x01010101, kTextureWidth, kTextureHeight);

    const int label_col = pair_index < 2 ? 0 : 31;
    const int title_row = 2 + 5 * static_cast<int>(pair_index & 1);
    const float left = TextColX(label_col + 3);

    pb_printat(title_row, label_col, "%02X/%02X", pair.left, pair.right);

    int text_row = title_row + 1;
    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, row.alpha_readout, Readout::kHalfBias);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kBarWidth, top + kBarHeight, kLeftU, kV, kRightU, kV);
      pb_printat(text_row, label_col, "%s", row.label);
      ++text_row;
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(12, 0, "Bars: left texel center to right texel center, TENT");
  pb_printat(13, 0, "U:no sign S:RGB signed A:A signed (alpha as grey)");
  pb_printat(14, 0, "Color: (t+1)/2");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestSigned16Filter(const std::string &name, const TextureFormatInfo &texture_format) {
  ConfigurePatchTestState();

  struct Pair {
    uint16_t left;
    uint16_t right;
  };
  static constexpr Pair kPairs[] = {
      {0x0000, 0x0100}, {0x0000, 0xFFFF}, {0x7FFF, 0x8000}, {0xC000, 0x4000}, {0x5A3C, 0x5A3C},
  };
  static constexpr uint32_t kNumPairs = sizeof(kPairs) / sizeof(kPairs[0]);
  static constexpr uint32_t kPairsPerColumn = 3;

  struct Row {
    const char *label;
    SignFlags flags;
    bool alpha_readout;
  };
  static constexpr Row kRows[] = {
      {"U", kNoSignFlags, false},
      {"S", kRGBSignFlags, false},
      {"A", kAlphaSignFlags, true},
  };

  // 32 texels keeps the linear pitch of the 16-bit format at 64 bytes.
  static constexpr uint32_t kTextureWidth = 32;
  static constexpr uint32_t kTextureHeight = 4;
  static constexpr float kBarWidth = 250.f;
  static constexpr float kBarHeight = 20.f;
  // Texel-space coordinates of the centers of the last left texel and the first right texel.
  static constexpr float kLeftU = 15.5f;
  static constexpr float kRightU = 16.5f;
  static constexpr float kV = 2.f;

  const bool two_fields = texture_format.xbox_bpp == 32;
  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  for (uint32_t pair_index = 0; pair_index < kNumPairs; ++pair_index) {
    const auto &pair = kPairs[pair_index];

    // Wait for any pending draws that may reference the current texture contents.
    host_.PBKitBusyWait();
    auto texture_memory = host_.GetTextureMemoryForStage(0);
    for (uint32_t y = 0; y < kTextureHeight; ++y) {
      for (uint32_t x = 0; x < kTextureWidth; ++x) {
        const uint16_t value = x < kTextureWidth / 2 ? pair.left : pair.right;
        if (two_fields) {
          const uint32_t texel = (static_cast<uint32_t>(value) << 16) | value;
          memcpy(texture_memory, &texel, sizeof(texel));
          texture_memory += sizeof(texel);
        } else {
          memcpy(texture_memory, &value, sizeof(value));
          texture_memory += sizeof(value);
        }
      }
    }
    stage.SetFormat(texture_format);
    stage.SetTextureDimensions(kTextureWidth, kTextureHeight);
    stage.SetImageDimensions(kTextureWidth, kTextureHeight);

    const int label_col = pair_index < kPairsPerColumn ? 0 : 31;
    const int title_row = 1 + 4 * static_cast<int>(pair_index % kPairsPerColumn);
    const float left = TextColX(label_col + 3);

    pb_printat(title_row, label_col, "%04X|%04X", pair.left, pair.right);

    int text_row = title_row + 1;
    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, row.alpha_readout, Readout::kHalfBias);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kBarWidth, top + kBarHeight, kLeftU, kV, kRightU, kV);
      pb_printat(text_row, label_col, "%s", row.label);
      ++text_row;
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(13, 0, "0x%02X %s. Bars: texel center to center, TENT", texture_format.xbox_format, texture_format.name);
  pb_printat(14, 0, "U:no sign S:RGB signed A:A signed (alpha as grey)");
  pb_printat(15, 0, "Color: (t+1)/2");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestAlphaKill(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint8_t kAlphaValues[] = {0x00, 0x01, 0x7F, 0x80, 0x81, 0xFF};
  static constexpr uint8_t kColorValue = 0x40;

  struct Row {
    const char *label;
    bool alpha_kill;
    SignFlags flags;
  };
  static constexpr Row kRows[] = {
      {"AK0 S", false, kAlphaSignFlags},
      {"AK1 U", true, kNoSignFlags},
      {"AK1 S", true, kAlphaSignFlags},
  };

  static constexpr int kFirstPatchCol = 7;
  static constexpr int kColStride = 9;
  static constexpr float kPatchWidth = 80.f;
  static constexpr int kFirstPatchRow = 3;
  static constexpr int kRowStride = 3;
  static constexpr float kPatchHeight = 60.f;

  const auto &texture_format = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8);
  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(kKilledBackgroundColor);

  int col = kFirstPatchCol;
  for (auto alpha : kAlphaValues) {
    const uint8_t texel[4] = {kColorValue, kColorValue, kColorValue, alpha};
    SetSolidTexture(texture_format, texel, sizeof(texel));

    const float left = TextColX(col);
    int text_row = kFirstPatchRow;
    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags);
      stage.SetAlphaKillEnable(row.alpha_kill);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, true, Readout::kHalfBias);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kPatchWidth, top + kPatchHeight);
      text_row += kRowStride;
    }

    pb_printat(kFirstPatchRow - 1, col + 3, "%02X", alpha);
    col += kColStride;
  }

  stage.SetAlphaKillEnable(false);
  host_.SetupTextureStages();

  int text_row = kFirstPatchRow;
  for (const auto &row : kRows) {
    pb_printat(text_row, 0, "%s", row.label);
    text_row += kRowStride;
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Texel RGB 40, A column. AK0/AK1: alphakill off/on");
  pb_printat(12, 0, "U: no sign  S: ASIGNED");
  pb_printat(13, 0, "Green: killed. Patch: (t.a+1)/2 as grey");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestColorKey(const std::string &name) {
  ConfigurePatchTestState();

  struct Column {
    uint8_t texel;
    uint8_t key;
  };
  static constexpr Column kColumns[] = {
      {0x80, 0x80}, {0x7F, 0x7F}, {0xFF, 0xFF}, {0x01, 0x01}, {0x80, 0x00}, {0xFF, 0x7F}, {0x7F, 0xFF}, {0x80, 0x81},
  };

  struct Row {
    const char *label;
    SignFlags flags;
  };
  static constexpr Row kRows[] = {
      {"U", kNoSignFlags},
      {"RGB", kRGBSignFlags},
      {"ARGB", kARGBSignFlags},
  };

  static constexpr int kFirstPatchCol = 5;
  static constexpr int kColStride = 7;
  static constexpr float kPatchWidth = 62.f;
  static constexpr int kFirstPatchRow = 4;
  static constexpr int kRowStride = 3;
  static constexpr float kPatchHeight = 60.f;

  const auto &texture_format = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8);
  auto &stage = host_.GetTextureStage(0);
  stage.SetColorKeyMode(TextureStage::CKM_KILL_TEXEL);

  host_.PrepareDraw(kKilledBackgroundColor);

  int col = kFirstPatchCol;
  for (const auto &column : kColumns) {
    const uint8_t texel[4] = {column.texel, column.texel, column.texel, column.texel};
    SetSolidTexture(texture_format, texel, sizeof(texel));

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_COLOR_KEY_COLOR, column.key * 0x01010101);
    Pushbuffer::End();

    const float left = TextColX(col);
    int text_row = kFirstPatchRow;
    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, false, Readout::kHalfBias);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kPatchWidth, top + kPatchHeight);
      text_row += kRowStride;
    }

    pb_printat(kFirstPatchRow - 1, col, "%02X/%02X", column.texel, column.key);
    col += kColStride;
  }

  stage.SetColorKeyMode(TextureStage::CKM_DISABLE);
  host_.SetupTextureStages();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_COLOR_KEY_COLOR, 0);
  Pushbuffer::End();

  int text_row = kFirstPatchRow;
  for (const auto &row : kRows) {
    pb_printat(text_row, 0, "%s", row.label);
    text_row += kRowStride;
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "TT/KK: texel 0xTTTTTTTT key 0xKKKKKKKK KILL_TEXEL");
  pb_printat(13, 0, "Signed channels: U none, RGB, ARGB");
  pb_printat(14, 0, "Green: killed. Patch: (t.rgb+1)/2");
  pb_draw_text_screen();

  FinishDraw(name);
}

//! Returns the value of a field of the given bit width for the TestFormat bit pattern with the given index.
static uint32_t PatternFieldValue(uint32_t pattern, uint32_t bits) {
  const uint32_t top_bit = 1u << (bits - 1);
  switch (pattern) {
    case 0:
      return 0;
    case 1:
      return top_bit - 1;
    case 2:
      return top_bit;
    case 3:
      return top_bit | (top_bit >> 1);
    default:
      return (1u << bits) - 1;
  }
}

static constexpr char kPatternNames[] = {'Z', 'P', 'N', 'Q', 'F'};
static constexpr uint32_t kNumPatterns = sizeof(kPatternNames);

//! Writes a texel (or compressed block) of the given format with every field set to the given pattern and returns
//! its size in bytes.
static uint32_t BuildPatternTexel(uint32_t xbox_format, uint32_t pattern, uint8_t *texel) {
  const auto value8 = static_cast<uint8_t>(PatternFieldValue(pattern, 8));
  auto set16 = [texel](uint32_t value) {
    texel[0] = value & 0xFF;
    texel[1] = (value >> 8) & 0xFF;
  };
  auto r5g6b5 = [pattern]() {
    const uint32_t value5 = PatternFieldValue(pattern, 5);
    return (value5 << 11) | (PatternFieldValue(pattern, 6) << 5) | value5;
  };

  switch (xbox_format) {
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y8:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_AY8:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8:
      texel[0] = value8;
      return 1;

    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8Y8:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_G8B8:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R8B8:
      texel[0] = value8;
      texel[1] = value8;
      return 2;

    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8:
      memset(texel, value8, 4);
      return 4;

    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y16:
      set16(PatternFieldValue(pattern, 16));
      return 2;

    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16: {
      const uint32_t value16 = PatternFieldValue(pattern, 16);
      texel[0] = texel[2] = value16 & 0xFF;
      texel[1] = texel[3] = (value16 >> 8) & 0xFF;
      return 4;
    }

    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R5G6B5:
      set16(r5g6b5());
      return 2;

    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A1R5G5B5: {
      const uint32_t value5 = PatternFieldValue(pattern, 5);
      set16((PatternFieldValue(pattern, 1) << 15) | (value5 << 10) | (value5 << 5) | value5);
      return 2;
    }

    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A4R4G4B4:
      set16(PatternFieldValue(pattern, 4) * 0x1111);
      return 2;

    case NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5:
      // color0, color1 = 0, all indices = 0.
      memset(texel, 0, 8);
      set16(r5g6b5());
      return 8;

    default:
      ASSERT(!"Unsupported format");
      return 0;
  }
}

//! Returns the distinct field widths used by the given format.
static std::vector<uint32_t> PatternFieldWidths(uint32_t xbox_format) {
  switch (xbox_format) {
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R5G6B5:
    case NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5:
      return {5, 6};
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A1R5G5B5:
      return {1, 5};
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y16:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16:
      return {16};
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A4R4G4B4:
      return {4};
    default:
      return {8};
  }
}

void TextureSignedComponentTests::TestFormat(const std::string &name, const TextureFormatInfo &texture_format) {
  ConfigurePatchTestState();

  struct Row {
    const char *label;
    SignFlags flags;
  };
  static constexpr Row kRows[] = {
      {"none", kNoSignFlags},
      {"A", kAlphaSignFlags},
      {"R", {false, true, false, false}},
      {"G", {false, false, true, false}},
      {"B", {false, false, false, true}},
      {"ARGB", kARGBSignFlags},
  };

  static constexpr int kFirstGroupCol = 5;
  static constexpr int kGroupColStride = 11;
  static constexpr float kPatchWidth = 50.f;
  static constexpr float kAlphaPatchOffset = 52.f;
  static constexpr int kFirstPatchRow = 3;
  static constexpr int kRowStride = 2;
  static constexpr float kPatchHeight = 44.f;

  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  int col = kFirstGroupCol;
  for (uint32_t pattern = 0; pattern < kNumPatterns; ++pattern) {
    uint8_t texel[8];
    const uint32_t texel_size = BuildPatternTexel(texture_format.xbox_format, pattern, texel);
    SetSolidTexture(texture_format, texel, texel_size);

    const float left = TextColX(col);
    int text_row = kFirstPatchRow;
    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags);
      host_.SetupTextureStages();

      const float top = TextRowY(text_row);
      SetReadoutCombiner(TestHost::SRC_TEX0, false, Readout::kHalfBias);
      DrawQuad(left, top, left + kPatchWidth, top + kPatchHeight);

      SetReadoutCombiner(TestHost::SRC_TEX0, true, Readout::kHalfBias);
      DrawQuad(left + kAlphaPatchOffset, top, left + kAlphaPatchOffset + kPatchWidth, top + kPatchHeight);
      text_row += kRowStride;
    }

    pb_printat(kFirstPatchRow - 1, col, "%c rgb  a", kPatternNames[pattern]);
    col += kGroupColStride;
  }

  int text_row = kFirstPatchRow;
  for (const auto &row : kRows) {
    pb_printat(text_row, 0, "%s", row.label);
    text_row += kRowStride;
  }

  pb_printat(0, 0, "%s  fmt 0x%02X", name.c_str(), texture_format.xbox_format);
  pb_printat(1, 0, "Z:0 P:01..1 N:10..0 Q:110..0 F:1..1  (t+1)/2: rgb, a");

  std::string field_values;
  for (auto bits : PatternFieldWidths(texture_format.xbox_format)) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%ub:", bits);
    field_values += buf;
    for (uint32_t pattern = 0; pattern < kNumPatterns; ++pattern) {
      snprintf(buf, sizeof(buf), " %02X", PatternFieldValue(pattern, bits));
      field_values += buf;
    }
    field_values += "  ";
  }
  pb_printat(15, 0, "%s", field_values.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestDotST(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint8_t kValues[] = {0x00, 0x01, 0x40, 0x7F, 0x80, 0x81, 0xC0, 0xFF};

  struct DotMapping {
    const char *label;
    uint32_t dot_rgbmapping;
  };
  // NV097_SET_DOT_RGBMAPPING values, applied to stages 1, 2, and 3.
  static constexpr DotMapping kDotMappings[] = {
      {"01", 0x000},  // dotmap_zero_to_one
      {"D3", 0x111},  // dotmap_minus1_to_1_d3d
      {"GL", 0x222},  // dotmap_minus1_to_1_gl
      {"-1", 0x333},  // dotmap_minus1_to_1
  };

  static constexpr int kFirstPatchCol = 7;
  static constexpr int kColStride = 6;
  static constexpr float kPatchWidth = 52.f;
  static constexpr int kFirstPatchRow = 3;
  static constexpr float kPatchHeight = 20.f;

  const auto &texture_format = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8);

  host_.SetTextureStageEnabled(1, true);
  host_.SetTextureStageEnabled(2, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_DOT_PRODUCT, TestHost::STAGE_DOT_ST);
  host_.SetShaderStageInput(0, 0);

  {
    auto &stage = host_.GetTextureStage(1);
    stage.SetFormat(texture_format);
    stage.SetTextureDimensions(kSolidTextureSize, kSolidTextureSize);
    stage.SetImageDimensions(kSolidTextureSize, kSolidTextureSize);
    memset(host_.GetTextureMemoryForStage(1), 0, kSolidTextureSize * kSolidTextureSize * 4);
  }
  SetXYLookupTexture(2);

  SetReadoutCombiner(TestHost::SRC_TEX2, false, Readout::kPositive);

  auto draw = [this](float left, float top, float right, float bottom) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    auto set_coords = [this](float u, float v) {
      host_.SetTexCoord0(u, v);
      host_.SetTexCoord1(1.f, 0.f, 0.f, 1.f);
      host_.SetTexCoord2(-1.f, 0.f, 0.f, 1.f);
    };
    set_coords(0.f, 0.f);
    host_.SetVertex(left, top, 1.f);
    set_coords(1.f, 0.f);
    host_.SetVertex(right, top, 1.f);
    set_coords(1.f, 1.f);
    host_.SetVertex(right, bottom, 1.f);
    set_coords(0.f, 1.f);
    host_.SetVertex(left, bottom, 1.f);
    host_.End();
  };

  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  int col = kFirstPatchCol;
  for (auto value : kValues) {
    const uint8_t texel[4] = {0x00, 0x00, value, 0xFF};
    SetSolidTexture(texture_format, texel, sizeof(texel));

    const float left = TextColX(col);
    int text_row = kFirstPatchRow;
    for (const auto &mapping : kDotMappings) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, mapping.dot_rgbmapping);
      Pushbuffer::End();

      for (auto red_signed : {false, true}) {
        stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0, false,
                        red_signed, false, false);
        host_.SetupTextureStages();

        const float top = TextRowY(text_row);
        draw(left, top, left + kPatchWidth, top + kPatchHeight);
        ++text_row;
      }
    }

    pb_printat(kFirstPatchRow - 1, col + 2, "%02X", value);
    col += kColStride;
  }

  host_.PBKitBusyWait();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, 0);
  Pushbuffer::End();
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetupTextureStages();

  int text_row = kFirstPatchRow;
  for (const auto &mapping : kDotMappings) {
    pb_printat(text_row++, 0, "%s U", mapping.label);
    pb_printat(text_row++, 0, "%s S", mapping.label);
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Tex0 R: column, G and B: 0. s: map(R), t: -map(R)");
  pb_printat(12, 0, "Lookup tex2: red x, green y (256x256)");
  pb_printat(13, 0, "01:0to1 D3:-1to1D3D GL:-1to1GL -1:-1to1");
  pb_printat(14, 0, "U: no sign  S: RSIGNED on stage 0");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestDotSTHiLoHemi(const std::string &name, bool signed_texture) {
  ConfigurePatchTestState();

  struct HiLo {
    uint16_t hi;
    uint16_t lo;
  };
  static constexpr HiLo kTexels[] = {
      {0x0000, 0x0000}, {0x1234, 0x5678}, {0xEDCC, 0xA988}, {0x4000, 0xC000},
      {0x7FFF, 0x0000}, {0x0000, 0x8001}, {0x8000, 0x8000}, {0xFFFF, 0xFFFF},
  };

  struct Axis {
    const char *label;
    float s[3];
  };
  static constexpr Axis kAxes[] = {
      {"+H", {1.f, 0.f, 0.f}},
      {"-H", {-1.f, 0.f, 0.f}},
      {"+L", {0.f, 1.f, 0.f}},
      {"-L", {0.f, -1.f, 0.f}},
  };

  struct Format {
    const char *label;
    uint32_t format;
  };
  static constexpr Format kFormats[] = {
      {"ARGB", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8},
      {"YBYA", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16},
  };

  static constexpr int kFirstPatchCol = 11;
  static constexpr int kColStride = 6;
  static constexpr float kPatchWidth = 52.f;
  static constexpr int kFirstPatchRow = 3;
  static constexpr float kPatchHeight = 20.f;

  host_.SetTextureStageEnabled(1, true);
  host_.SetTextureStageEnabled(2, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_DOT_PRODUCT, TestHost::STAGE_DOT_ST);
  host_.SetShaderStageInput(0, 0);

  {
    auto &stage = host_.GetTextureStage(1);
    stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
    stage.SetTextureDimensions(kSolidTextureSize, kSolidTextureSize);
    stage.SetImageDimensions(kSolidTextureSize, kSolidTextureSize);
    memset(host_.GetTextureMemoryForStage(1), 0, kSolidTextureSize * kSolidTextureSize * 4);
  }
  SetXYLookupTexture(2);

  SetReadoutCombiner(TestHost::SRC_TEX2, false, Readout::kPositive);

  auto &stage0 = host_.GetTextureStage(0);
  stage0.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0, signed_texture,
                   signed_texture, signed_texture, signed_texture);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, 0x777);
  Pushbuffer::End();

  auto draw = [this](float left, float top, float right, float bottom, const float *s) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    auto set_coords = [this, s](float u, float v) {
      host_.SetTexCoord0(u, v);
      host_.SetTexCoord1(s[0], s[1], s[2], 1.f);
      host_.SetTexCoord2(0.f, 0.f, 1.f, 1.f);
    };
    set_coords(0.f, 0.f);
    host_.SetVertex(left, top, 1.f);
    set_coords(1.f, 0.f);
    host_.SetVertex(right, top, 1.f);
    set_coords(1.f, 1.f);
    host_.SetVertex(right, bottom, 1.f);
    set_coords(0.f, 1.f);
    host_.SetVertex(left, bottom, 1.f);
    host_.End();
  };

  host_.PrepareDraw(0xFF202020);

  int text_row = kFirstPatchRow;
  for (const auto &format : kFormats) {
    const auto &texture_format = GetTextureFormatInfo(format.format);
    int col = kFirstPatchCol;
    for (const auto &hilo : kTexels) {
      const uint32_t texel = (static_cast<uint32_t>(hilo.hi) << 16) | hilo.lo;
      SetSolidTexture(texture_format, reinterpret_cast<const uint8_t *>(&texel), sizeof(texel));
      host_.SetupTextureStages();

      const float left = TextColX(col);
      int row = text_row;
      for (const auto &axis : kAxes) {
        const float top = TextRowY(row);
        draw(left, top, left + kPatchWidth, top + kPatchHeight, axis.s);
        ++row;
      }
      col += kColStride;
    }
    text_row += static_cast<int>(sizeof(kAxes) / sizeof(kAxes[0]));
  }

  host_.PBKitBusyWait();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, 0);
  Pushbuffer::End();
  stage0.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0, false, false,
                   false, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetupTextureStages();

  int col = kFirstPatchCol;
  for (const auto &hilo : kTexels) {
    pb_printat(1, col, "%04X", hilo.hi);
    pb_printat(2, col, "%04X", hilo.lo);
    col += kColStride;
  }

  text_row = kFirstPatchRow;
  for (const auto &format : kFormats) {
    for (const auto &axis : kAxes) {
      pb_printat(text_row++, 0, "%s %s", format.label, axis.label);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(11, 0, "Tex0 HI/LO above column. HILO_HEMISPHERE. %s", signed_texture ? "ARGB signed" : "Unsigned");
  pb_printat(12, 0, "Lookup tex2: red x, green y (256x256)");
  pb_printat(13, 0, "red: s = +-H or +-L   green: t = Z");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestAlphaKillFiltered(const std::string &name) {
  ConfigurePatchTestState();

  struct Pair {
    uint8_t left;
    uint8_t right;
  };
  static constexpr Pair kPairs[] = {{0x01, 0xFF}, {0x7F, 0x81}, {0x00, 0x00}, {0x00, 0x80}, {0x80, 0x00}, {0x00, 0x7F}};

  struct Row {
    const char *label;
    SignFlags flags;
  };
  static constexpr Row kRows[] = {
      {"U", kNoSignFlags},
      {"S", kAlphaSignFlags},
  };

  static constexpr uint8_t kColorValue = 0x40;
  static constexpr int kBarCol = 8;
  static constexpr float kBarWidth = 400.f;
  static constexpr float kBarHeight = 20.f;
  static constexpr int kFirstBarRow = 2;
  // Texel-space coordinates of the centers of the last left texel and the first right texel.
  static constexpr float kLeftU = 7.5f;
  static constexpr float kRightU = 8.5f;
  static constexpr float kV = 2.f;

  auto &stage = host_.GetTextureStage(0);
  stage.SetAlphaKillEnable(true);

  host_.PrepareDraw(kKilledBackgroundColor);

  const float left = TextColX(kBarCol);
  int text_row = kFirstBarRow;
  for (const auto &pair : kPairs) {
    SetEdgeTexture((static_cast<uint32_t>(pair.left) << 24) | (kColorValue * 0x010101),
                   (static_cast<uint32_t>(pair.right) << 24) | (kColorValue * 0x010101));

    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, true, Readout::kHalfBias);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kBarWidth, top + kBarHeight, kLeftU, kV, kRightU, kV);
      pb_printat(text_row, 0, "%02X/%02X %s", pair.left, pair.right, row.label);
      ++text_row;
    }
  }

  stage.SetAlphaKillEnable(false);
  host_.SetupTextureStages();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Alphakill on, TENT. Grey: (a+1)/2. Green: killed");
  pb_printat(14, kBarCol, "0");
  pb_printat(14, kBarCol + 10, "25");
  pb_printat(14, kBarCol + 20, "50");
  pb_printat(14, kBarCol + 30, "75");
  pb_printat(14, kBarCol + 40, "100");
  pb_printat(15, 0, "Bar x 100 to 500: u 7.5 to 8.5, A 40 40 40. U:no S:ASIGNED");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestColorKeyFiltered(const std::string &name) {
  ConfigurePatchTestState();

  struct Case {
    uint8_t left;
    uint8_t right;
    uint8_t key;
  };
  static constexpr Case kCases[] = {{0x80, 0x40, 0x80}, {0x40, 0x80, 0x80}, {0x00, 0xFF, 0x80}, {0xFF, 0x01, 0x00}};

  struct Row {
    const char *label;
    SignFlags flags;
  };
  static constexpr Row kRows[] = {
      {"U", kNoSignFlags},
      {"RGB", kRGBSignFlags},
      {"ARGB", kARGBSignFlags},
  };

  static constexpr int kBarCol = 15;
  static constexpr float kBarWidth = 400.f;
  static constexpr float kBarHeight = 20.f;
  static constexpr int kFirstBarRow = 2;
  // Texel-space coordinates of the centers of the last left texel and the first right texel.
  static constexpr float kLeftU = 7.5f;
  static constexpr float kRightU = 8.5f;
  static constexpr float kV = 2.f;

  auto &stage = host_.GetTextureStage(0);
  stage.SetColorKeyMode(TextureStage::CKM_KILL_TEXEL);

  host_.PrepareDraw(kKilledBackgroundColor);

  const float left = TextColX(kBarCol);
  int text_row = kFirstBarRow;
  for (const auto &test_case : kCases) {
    SetEdgeTexture(test_case.left * 0x01010101, test_case.right * 0x01010101);

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_COLOR_KEY_COLOR, test_case.key * 0x01010101);
    Pushbuffer::End();

    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, false, Readout::kHalfBias);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kBarWidth, top + kBarHeight, kLeftU, kV, kRightU, kV);
      pb_printat(text_row, 0, "%02X/%02X K%02X %s", test_case.left, test_case.right, test_case.key, row.label);
      ++text_row;
    }
  }

  stage.SetColorKeyMode(TextureStage::CKM_DISABLE);
  host_.SetupTextureStages();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_COLOR_KEY_COLOR, 0);
  Pushbuffer::End();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Colorkey KILL_TEXEL, TENT. Grey: (t+1)/2. Green: killed");
  pb_printat(14, kBarCol, "0");
  pb_printat(14, kBarCol + 10, "25");
  pb_printat(14, kBarCol + 20, "50");
  pb_printat(14, kBarCol + 30, "75");
  pb_printat(14, kBarCol + 40, "100");
  pb_printat(15, 0, "LL/RR Kkk: left, right texel, key. Bar x 170 to 570");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestBorderSigned(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint8_t kBorderValues[] = {0x00, 0x7F, 0x80, 0xFF};
  static constexpr uint8_t kTexelValue = 0x40;

  struct Row {
    const char *label;
    SignFlags flags;
    bool alpha_readout;
  };
  static constexpr Row kRows[] = {
      {"U", kNoSignFlags, false},
      {"S", kRGBSignFlags, false},
      {"A", kAlphaSignFlags, true},
  };

  struct Group {
    int label_col;
    int bar_col;
    float bar_width;
    TextureStage::MinFilter min;
    TextureStage::MagFilter mag;
  };
  static constexpr Group kGroups[] = {
      {0, 5, 240.f, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0},
      {31, 36, 240.f, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0},
  };

  static constexpr float kBarHeight = 20.f;
  static constexpr int kFirstBarRow = 2;
  // Texel-space coordinates of the bar edges. The left edge of the texture is at u = 0.
  static constexpr float kLeftU = -1.5f;
  static constexpr float kRightU = 1.5f;
  static constexpr float kV = 2.f;

  auto &stage = host_.GetTextureStage(0);
  stage.SetUWrap(TextureStage::WRAP_BORDER);
  stage.SetVWrap(TextureStage::WRAP_BORDER);
  stage.SetBorderFromColor(true);

  host_.PrepareDraw(0xFF202020);

  for (const auto &group : kGroups) {
    const float left = TextColX(group.bar_col);
    int text_row = kFirstBarRow;
    for (auto border : kBorderValues) {
      SetEdgeTexture(kTexelValue * 0x01010101, kTexelValue * 0x01010101);
      stage.SetBorderColor(border * 0x01010101);

      for (const auto &row : kRows) {
        SetStageFilter(stage, row.flags, group.min, group.mag);
        host_.SetupTextureStages();
        SetReadoutCombiner(TestHost::SRC_TEX0, row.alpha_readout, Readout::kHalfBias);

        const float top = TextRowY(text_row);
        DrawQuad(left, top, left + group.bar_width, top + kBarHeight, kLeftU, kV, kRightU, kV);
        pb_printat(text_row, group.label_col, "%02X %s", border, row.label);
        ++text_row;
      }
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Address mode BORDER. Border color: all bytes VV");
  pb_printat(14, 0, "Left BOX, right TENT. Bar: u -1.5 to 1.5, edge at middle");
  pb_printat(15, 0, "Texel 40 all bytes. U:no S:RGB A:alpha. (t+1)/2 readout");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestConvolutionDomain(const std::string &name) {
  ConfigurePatchTestState();

  struct Pair {
    uint8_t left;
    uint8_t right;
  };
  static constexpr Pair kPairs[] = {{0x7F, 0x81}, {0xC0, 0x40}};

  struct Row {
    const char *label;
    SignFlags flags;
    TextureStage::MinFilter min;
    TextureStage::MagFilter mag;
    TextureStage::ConvolutionKernel kernel;
  };
  static constexpr Row kRows[] = {
      {"Q U", kNoSignFlags, TextureStage::MIN_CONVOLUTION_2D_LOD0, TextureStage::MAG_CONVOLUTION_2D_LOD0,
       TextureStage::K_QUINCUNX},
      {"Q S", kRGBSignFlags, TextureStage::MIN_CONVOLUTION_2D_LOD0, TextureStage::MAG_CONVOLUTION_2D_LOD0,
       TextureStage::K_QUINCUNX},
      {"G U", kNoSignFlags, TextureStage::MIN_CONVOLUTION_2D_LOD0, TextureStage::MAG_CONVOLUTION_2D_LOD0,
       TextureStage::K_GAUSSIAN_3},
      {"G S", kRGBSignFlags, TextureStage::MIN_CONVOLUTION_2D_LOD0, TextureStage::MAG_CONVOLUTION_2D_LOD0,
       TextureStage::K_GAUSSIAN_3},
      {"T S", kRGBSignFlags, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0, TextureStage::K_QUINCUNX},
  };

  static constexpr uint32_t kTextureWidth = 16;
  static constexpr uint32_t kTextureHeight = 16;
  static constexpr int kBarCol = 10;
  static constexpr float kBarWidth = 400.f;
  static constexpr float kBarHeight = 20.f;
  static constexpr int kFirstBarRow = 2;
  // Normalized coordinates 2.5 texels either side of the edge between the left and right halves at u = 8 / 16.
  static constexpr float kLeftU = 5.5f / kTextureWidth;
  static constexpr float kRightU = 10.5f / kTextureWidth;
  static constexpr float kV = 0.5f;

  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  const float left = TextColX(kBarCol);
  int text_row = kFirstBarRow;
  for (const auto &pair : kPairs) {
    {
      uint32_t texels[kTextureWidth * kTextureHeight];
      for (uint32_t y = 0; y < kTextureHeight; ++y) {
        for (uint32_t x = 0; x < kTextureWidth; ++x) {
          texels[y * kTextureWidth + x] = (x < kTextureWidth / 2 ? pair.left : pair.right) * 0x01010101;
        }
      }

      host_.PBKitBusyWait();
      swizzle_rect(reinterpret_cast<const uint8_t *>(texels), kTextureWidth, kTextureHeight,
                   host_.GetTextureMemoryForStage(0), kTextureWidth * 4, 4);
      stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
      stage.SetTextureDimensions(kTextureWidth, kTextureHeight);
      stage.SetImageDimensions(kTextureWidth, kTextureHeight);
    }

    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags, row.min, row.mag, row.kernel);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, false, Readout::kHalfBias);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kBarWidth, top + kBarHeight, kLeftU, kV, kRightU, kV);
      pb_printat(text_row, 0, "%02X/%02X %s", pair.left, pair.right, row.label);
      ++text_row;
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Convolution, min and mag. (t+1)/2 readout");
  pb_printat(13, kBarCol, "u5.5");
  pb_printat(13, kBarCol + 20, "u7.5");
  pb_printat(13, kBarCol + 30, "u8.0");
  pb_printat(13, kBarCol + 40, "u10.5");
  pb_printat(14, 0, "Q:quincunx G:gaussian3 T:tent U:no sign S:RGB signed");
  pb_printat(15, 0, "Texture 16x16, left half LL, right half RR. Bar x 120-520");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestMipmapDomain(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint32_t kTextureSize = 64;
  static constexpr uint32_t kNumLevels = 7;
  //! Value of every texel in each mip level, from level 0 (64x64) down to level 6 (1x1).
  static constexpr uint8_t kLevelValues[kNumLevels] = {0xC0, 0x40, 0x7F, 0x81, 0x00, 0x00, 0x00};
  struct LodBias {
    const char *label;
    float value;
  };
  static constexpr LodBias kLodBiases[] = {{"0", 0.f}, {"0.25", 0.25f}, {"0.5", 0.5f}, {"0.75", 0.75f}, {"1", 1.f}};

  struct Row {
    const char *label;
    SignFlags flags;
    bool alpha_readout;
  };
  static constexpr Row kRows[] = {
      {"U", kNoSignFlags, false},
      {"S", kRGBSignFlags, false},
      {"A", kAlphaSignFlags, true},
  };

  static constexpr int kFirstPatchCol = 5;
  static constexpr int kColStride = 7;
  static constexpr float kPatchWidth = 64.f;
  static constexpr float kPatchHeight = 44.f;
  static constexpr int kFirstPatchRow = 3;
  static constexpr int kRowStride = 2;

  host_.PBKitBusyWait();
  {
    // Every texel of a level holds the same value, so the swizzled layout of each level is irrelevant.
    auto level = reinterpret_cast<uint32_t *>(host_.GetTextureMemoryForStage(0));
    uint32_t level_size = kTextureSize;
    for (auto value : kLevelValues) {
      for (uint32_t i = 0; i < level_size * level_size; ++i) {
        *level++ = value * 0x01010101;
      }
      level_size >>= 1;
    }
  }

  auto &stage = host_.GetTextureStage(0);
  stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  stage.SetTextureDimensions(kTextureSize, kTextureSize);
  stage.SetImageDimensions(kTextureSize, kTextureSize);
  stage.SetMipMapLevels(kNumLevels);

  host_.PrepareDraw(0xFF202020);

  int col = kFirstPatchCol;
  for (const auto &bias : kLodBiases) {
    const float left = TextColX(col);
    int text_row = kFirstPatchRow;
    for (const auto &row : kRows) {
      stage.SetFilter(bias.value, TextureStage::K_QUINCUNX, TextureStage::MIN_TENT_TENT_LOD,
                      TextureStage::MAG_TENT_LOD0, row.flags.alpha, row.flags.red, row.flags.green, row.flags.blue);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, row.alpha_readout, Readout::kHalfBias);

      // The patch maps texels to pixels 1:1.
      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kPatchWidth, top + kPatchHeight, 0.f, 0.f, 1.f, kPatchHeight / kTextureSize);
      text_row += kRowStride;
    }

    pb_printat(kFirstPatchRow - 1, col + 1, "%s", bias.label);
    col += kColStride;
  }

  int text_row = kFirstPatchRow;
  for (const auto &row : kRows) {
    pb_printat(text_row, 0, "%s", row.label);
    text_row += kRowStride;
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "LOD bias per column. Level 0 C0, level 1 40, 2 7F, 3 81");
  pb_printat(12, 0, "64x64 mipmapped, 7 levels, MIN_TENT_TENT_LOD");
  pb_printat(13, 0, "Patch 64x44 pixels, 1:1 texel to pixel");
  pb_printat(14, 0, "U:no sign S:RGB A:alpha. (t+1)/2 readout");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestPaletteSigned(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint8_t kValues[] = {0x00, 0x01, 0x40, 0x7F, 0x80, 0x81, 0xC0, 0xFF};
  static constexpr uint32_t kNumValues = sizeof(kValues);
  //! Palette indices of the values used on each side of the bars.
  static constexpr uint8_t kBarLeftIndex = 3;
  static constexpr uint8_t kBarRightIndex = 5;

  struct Row {
    const char *label;
    SignFlags flags;
    bool alpha_readout;
  };
  static constexpr Row kRows[] = {
      {"U", kNoSignFlags, false},
      {"S", kRGBSignFlags, false},
      {"A", kAlphaSignFlags, true},
  };

  static constexpr int kFirstPatchCol = 5;
  static constexpr int kColStride = 6;
  static constexpr float kPatchWidth = 52.f;
  static constexpr float kPatchHeight = 44.f;
  static constexpr int kFirstPatchRow = 3;
  static constexpr int kRowStride = 2;

  static constexpr int kBarCol = 8;
  static constexpr float kBarWidth = 400.f;
  static constexpr float kBarHeight = 20.f;
  static constexpr int kFirstBarRow = 10;
  static constexpr uint32_t kBarTextureSize = 16;

  const auto &texture_format = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_I8_A8R8G8B8);
  auto &stage = host_.GetTextureStage(0);

  uint32_t palette[TestHost::PALETTE_32] = {};
  for (uint32_t i = 0; i < kNumValues; ++i) {
    palette[i] = kValues[i] * 0x01010101;
  }
  host_.PBKitBusyWait();
  const int set_palette_result = host_.SetPalette(palette, TestHost::PALETTE_32, 0);
  ASSERT(!set_palette_result && "Failed to set palette");

  host_.PrepareDraw(0xFF202020);

  int col = kFirstPatchCol;
  for (uint32_t index = 0; index < kNumValues; ++index) {
    const auto texel = static_cast<uint8_t>(index);
    SetSolidTexture(texture_format, &texel, sizeof(texel));

    const float left = TextColX(col);
    int text_row = kFirstPatchRow;
    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, row.alpha_readout, Readout::kHalfBias);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kPatchWidth, top + kPatchHeight);
      text_row += kRowStride;
    }

    pb_printat(kFirstPatchRow - 1, col + 2, "%02X", kValues[index]);
    col += kColStride;
  }

  {
    uint8_t indices[kBarTextureSize * kBarTextureSize];
    for (uint32_t y = 0; y < kBarTextureSize; ++y) {
      for (uint32_t x = 0; x < kBarTextureSize; ++x) {
        indices[y * kBarTextureSize + x] = x < kBarTextureSize / 2 ? kBarLeftIndex : kBarRightIndex;
      }
    }

    host_.PBKitBusyWait();
    swizzle_rect(indices, kBarTextureSize, kBarTextureSize, host_.GetTextureMemoryForStage(0), kBarTextureSize, 1);
    stage.SetFormat(texture_format);
    stage.SetTextureDimensions(kBarTextureSize, kBarTextureSize);
    stage.SetImageDimensions(kBarTextureSize, kBarTextureSize);
  }

  const float bar_left = TextColX(kBarCol);
  int text_row = kFirstBarRow;
  for (const auto &row : kRows) {
    SetStageFilter(stage, row.flags, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
    host_.SetupTextureStages();
    SetReadoutCombiner(TestHost::SRC_TEX0, row.alpha_readout, Readout::kHalfBias);

    const float top = TextRowY(text_row);
    // Normalized coordinates of the centers of the last left texel and the first right texel.
    DrawQuad(bar_left, top, bar_left + kBarWidth, top + kBarHeight, 7.5f / kBarTextureSize, 0.5f,
             8.5f / kBarTextureSize, 0.5f);
    pb_printat(text_row, 0, "%s bar", row.label);
    ++text_row;
  }

  text_row = kFirstPatchRow;
  for (const auto &row : kRows) {
    pb_printat(text_row, 0, "%s", row.label);
    text_row += kRowStride;
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "I8_A8R8G8B8, palette entry is the column value, all bytes");
  pb_printat(9, 0, "Bars: TENT between entries 7F and 81, x 100 to 500");
  pb_printat(14, 0, "U:no sign S:RGB signed A:alpha signed");
  pb_printat(15, 0, "(t+1)/2 readout");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestRenderToTexture(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint32_t kTextureWidth = 32;
  static constexpr uint32_t kTextureHeight = 16;
  static constexpr uint32_t kLeftValue = 0x7F7F7F7F;
  static constexpr uint32_t kRightValue = 0x81818181;

  enum class Source { kCpu, kRenderLinear, kRenderSwizzled };
  struct Variant {
    const char *label;
    Source source;
  };
  static constexpr Variant kVariants[] = {
      {"CPU L", Source::kCpu},
      {"RTT L", Source::kRenderLinear},
      {"RTT S", Source::kRenderSwizzled},
  };

  struct Row {
    const char *label;
    SignFlags flags;
    bool alpha_readout;
  };
  static constexpr Row kRows[] = {
      {"U", kNoSignFlags, false},
      {"S", kRGBSignFlags, false},
      {"A", kAlphaSignFlags, true},
  };

  static constexpr int kBarCol = 10;
  static constexpr float kBarWidth = 400.f;
  static constexpr float kBarHeight = 20.f;
  static constexpr int kFirstBarRow = 2;

  auto fill_rect = [this](float left, float top, float right, float bottom, uint32_t color) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(color);
    host_.SetVertex(left, top, 1.f);
    host_.SetVertex(right, top, 1.f);
    host_.SetVertex(right, bottom, 1.f);
    host_.SetVertex(left, bottom, 1.f);
    host_.End();
  };

  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  const float left = TextColX(kBarCol);
  int text_row = kFirstBarRow;
  for (const auto &variant : kVariants) {
    const bool swizzled = variant.source == Source::kRenderSwizzled;

    if (variant.source == Source::kCpu) {
      SetEdgeTexture(kLeftValue, kRightValue, kTextureWidth, kTextureHeight);
    } else {
      // Texture 0 must not sample the memory that is about to be rendered to.
      host_.PBKitBusyWait();
      // Overwrite any previous contents so that a texture that was not produced by the render is distinguishable.
      memset(host_.GetTextureMemoryForStage(0), 0, kTextureWidth * kTextureHeight * 4);
      host_.SetTextureStageEnabled(0, false);
      host_.SetShaderStageProgram(TestHost::STAGE_NONE);
      host_.SetupTextureStages();

      if (swizzled) {
        // The zeta buffer lives in the (otherwise unused) memory of texture stage 2.
        host_.RenderToSurfaceStart(host_.GetTextureMemoryForStage(0), TestHost::SCF_A8R8G8B8,
                                   host_.GetTextureMemoryForStage(2), TestHost::SZF_Z24S8, kTextureWidth,
                                   kTextureHeight, true);
      } else {
        host_.RenderToSurfaceStart(host_.GetTextureMemoryForStage(0), TestHost::SCF_A8R8G8B8, kTextureWidth,
                                   kTextureHeight, false);
      }

      host_.SetBlend(false);
      host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
      host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
      const auto half_width = static_cast<float>(kTextureWidth / 2);
      fill_rect(0.f, 0.f, half_width, kTextureHeight, kLeftValue);
      fill_rect(half_width, 0.f, kTextureWidth, kTextureHeight, kRightValue);
      host_.RenderToSurfaceEnd();
      host_.PBKitBusyWait();

      host_.SetTextureStageEnabled(0, true);
      host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
      stage.SetFormat(GetTextureFormatInfo(swizzled ? NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8
                                                    : NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
      stage.SetTextureDimensions(kTextureWidth, kTextureHeight);
      stage.SetImageDimensions(kTextureWidth, kTextureHeight);
    }

    // Texel centers of the last left and first right texels.
    const float u0 = swizzled ? 15.5f / kTextureWidth : 15.5f;
    const float u1 = swizzled ? 16.5f / kTextureWidth : 16.5f;
    const float v = swizzled ? 0.5f : kTextureHeight / 2.f;

    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
      host_.SetupTextureStages();
      SetReadoutCombiner(TestHost::SRC_TEX0, row.alpha_readout, Readout::kHalfBias);

      const float top = TextRowY(text_row);
      DrawQuad(left, top, left + kBarWidth, top + kBarHeight, u0, v, u1, v);
      pb_printat(text_row, 0, "%s %s", variant.label, row.label);
      ++text_row;
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "32x16 ARGB 7F left half, 81 right half. TENT");
  pb_printat(12, 0, "CPU: written by CPU. RTT: rendered by GPU into surface");
  pb_printat(13, 0, "L:linear surface S:swizzled surface. Bar x 120 to 520");
  pb_printat(14, 0, "U:no sign S:RGB signed A:alpha signed. (t+1)/2 readout");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestBumpEnvDecode(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint8_t kValues[] = {0x00, 0x01, 0x40, 0x7F, 0x80, 0x81, 0xC0, 0xFF};

  //! Byte offsets of each channel within an A8R8G8B8 texel in memory.
  static constexpr int kBlueByte = 0;
  static constexpr int kGreenByte = 1;

  struct DecodeRow {
    const char *label;
    //! Byte of the stage 0 texel that holds the column value. All other color bytes are 0 and alpha is FF.
    int value_byte;
    SignFlags flags;
  };
  static constexpr DecodeRow kDecodeRows[] = {
      {"B u", kBlueByte, kNoSignFlags},
      {"B s", kBlueByte, {false, false, false, true}},
      {"G u", kGreenByte, kNoSignFlags},
      {"G s", kGreenByte, {false, false, true, false}},
  };

  static constexpr float kBumpMatrixScale = 0.25f;
  static constexpr int kFirstPatchCol = 5;
  static constexpr int kColStride = 6;
  static constexpr float kPatchWidth = 52.f;
  static constexpr float kPatchHeight = 20.f;
  static constexpr int kFirstDecodeRow = 3;
  static constexpr uint32_t kLookupTextureSize = 256;
  //! Normalized coordinate of the center of the lookup texel (128, 128).
  static constexpr float kLookupCenter = 128.5f / kLookupTextureSize;

  const auto &texture_format = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8);

  host_.SetTextureStageEnabled(1, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_BUMPENVMAP);
  host_.SetShaderStageInput(0, 0);

  SetXYLookupTexture(1);
  auto &lookup_stage = host_.GetTextureStage(1);

  SetReadoutCombiner(TestHost::SRC_TEX1, false, Readout::kPositive);

  auto draw = [this](float left, float top, float right, float bottom) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0xFFFFFFFF);
    host_.SetTexCoord0(0.5f, 0.5f);
    host_.SetTexCoord1(kLookupCenter, kLookupCenter);
    host_.SetVertex(left, top, 1.f);
    host_.SetVertex(right, top, 1.f);
    host_.SetVertex(right, bottom, 1.f);
    host_.SetVertex(left, bottom, 1.f);
    host_.End();
  };

  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  lookup_stage.SetBumpEnv(kBumpMatrixScale, 0.f, 0.f, kBumpMatrixScale, 1.f, 0.f);
  int text_row = kFirstDecodeRow;
  for (const auto &row : kDecodeRows) {
    const float top = TextRowY(text_row);
    int col = kFirstPatchCol;
    for (auto value : kValues) {
      // Byte order in memory is B, G, R, A.
      uint8_t texel[4] = {0x00, 0x00, 0x00, 0xFF};
      texel[row.value_byte] = value;
      SetSolidTexture(texture_format, texel, sizeof(texel));
      SetStageFilter(stage, row.flags);
      host_.SetupTextureStages();

      const float left = TextColX(col);
      draw(left, top, left + kPatchWidth, top + kPatchHeight);
      col += kColStride;
    }
    pb_printat(text_row, 0, "%s", row.label);
    ++text_row;
  }

  host_.PBKitBusyWait();
  lookup_stage.SetBumpEnv(0.f, 0.f, 0.f, 0.f, 1.f, 0.f);
  host_.SetTextureStageEnabled(1, false);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetupTextureStages();

  int col = kFirstPatchCol;
  for (auto value : kValues) {
    pb_printat(kFirstDecodeRow - 1, col + 2, "%02X", value);
    col += kColStride;
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Bump env map. Tex0 one byte: column, rest 0, A FF");
  pb_printat(13, 0, "Tex1 256x256: red x, green y. Coord (128.5, 128.5)/256");
  pb_printat(14, 0, "Matrix 0.25 diagonal. u: unsigned s: signed");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestBumpEnvFiltered(const std::string &name) {
  ConfigurePatchTestState();

  struct Pair {
    uint8_t left;
    uint8_t right;
  };
  static constexpr Pair kPairs[] = {{0x00, 0x40}, {0x7F, 0x81}, {0xFF, 0x01}, {0x80, 0x7F}, {0xC0, 0x40}, {0x00, 0x80}};

  struct Column {
    //! Bit position of the bump source channel within an A8R8G8B8 texel.
    uint32_t value_shift;
    SignFlags signed_flags;
    float mat00;
    float mat01;
    float mat10;
    float mat11;
    float left;
  };
  static constexpr float kBumpMatrixScale = 0.25f;
  static constexpr uint32_t kBlueShift = 0;
  static constexpr uint32_t kGreenShift = 8;
  static constexpr Column kColumns[] = {
      {kBlueShift, {false, false, false, true}, kBumpMatrixScale, 0.f, 0.f, 0.f, 100.f},
      {kGreenShift, {false, false, true, false}, 0.f, 0.f, kBumpMatrixScale, 0.f, 360.f},
  };

  static constexpr uint32_t kTextureWidth = 16;
  static constexpr uint32_t kTextureHeight = 4;
  static constexpr float kBarWidth = 240.f;
  static constexpr float kBarHeight = 20.f;
  // Texel-space coordinates of the centers of the last left texel and the first right texel.
  static constexpr float kLeftU = 7.5f;
  static constexpr float kRightU = 8.5f;
  static constexpr float kV = 2.f;
  static constexpr int kFirstBarRow = 2;
  static constexpr uint32_t kLookupTextureSize = 256;
  //! Normalized coordinate of the center of the lookup texel (128, 128).
  static constexpr float kLookupCenter = 128.5f / kLookupTextureSize;

  host_.SetTextureStageEnabled(1, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_BUMPENVMAP);
  host_.SetShaderStageInput(0, 0);

  SetXYLookupTexture(1);
  auto &lookup_stage = host_.GetTextureStage(1);
  SetStageFilter(lookup_stage, kNoSignFlags);

  SetReadoutCombiner(TestHost::SRC_TEX1, false, Readout::kPositive);

  auto draw = [this](float left, float top, float right, float bottom) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0xFFFFFFFF);
    host_.SetTexCoord1(kLookupCenter, kLookupCenter);
    host_.SetTexCoord0(kLeftU, kV);
    host_.SetVertex(left, top, 1.f);
    host_.SetTexCoord0(kRightU, kV);
    host_.SetVertex(right, top, 1.f);
    host_.SetTexCoord0(kRightU, kV);
    host_.SetVertex(right, bottom, 1.f);
    host_.SetTexCoord0(kLeftU, kV);
    host_.SetVertex(left, bottom, 1.f);
    host_.End();
  };

  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  int text_row = kFirstBarRow;
  for (const auto &pair : kPairs) {
    for (const auto &column : kColumns) {
      SetEdgeTexture(0xFF000000 | (pair.left << column.value_shift), 0xFF000000 | (pair.right << column.value_shift),
                     kTextureWidth, kTextureHeight);
      lookup_stage.SetBumpEnv(column.mat00, column.mat01, column.mat10, column.mat11, 1.f, 0.f);

      int row = text_row;
      for (const auto &flags : {kNoSignFlags, column.signed_flags}) {
        SetStageFilter(stage, flags, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
        host_.SetupTextureStages();

        const float top = TextRowY(row);
        draw(column.left, top, column.left + kBarWidth, top + kBarHeight);
        ++row;
      }
    }

    pb_printat(text_row, 0, "%02X/%02X u", pair.left, pair.right);
    pb_printat(text_row + 1, 0, "%02X/%02X s", pair.left, pair.right);
    text_row += 2;
  }

  host_.PBKitBusyWait();
  lookup_stage.SetBumpEnv(0.f, 0.f, 0.f, 0.f, 1.f, 0.f);
  host_.SetTextureStageEnabled(1, false);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetupTextureStages();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 8, "du: B, m00 0.25, red");
  pb_printat(1, 34, "dv: G, m10 0.25, green");
  pb_printat(14, 0, "Tex0 16x4 TENT, u 7.5 to 8.5. s: BSIGNED or GSIGNED");
  pb_printat(15, 0, "Tex1 256x256 red x green y, point. Coord 128.5/256");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestBumpEnvLuminance(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint8_t kValues[] = {0x00, 0x01, 0x40, 0x7F, 0x80, 0x81, 0xC0, 0xFF};

  struct Row {
    const char *label;
    SignFlags flags;
    float scale;
    float offset;
  };
  static constexpr Row kRows[] = {
      {"U s1 o0", kNoSignFlags, 1.f, 0.f},
      {"R s1 o0", {false, true, false, false}, 1.f, 0.f},
      {"U s.5 o.5", kNoSignFlags, 0.5f, 0.5f},
      {"R s.5 o.5", {false, true, false, false}, 0.5f, 0.5f},
  };

  static constexpr int kFirstPatchCol = 10;
  static constexpr int kColStride = 6;
  static constexpr float kPatchWidth = 52.f;
  static constexpr float kPatchHeight = 44.f;
  static constexpr int kFirstPatchRow = 3;
  static constexpr int kRowStride = 2;
  static constexpr uint32_t kLookupTextureSize = 256;

  const auto &texture_format = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8);

  host_.SetTextureStageEnabled(1, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_BUMPENVMAP_LUMINANCE);
  host_.SetShaderStageInput(0, 0);

  // The lookup texture is solid white so the bump offsets do not matter and the output is the luminance factor.
  {
    host_.PBKitBusyWait();
    auto &lookup_stage = host_.GetTextureStage(1);
    lookup_stage.SetFormat(texture_format);
    lookup_stage.SetTextureDimensions(kLookupTextureSize, kLookupTextureSize);
    lookup_stage.SetImageDimensions(kLookupTextureSize, kLookupTextureSize);
    memset(host_.GetTextureMemoryForStage(1), 0xFF, kLookupTextureSize * kLookupTextureSize * 4);
  }

  SetReadoutCombiner(TestHost::SRC_TEX1, false, Readout::kPositive);

  auto draw = [this](float left, float top, float right, float bottom) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0xFFFFFFFF);
    host_.SetTexCoord0(0.5f, 0.5f);
    host_.SetTexCoord1(0.5f, 0.5f);
    host_.SetVertex(left, top, 1.f);
    host_.SetVertex(right, top, 1.f);
    host_.SetVertex(right, bottom, 1.f);
    host_.SetVertex(left, bottom, 1.f);
    host_.End();
  };

  auto &stage = host_.GetTextureStage(0);

  host_.PrepareDraw(0xFF202020);

  int col = kFirstPatchCol;
  for (auto value : kValues) {
    // Bump source texel: B = du = 0, G = dv = 0, R = luminance, A = FF.
    const uint8_t texel[4] = {0x00, 0x00, value, 0xFF};
    SetSolidTexture(texture_format, texel, sizeof(texel));

    const float left = TextColX(col);
    int text_row = kFirstPatchRow;
    for (const auto &row : kRows) {
      SetStageFilter(stage, row.flags);
      host_.GetTextureStage(1).SetBumpEnv(0.f, 0.f, 0.f, 0.f, row.scale, row.offset);
      host_.SetupTextureStages();

      const float top = TextRowY(text_row);
      draw(left, top, left + kPatchWidth, top + kPatchHeight);
      text_row += kRowStride;
    }

    pb_printat(kFirstPatchRow - 1, col + 2, "%02X", value);
    col += kColStride;
  }

  host_.PBKitBusyWait();
  host_.SetTextureStageEnabled(1, false);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetupTextureStages();

  int text_row = kFirstPatchRow;
  for (const auto &row : kRows) {
    pb_printat(text_row, 0, "%s", row.label);
    text_row += kRowStride;
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Bump env map luminance. Tex0 R: column, B G 0, A FF");
  pb_printat(13, 0, "Tex1 solid white. Output: white * (scale * L + offset)");
  pb_printat(14, 0, "U:no sign R:RSIGNED on stage 0. s:scale o:offset");
  pb_draw_text_screen();

  FinishDraw(name);
}

void TextureSignedComponentTests::TestBumpEnvLuminanceYB16YA16(const std::string &name) {
  ConfigurePatchTestState();

  static constexpr uint8_t kLuminanceValues[] = {0x00, 0x80, 0xFF};
  //! YB in the high 16 bits, YA in the low 16 bits. All four bytes differ so a misplaced byte is visible.
  static constexpr uint32_t kLookupTexel = 0xE15A7B26;

  struct Row {
    const char *label;
    uint32_t format;
    float scale;
    float offset;
  };
  static constexpr Row kRows[] = {
      {"SZ s1 o0", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16, 1.f, 0.f},
      {"SZ s.5 o.5", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16, 0.5f, 0.5f},
      {"LU s1 o0", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_YB16YA16, 1.f, 0.f},
      {"LU s.5 o.5", NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_YB16YA16, 0.5f, 0.5f},
  };

  static constexpr int kFirstPatchCol = 12;
  static constexpr int kGroupStride = 15;
  static constexpr int kAlphaPatchOffset = 5;
  static constexpr float kPatchWidth = 44.f;
  static constexpr float kPatchHeight = 44.f;
  static constexpr int kFirstPatchRow = 4;
  static constexpr int kRowStride = 2;

  const auto &luminance_format = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8);

  host_.SetTextureStageEnabled(1, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_BUMPENVMAP_LUMINANCE);
  host_.SetShaderStageInput(0, 0);

  auto &stage = host_.GetTextureStage(0);
  SetStageFilter(stage, kNoSignFlags);

  auto &lookup_stage = host_.GetTextureStage(1);
  SetStageFilter(lookup_stage, kNoSignFlags);
  lookup_stage.SetUWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
  lookup_stage.SetVWrap(TextureStage::WRAP_CLAMP_TO_EDGE);
  lookup_stage.SetTextureDimensions(kSolidTextureSize, kSolidTextureSize);
  lookup_stage.SetImageDimensions(kSolidTextureSize, kSolidTextureSize);
  {
    // Every texel is identical, so the same memory serves both the swizzled and linear layouts.
    host_.PBKitBusyWait();
    auto texels = reinterpret_cast<uint32_t *>(host_.GetTextureMemoryForStage(1));
    for (uint32_t i = 0; i < kSolidTextureSize * kSolidTextureSize; ++i) {
      texels[i] = kLookupTexel;
    }
  }

  auto draw = [this](float left, float top, float right, float bottom) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0xFFFFFFFF);
    host_.SetTexCoord0(0.5f, 0.5f);
    host_.SetTexCoord1(0.5f, 0.5f);
    host_.SetVertex(left, top, 1.f);
    host_.SetVertex(right, top, 1.f);
    host_.SetVertex(right, bottom, 1.f);
    host_.SetVertex(left, bottom, 1.f);
    host_.End();
  };

  host_.PrepareDraw(0xFF202020);

  int col = kFirstPatchCol;
  for (auto value : kLuminanceValues) {
    // Bump source texel: B = du = 0, G = dv = 0, R = luminance, A = FF.
    const uint8_t texel[4] = {0x00, 0x00, value, 0xFF};
    SetSolidTexture(luminance_format, texel, sizeof(texel));

    int text_row = kFirstPatchRow;
    for (const auto &row : kRows) {
      lookup_stage.SetFormat(GetTextureFormatInfo(row.format));
      lookup_stage.SetBumpEnv(0.f, 0.f, 0.f, 0.f, row.scale, row.offset);
      host_.SetupTextureStages();

      const float top = TextRowY(text_row);
      float left = TextColX(col);
      SetReadoutCombiner(TestHost::SRC_TEX1, false, Readout::kPositive);
      draw(left, top, left + kPatchWidth, top + kPatchHeight);

      left = TextColX(col + kAlphaPatchOffset);
      SetReadoutCombiner(TestHost::SRC_TEX1, true, Readout::kPositive);
      draw(left, top, left + kPatchWidth, top + kPatchHeight);

      text_row += kRowStride;
    }

    pb_printat(kFirstPatchRow - 2, col + 2, "L %02X", value);
    pb_printat(kFirstPatchRow - 1, col, "RGB");
    pb_printat(kFirstPatchRow - 1, col + kAlphaPatchOffset + 1, "A");
    col += kGroupStride;
  }

  host_.PBKitBusyWait();
  lookup_stage.SetBumpEnv(0.f, 0.f, 0.f, 0.f, 1.f, 0.f);
  host_.SetTextureStageEnabled(1, false);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetupTextureStages();

  int text_row = kFirstPatchRow;
  for (const auto &row : kRows) {
    pb_printat(text_row, 0, "%s", row.label);
    text_row += kRowStride;
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Bump env map luminance. Tex0 R: L, B G 0, A FF");
  pb_printat(13, 0, "Tex1 solid YB16YA16 0x%08X (YB E15A, YA 7B26)", kLookupTexel);
  pb_printat(14, 0, "SZ:SZ_YB_16_YA_16 LU:LU_IMAGE_YB16YA16");
  pb_printat(15, 0, "s:scale o:offset. Output: tex1 * (scale * L + offset)");
  pb_draw_text_screen();

  FinishDraw(name);
}

std::string TextureSignedComponentTests::MakeTestName(const TextureFormatInfo &texture_format, uint32_t signed_flags) {
  std::string test_name = texture_format.name;
  if (texture_format.xbox_linear) {
    test_name += "_L";
  }

  char buf[16] = {0};
  sprintf(buf, "_0x%04X", signed_flags);
  test_name += buf;

  return std::move(test_name);
}

static int GenerateBlockTestSurface(SDL_Surface **surface, int width, int height) {
  int ret = GenerateCheckerboardSurface(surface, width, height, 0xFFFEFDFC, 0x7F202122);
  if (ret) {
    return ret;
  }

  if (SDL_LockSurface(*surface)) {
    SDL_FreeSurface(*surface);
    *surface = nullptr;
    return 2;
  }

  auto pixels = static_cast<uint32_t *>((*surface)->pixels);

  static constexpr int kLeft = 5;
  static constexpr int kTop = 10;
  int x = kLeft;
  int y = kTop;
  const int sub_width = width / 7;
  const int sub_height = height / 5;

  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0xFF0000FF, 0xFF00007F, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0xFF000080, 0xFF000000, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x7F0000FF, 0x7F00007F, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x7F000080, 0x7F000000, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x000000FF, 0x0000007F, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x00000080, 0x00000000, 4);
  x = kLeft;

  y += sub_height + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0xFF00FF00, 0xFF007F00, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0xFF008000, 0xFF000000, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x7F00FF00, 0x7F007F00, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x7F008000, 0x7F000000, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x0000FF00, 0x00007F00, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x00008000, 0x00000000, 4);
  x = kLeft;

  y += sub_height + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0xFFFF0000, 0xFF7F0000, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0xFF800000, 0xFF000000, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x7FFF0000, 0x7F7F0000, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x7F800000, 0x7F000000, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x00FF0000, 0x007F0000, 4);
  x += sub_width + 2;
  GenerateRGBACheckerboard(pixels, x, y, sub_width, sub_height, (*surface)->pitch, 0x00800000, 0x00000000, 4);

  SDL_UnlockSurface(*surface);

  return 0;
}
