#ifndef NXDK_PGRAPH_TESTS_COLOR_ZETA_OVERLAP_TESTS_H
#define NXDK_PGRAPH_TESTS_COLOR_ZETA_OVERLAP_TESTS_H

#include <memory>
#include <string>

#include "test_host.h"
#include "test_suite.h"

/**
 * Tests behavior when the color buffer and z/stencil buffers overlap in RAM.
 *
 * WARNING: These tests are non-deterministic on Xbox hardware. The primary
 * intent of these tests is to verify that emulators do not crash.
 */
class ColorZetaOverlapTests : public TestSuite {
 public:
  ColorZetaOverlapTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  void TestColorIntoDepth();
  void TestDepthIntoColor();
  void TestSwap();
  void TestZetaRebindAfterColorMove(bool color_onto_zeta);
  void TestColorMaskedZetaOntoColor();
  void TestReadOnlyZetaOntoColor();
  void TestColorWriteIntoStencil(bool signed_blend, bool stencil_test_during_color_write = false);

  //! Renders the given 128x128 linear A8R8G8B8 surface to the center of the framebuffer at 2x scale.
  void DrawOverlapSurfaceToFramebuffer(uint8_t* surface);

  // Tests the behavior identified in xemu #405
  void TestXemuAdjacentSurfaceWithClipOffset(bool swizzle);
  void TestXemuAdjacentSurfaceWithAA();

  void SetSurfaceDMAs() const;
  void RestoreSurfaceDMAs() const;
};

#endif  // NXDK_PGRAPH_TESTS_COLOR_ZETA_OVERLAP_TESTS_H
