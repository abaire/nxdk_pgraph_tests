#include "pixel_shader_tests.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <windows.h>
#pragma clang diagnostic pop

#include <xboxkrnl/xboxkrnl.h>

#include <cstring>
#include <memory>
#include <vector>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_format.h"
#include "texture_generator.h"
#include "third_party/gpu_m2m.h"
#include "xbox-swizzle/swizzle.h"
#include "xbox_math_matrix.h"

static constexpr char kPassthrough[] = "Passthru";
static constexpr char kPassthroughClamping[] = "PassthruClamping";
static constexpr char kClipPlane[] = "ClipPlane";
static constexpr char kBumpEnvMap[] = "BumpEnvMap";
static constexpr char kBumpEnvMapLuminance[] = "BumpEnvMapLuminance";
static constexpr char kBumpEnvMapChannels[] = "BumpEnvMapChannels";
// static constexpr char kBRDF[] = "BRDF";
static constexpr char kDotST[] = "DotST";
static constexpr char kDotZW[] = "DotZW";
static constexpr char kStageDependentAR[] = "StageDependentAlphaRed";
static constexpr char kStageDependentGB[] = "StageDependentGreenBlue";

// Texel value used by the DotZW_HILO_* tests. Its 16-bit halves (0x1234, 0x5678) differ from every byte pair the
// HILO lookup could otherwise be built from.
static constexpr uint32_t kDotZWHiLoTexel = 0x12345678;
// Texel used by the DotZW_HILOHemi_*_Neg tests. Its 16-bit halves are the two's complement negations of the halves
// of kDotZWHiLoTexel.
static constexpr uint32_t kDotZWHiLoHemiNegativeTexel = 0xEDCCA988;

struct NamedDotZWDepthFormat {
  const char *name;
  TestHost::SurfaceZetaFormat format;
  bool float_depth;
};

static constexpr NamedDotZWDepthFormat kDotZWDepthFormats[] = {
    {"DotZW_Z16", TestHost::SZF_Z16, false},
    {"DotZW_Z16F", TestHost::SZF_Z16, true},
    {"DotZW_Z24", TestHost::SZF_Z24S8, false},
    {"DotZW_Z24F", TestHost::SZF_Z24S8, true},
};

struct NamedTextureFormat {
  const char *name;
  uint32_t format;
};

static constexpr NamedTextureFormat kDotZWHiLoFormats[] = {
    {"DotZW_HILO_A8R8G8B8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8},
    {"DotZW_HILO_X8R8G8B8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8},
    {"DotZW_HILO_A8B8G8R8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8},
    {"DotZW_HILO_B8G8R8A8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_B8G8R8A8},
    {"DotZW_HILO_R8G8B8A8", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R8G8B8A8},
};

// With a stage 0 texel of (1, 0, 0) (dotmap_zero_to_one), z = tex1.s and w = tex2.s.
static const std::vector<PixelShaderTests::DotZWCase> kDotZWDepthCases = {
    {"z/w = 0/1", {0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 0.25/1", {0.25f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 0.5/1", {0.5f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 1/1", {1.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 1.5/1", {1.5f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 255/1", {255.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 256/1", {256.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 4096/1", {4096.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 65535/1", {65535.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 65536/1", {65536.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 16777215/1", {16777215.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 16777216/1", {16777216.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
    {"z/w = 1/4", {1.f, 0.f, 0.f}, {4.f, 0.f, 0.f}},
};

struct NamedHiLoHemiTest {
  const char *name;
  uint32_t format;
  uint32_t texel;
  bool signed_texture;
};

static constexpr NamedHiLoHemiTest kDotZWHiLoHemiTests[] = {
    {"DotZW_HILOHemi_A8R8G8B8_Pos", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8, kDotZWHiLoTexel, false},
    {"DotZW_HILOHemi_A8R8G8B8_Neg", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8, kDotZWHiLoHemiNegativeTexel, false},
    {"DotZW_HILOHemi_YB16YA16_Pos", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16, kDotZWHiLoTexel, false},
    {"DotZW_HILOHemi_YB16YA16_Neg", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16, kDotZWHiLoHemiNegativeTexel, false},
    {"DotZW_HILOHemi_A8R8G8B8_PosS", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8, kDotZWHiLoTexel, true},
    {"DotZW_HILOHemi_A8R8G8B8_NegS", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8, kDotZWHiLoHemiNegativeTexel, true},
    {"DotZW_HILOHemi_YB16YA16_PosS", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16, kDotZWHiLoTexel, true},
    {"DotZW_HILOHemi_YB16YA16_NegS", NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16, kDotZWHiLoHemiNegativeTexel, true},
};

// With dotmap_hilo_1 the stage 0 texel is (HI, LO, 1).
static const std::vector<PixelShaderTests::DotZWCase> kDotZWHiLoCases = {
    {"z = 65535 * HI, w = 1", {65535.f, 0.f, 0.f}, {0.f, 0.f, 1.f}},
    {"z = 65535 * LO, w = 1", {0.f, 65535.f, 0.f}, {0.f, 0.f, 1.f}},
    {"z = 4660 * 1, w = 1", {0.f, 0.f, 4660.f}, {0.f, 0.f, 1.f}},
    {"z = 65535 * HI, w = 256 * LO", {65535.f, 0.f, 0.f}, {0.f, 256.f, 0.f}},
};

// With dotmap_hilo_hemisphere the stage 0 texel is (HI, LO, Z).
static const std::vector<PixelShaderTests::DotZWCase> kDotZWHiLoHemiCases = {
    {"z = 65535 * HI, w = Z", {65535.f, 0.f, 0.f}, {0.f, 0.f, 1.f}},
    {"z = -65535 * HI, w = Z", {-65535.f, 0.f, 0.f}, {0.f, 0.f, 1.f}},
    {"z = 65535 * LO, w = Z", {0.f, 65535.f, 0.f}, {0.f, 0.f, 1.f}},
    {"z = -65535 * LO, w = Z", {0.f, -65535.f, 0.f}, {0.f, 0.f, 1.f}},
};

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc Passthru
 *  Demonstrates behavior of PS_TEXTUREMODES_PASSTHRU, which simply utilizes texture coordinates as colors.
 *
 * @tc PassthruClamping
 *  Validates that PS_TEXTUREMODES_PASSTHRU clamps texture coordinates to [0, 1] before passing them to the register
 *  combiners. Multi-stage color combiners apply multiplication, addition, and subtraction against known constants.
 *  Top row uses a 3-stage combiner (Mul -> Add -> Sub); bottom row uses a 2-stage combiner (Sub -> Mul + Add).
 *  Four quads per row test [0, 1], negative [-1, 0], above one [1, 2], and mixed [-0.5, 1.5] coordinates.
 *  Out-of-range regions appear as solid clamped plateaus on hardware, whereas unclamped coordinates produce gradients.
 *
 * @tc ClipPlane
 *   Demonstrates behavior of PS_TEXTUREMODES_CLIPPLANE. Various mock values for clipping planes are assigned to texture
 *   coordinates for stages 0 (red), 1 (green), and 2 (blue). The values of the coordinates are summarized in the image,
 *   with "1" used to indicate a positive value and "-" to indicate a negative one. The comparator function is set for
 *   each quad in the image with a similar shorthand indicating whether results < 0 are clipped ("-") or >= 0 ("0").
 *
 * @tc BumpEnvMap
 *   Demonstrates behavior of PS_TEXTUREMODES_BUMPENVMAP with various values for the NV097_SET_TEXTURE_SET_BUMP_ENV_MAT
 *   matrix. Values are {-1.f, 0.f, 1.f, 0.f}, {1.f, 1.f, 1.f, 1.f}, {0.f, 0.2f, 0.f, 0.75f},
 *   {0.5f, -0.5f, 0.5f, -0.5f}, {0.3f, 0.5f, 0.7f, 1.f}, {0.f, 1.f, -1.f, 0.f}, {0.f, 0.f, 1.f, 1.f},
 *   {0.5f, 0.8f, 0.f, 0.f},
 *
 * @tc BumpEnvMapLuminance
 *   Demonstrates behavior of PS_TEXTUREMODES_BUMPENVMAP_LUM with various values for
 *   NV097_SET_TEXTURE_SET_BUMP_ENV_SCALE and NV097_SET_TEXTURE_SET_BUMP_ENV_OFFSET. Outputs are grouped by the env bump
 *   matrix (the value of each element is identical and printed in row 1). Columns are divided up by the scale factor,
 *   whose value is printed in row 2. Rows are defined by the offset value: {0, 0.25, 0.75, 1.0}.
 *
 * @tc BumpEnvMapChannels
 *   Renders patches with a passthrough vertex shader, blending disabled, using PS_TEXTUREMODES_BUMPENVMAP on stage 1
 *   with a constant texture coordinate of (128.5, 128.5) / 256, NV097_SET_TEXTURE_SET_BUMP_ENV_SCALE of 1 and
 *   NV097_SET_TEXTURE_SET_BUMP_ENV_OFFSET of 0. Stage 0 is a swizzled 16x16 A8R8G8B8 texture in which one byte holds a
 *   test value, the other color bytes are 0 and alpha is FF (unless alpha holds the value), using point sampling.
 *   Stage 1 is a 256x256 swizzled A8R8G8B8 texture whose texel (x, y) has red = x, green = y, blue = 0, using point
 *   sampling and clamp to edge. Every patch outputs stage 1 unmodified.
 *   The top grid uses NV097_SET_TEXTURE_SET_BUMP_ENV_MAT of 0.25 on the diagonal (mat00 and mat11) and 0 elsewhere.
 *   Each column uses the value printed above it (00, 01, 40, 7F, 80, 81, C0, FF). Rows:
 *   R s: value in R, all channels signed.
 *   A s: value in alpha (R, G, and B 0), all channels signed.
 *   The bottom grid (Mat) uses the value 40 with no channels signed, in B (row B 40) or G (row G 40). Each column
 *   sets only the named bump env matrix entry (m00, m01, m10, m11, as passed to TextureStage::SetBumpEnv) to 0.25 and
 *   the others to 0.
 *   The R s and A s rows read 128,128 in every patch.
 *   In the bottom grid (red,green), B 40 reads 160,128 (m00), 128,160 (m01), 128,128 (m10), and 128,128 (m11), and
 *   G 40 reads 128,128 (m00), 128,128 (m01), 128,160 (m10), and 160,128 (m11).
 *
 * @tc DotST
 *   Renders a quad using PS_TEXTUREMODES_DOT_ST. Texture stage 0 is set to a bump map, stage 2 to an image with
 *   diagonal lines. Texture coordinates 1 are set to a normalized vector from the eye coordinate to each vertex
 *   (technically to a virtual position rather than the actual vertex position) and coordinate 2 is set to a normalized
 *   vector from the vertex to a virtual light. See
 *   https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texm3x2tex---ps
 *
 * @tc DotZW
 *   Renders a quad using PS_TEXTUREMODES_DOT_ZW. Texture stage 0 is set to a bump map. Tex coords for stages 1 and 2
 *   define a 3x2 matrix multiplied against the texture 0 sampler to determine the Z and W components of the fragment's
 *   depth (z = tex1.uvw * tex0.rgb, w = tex2.uvw * tex0.rgb, final depth = z/w).
 *   See https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texm3x2depth---ps
 *
 * @tc DotZW_Z16
 *   Stage 0 is a 4x4 A8R8G8B8 texture whose every texel is 0xFFFF0000; with dotmap_zero_to_one, z = tex1.s and
 *   w = tex2.s. One 16x16 PS_TEXTUREMODES_DOT_ZW quad is drawn per listed z/w on a 16-bit fixed point zeta surface
 *   (vertex z = 0, depth test ALWAYS, depth clip 0..16777216) and the zeta word at each quad's center is printed.
 *   The stored value is the quotient in zeta units with the fraction truncated: 0/1, 0.25/1, 0.5/1 and 1/4 store
 *   0x0000, 1/1 and 1.5/1 store 0x0001, 255/1 stores 0x00FF, 256/1 stores 0x0100, 4096/1 stores 0x1000, and 65535/1
 *   and larger store 0xFFFF.
 *
 * @tc DotZW_Z16F
 *   As DotZW_Z16 on a 16-bit floating point zeta surface. The printed words are the raw stored bits: 0/1 stores
 *   0x0000, 0.25/1 and 1/4 store 0x5000, 0.5/1 stores 0x6000, 1/1 stores 0x7000, 1.5/1 stores 0x7800, 255/1 stores
 *   0xEFE0, 256/1 stores 0xF000, and 4096/1 and larger store 0xFFFF.
 *
 * @tc DotZW_Z24
 *   As DotZW_Z16 on a 24-bit fixed point zeta surface; the printed value is the 24-bit depth with stencil removed.
 *   The stored value is the quotient in zeta units with the fraction truncated: 0/1, 0.25/1, 0.5/1 and 1/4 store
 *   0x000000, 1/1 and 1.5/1 store 0x000001, 255/1 stores 0x0000FF, 256/1 stores 0x000100, 4096/1 stores 0x001000,
 *   65535/1 stores 0x00FFFF, 65536/1 stores 0x010000, and 16777215/1 and 16777216/1 store 0xFFFFFF.
 *
 * @tc DotZW_Z24F
 *   As DotZW_Z24 on a 24-bit floating point zeta surface; the printed value is the raw 24-bit depth. 0/1 stores
 *   0x000000, 0.25/1 and 1/4 store 0x7D0000, 0.5/1 stores 0x7E0000, 1/1 stores 0x7F0000, 1.5/1 stores 0x7F8000,
 *   255/1 stores 0x86FE00, 256/1 stores 0x870000, 4096/1 stores 0x8B0000, 65535/1 stores 0x8EFFFE, 65536/1 stores
 *   0x8F0000, 16777215/1 stores 0x96FFFF and 16777216/1 stores 0x970000.
 *
 * @tc DotZW_HILO_A8R8G8B8
 *   NV097_SET_DOT_RGBMAPPING is 0x044 (dotmap_hilo_1 for stages 1 and 2). Every texel of the 4x4 swizzled stage 0
 *   texture is the 32-bit word 0x12345678 in the listed format. One PS_TEXTUREMODES_DOT_ZW quad is drawn per row on a
 *   24-bit fixed point zeta surface, with tex1/tex2 chosen so the rows compute z = 65535 * HI, z = 65535 * LO,
 *   z = 4660 (independent of the texel) and z / w = 65535 * HI / (256 * LO); the 24-bit depth at each quad's center
 *   is printed. HI is formed from the texel's alpha and red bytes and LO from its green and blue bytes. The rows
 *   print 0x001233, 0x005677, 0x001234 and 0x000035.
 *
 * @tc DotZW_HILO_X8R8G8B8
 *   As DotZW_HILO_A8R8G8B8 with an X8R8G8B8 texture. The X byte is read as 0xFF: the rows print 0x00FF33, 0x005677,
 *   0x001234 and 0x0002F3.
 *
 * @tc DotZW_HILO_A8B8G8R8
 *   As DotZW_HILO_A8R8G8B8 with an A8B8G8R8 texture (alpha 0x12, red 0x78, green 0x56, blue 0x34). The rows print
 *   0x001277, 0x005633, 0x001234 and 0x000036.
 *
 * @tc DotZW_HILO_B8G8R8A8
 *   As DotZW_HILO_A8R8G8B8 with a B8G8R8A8 texture (alpha 0x78, red 0x56, green 0x34, blue 0x12). The rows print
 *   0x007855, 0x003411, 0x001234 and 0x00024F.
 *
 * @tc DotZW_HILO_R8G8B8A8
 *   As DotZW_HILO_A8R8G8B8 with an R8G8B8A8 texture (alpha 0x78, red 0x12, green 0x34, blue 0x56). The rows print
 *   0x007811, 0x003455, 0x001234 and 0x00024B.
 *
 * @tc DotZW_HILOHemi_A8R8G8B8_Pos
 *   NV097_SET_DOT_RGBMAPPING is 0x077 (dotmap_hilo_hemisphere for stages 1 and 2). Every texel of the 4x4 swizzled
 *   A8R8G8B8 stage 0 texture is the 32-bit word 0x12345678. One PS_TEXTUREMODES_DOT_ZW quad is drawn per row on a
 *   24-bit fixed point zeta surface. Stage 2's texture coordinates are (0, 0, 1), so w is the third component of the
 *   dot-mapped texel (Z). Stage 1's texture coordinates are chosen so the rows compute z = 65535 * HI, z = -65535 * HI,
 *   z = 65535 * LO and z = -65535 * LO, where HI and LO are the first and second components of the dot-mapped texel.
 *   The 24-bit depth at each quad's center is printed. The rows print 0x003252, 0xFFFFFF, 0x00EF0C and 0xFFFFFF,
 *   matching HI = 0x1234 / 32767 (alpha and red bytes), LO = 0x5678 / 32767 (green and blue bytes) and
 *   Z = sqrt(1 - HI^2 - LO^2). Rows whose z / w is negative store 0xFFFFFF.
 *
 * @tc DotZW_HILOHemi_A8R8G8B8_Neg
 *   As DotZW_HILOHemi_A8R8G8B8_Pos with the texel word 0xEDCCA988, whose 16-bit halves are the two's complement
 *   negations of 0x1234 and 0x5678. The rows print 0xFFFFFF, 0x003252, 0xFFFFFF and 0x00EF0C: HI and LO are read as
 *   signed 16-bit values.
 *
 * @tc DotZW_HILOHemi_YB16YA16_Pos
 *   As DotZW_HILOHemi_A8R8G8B8_Pos with an SZ_YB_16_YA_16 stage 0 texture (HI in YB, LO in YA). The rows print the
 *   same values as DotZW_HILOHemi_A8R8G8B8_Pos.
 *
 * @tc DotZW_HILOHemi_YB16YA16_Neg
 *   As DotZW_HILOHemi_A8R8G8B8_Neg with an SZ_YB_16_YA_16 stage 0 texture. The rows print the same values as
 *   DotZW_HILOHemi_A8R8G8B8_Neg.
 *
 * @tc DotZW_HILOHemi_A8R8G8B8_PosS
 *   As DotZW_HILOHemi_A8R8G8B8_Pos with ASIGNED, RSIGNED, GSIGNED, and BSIGNED set on stage 0. The rows print the same
 *   values as DotZW_HILOHemi_A8R8G8B8_Pos: the sign flags do not change the HILO hemisphere input.
 *
 * @tc DotZW_HILOHemi_A8R8G8B8_NegS
 *   As DotZW_HILOHemi_A8R8G8B8_Neg with ASIGNED, RSIGNED, GSIGNED, and BSIGNED set on stage 0. The rows print the same
 *   values as DotZW_HILOHemi_A8R8G8B8_Neg.
 *
 * @tc DotZW_HILOHemi_YB16YA16_PosS
 *   As DotZW_HILOHemi_YB16YA16_Pos with ASIGNED, RSIGNED, GSIGNED, and BSIGNED set on stage 0. The rows print the same
 *   values as DotZW_HILOHemi_YB16YA16_Pos.
 *
 * @tc DotZW_HILOHemi_YB16YA16_NegS
 *   As DotZW_HILOHemi_YB16YA16_Neg with ASIGNED, RSIGNED, GSIGNED, and BSIGNED set on stage 0. The rows print the same
 *   values as DotZW_HILOHemi_YB16YA16_Neg.
 *
 * @tc StageDependentAlphaRed
 *   Renders a quad using PS_TEXTUREMODES_DPNDNT_AR. Texture stage 0 is set to a gradient textured. The sampled alpha
 *   and red channels from this texture are used as UV coordinates into the texture at stage 2.
 *
 * @tc StageDependentGreenBlue
 *   Renders a quad using PS_TEXTUREMODES_DPNDNT_GB. Texture stage 0 is set to a gradient textured. The sampled green
 *   and blue channels from this texture are used as UV coordinates into the texture at stage 2.
 *
 */
PixelShaderTests::PixelShaderTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Pixel shader", config) {
  tests_[kPassthrough] = [this]() { TestPassthrough(); };
  tests_[kPassthroughClamping] = [this]() { TestPassthroughClamping(); };
  tests_[kClipPlane] = [this]() { TestClipPlane(); };
  tests_[kBumpEnvMap] = [this]() { TestBumpEnvMap(); };
  tests_[kBumpEnvMapLuminance] = [this]() { TestBumpEnvMap(true); };
  tests_[kBumpEnvMapChannels] = [this]() { TestBumpEnvMapChannels(); };

  tests_[kDotST] = [this]() { TestDotST(); };
  tests_[kDotZW] = [this]() { TestDotZW(); };

  for (auto &format : kDotZWDepthFormats) {
    std::string name = format.name;
    tests_[name] = [this, name, &format]() {
      TestDotZWReadback(name, "Depth of DOT_ZW quads, texel (1, 0, 0)", format.format, format.float_depth,
                        NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8, 0xFFFF0000, 0, kDotZWDepthCases);
    };
  }
  for (auto &format : kDotZWHiLoFormats) {
    std::string name = format.name;
    tests_[name] = [this, name, &format]() {
      TestDotZWReadback(name, "HILO_1 texel word 0x12345678, Z24 depth", TestHost::SZF_Z24S8, false, format.format,
                        kDotZWHiLoTexel, 0x044, kDotZWHiLoCases);
    };
  }

  for (auto &test : kDotZWHiLoHemiTests) {
    std::string name = test.name;
    tests_[name] = [this, name, &test]() {
      TestDotZWReadback(
          name,
          test.signed_texture ? "HILO_HEMISPHERE texel, ARGB signed, Z24 depth" : "HILO_HEMISPHERE texel, Z24 depth",
          TestHost::SZF_Z24S8, false, test.format, test.texel, 0x077, kDotZWHiLoHemiCases, test.signed_texture);
    };
  }

  tests_[kStageDependentAR] = [this]() { TestDependentColorChannel(); };
  tests_[kStageDependentGB] = [this]() { TestDependentColorChannel(true); };
}

void PixelShaderTests::Initialize() {
  TestSuite::Initialize();

  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z16, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());

  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  water_bump_map_.LoadPNG("D:\\pixel_shader\\water_bump_map.png");
  bump_map_test_image_.LoadPNG("D:\\pixel_shader\\bump_map_test_image.png");
}

void PixelShaderTests::TestPassthrough() {
  host_.PrepareDraw(0xFF222222);

  static constexpr auto kQuadSize = 256;
  auto draw_quad = [this](float left, float top) {
    host_.SetDiffuse(0xFF7F7F7F);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.f, 0.f, 1.f, 0.25f);
    host_.SetScreenVertex(left, top);

    host_.SetTexCoord0(0.f, 1.f, 0.f, 0.5f);
    host_.SetScreenVertex(left + kQuadSize, top);

    host_.SetTexCoord0(1.f, 0.f, 0.f, 0.75f);
    host_.SetScreenVertex(left + kQuadSize, top + kQuadSize);

    host_.SetTexCoord0(1.f, 1.f, 0.4f, 0.33f);
    host_.SetScreenVertex(left, top + kQuadSize);
    host_.End();
  };

  // The stage must be enabled. If it is not, SRC_TEX0 will be (0, 0, 0, 1) and the per-vertex coords will be ignored.
  host_.SetTextureStageEnabled(0, true);
  host_.SetupTextureStages();

  host_.SetShaderStageProgram(TestHost::STAGE_PASS_THROUGH);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

  draw_quad(host_.CenterX(kQuadSize), host_.CenterY(kQuadSize));

  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  pb_print("%s\n", kPassthrough);
  pb_print("Tex coords are used as colors\n");
  pb_draw_text_screen();

  FinishDraw(kPassthrough);
}

void PixelShaderTests::TestPassthroughClamping() {
  host_.PrepareDraw(0xFF222222);

  // The stage must be enabled. If it is not, SRC_TEX0 will be (0, 0, 0, 1) and the per-vertex coords will be ignored.
  host_.SetTextureStageEnabled(0, true);
  host_.SetupTextureStages();

  host_.SetShaderStageProgram(TestHost::STAGE_PASS_THROUGH);

  struct QuadCoords {
    float s_min;
    float s_max;
    float t_min;
    float t_max;
  };

  static constexpr QuadCoords kQuadRanges[] = {
      {0.0f, 1.0f, 0.0f, 1.0f},    // In-range [0.0, 1.0]
      {-1.0f, 0.0f, -1.0f, 0.0f},  // Negative [-1.0, 0.0]
      {1.0f, 2.0f, 1.0f, 2.0f},    // Above 1 [1.0, 2.0]
      {-0.5f, 1.5f, -0.5f, 1.5f},  // Mixed [-0.5, 1.5]
  };

  static constexpr float kQuadWidth = 110.0f;
  static constexpr float kQuadHeight = 100.0f;
  static constexpr float kQuadLefts[] = {35.0f, 185.0f, 335.0f, 485.0f};

  auto draw_quad = [this](float left, float top, const QuadCoords &coords) {
    host_.SetDiffuse(0xFFFFFFFF);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(coords.s_min, coords.t_min, 0.5f, 1.0f);
    host_.SetScreenVertex(left, top);

    host_.SetTexCoord0(coords.s_max, coords.t_min, 0.5f, 1.0f);
    host_.SetScreenVertex(left + kQuadWidth, top);

    host_.SetTexCoord0(coords.s_max, coords.t_max, 0.5f, 1.0f);
    host_.SetScreenVertex(left + kQuadWidth, top + kQuadHeight);

    host_.SetTexCoord0(coords.s_min, coords.t_max, 0.5f, 1.0f);
    host_.SetScreenVertex(left, top + kQuadHeight);
    host_.End();
  };

  // Top Row: 3-stage combiner (Mul -> Add -> Sub)
  // Stage 0: R0 = Tex0 * C0 (C0 = 0.5)
  // Stage 1: R1 = R0 + C0   (C0 = 0.2)
  // Stage 2: R0 = C0 - R1   (C0 = 0.8) -> R0 = 0.6 - (Tex0 * 0.5)
  host_.SetCombinerControl(3);

  host_.SetCombinerFactorC0(0, 0.5f, 0.5f, 0.5f, 0.5f);
  host_.SetInputColorCombiner(0, TestHost::ColorInput(TestHost::SRC_TEX0, TestHost::MAP_SIGNED_IDENTITY),
                              TestHost::ColorInput(TestHost::SRC_C0, TestHost::MAP_UNSIGNED_IDENTITY));
  host_.SetOutputColorCombiner(0, TestHost::DST_R0);
  host_.SetInputAlphaCombiner(0, TestHost::ZeroInput(), TestHost::ZeroInput());
  host_.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD);

  host_.SetCombinerFactorC0(1, 0.2f, 0.2f, 0.2f, 0.2f);
  host_.SetInputColorCombiner(
      1, TestHost::ColorInput(TestHost::SRC_R0, TestHost::MAP_SIGNED_IDENTITY), TestHost::OneInput(),
      TestHost::ColorInput(TestHost::SRC_C0, TestHost::MAP_UNSIGNED_IDENTITY), TestHost::OneInput());
  host_.SetOutputColorCombiner(1, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R1);
  host_.SetInputAlphaCombiner(1, TestHost::ZeroInput(), TestHost::ZeroInput());
  host_.SetOutputAlphaCombiner(1, TestHost::DST_DISCARD);

  host_.SetCombinerFactorC0(2, 0.8f, 0.8f, 0.8f, 0.8f);
  host_.SetInputColorCombiner(2, TestHost::ColorInput(TestHost::SRC_C0, TestHost::MAP_UNSIGNED_IDENTITY),
                              TestHost::OneInput(), TestHost::ColorInput(TestHost::SRC_R1, TestHost::MAP_SIGNED_NEGATE),
                              TestHost::OneInput());
  host_.SetOutputColorCombiner(2, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
  host_.SetInputAlphaCombiner(2, TestHost::ZeroInput(), TestHost::ZeroInput());
  host_.SetOutputAlphaCombiner(2, TestHost::DST_DISCARD);

  host_.SetFinalCombiner0Just(TestHost::SRC_R0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  static constexpr float kTopRowY = 125.0f;
  for (size_t i = 0; i < 4; ++i) {
    draw_quad(kQuadLefts[i], kTopRowY, kQuadRanges[i]);
  }

  // Bottom Row: 2-stage combiner (Sub -> Mul + Add)
  // Stage 0: R0 = C0 - Tex0 (C0 = 0.5)
  // Stage 1: R0 = (R0 * C0) + C1 (C0 = 0.5, C1 = 0.25) -> R0 = 0.5 - (Tex0 * 0.5)
  host_.SetCombinerControl(2);

  host_.SetCombinerFactorC0(0, 0.5f, 0.5f, 0.5f, 0.5f);
  host_.SetInputColorCombiner(
      0, TestHost::ColorInput(TestHost::SRC_C0, TestHost::MAP_UNSIGNED_IDENTITY), TestHost::OneInput(),
      TestHost::ColorInput(TestHost::SRC_TEX0, TestHost::MAP_SIGNED_NEGATE), TestHost::OneInput());
  host_.SetOutputColorCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
  host_.SetInputAlphaCombiner(0, TestHost::ZeroInput(), TestHost::ZeroInput());
  host_.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD);

  host_.SetCombinerFactorC0(1, 0.5f, 0.5f, 0.5f, 0.5f);
  host_.SetCombinerFactorC1(1, 0.25f, 0.25f, 0.25f, 0.25f);
  host_.SetInputColorCombiner(1, TestHost::ColorInput(TestHost::SRC_R0, TestHost::MAP_SIGNED_IDENTITY),
                              TestHost::ColorInput(TestHost::SRC_C0, TestHost::MAP_UNSIGNED_IDENTITY),
                              TestHost::ColorInput(TestHost::SRC_C1, TestHost::MAP_UNSIGNED_IDENTITY),
                              TestHost::OneInput());
  host_.SetOutputColorCombiner(1, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
  host_.SetInputAlphaCombiner(1, TestHost::ZeroInput(), TestHost::ZeroInput());
  host_.SetOutputAlphaCombiner(1, TestHost::DST_DISCARD);

  host_.SetFinalCombiner0Just(TestHost::SRC_R0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  static constexpr float kBottomRowY = 275.0f;
  for (size_t i = 0; i < 4; ++i) {
    draw_quad(kQuadLefts[i], kBottomRowY, kQuadRanges[i]);
  }

  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  pb_printat(0, 2, (char *)"Pixel shader: PassthruClamping");
  pb_printat(1, 2, (char *)"Validates [0, 1] clamping of passthrough coordinates");
  pb_printat(2, 2, (char *)"Top: Mul->Add->Sub | Bottom: Sub->Mul+Add");
  pb_printat(3, 2, (char *)"[0.0, 1.0]     [-1.0, 0.0]     [1.0, 2.0]     [-0.5, 1.5]");
  pb_printat(15, 2, (char *)"Expected: Out-of-bounds regions show solid clamped color");
  pb_draw_text_screen();

  FinishDraw(kPassthroughClamping);
}

void PixelShaderTests::TestClipPlane() {
  host_.PrepareDraw();

  // No configuration of the stage is necessary, and no texture should be bound.

  static constexpr uint32_t kBackgroundColor = 0xFF333333;
  static constexpr uint32_t kRedFragmentColor = 0xFF7F44DD;
  static constexpr uint32_t kGreenFragmentColor = 0xFF6EDD44;
  static constexpr uint32_t kBlueFragmentColor = 0xFFEE6655;

  static constexpr auto kQuadSize = 64;
  auto draw_quad = [this](float left, float top, uint32_t color) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(color);
    host_.SetTexCoord0(0.f, 0.1f, -0.02f, -0.25f);
    host_.SetTexCoord1(-0.1f, -0.1f, 0.02f, 0.25f);
    host_.SetTexCoord2(-0.1f, -0.1f, -0.1f, 0.1f);
    host_.SetScreenVertex(left, top);

    host_.SetTexCoord0(1.f, -0.3f, 1.f, 0.f);
    host_.SetTexCoord1(0.1f, 0.3f, -0.2f, -0.01f);
    host_.SetTexCoord2(0.1f, -0.1f, -0.1f, -0.1f);
    host_.SetScreenVertex(left + kQuadSize, top);

    host_.SetTexCoord0(-1.f, -0.1f, -0.1f, 0.5f);
    host_.SetTexCoord1(1.f, 0.1f, 0.1f, -0.25f);
    host_.SetTexCoord2(-0.1f, 0.1f, -0.1f, -0.1f);
    host_.SetScreenVertex(left + kQuadSize, top + kQuadSize);

    host_.SetTexCoord0(-0.1f, 2.f, 3.f, 0.25f);
    host_.SetTexCoord1(0.1f, -0.6f, 1.1f, -0.35f);
    host_.SetTexCoord2(-0.1f, -0.1f, 0.1f, -0.1f);
    host_.SetScreenVertex(left, top + kQuadSize);
    host_.End();
  };

  static constexpr float kSpacing = kQuadSize + 16.f;

  static constexpr float kHorizontalStart = 32.f;
  float left = kHorizontalStart;
  static constexpr float kTextColumnStart = 2;
  int tex_col = kTextColumnStart;

  float top = 208.f;
  int tex_row = 6;

  // The stage must be enabled. If it is not, SRC_TEXx will be (0, 0, 0, 1) and the per-vertex coords will be ignored.
  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, true);
  host_.SetTextureStageEnabled(2, true);
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  for (auto s_ge_zero : {false, true}) {
    for (auto t_ge_zero : {false, true}) {
      for (auto r_ge_zero : {false, true}) {
        for (auto q_ge_zero : {false, true}) {
          host_.SetShaderStageProgram(TestHost::STAGE_NONE);
          draw_quad(left, top, kBackgroundColor);

          host_.SetShaderStageProgram(TestHost::STAGE_CLIP_PLANE);
          host_.SetShaderClipPlaneComparator(0, s_ge_zero, t_ge_zero, r_ge_zero, q_ge_zero);
          draw_quad(left, top, kRedFragmentColor);

          host_.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_CLIP_PLANE);
          host_.SetShaderClipPlaneComparator(1, s_ge_zero, t_ge_zero, r_ge_zero, q_ge_zero);
          draw_quad(left, top, kGreenFragmentColor);

          host_.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_NONE, TestHost::STAGE_CLIP_PLANE);
          host_.SetShaderClipPlaneComparator(2, s_ge_zero, t_ge_zero, r_ge_zero, q_ge_zero);
          draw_quad(left, top, kBlueFragmentColor);

          pb_printat(tex_row, tex_col, "%s%s%s%s", s_ge_zero ? "0" : "-", t_ge_zero ? "0" : "-", r_ge_zero ? "0" : "-",
                     q_ge_zero ? "0" : "-");
          left += kSpacing;
          tex_col += 8;

          if (left + kQuadSize >= host_.GetFramebufferWidthF()) {
            left = kHorizontalStart;
            top += kSpacing + 16.f;

            tex_row += 4;
            tex_col = kTextColumnStart;
          }
        }
      }
    }
  }

  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetTextureStageEnabled(0, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetupTextureStages();

  pb_printat(0, 0, "%s\n", kClipPlane);
  pb_printat(1, 0, "Tex coords are used to cull fragments based on sign\n");
  pb_printat(2, 0, "Red   11-- 1-11 ---1 -111\n");
  pb_printat(3, 0, "Green --11 11-- 111- 1---\n");
  pb_printat(4, 0, "Blue ---1 1--- -1-- --1-\n");
  pb_draw_text_screen();

  FinishDraw(kClipPlane);
}

void PixelShaderTests::TestBumpEnvMap(bool luminance) {
  host_.PrepareDraw(0xFF222222);

  static constexpr auto kTop = 64.f;
  const auto kQuadSize = luminance ? 64.f : 128.f;
  const auto kQuadSpacing = kQuadSize + 16.f;
  static constexpr auto kReferenceLeft = 8.f;
  DrawPlainImage(kReferenceLeft, kTop, bump_map_test_image_, kQuadSize);
  DrawPlainImage(kReferenceLeft, kTop + kQuadSize + 16.f, water_bump_map_, kQuadSize);

  // The BumpEnv stage reads the normal map from a previous stage (for stage 1, only stage 0 may be used, for later
  // stages SetShaderStageInput could be used to pick a previous stage).
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE,
                              luminance ? TestHost::STAGE_BUMPENVMAP_LUMINANCE : TestHost::STAGE_BUMPENVMAP);
  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, true);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX1);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX1, true);

  {
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    texture_stage.SetImageDimensions(water_bump_map_.width, water_bump_map_.height);
    water_bump_map_.CopyTo(host_.GetTextureMemoryForStage(0));
  }
  {
    auto &texture_stage = host_.GetTextureStage(1);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    texture_stage.SetImageDimensions(bump_map_test_image_.width, bump_map_test_image_.height);
    bump_map_test_image_.CopyTo(host_.GetTextureMemoryForStage(1));
  }
  host_.SetupTextureStages();

  auto draw_quad = [this, kQuadSize](float left, float top) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.f, 0.f);
    host_.SetTexCoord1(0.f, 0.f);
    host_.SetScreenVertex(left, top);

    host_.SetTexCoord0(static_cast<float>(water_bump_map_.width), 0.f);
    host_.SetTexCoord1(static_cast<float>(bump_map_test_image_.width), 0.f);
    host_.SetScreenVertex(left + kQuadSize, top);

    host_.SetTexCoord0(static_cast<float>(water_bump_map_.width), static_cast<float>(water_bump_map_.height));
    host_.SetTexCoord1(static_cast<float>(bump_map_test_image_.width), static_cast<float>(bump_map_test_image_.height));
    host_.SetScreenVertex(left + kQuadSize, top + kQuadSize);

    host_.SetTexCoord0(0.f, static_cast<float>(water_bump_map_.height));
    host_.SetTexCoord1(0.f, static_cast<float>(bump_map_test_image_.height));
    host_.SetScreenVertex(left, top + kQuadSize);
    host_.End();
  };

  const auto kLeft = kReferenceLeft + kQuadSize + 16.f;

  float left = kLeft;
  float top = kTop;

  // Note that values must be in the range -1, 1 or hardware will assert.
  if (luminance) {
    static constexpr float kEnvMapMatrices[][4] = {
        {0.f, 0.f, 0.f, 0.f},  // 0.f cancels out the normal map jitter entirely and produces the source image.
        {0.5f, 0.5f, 0.5f, 0.5f},
    };

    static constexpr float kLuminanceTitleSpace = 32.f;
    top += kLuminanceTitleSpace;

    int matrix_col = 17;
    int scale_col = 10;

    for (auto matrix : kEnvMapMatrices) {
      pb_printat(1, matrix_col, "0.%d", static_cast<int>(matrix[0] * 10));
      matrix_col += 27;

      for (auto scale : {0.f, 1.f, 2.f}) {
        for (auto offset : {0.f, 0.25f, 0.75f, 1.f}) {
          auto &texture_stage = host_.GetTextureStage(1);
          texture_stage.SetBumpEnv(matrix[0], matrix[1], matrix[2], matrix[3], scale, offset);
          host_.SetupTextureStages();

          draw_quad(left, top);

          top += kQuadSpacing;
        }

        top = kTop + kLuminanceTitleSpace;
        left += kQuadSpacing;
        pb_printat(2, scale_col, "%d", static_cast<int>(scale));
        scale_col += 8;
      }

      left += kQuadSpacing * 0.5f;
      scale_col += 4;
    }
  } else {
    static constexpr float kEnvMapMatrices[][4] = {
        // {0.f, 0.f, 0.f, 0.f}, // 0.f cancels out the normal map jitter entirely and produces the source image.
        {-1.f, 0.f, 1.f, 0.f},   {1.f, 1.f, 1.f, 1.f},  {0.f, 0.2f, 0.f, 0.75f}, {0.5f, -0.5f, 0.5f, -0.5f},
        {0.3f, 0.5f, 0.7f, 1.f}, {0.f, 1.f, -1.f, 0.f}, {0.f, 0.f, 1.f, 1.f},    {0.5f, 0.8f, 0.f, 0.f},
    };

    for (auto matrix : kEnvMapMatrices) {
      auto &texture_stage = host_.GetTextureStage(1);
      texture_stage.SetBumpEnv(matrix[0], matrix[1], matrix[2], matrix[3]);
      host_.SetupTextureStages();

      draw_quad(left, top);

      left += kQuadSpacing;
      if (left + kQuadSize > host_.GetFramebufferWidthF()) {
        left = kLeft;
        top += kQuadSpacing;
      }
    }
  }

  host_.SetTextureStageEnabled(0, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  pb_printat(0, 0, "%s\n", luminance ? kBumpEnvMapLuminance : kBumpEnvMap);
  pb_draw_text_screen();

  FinishDraw(luminance ? kBumpEnvMapLuminance : kBumpEnvMap);
}

void PixelShaderTests::TestBumpEnvMapChannels() {
  static constexpr uint8_t kValues[] = {0x00, 0x01, 0x40, 0x7F, 0x80, 0x81, 0xC0, 0xFF};

  //! Byte offsets of each channel within an A8R8G8B8 texel in memory.
  static constexpr int kBlueByte = 0;
  static constexpr int kGreenByte = 1;
  static constexpr int kRedByte = 2;
  static constexpr int kAlphaByte = 3;

  struct DecodeRow {
    const char *label;
    //! Byte of the stage 0 texel that holds the column value. All other color bytes are 0 and alpha is FF unless
    //! the value is placed in alpha.
    int value_byte;
  };
  static constexpr DecodeRow kDecodeRows[] = {{"R s", kRedByte}, {"A s", kAlphaByte}};

  struct MatrixColumn {
    const char *label;
    float mat00;
    float mat01;
    float mat10;
    float mat11;
  };
  static constexpr float kBumpMatrixScale = 0.25f;
  static constexpr MatrixColumn kMatrixColumns[] = {
      {"m00", kBumpMatrixScale, 0.f, 0.f, 0.f},
      {"m01", 0.f, kBumpMatrixScale, 0.f, 0.f},
      {"m10", 0.f, 0.f, kBumpMatrixScale, 0.f},
      {"m11", 0.f, 0.f, 0.f, kBumpMatrixScale},
  };
  struct MatrixRow {
    const char *label;
    int value_byte;
  };
  static constexpr MatrixRow kMatrixRows[] = {{"B 40", kBlueByte}, {"G 40", kGreenByte}};
  static constexpr uint8_t kMatrixProbeValue = 0x40;

  static constexpr int kFirstPatchCol = 5;
  static constexpr int kColStride = 6;
  static constexpr float kPatchWidth = 52.f;
  static constexpr float kPatchHeight = 20.f;
  static constexpr int kFirstDecodeRow = 3;
  static constexpr int kMatrixHeaderRow =
      kFirstDecodeRow + static_cast<int>(sizeof(kDecodeRows) / sizeof(kDecodeRows[0]));
  static constexpr int kFirstMatrixRow = kMatrixHeaderRow + 1;
  static constexpr uint32_t kSourceTextureSize = 16;
  static constexpr uint32_t kLookupTextureSize = 256;
  //! Normalized coordinate of the center of the lookup texel (128, 128).
  static constexpr float kLookupCenter = 128.5f / kLookupTextureSize;

  auto text_row_y = [](int row) { return 25.f + 25.f * static_cast<float>(row); };
  auto text_col_x = [](int col) { return 20.f + 10.f * static_cast<float>(col); };

  const auto &texture_format = GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8);

  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.SetBlend(false);
  host_.SetAlphaFunc(false, NV097_SET_ALPHA_FUNC_V_ALWAYS);

  SetDefaultTextureFormat();
  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, true);
  host_.SetTextureStageEnabled(2, false);
  host_.SetTextureStageEnabled(3, false);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_BUMPENVMAP);
  host_.SetShaderStageInput(0, 0);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX1);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  auto &stage = host_.GetTextureStage(0);
  stage.SetFormat(texture_format);
  stage.SetTextureDimensions(kSourceTextureSize, kSourceTextureSize);
  stage.SetImageDimensions(kSourceTextureSize, kSourceTextureSize);

  auto &lookup_stage = host_.GetTextureStage(1);
  {
    lookup_stage.SetFormat(texture_format);
    lookup_stage.SetTextureDimensions(kLookupTextureSize, kLookupTextureSize);
    lookup_stage.SetImageDimensions(kLookupTextureSize, kLookupTextureSize);

    std::vector<uint32_t> lookup(kLookupTextureSize * kLookupTextureSize);
    auto texel = lookup.begin();
    for (uint32_t y = 0; y < kLookupTextureSize; ++y) {
      for (uint32_t x = 0; x < kLookupTextureSize; ++x) {
        *texel++ = 0xFF000000 | (x << 16) | (y << 8);
      }
    }
    swizzle_rect(reinterpret_cast<const uint8_t *>(lookup.data()), kLookupTextureSize, kLookupTextureSize,
                 host_.GetTextureMemoryForStage(1), kLookupTextureSize * 4, 4);
  }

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

  auto set_bump_source = [this](int value_byte, uint8_t value) {
    // Wait for any pending draws that may reference the current texture contents.
    host_.PBKitBusyWait();

    // Byte order in memory is B, G, R, A.
    uint8_t texel[4] = {0x00, 0x00, 0x00, 0xFF};
    texel[value_byte] = value;
    auto texture_memory = host_.GetTextureMemoryForStage(0);
    for (uint32_t offset = 0; offset < kSourceTextureSize * kSourceTextureSize * sizeof(texel);
         offset += sizeof(texel)) {
      memcpy(texture_memory + offset, texel, sizeof(texel));
    }
  };

  auto set_source_signed = [&stage](bool all_signed) {
    stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0, all_signed,
                    all_signed, all_signed, all_signed);
  };

  host_.PrepareDraw(0xFF202020);

  // Decode grid: diagonal matrix, one channel of the bump source holds the column value.
  lookup_stage.SetBumpEnv(kBumpMatrixScale, 0.f, 0.f, kBumpMatrixScale, 1.f, 0.f);
  int text_row = kFirstDecodeRow;
  for (const auto &row : kDecodeRows) {
    const float top = text_row_y(text_row);
    int col = kFirstPatchCol;
    for (auto value : kValues) {
      set_bump_source(row.value_byte, value);
      set_source_signed(true);
      host_.SetupTextureStages();

      const float left = text_col_x(col);
      draw(left, top, left + kPatchWidth, top + kPatchHeight);
      col += kColStride;
    }
    pb_printat(text_row, 0, "%s", row.label);
    ++text_row;
  }

  // Matrix probe: one matrix element set per column, one channel of the bump source holds 40.
  text_row = kFirstMatrixRow;
  for (const auto &row : kMatrixRows) {
    const float top = text_row_y(text_row);
    set_bump_source(row.value_byte, kMatrixProbeValue);
    set_source_signed(false);

    int col = kFirstPatchCol;
    for (const auto &column : kMatrixColumns) {
      lookup_stage.SetBumpEnv(column.mat00, column.mat01, column.mat10, column.mat11, 1.f, 0.f);
      host_.SetupTextureStages();

      const float left = text_col_x(col);
      draw(left, top, left + kPatchWidth, top + kPatchHeight);
      col += kColStride;
    }
    pb_printat(text_row, 0, "%s", row.label);
    ++text_row;
  }

  host_.PBKitBusyWait();
  SetDefaultTextureFormat();
  host_.SetTextureStageEnabled(0, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetupTextureStages();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetBlend();

  int col = kFirstPatchCol;
  for (auto value : kValues) {
    pb_printat(kFirstDecodeRow - 1, col + 2, "%02X", value);
    col += kColStride;
  }
  col = kFirstPatchCol;
  for (const auto &column : kMatrixColumns) {
    pb_printat(kMatrixHeaderRow, col + 1, "%s", column.label);
    col += kColStride;
  }

  pb_printat(0, 0, "%s", kBumpEnvMapChannels);
  pb_printat(1, 0, "Bump env map. Tex0 one byte: column, rest 0, A FF");
  pb_printat(kMatrixHeaderRow, 0, "Mat");
  pb_printat(13, 0, "Tex1 256x256: red x, green y. Coord (128.5, 128.5)/256");
  pb_printat(14, 0, "Top: matrix 0.25 diagonal. s: all channels signed");
  pb_printat(15, 0, "Bottom: only the named matrix entry 0.25, unsigned");
  pb_draw_text_screen();

  FinishDraw(kBumpEnvMapChannels);
}

void PixelShaderTests::TestDotST() {
  host_.PrepareDraw(0xFF222222);

  static constexpr auto kQuadSize = 256.f;

  auto set_look_and_light_vectors = [this](const vector_t &at) {
    const vector_t eye{0.f, 0.f, -7.f, 1.f};
    const vector_t light{-1.5f, 5.f, 0.f, 1.f};

    vector_t look_dir{0.f, 0.f, 0.f, 1.f};
    VectorSubtractVector(at, eye, look_dir);
    VectorNormalize(look_dir);

    vector_t light_dir{0.f, 0.f, 0.f, 1.f};
    VectorSubtractVector(light, at, light_dir);
    VectorNormalize(light_dir);

    host_.SetTexCoord1(look_dir[0], look_dir[1], look_dir[2], look_dir[3]);
    host_.SetTexCoord2(light_dir[0], light_dir[1], light_dir[2], light_dir[3]);
  };

  auto draw_quad = [this, set_look_and_light_vectors](float left, float top) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    // Tex 0 is the source bump map.
    host_.SetTexCoord0(0.f, 0.f);
    // Tex 1 and 2 specify a 3x2 matrix combined with the tex0 sample to produce the u,v coordinate used to sample tex2.
    set_look_and_light_vectors({-1.f, 1.f, 4.f, 1.f});
    host_.SetScreenVertex(left, top);

    host_.SetTexCoord0(static_cast<float>(water_bump_map_.width), 0.f);
    set_look_and_light_vectors({1.f, 1.f, 7.f, 1.f});
    host_.SetScreenVertex(left + kQuadSize, top);

    host_.SetTexCoord0(static_cast<float>(water_bump_map_.width), static_cast<float>(water_bump_map_.height));
    set_look_and_light_vectors({1.f, -2.f, 6.f, 1.f});
    host_.SetScreenVertex(left + kQuadSize, top + kQuadSize);

    host_.SetTexCoord0(0.f, static_cast<float>(water_bump_map_.height));
    set_look_and_light_vectors({-1.f, -2.f, 4.f, 1.f});
    host_.SetScreenVertex(left, top + kQuadSize);

    host_.End();
  };

  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, true);
  host_.SetTextureStageEnabled(2, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_DOT_PRODUCT, TestHost::STAGE_DOT_ST);
  host_.SetShaderStageInput(0);

  {
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    texture_stage.SetImageDimensions(water_bump_map_.width, water_bump_map_.height);
    water_bump_map_.CopyTo(host_.GetTextureMemoryForStage(0));
  }
  {
    auto &texture_stage = host_.GetTextureStage(2);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
    texture_stage.SetTextureDimensions(bump_map_test_image_.width, bump_map_test_image_.height);
    bump_map_test_image_.SwizzleTo(host_.GetTextureMemoryForStage(2));
  }
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX2);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX2, true);

  draw_quad(host_.CenterX(kQuadSize), host_.CenterY(kQuadSize));

  host_.SetTextureStageEnabled(0, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  pb_printat(0, 0, "%s\n", kDotST);
  pb_draw_text_screen();

  FinishDraw(kDotST);
}

void PixelShaderTests::TestDotZW() {
  host_.PrepareDraw(0xFF222222);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::End();

  // Override the depth clip to ensure that max_val depths (post-projection) are never clipped.
  host_.SetDepthClip(0.0f, 16777216);

  static constexpr auto kQuadSize = 256.f;
  static constexpr auto kZ = 0;

  auto set_matrix = [this](const vector_t &row0, const vector_t &row1) {
    host_.SetTexCoord1(row0[0], row0[1], row0[2], row0[3]);
    host_.SetTexCoord2(row1[0], row1[1], row1[2], row1[3]);
  };

  auto draw_quad = [this, set_matrix](float left, float top) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    // Tex 0 is the source bump map.
    host_.SetTexCoord0(0.f, 0.f);
    // Tex 1 and 2 specify a 3x2 matrix combined with the tex0 sample to produce the z,w values used to produce fragment
    // depth = z/w.
    //
    // A typical value from the texture would be 0.5, 0.5, 0.9
    // Final values must fit in the range supported by the current depth buffer.
    set_matrix({1000.f, 1000.f, 1000.f, 1.f}, {0.1f, 0.1f, 0.1f, 1.f});
    host_.SetScreenVertex(left, top, kZ);

    host_.SetTexCoord0(static_cast<float>(water_bump_map_.width), 0.f);
    set_matrix({100.f, 100.f, 40000.f, 1.f}, {1.f, 1.f, 0.f, 1.f});
    host_.SetScreenVertex(left + kQuadSize, top, kZ);

    host_.SetTexCoord0(static_cast<float>(water_bump_map_.width), static_cast<float>(water_bump_map_.height));
    set_matrix({10.f, 100.f, 1000.f, 1.f}, {1.f, 0.f, 0.f, 1.f});
    host_.SetScreenVertex(left + kQuadSize, top + kQuadSize, kZ);

    host_.SetTexCoord0(0.f, static_cast<float>(water_bump_map_.height));
    set_matrix({100.f, 100.f, 100.f, 1.f}, {0.f, 0.f, 1.f, 1.f});
    host_.SetScreenVertex(left, top + kQuadSize, kZ);

    host_.End();
  };

  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, true);
  host_.SetTextureStageEnabled(2, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_DOT_PRODUCT, TestHost::STAGE_DOT_ZW);
  host_.SetShaderStageInput(0);

  {
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    texture_stage.SetImageDimensions(water_bump_map_.width, water_bump_map_.height);
    water_bump_map_.CopyTo(host_.GetTextureMemoryForStage(0));
  }
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

  draw_quad(host_.CenterX(kQuadSize), host_.CenterY(kQuadSize));

  host_.PBKitBusyWait();

  host_.SetTextureStageEnabled(0, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);

  {
    // Render the Z buffer over the quad.
    const float left = host_.CenterX(kQuadSize);
    const float top = host_.CenterY(kQuadSize);
    DrawZBuffer(left, top, static_cast<uint32_t>(left), static_cast<uint32_t>(top), kQuadSize);
  }

  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  pb_printat(0, 0, "%s\n", kDotZW);
  pb_printat(1, 0, "Quad at z = %d but reassigned via DOT_ZW\n", kZ);
  pb_printat(2, 0, "Depth buffer as R5G6B5\n");
  pb_draw_text_screen();

  FinishDraw(kDotZW);
}

void PixelShaderTests::TestDotZWReadback(const std::string &name, const char *description,
                                         TestHost::SurfaceZetaFormat zeta_format, bool float_depth,
                                         uint32_t texture_format, uint32_t texel, uint32_t dot_rgb_mapping,
                                         const std::vector<DotZWCase> &cases, bool signed_texture) {
  static constexpr uint32_t kFirstRow = 2;
  static constexpr float kQuadLeft = 520.f;
  static constexpr float kQuadSize = 16.f;
  static constexpr uint32_t kTextureSize = 4;

  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, zeta_format, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(float_depth);
  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.PrepareDraw(0xFF222222);
  host_.SetupControl0();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, false);
  Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, dot_rgb_mapping);
  Pushbuffer::End();
  host_.SetDepthClip(0.0f, 16777216);

  {
    auto texels = reinterpret_cast<uint32_t *>(host_.GetTextureMemoryForStage(0));
    for (uint32_t i = 0; i < kTextureSize * kTextureSize; ++i) {
      texels[i] = texel;
    }
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetFormat(GetTextureFormatInfo(texture_format));
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0,
                            signed_texture, signed_texture, signed_texture, signed_texture);
  }
  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, true);
  host_.SetTextureStageEnabled(2, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_DOT_PRODUCT, TestHost::STAGE_DOT_ZW);
  host_.SetShaderStageInput(0);
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  auto quad_top = [](uint32_t index) { return static_cast<float>(25 + 25 * (kFirstRow + index)); };

  for (uint32_t i = 0; i < cases.size(); ++i) {
    const auto &c = cases[i];
    const float top = quad_top(i);
    auto set_vertex = [this, &c](float x, float y, float u, float v) {
      host_.SetTexCoord0(u, v);
      host_.SetTexCoord1(c.tex1[0], c.tex1[1], c.tex1[2], 1.f);
      host_.SetTexCoord2(c.tex2[0], c.tex2[1], c.tex2[2], 1.f);
      host_.SetVertex(x, y, 0.f, 1.f);
    };
    host_.SetDiffuse(0xFFFFFFFF);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    set_vertex(kQuadLeft, top, 0.f, 0.f);
    set_vertex(kQuadLeft + kQuadSize, top, 1.f, 0.f);
    set_vertex(kQuadLeft + kQuadSize, top + kQuadSize, 1.f, 1.f);
    set_vertex(kQuadLeft, top + kQuadSize, 0.f, 1.f);
    host_.End();
  }

  host_.PBKitBusyWait();

  const bool is_z16 = zeta_format == TestHost::SZF_Z16;
  {
    const uint32_t depth_pitch = pb_depth_stencil_pitch();
    const uint32_t depth_size = depth_pitch * host_.GetFramebufferHeight();
    auto depth_buf = static_cast<uint8_t *>(MmAllocateContiguousMemoryEx(depth_size, 0, MAXRAM, 0, PAGE_READWRITE));
    ASSERT(depth_buf && "Failed to allocate contiguous buffer for depth readback");
    ASSERT(gpum_copy(depth_buf, pb_depth_stencil_buffer(), depth_size) && "Failed to copy depth buffer with M2M");

    const uint32_t x = static_cast<uint32_t>(kQuadLeft + kQuadSize * 0.5f);
    for (uint32_t i = 0; i < cases.size(); ++i) {
      const uint32_t y = static_cast<uint32_t>(quad_top(i) + kQuadSize * 0.5f);
      if (is_z16) {
        const uint16_t value = *reinterpret_cast<const uint16_t *>(depth_buf + y * depth_pitch + x * 2);
        pb_printat(kFirstRow + i, 0, "%s", cases[i].label);
        pb_printat(kFirstRow + i, 38, "Z=0x%04X", value);
      } else {
        const uint32_t value = *reinterpret_cast<const uint32_t *>(depth_buf + y * depth_pitch + x * 4);
        pb_printat(kFirstRow + i, 0, "%s", cases[i].label);
        pb_printat(kFirstRow + i, 38, "Z=0x%06X", value >> 8);
      }
    }
    MmFreeContiguousMemory(depth_buf);
  }

  host_.GetTextureStage(0).SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0,
                                     TextureStage::MAG_BOX_LOD0, false, false, false, false);
  host_.SetTextureStageEnabled(0, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, 0);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "%s", description);
  pb_draw_text_screen();

  FinishDraw(name, true);

  host_.SetDepthBufferFloatMode(false);
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z16, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetupControl0();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

void PixelShaderTests::TestDependentColorChannel(bool use_blue_green) {
  host_.PrepareDraw(0xFF282828);

  static constexpr auto kQuadSize = 256.f;

  auto draw_quad = [this](float left, float top) {
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.f, 0.f);
    host_.SetScreenVertex(left, top);

    host_.SetTexCoord0(1.f, 0.f);
    host_.SetScreenVertex(left + kQuadSize, top);

    host_.SetTexCoord0(1.f, 1.f);
    host_.SetScreenVertex(left + kQuadSize, top + kQuadSize);

    host_.SetTexCoord0(0.f, 1.f);
    host_.SetScreenVertex(left, top + kQuadSize);

    host_.End();
  };

  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, true);
  host_.SetTextureStageEnabled(2, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE,
                              use_blue_green ? TestHost::STAGE_DEPENDENT_GB : TestHost::STAGE_DEPENDENT_AR);
  host_.SetShaderStageInput(0);

  {
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
    texture_stage.SetTextureDimensions(kQuadSize, kQuadSize);
    GenerateSwizzledRGBRadialATestPattern(host_.GetTextureMemoryForStage(0), kQuadSize, kQuadSize);
  }
  {
    auto &texture_stage = host_.GetTextureStage(1);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
    texture_stage.SetTextureDimensions(kQuadSize, kQuadSize);
    GenerateSwizzledRGBATestPattern(host_.GetTextureMemoryForStage(1), kQuadSize, kQuadSize);
  }
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX1);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX1, true);

  draw_quad(host_.CenterX(kQuadSize), host_.CenterY(kQuadSize));

  host_.PBKitBusyWait();

  host_.SetTextureStageEnabled(0, false);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  pb_printat(0, 0, "%s\n", use_blue_green ? kStageDependentGB : kStageDependentAR);
  pb_draw_text_screen();

  FinishDraw(use_blue_green ? kStageDependentGB : kStageDependentAR);
}

void PixelShaderTests::DrawPlainImage(float x, float y, const ImageResource &image, float quad_size,
                                      bool border) const {
  if (border) {
    static constexpr float kBorderThickness = 2.f;
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0xFFFFFFFF);
    host_.SetScreenVertex(x - kBorderThickness, y - kBorderThickness);
    host_.SetScreenVertex(x + quad_size + kBorderThickness, y - kBorderThickness);
    host_.SetScreenVertex(x + quad_size + kBorderThickness, y + quad_size + kBorderThickness);
    host_.SetScreenVertex(x - kBorderThickness, y + quad_size + kBorderThickness);
    host_.End();
  }

  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetTextureStageEnabled(3, false);

  {
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    texture_stage.SetImageDimensions(image.width, image.height);
    image.CopyTo(host_.GetTextureMemoryForStage(0));
  }
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetTexCoord0(0.f, 0.f);
  host_.SetScreenVertex(x, y);

  host_.SetTexCoord0(static_cast<float>(image.width), 0.f);
  host_.SetScreenVertex(x + quad_size, y);

  host_.SetTexCoord0(static_cast<float>(image.width), static_cast<float>(image.height));
  host_.SetScreenVertex(x + quad_size, y + quad_size);

  host_.SetTexCoord0(0.f, static_cast<float>(image.height));
  host_.SetScreenVertex(x, y + quad_size);
  host_.End();

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  host_.PBKitBusyWait();
}

void PixelShaderTests::DrawZBuffer(float left, float top, uint32_t src_x, uint32_t src_y, uint32_t quad_size) const {
  const auto z_buffer_pitch = pb_depth_stencil_pitch();
  const auto byte_length = static_cast<uint32_t>(quad_size * 2);
  const auto depth_slice_size = (quad_size - 1) * z_buffer_pitch + byte_length;

  auto cached_buf =
      static_cast<uint8_t *>(MmAllocateContiguousMemoryEx(depth_slice_size, 0, MAXRAM, 0, PAGE_READWRITE));
  ASSERT(cached_buf && "Failed to allocate contiguous buffer for Z-buffer readback");

  const auto *src = pb_depth_stencil_buffer() + src_x * 2 + src_y * z_buffer_pitch;
  ASSERT(gpum_copy(cached_buf, src, depth_slice_size) && "Failed to copy Z-buffer with M2M");

  auto texture = host_.GetTextureMemoryForStage(0);
  const auto *cached_ptr = cached_buf;
  for (auto y = 0; y < static_cast<uint32_t>(quad_size); ++y) {
    memcpy(texture, cached_ptr, byte_length);
    cached_ptr += z_buffer_pitch;
    texture += byte_length;
  }
  MmFreeContiguousMemory(cached_buf);

  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, false);
  host_.SetTextureStageEnabled(2, false);
  host_.SetTextureStageEnabled(3, false);

  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_R5G6B5));
  texture_stage.SetImageDimensions(quad_size, quad_size);
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  host_.SetBlend(false);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();

  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetTexCoord0(0.f, 0.f);
  host_.SetScreenVertex(left, top);

  host_.SetTexCoord0(quad_size, 0.f);
  host_.SetScreenVertex(left + quad_size, top);

  host_.SetTexCoord0(quad_size, quad_size);
  host_.SetScreenVertex(left + quad_size, top + quad_size);

  host_.SetTexCoord0(0.f, quad_size);
  host_.SetScreenVertex(left, top + quad_size);

  host_.End();

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  host_.PBKitBusyWait();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();

  host_.SetBlend(true);
}
