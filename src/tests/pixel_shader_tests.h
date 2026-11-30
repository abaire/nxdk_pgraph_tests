#ifndef NXDK_PGRAPH_TESTS_PIXEL_SHADER_TESTS_H
#define NXDK_PGRAPH_TESTS_PIXEL_SHADER_TESTS_H

#include "image_resource.h"
#include "test_suite.h"

/**
 * Tests various D3D PixelShader / NV097_SET_SHADER_STAGE_PROGRAM operations.
 *
 * See https://xboxdevwiki.net/NV2A/Pixel_Combiner
 * See
 * https://web.archive.org/web/20240607015835/https://developer.download.nvidia.com/assets/gamedev/docs/GDC2K1_DX8_Pixel_Shaders.pdf
 */
class PixelShaderTests : public TestSuite {
 public:
  PixelShaderTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;

 private:
  //! Tests PS_TEXTUREMODES_PASSTHRU
  //! Demonstrates that the 4d texture coordinate may be used directly as a color.
  void TestPassthrough();

  //! Tests PS_TEXTUREMODES_PASSTHRU coordinate clamping.
  //! Validates that out-of-range coordinates are clamped to [0, 1] using multi-stage color combiners.
  void TestPassthroughClamping();

  //! Tests PS_TEXTUREMODES_CLIPPLANE
  //! Demonstrates the use of clip planes specified via texcoords in combination with
  //! `NV097_SET_SHADER_CLIP_PLANE_MODE`.
  void TestClipPlane();

  //! Tests PS_TEXTUREMODES_BUMPENVMAP and PS_TEXTUREMODES_BUMPENVMAP_LUM
  //! Demonstrates the use of NV097_SET_TEXTURE_SET_BUMP_ENV_MAT to modify texture UV coordinates with a normal map.
  //!
  //! In luminance mode, demonstrates use of NV097_SET_TEXTURE_SET_BUMP_ENV_SCALE and
  //! NV097_SET_TEXTURE_SET_BUMP_ENV_OFFSET to calculate final RGB color from the normal map's red channel via
  //! `out_color = out_color * (lum_scale * nm.r + lum_bias)`.
  //!
  //! With MAT[0..3] being the NV097_SET_TEXTURE_SET_BUMP_ENV_MAT words in the order passed to
  //! TextureStage::SetBumpEnv (mat00, mat01, mat10, mat11) and normalmap.b and normalmap.g taken as signed bytes
  //! (see BumpEnvMapChannels):
  //! u' = u + MAT[0] * normalmap.b + MAT[3] * normalmap.g
  //! v' = v + MAT[1] * normalmap.b + MAT[2] * normalmap.g
  void TestBumpEnvMap(bool luminance = false);

  //! Tests which channels of the PS_TEXTUREMODES_BUMPENVMAP source texture feed du and dv and how each element of
  //! NV097_SET_TEXTURE_SET_BUMP_ENV_MAT is applied to them.
  void TestBumpEnvMapChannels();

  //  //! Tests PS_TEXTUREMODES_BRDF
  //  void TestBRDF();

  //! Tests PS_TEXTUREMODES_DOT_ST.
  void TestDotST();

  //! Tests PS_TEXTUREMODES_DOT_ZW.
  void TestDotZW();

  //! Tests PS_TEXTUREMODES_DPNDNT_AR and PS_TEXTUREMODES_DPNDNT_GB.
  void TestDependentColorChannel(bool use_green_blue = false);

  //! Draws a basic 2d sampled quad at the given coordinates.
  //!
  //! Note: This modifies texture stage settings, shader stage programs, and combiner settings.
  void DrawPlainImage(float x, float y, const ImageResource &image, float quad_size, bool border = true) const;
  void DrawZBuffer(float left, float top, uint32_t src_x, uint32_t src_y, uint32_t quad_size) const;

 private:
  ImageResource water_bump_map_;
  ImageResource bump_map_test_image_;
};

#endif  // NXDK_PGRAPH_TESTS_PIXEL_SHADER_TESTS_H
