#ifndef NXDK_PGRAPH_TESTS_TEXTURE_FILTER_TESTS_H
#define NXDK_PGRAPH_TESTS_TEXTURE_FILTER_TESTS_H

#include <cstdint>
#include <string>

#include "test_host.h"
#include "test_suite.h"

using namespace PBKitPlusPlus;

/**
 * @brief Tests texture filtering behavior.
 *
 * The Filter_ tests check which value the texture filter interpolates for each texture format. Each one magnifies pairs
 * of adjacent texels of one texture format with bilinear (tent) filtering and draws the ramp between the two texel
 * centers next to the same ramp sampled from an A8R8G8B8 reference texture. The reference holds the 8-bit channel
 * values that each texel decodes to when point sampled. The comparison shows whether the filter interpolates the
 * decoded per-channel values or the raw fields stored in the texel.
 *
 * The Convolution2DKernel tests map the texel footprint and weights of the 2D convolution filter kernels.
 */
class TextureFilterTests : public TestSuite {
 public:
  //! Raw texel values of two horizontally adjacent texels.
  struct TexelPair {
    uint32_t left;
    uint32_t right;
  };

  //! Describes a single test: the format under test, the texel pairs it draws, and how texels decode to A8R8G8B8.
  struct FormatTest {
    const char *name;
    uint32_t format;
    const TexelPair *pairs;
    uint32_t num_pairs;
    //! Returns the A8R8G8B8 value that the given raw texel decodes to.
    uint32_t (*decode)(uint32_t texel);
  };

 public:
  TextureFilterTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;

 private:
  void Test(const FormatTest &test);
  //! Draws the convolution kernel grids around a single white texel at (texel_x, texel_y).
  void TestConvolution2DKernel(const char *name, uint32_t texel_x, uint32_t texel_y);

  //! Sets all state shared by every test: shaders, texture stage enables, stage 0 addressing, combiners, blending, and
  //! depth/stencil tests.
  void SetCommonState();

  //! Fills texture stage 0 memory with the given texel pairs using the given format's texel size and layout.
  void WriteTexture(const TextureFormatInfo &format, const TexelPair *pairs, uint32_t num_pairs,
                    uint32_t (*transform)(uint32_t));

  //! Draws one column of bars, one per texel pair, using the current texture stage configuration.
  void DrawColumn(const TextureFormatInfo &format, uint32_t num_pairs, int column_index, bool alpha);
};

#endif  // NXDK_PGRAPH_TESTS_TEXTURE_FILTER_TESTS_H
