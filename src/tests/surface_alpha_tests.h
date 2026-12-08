#ifndef NXDK_PGRAPH_TESTS_SURFACE_ALPHA_TESTS_H
#define NXDK_PGRAPH_TESTS_SURFACE_ALPHA_TESTS_H

#include "test_host.h"
#include "test_suite.h"

/**
 * Tests how surface color formats without a full alpha channel (X1R5G5B5, R5G6B5, X8R8G8B8, X1A7R8G8B8) interact with
 * destination alpha blend factors, and which alpha bits they store in memory. A8R8G8B8 is included as a control.
 */
class SurfaceAlphaTests : public TestSuite {
 public:
  SurfaceAlphaTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;

 private:
  //! Blends with sfactor ZERO and the given destination alpha dfactor over backgrounds of varying alpha.
  void TestDstAlphaAsDestination(const std::string &name, TestHost::SurfaceColorFormat surface_format,
                                 uint32_t dfactor);

  //! Blends a grid of source alphas over a grid of background alphas with the given factors.
  void TestSaturate(const std::string &name, TestHost::SurfaceColorFormat surface_format, uint32_t sfactor,
                    uint32_t dfactor);

  //! Draws over part of a CPU-filled surface and reads the stored pixel words back with the CPU.
  void TestStored(const std::string &name, TestHost::SurfaceColorFormat surface_format, uint32_t fill_word);

  //! Draws into a CPU-filled surface with several logic ops, with and without alpha writes, and reads the stored
  //! pixel words back with the CPU.
  void TestLogicOp(const std::string &name, TestHost::SurfaceColorFormat surface_format, uint32_t fill_word);

  //! Clears a CPU-filled surface with several subsets of the color channels and reads the stored pixel words back.
  void TestPartialClear(const std::string &name, TestHost::SurfaceColorFormat surface_format, uint32_t fill_word,
                        uint32_t clear_value);

  //! Draws with depth writes and a stencil INCR into a CPU-filled surface, with and without a logic op, and reads the
  //! stored color and zeta words back.
  void TestDepthStencil(const std::string &name, TestHost::SurfaceColorFormat surface_format, uint32_t fill_word);

  //! Blends white with (DST_ALPHA, ZERO) over a dense set of background alphas and reads the stored alpha bytes.
  void TestAlphaRamp(const std::string &name, TestHost::SurfaceColorFormat surface_format);

  //! Uses the given format as the framebuffer surface format while clearing and blending with (SRC_ALPHA, DST_ALPHA).
  void TestBackbuffer(const std::string &name, TestHost::SurfaceColorFormat surface_format);

  //! Repeats an identical blended draw into A8R8G8B8, X8R8G8B8_Z8R8G8B8 and A8R8G8B8 surfaces.
  void TestFormatSwitch(const std::string &name);

  //! Renders into memory with an X8R8G8B8 format, then blends into the same memory bound as A8R8G8B8.
  void TestReinterpret(const std::string &name);

  //! Sets the blend, color mask, combiner, and texture stage state shared by all tests.
  void ResetState();

  //! Draws a rect with the given ABGR diffuse color into the active surface.
  void FillRect(uint32_t abgr, float left, float top, float right, float bottom) const;

  //! Draws the memory of the given texture stage to the framebuffer as a linear texture with blending disabled and
  //! alpha forced to opaque. If alpha_as_rgb is true, the texture's alpha is written to the color channels.
  void DrawSurface(uint32_t stage, uint32_t texture_format, uint32_t width, uint32_t height, float left, float top,
                   bool alpha_as_rgb = false);
};

#endif  // NXDK_PGRAPH_TESTS_SURFACE_ALPHA_TESTS_H
