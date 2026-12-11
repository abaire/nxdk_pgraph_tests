#ifndef NXDK_PGRAPH_TESTS_BUMP_ENV_LUM_TESTS_H
#define NXDK_PGRAPH_TESTS_BUMP_ENV_LUM_TESTS_H

#include <string>

#include "test_host.h"
#include "test_suite.h"

namespace PBKitPlusPlus {
struct TextureFormatInfo;
}

/**
 * Tests NV2A BUMPENVMAP_LUMINANCE texture shading across bump map texture formats and signed/unsigned component
 * filtering.
 *
 * The perturbed stage samples a 256x256 swizzled A8R8G8B8 texture with nearest filtering and mirrored wrapping, whose
 * texels hold their own coordinates (R = x, G = y, B = 0xFF, A = 0xFF). The luminance factor scales RGB, so B reports
 * the luminance factor and R / B and G / B report the texel that the perturbed texture coordinate selected.
 */
class BumpEnvLumTests : public TestSuite {
 public:
  BumpEnvLumTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;

 private:
  void Test(const TextureFormatInfo &texture_format, bool cross_on_blue, bool rotate90);
  static std::string MakeTestName(const TextureFormatInfo &texture_format, bool cross_on_blue, bool rotate90);
};

#endif  // NXDK_PGRAPH_TESTS_BUMP_ENV_LUM_TESTS_H
