#ifndef NXDK_PGRAPH_TESTS_TEXTURE_SIGNED_COMPONENT_TESTS_H
#define NXDK_PGRAPH_TESTS_TEXTURE_SIGNED_COMPONENT_TESTS_H

#include <string>

#include "test_host.h"
#include "test_suite.h"

namespace PBKitPlusPlus {
struct TextureFormatInfo;
}

using namespace PBKitPlusPlus;

class TextureSignedComponentTests : public TestSuite {
 public:
  //! Selects how a combiner input value `t` is mapped to the rendered color.
  enum class Readout {
    //! Renders (t + 1) / 2, making the full signed range visible.
    kHalfBias,
    //! Renders max(0, t).
    kPositive,
    //! Renders max(0, -t).
    kNegative,
  };

 public:
  TextureSignedComponentTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;

 private:
  void CreateGeometry();

  //! Sets all texture, combiner, and raster state observed by the tests in this suite to a known baseline.
  void ConfigureCommonState();

  void Test(const TextureFormatInfo &texture_format, uint32_t signed_flags, const std::string &test_name);
  void TestGradients(const std::string &name, const TextureFormatInfo &texture_format, uint32_t blend_op);

  void TestNegativeEncoding(const std::string &name);
  void TestFilterDomain(const std::string &name);
  void TestAlphaKill(const std::string &name);
  void TestColorKey(const std::string &name);
  void TestFormat(const std::string &name, const TextureFormatInfo &texture_format);
  void TestDotST(const std::string &name);
  void TestDotSTHiLoHemi(const std::string &name, bool signed_texture);
  void TestAlphaKillFiltered(const std::string &name);
  void TestColorKeyFiltered(const std::string &name);
  void TestBorderSigned(const std::string &name);
  void TestConvolutionDomain(const std::string &name);
  void TestMipmapDomain(const std::string &name);
  void TestPaletteSigned(const std::string &name);
  void TestRenderToTexture(const std::string &name);
  void TestBumpEnvDecode(const std::string &name);
  void TestBumpEnvFiltered(const std::string &name);
  void TestBumpEnvLuminance(const std::string &name);
  void TestBumpEnvLuminanceYB16YA16(const std::string &name);
  void TestSigned16Filter(const std::string &name, const TextureFormatInfo &texture_format);

  //! Prepares state shared by the tests that render screen-space patches with a passthrough vertex shader.
  void ConfigurePatchTestState();

  //! Sets combiner stage 0 and the final combiner to render `source` (or its alpha replicated to RGB if
  //! `alpha` is true) using the given readout mapping, with opaque output alpha.
  void SetReadoutCombiner(TestHost::CombinerSource source, bool alpha, Readout readout);

  //! Fills texture stage 0 with a 16x16 texture of the given format where every texel (or compressed block) is
  //! `texel`.
  void SetSolidTexture(const TextureFormatInfo &texture_format, const uint8_t *texel, uint32_t texel_size);

  //! Fills texture stage 0 with a linear A8R8G8B8 texture of the given size in which the left half of every row holds
  //! `left_texel` and the right half holds `right_texel`.
  void SetEdgeTexture(uint32_t left_texel, uint32_t right_texel, uint32_t width = 16, uint32_t height = 4);

  //! Fills the given texture stage with a 256x256 swizzled A8R8G8B8 texture whose texel (x, y) has red = x, green = y,
  //! blue = 0, and alpha = 0xFF.
  void SetXYLookupTexture(uint32_t stage);

  //! Draws a screen-space quad with the given texture coordinates for stage 0.
  void DrawQuad(float left, float top, float right, float bottom, float u0 = 0.f, float v0 = 0.f, float u1 = 1.f,
                float v1 = 1.f) const;

  static std::string MakeTestName(const TextureFormatInfo &texture_format, uint32_t signed_flags);
};

#endif  // NXDK_PGRAPH_TESTS_TEXTURE_SIGNED_COMPONENT_TESTS_H
