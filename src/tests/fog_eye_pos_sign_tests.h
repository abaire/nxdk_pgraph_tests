#ifndef NXDK_PGRAPH_TESTS_FOG_EYE_POS_SIGN_TESTS_H
#define NXDK_PGRAPH_TESTS_FOG_EYE_POS_SIGN_TESTS_H

#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests how absolute planar fog generation handles a negative eye-space w.
 *
 * The model view matrix is replaced so that every vertex maps to the constant eye-space position (0, 0, z, w), while
 * the composite matrix is left at its default so the screen position is unaffected. Linear fog uses the plane
 * (0, 0, 1, 0), so the fog distance depends only on z and w. Planar and absolute planar generation are drawn side by
 * side for each of twelve eye positions: z in {+10, -10} crossed with w in {1, -1, 1e-6, -1e-6, 0.5, -0.5}.
 *
 * Fog color is white and diffuse black, so the red channel of each quad is the fog factor. The center of each quad is
 * read back from the framebuffer and printed as a hex byte. Using the fit from the ConstEyePos-lin page (bias 1.5,
 * multiplier -1/60, planar distance d = z / w), the byte is about 255 * (0.5 + d / 60), saturated at 00 for d <= -30
 * and FF for d >= 30. The distance can be recovered as d = 60 * (byte / 255 - 0.5), to within about 0.25.
 *
 * Observations from HW: none yet. This suite has not been run on hardware.
 */
class FogEyePosSignTests : public TestSuite {
 public:
  FogEyePosSignTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  void TestConstantEyePositionSign(const std::string& name);
};

#endif  // NXDK_PGRAPH_TESTS_FOG_EYE_POS_SIGN_TESTS_H
