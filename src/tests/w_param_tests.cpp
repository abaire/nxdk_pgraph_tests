#include "w_param_tests.h"

#include <pbkit/pbkit.h>

#include <vector>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_generator.h"
#include "vertex_buffer.h"
#include "xbox_math_matrix.h"

static constexpr char kTexturePerspectiveEnabledSuffix[] = "_tex_persp";
static constexpr const char kTestWGaps[] = "w_gaps";
static constexpr const char kTestWPositiveTriangleStrip[] = "w_pos_strip";
static constexpr const char kTestWNegativeTriangleStrip[] = "w_neg_strip";
static constexpr const char kTestFixedFunctionZeroW[] = "ff_w_zero_";
static constexpr const char kTestFixedFunctionZeroInfW[] = "ff_w_zero_inf_";
static constexpr const char kTestProgZeroInfW[] = "prog_w_zero_inf_";
static constexpr const char kTestRccZeroInfW[] = "rcc_w_zero_inf_";
static constexpr const char kTestCornerW[] = "corner_w_";
static constexpr const char kTestWAllNegJoin[] = "w_all_neg_join_";
static constexpr const char kTestWMixedJoin[] = "w_mixed_join_";
static constexpr const char kTestWZeroLenLineList[] = "w_zero_len_line_list";
static constexpr const char kTestWZeroLenPolyLine[] = "w_zero_len_poly_line";
static constexpr const char kTestWZeroLenLineStrip[] = "w_zero_len_line_strip";
static constexpr const char kTestWFarVertexFirstFF[] = "w_far_vertex_first_ff";
static constexpr const char kTestWFarVertexFirstProg[] = "w_far_vertex_first_prog";
static constexpr const char kTestTinyWReadout[] = "tiny_w_readout";
static constexpr const char kTestTinyWWeights[] = "tiny_w_weights";
static constexpr float kMinW = 5.421011e-20f;
static constexpr float kMaxW = 1.8446744e19f;
static constexpr float kNegW2Pow127 = -0x1p127f;

static const uint32_t kRccTestVsh[] = {
#include "rcc_clamp_test.vshinc"
};

static std::string AugmentTestName(const std::string &test_name, bool texture_perspective_enable) {
  return test_name + (texture_perspective_enable ? kTexturePerspectiveEnabledSuffix : "");
};

static std::string format_float(float value) {
  char buf[32] = {0};

  if (*(uint32_t *)&value == 0x80000000) {
    // snprintf doesn't handle sign of negative zero
    snprintf(buf, sizeof(buf), "-0.00");
  } else {
    bool simple = (value == 0.0f || (abs(value) >= 0.01f && abs(value) <= 100.0f));
    snprintf(buf, sizeof(buf), simple ? "%.02f" : "%.02e", value);

    char *ptr = strchr(buf, '+');
    if (ptr) {
      memmove(ptr, ptr + 1, strlen(ptr));
    }
  }

  return std::string(buf);
}

static std::string MakeFFZeroWTestName(bool draw_quad, bool texture_perspective_enable) {
  return std::string(kTestFixedFunctionZeroW) + (draw_quad ? "_quad" : "_bitri") +
         (texture_perspective_enable ? kTexturePerspectiveEnabledSuffix : "");
}

static std::string MakeFFZeroInfWTestName(bool draw_quad, float w_multiplier) {
  return std::string(kTestFixedFunctionZeroInfW) + (draw_quad ? "_quad" : "_bitri") + "_w" + format_float(w_multiplier);
}

static std::string MakeProgZeroInfWTestName(bool draw_quad, float w_multiplier) {
  return std::string(kTestProgZeroInfW) + (draw_quad ? "_quad" : "_bitri") + "_w" + format_float(w_multiplier);
}

static std::string MakeRccZeroInfWTestName(float w_multiplier) {
  return std::string(kTestRccZeroInfW) + "_z" + format_float(w_multiplier);
}

static bool IsNegative(float value) { return *(int32_t *)&value < 0; }

// pb_print doesn't print the sign for negative zero floats
static void print_negzero_sign(float value) {
  if (*(uint32_t *)&value == 0x80000000) {
    pb_print("-");
  }
}

static void print_precision_warning() {
  pb_print("\n\nNOTE!\n");
  pb_print("Numerical\ninstability\npossible with\nOpenGL/Vulkan.\n");
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc w_gaps
 *   Passthrough vertex program with texture perspective disabled. A triangle strip across the upper half of the
 *   screen alternates seven visible quads, whose corners all have w = inf, with six gap quads whose corners have
 *   w = (0, 0), (0.9, 0), (10.9, 0), (-0.9, 0), (-10.9, 10) and (inf, inf); the labels give each gap's pair. The
 *   strip is drawn filled with per-vertex colour and then as a white wireframe. The same geometry is drawn below
 *   as a triangle list, filled and then as a wireframe. The seven visible quads are filled in both rows and none
 *   of the gap quads are filled. The wireframe draws the gap edges as diagonal lines between the quads, and in
 *   the lower row some gap edges continue below the quads to the bottom of the screen.
 *
 * @tc w_gaps_tex_persp
 *   As w_gaps with texture perspective enabled. The result is identical to w_gaps.
 *
 * @tc w_pos_strip
 *   Passthrough vertex program with texture perspective disabled. A triangle strip of four triangles covers a
 *   rectangle in the middle of the screen. Its vertices are grey at the bottom left (w = 0), green at the top
 *   left (w = inf), red at the bottom middle (w = 0.1), blue at the top middle (w = 0.5), teal at the bottom
 *   right (w = 1.5) and yellow-green at the top right (w = 10.5). The whole rectangle is filled with colours
 *   blended smoothly between the vertices.
 *
 * @tc w_pos_strip_tex_persp
 *   As w_pos_strip with texture perspective enabled. The lower left of the first triangle is flat grey, red
 *   fills a diagonal band from the top left to the bottom middle, blue fills most of the right half and yellow-
 *   green appears only as a thin strip along the right edge.
 *
 * @tc w_neg_strip
 *   Passthrough vertex program with texture perspective disabled. A triangle strip over a rectangle in the
 *   middle of the screen with vertices grey at the bottom left, white at the top left, grey at the bottom middle
 *   and green at the top middle, all with w = 1, then a red vertex at the top middle with w = -0.1 and a teal
 *   vertex at the bottom right with w = 1. The strip is drawn filled and then as a white wireframe. The left
 *   half is filled with a gradient from white through grey to green. Nothing is filled in the right half. In the
 *   wireframe, the vertical edge at the middle and the edge from the top middle to the bottom right continue
 *   past the bottom of the rectangle to the bottom of the screen.
 *
 * @tc w_neg_strip_tex_persp
 *   As w_neg_strip with texture perspective enabled. The result is identical to w_neg_strip.
 *
 * @tc ff_w_zero__bitri
 *   Fixed function with the XDK default viewport and matrices, texture perspective disabled and a 256x256 cyan
 *   and black checkerboard texture. Two triangles form a quad with corners at (-1.75, 1.75) to (1.75, -1.75);
 *   the top-left corner has w = 0 and the others w = 1. The triangle with the w = 0 corner is solid black and
 *   reaches the top and left edges of the screen. The other triangle shows a fine checkerboard.
 *
 * @tc ff_w_zero__bitri_tex_persp
 *   As ff_w_zero__bitri with texture perspective enabled. Both triangles show the checkerboard. In the triangle
 *   with the w = 0 corner the cells grow into large diamonds towards the top left, reaching the top and left
 *   edges of the screen.
 *
 * @tc ff_w_zero__quad
 *   As ff_w_zero__bitri, drawn as a single quad. The quad is drawn as cyan and black diagonal stripes running
 *   from the upper left to the lower right, reaching the top and left edges of the screen.
 *
 * @tc ff_w_zero__quad_tex_persp
 *   As ff_w_zero__quad with texture perspective enabled. The quad shows the checkerboard as diamonds that grow
 *   towards the upper left and reach the top and left edges of the screen.
 *
 * @tc ff_w_zero_inf__bitri_w0.00
 *   As ff_w_zero_inf__bitri_w1.00 with m = 0. No cyan is drawn. A red band runs from the middle of the screen
 *   down and to the right off the screen.
 *
 * @tc ff_w_zero_inf__bitri_w0.25
 *   As ff_w_zero_inf__bitri_w1.00 with m = 0.25. A small cyan triangle at the upper left meets a red triangle
 *   that stretches down and to the right to the bottom edge of the screen.
 *
 * @tc ff_w_zero_inf__bitri_w0.50
 *   As ff_w_zero_inf__bitri_w1.00 with m = 0.5. As ff_w_zero_inf__bitri_w0.25, but the red triangle ends above
 *   the bottom of the screen, near (470, 395).
 *
 * @tc ff_w_zero_inf__bitri_w1.00
 *   Fixed function with identity model view and projection matrices, viewport offset (320, 240), texture
 *   perspective enabled, additive (ONE, ONE) blending and a 256x256 cyan and red checkerboard texture. Two
 *   triangles form a quad with corners at clip top-left (-80 * kMinW, -80 * kMinW, 0, kMinW / m), top-right (80,
 *   -80, 0, 1), bottom-right (80 * kMaxW, 80 * kMaxW, 0, kMaxW * m) and bottom-left (-80, 80, 0, 1), where kMinW
 *   = 5.421011e-20, kMaxW = 1.8446744e19 and the multiplier m is 1. The first triangle holds the top-left corner
 *   and the second the bottom-right corner. Texture coordinates run from 0 to 256 across the quad, and the w
 *   values are printed on screen. A square from (240, 160) to (400, 320) is split along its top-right to bottom-
 *   left diagonal: the upper-left triangle is cyan and the lower-right triangle is red.
 *
 * @tc ff_w_zero_inf__bitri_w2.00
 *   As ff_w_zero_inf__bitri_w1.00 with m = 2. A square from (240, 160) to (400, 320) is split along its top-
 *   right to bottom-left diagonal: the upper-left triangle is cyan and the lower-right triangle is red.
 *
 * @tc ff_w_zero_inf__bitri_w4.00
 *   As ff_w_zero_inf__bitri_w1.00 with m = 4. A square from (240, 160) to (400, 320) is split along its top-
 *   right to bottom-left diagonal: the upper-left triangle is cyan and the lower-right triangle is red.
 *
 * @tc ff_w_zero_inf__bitri_winf
 *   As ff_w_zero_inf__bitri_w1.00 with m = inf. A square from (240, 160) to (400, 320) is split along its top-
 *   right to bottom-left diagonal: the upper-left triangle is cyan and the lower-right triangle is red.
 *
 * @tc ff_w_zero_inf__bitri_w-inf
 *   As ff_w_zero_inf__bitri_w1.00 with m = -inf. Cyan fills the upper-left half of the square from (240, 160) to
 *   (400, 320), and red fills the rest of the screen right of x = 240 and below y = 160, reaching the right and
 *   bottom edges.
 *
 * @tc ff_w_zero_inf__bitri_w-4.00
 *   As ff_w_zero_inf__bitri_w1.00 with m = -4. Cyan fills the upper left of the screen and red the lower right.
 *   The background shows in the top-right corner (right of x = 400, above y = 160) and the bottom-left corner
 *   (left of x = 240, below y = 320).
 *
 * @tc ff_w_zero_inf__bitri_w-2.00
 *   As ff_w_zero_inf__bitri_w1.00 with m = -2. Cyan fills the upper left of the screen and red the lower right.
 *   The background shows in the top-right corner (right of x = 400, above y = 160) and the bottom-left corner
 *   (left of x = 240, below y = 320).
 *
 * @tc ff_w_zero_inf__bitri_w-1.00
 *   As ff_w_zero_inf__bitri_w1.00 with m = -1. Cyan fills the upper left of the screen and red the lower right.
 *   The background shows in the top-right corner (right of x = 400, above y = 160) and the bottom-left corner
 *   (left of x = 240, below y = 320).
 *
 * @tc ff_w_zero_inf__bitri_w-0.50
 *   As ff_w_zero_inf__bitri_w1.00 with m = -0.5. As ff_w_zero_inf__bitri_w-1.00, but the outer edges are
 *   slanted, so the cyan and red regions are wedge shaped.
 *
 * @tc ff_w_zero_inf__bitri_w-0.25
 *   As ff_w_zero_inf__bitri_w1.00 with m = -0.25. As ff_w_zero_inf__bitri_w-1.00, but the outer edges are
 *   slanted, so the cyan and red regions are wedge shaped.
 *
 * @tc ff_w_zero_inf__bitri_w-0.00
 *   As ff_w_zero_inf__bitri_w1.00 with m = -0. The result matches ff_w_zero_inf__bitri_w0.00.
 *
 * @tc ff_w_zero_inf__bitri_w-3.08e-33
 *   As ff_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^20 * kMinW. The result matches ff_w_zero_inf__bitri_w0.00.
 *
 * @tc ff_w_zero_inf__bitri_w-0.96e-34
 *   As ff_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^15 * kMinW. The result matches ff_w_zero_inf__bitri_w0.00.
 *
 * @tc ff_w_zero_inf__bitri_w-1.50e-36
 *   As ff_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^9 * kMinW. The result matches ff_w_zero_inf__bitri_w0.00.
 *
 * @tc ff_w_zero_inf__bitri_w-7.52e-37
 *   As ff_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^8 * kMinW. The result matches ff_w_zero_inf__bitri_w0.00.
 *
 * @tc ff_w_zero_inf__bitri_w-3.76e-37
 *   As ff_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^7 * kMinW. The result matches ff_w_zero_inf__bitri_w0.00.
 *
 * @tc ff_w_zero_inf__bitri_w-1.88e-37
 *   As ff_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^6 * kMinW. The result matches ff_w_zero_inf__bitri_w0.00.
 *
 * @tc ff_w_zero_inf__quad_w0.00
 *   As ff_w_zero_inf__quad_w1.00 with m = 0. A red band with a thin line along its centre runs from the middle
 *   of the screen down and to the right off the screen.
 *
 * @tc ff_w_zero_inf__quad_w0.25
 *   As ff_w_zero_inf__quad_w1.00 with m = 0.25. A cyan quadrilateral runs from the upper middle of the screen
 *   down and to the right to the bottom edge.
 *
 * @tc ff_w_zero_inf__quad_w0.50
 *   As ff_w_zero_inf__quad_w1.00 with m = 0.5. As ff_w_zero_inf__quad_w0.25, but the quadrilateral ends above
 *   the bottom of the screen, near (440, 400).
 *
 * @tc ff_w_zero_inf__quad_w1.00
 *   As ff_w_zero_inf__bitri_w1.00, drawn as a single quad. A cyan square is drawn from (240, 160) to (400, 320).
 *
 * @tc ff_w_zero_inf__quad_w2.00
 *   As ff_w_zero_inf__quad_w1.00 with m = 2. A cyan square is drawn from (240, 160) to (400, 320).
 *
 * @tc ff_w_zero_inf__quad_w4.00
 *   As ff_w_zero_inf__quad_w1.00 with m = 4. A cyan square is drawn from (240, 160) to (400, 320).
 *
 * @tc ff_w_zero_inf__quad_winf
 *   As ff_w_zero_inf__quad_w1.00 with m = inf. A cyan square is drawn from (240, 160) to (400, 320).
 *
 * @tc ff_w_zero_inf__quad_w-inf
 *   As ff_w_zero_inf__quad_w1.00 with m = -inf. Nothing is drawn.
 *
 * @tc ff_w_zero_inf__quad_w-4.00
 *   As ff_w_zero_inf__quad_w1.00 with m = -4. Two cyan rectangles are drawn, from (400, 0) to (640, 160) and
 *   from (0, 320) to (240, 480).
 *
 * @tc ff_w_zero_inf__quad_w-2.00
 *   As ff_w_zero_inf__quad_w1.00 with m = -2. Two cyan rectangles are drawn, from (400, 0) to (640, 160) and
 *   from (0, 320) to (240, 480).
 *
 * @tc ff_w_zero_inf__quad_w-1.00
 *   As ff_w_zero_inf__quad_w1.00 with m = -1. Two cyan rectangles are drawn, from (400, 0) to (640, 160) and
 *   from (0, 320) to (240, 480).
 *
 * @tc ff_w_zero_inf__quad_w-0.50
 *   As ff_w_zero_inf__quad_w1.00 with m = -0.5. Two cyan quadrilaterals are drawn at the top right and bottom
 *   left of the screen, with slanted inner edges.
 *
 * @tc ff_w_zero_inf__quad_w-0.25
 *   As ff_w_zero_inf__quad_w1.00 with m = -0.25. Two cyan quadrilaterals are drawn at the top right and bottom
 *   left of the screen, with slanted inner edges.
 *
 * @tc ff_w_zero_inf__quad_w-0.00
 *   As ff_w_zero_inf__quad_w1.00 with m = -0. Two red triangles are drawn: one with its tip at (400, 160)
 *   widening to the right edge of the screen, and one with its tip at (240, 320) widening to the bottom edge.
 *
 * @tc ff_w_zero_inf__quad_w-3.08e-33
 *   As ff_w_zero_inf__quad_w1.00 with m = -kMinW * 2^20 * kMinW. Two red triangles are drawn: one with its tip
 *   at (400, 160) widening to the right edge of the screen, and one with its tip at (240, 320) widening to the
 *   bottom edge.
 *
 * @tc ff_w_zero_inf__quad_w-0.96e-34
 *   As ff_w_zero_inf__quad_w1.00 with m = -kMinW * 2^15 * kMinW. Two red triangles are drawn: one with its tip
 *   at (400, 160) widening to the right edge of the screen, and one with its tip at (240, 320) widening to the
 *   bottom edge.
 *
 * @tc ff_w_zero_inf__quad_w-1.50e-36
 *   As ff_w_zero_inf__quad_w1.00 with m = -kMinW * 2^9 * kMinW. Two red triangles are drawn: one with its tip at
 *   (400, 160) widening to the right edge of the screen, and one with its tip at (240, 320) widening to the
 *   bottom edge.
 *
 * @tc ff_w_zero_inf__quad_w-7.52e-37
 *   As ff_w_zero_inf__quad_w1.00 with m = -kMinW * 2^8 * kMinW. Two red triangles are drawn: one with its tip at
 *   (400, 160) widening to the right edge of the screen, and one with its tip at (240, 320) widening to the
 *   bottom edge.
 *
 * @tc ff_w_zero_inf__quad_w-3.76e-37
 *   As ff_w_zero_inf__quad_w1.00 with m = -kMinW * 2^7 * kMinW. Two red triangles are drawn: one with its tip at
 *   (400, 160) widening to the right edge of the screen, and one with its tip at (240, 320) widening to the
 *   bottom edge.
 *
 * @tc ff_w_zero_inf__quad_w-1.88e-37
 *   As ff_w_zero_inf__quad_w1.00 with m = -kMinW * 2^6 * kMinW. Two red triangles are drawn: one with its tip at
 *   (400, 160) widening to the right edge of the screen, and one with its tip at (240, 320) widening to the
 *   bottom edge.
 *
 * @tc prog_w_zero_inf__bitri_w0.00
 *   As prog_w_zero_inf__bitri_w1.00 with m = 0. The upper-left triangle is solid red and the lower-right
 *   triangle is solid cyan.
 *
 * @tc prog_w_zero_inf__bitri_w0.25
 *   As prog_w_zero_inf__bitri_w1.00 with m = 0.25. The checkerboard fills the square, heavily distorted into
 *   thin diamonds that fan out across it.
 *
 * @tc prog_w_zero_inf__bitri_w0.50
 *   As prog_w_zero_inf__bitri_w1.00 with m = 0.5. As prog_w_zero_inf__bitri_w0.25 with less distortion.
 *
 * @tc prog_w_zero_inf__bitri_w1.00
 *   Passthrough vertex program with texture perspective enabled, additive (ONE, ONE) blending and a 256x256 cyan
 *   and red checkerboard texture. Two triangles cover the screen square from (160, 70) to (480, 390). The first
 *   triangle's top-left corner has w = kMinW / m and its other corners w = kMinW; the second triangle's bottom-
 *   right corner has w = kMaxW * m and its other corners w = kMaxW, where kMinW = 5.421011e-20, kMaxW =
 *   1.8446744e19 and the multiplier m is 1. A corner whose w is negative is placed at the opposite corner of the
 *   square. Texture coordinates run from 0 to 256 across the square, and the w values are printed on screen. A
 *   regular checkerboard fills the square.
 *
 * @tc prog_w_zero_inf__bitri_w2.00
 *   As prog_w_zero_inf__bitri_w1.00 with m = 2. A regular checkerboard fills the square.
 *
 * @tc prog_w_zero_inf__bitri_w4.00
 *   As prog_w_zero_inf__bitri_w1.00 with m = 4. A regular checkerboard fills the square.
 *
 * @tc prog_w_zero_inf__bitri_winf
 *   As prog_w_zero_inf__bitri_w1.00 with m = inf. A regular checkerboard fills the square.
 *
 * @tc prog_w_zero_inf__bitri_w-inf
 *   As prog_w_zero_inf__bitri_w1.00 with m = -inf. A distorted checkerboard covers the screen except the top-
 *   right corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390),
 *   where the background shows.
 *
 * @tc prog_w_zero_inf__bitri_w-4.00
 *   As prog_w_zero_inf__bitri_w1.00 with m = -4. A distorted checkerboard covers the screen except the top-right
 *   corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390), where
 *   the background shows.
 *
 * @tc prog_w_zero_inf__bitri_w-2.00
 *   As prog_w_zero_inf__bitri_w1.00 with m = -2. A distorted checkerboard covers the screen except the top-right
 *   corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390), where
 *   the background shows.
 *
 * @tc prog_w_zero_inf__bitri_w-1.00
 *   As prog_w_zero_inf__bitri_w1.00 with m = -1. A distorted checkerboard covers the screen except the top-right
 *   corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390), where
 *   the background shows.
 *
 * @tc prog_w_zero_inf__bitri_w-0.50
 *   As prog_w_zero_inf__bitri_w1.00 with m = -0.5. As prog_w_zero_inf__bitri_w-1.00 with a differently distorted
 *   checkerboard.
 *
 * @tc prog_w_zero_inf__bitri_w-0.25
 *   As prog_w_zero_inf__bitri_w1.00 with m = -0.25. As prog_w_zero_inf__bitri_w-1.00 with a differently
 *   distorted checkerboard.
 *
 * @tc prog_w_zero_inf__bitri_w-0.00
 *   As prog_w_zero_inf__bitri_w1.00 with m = -0. Red fills the upper left of the screen and cyan the lower
 *   right, meeting along a diagonal from (160, 390) to (480, 70). The background shows in the top-right corner
 *   (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__bitri_w-3.08e-33
 *   As prog_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^20 * kMinW. Red fills the upper left of the screen and
 *   cyan the lower right, meeting along a diagonal from (160, 390) to (480, 70). The background shows in the
 *   top-right corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y =
 *   390).
 *
 * @tc prog_w_zero_inf__bitri_w-0.96e-34
 *   As prog_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^15 * kMinW. Red fills the upper left of the screen and
 *   cyan the lower right, meeting along a diagonal from (160, 390) to (480, 70). The background shows in the
 *   top-right corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y =
 *   390).
 *
 * @tc prog_w_zero_inf__bitri_w-1.50e-36
 *   As prog_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^9 * kMinW. Red fills the upper left of the screen and
 *   cyan the lower right, meeting along a diagonal from (160, 390) to (480, 70). The background shows in the
 *   top-right corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y =
 *   390).
 *
 * @tc prog_w_zero_inf__bitri_w-7.52e-37
 *   As prog_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^8 * kMinW. Red fills the upper left of the screen and
 *   cyan the lower right, meeting along a diagonal from (160, 390) to (480, 70). The background shows in the
 *   top-right corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y =
 *   390).
 *
 * @tc prog_w_zero_inf__bitri_w-3.76e-37
 *   As prog_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^7 * kMinW. Red fills the upper left of the screen and
 *   cyan the lower right, meeting along a diagonal from (160, 390) to (480, 70). The background shows in the
 *   top-right corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y =
 *   390).
 *
 * @tc prog_w_zero_inf__bitri_w-1.88e-37
 *   As prog_w_zero_inf__bitri_w1.00 with m = -kMinW * 2^6 * kMinW. Red fills the upper left of the screen and
 *   cyan the lower right, meeting along a diagonal from (160, 390) to (480, 70). The background shows in the
 *   top-right corner (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y =
 *   390).
 *
 * @tc prog_w_zero_inf__quad_w0.00
 *   As prog_w_zero_inf__quad_w1.00 with m = 0. A solid cyan square is drawn from (160, 70) to (480, 390).
 *
 * @tc prog_w_zero_inf__quad_w0.25
 *   As prog_w_zero_inf__quad_w1.00 with m = 0.25. A solid cyan square is drawn from (160, 70) to (480, 390).
 *
 * @tc prog_w_zero_inf__quad_w0.50
 *   As prog_w_zero_inf__quad_w1.00 with m = 0.5. A solid cyan square is drawn from (160, 70) to (480, 390).
 *
 * @tc prog_w_zero_inf__quad_w1.00
 *   As prog_w_zero_inf__bitri_w1.00, drawn as a single quad whose top-right and bottom-left corners have w = 1.
 *   A solid cyan square is drawn from (160, 70) to (480, 390).
 *
 * @tc prog_w_zero_inf__quad_w2.00
 *   As prog_w_zero_inf__quad_w1.00 with m = 2. A solid cyan square is drawn from (160, 70) to (480, 390).
 *
 * @tc prog_w_zero_inf__quad_w4.00
 *   As prog_w_zero_inf__quad_w1.00 with m = 4. A solid cyan square is drawn from (160, 70) to (480, 390).
 *
 * @tc prog_w_zero_inf__quad_winf
 *   As prog_w_zero_inf__quad_w1.00 with m = inf. A solid cyan square is drawn from (160, 70) to (480, 390).
 *
 * @tc prog_w_zero_inf__quad_w-inf
 *   As prog_w_zero_inf__quad_w1.00 with m = -inf. Two cyan rectangles fill the top-right corner (right of x =
 *   480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-4.00
 *   As prog_w_zero_inf__quad_w1.00 with m = -4. Two cyan rectangles fill the top-right corner (right of x = 480,
 *   above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-2.00
 *   As prog_w_zero_inf__quad_w1.00 with m = -2. Two cyan rectangles fill the top-right corner (right of x = 480,
 *   above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-1.00
 *   As prog_w_zero_inf__quad_w1.00 with m = -1. Two cyan rectangles fill the top-right corner (right of x = 480,
 *   above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-0.50
 *   As prog_w_zero_inf__quad_w1.00 with m = -0.5. Two cyan rectangles fill the top-right corner (right of x =
 *   480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-0.25
 *   As prog_w_zero_inf__quad_w1.00 with m = -0.25. Two cyan rectangles fill the top-right corner (right of x =
 *   480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-0.00
 *   As prog_w_zero_inf__quad_w1.00 with m = -0. Two cyan rectangles fill the top-right corner (right of x = 480,
 *   above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-3.08e-33
 *   As prog_w_zero_inf__quad_w1.00 with m = -kMinW * 2^20 * kMinW. Two cyan rectangles fill the top-right corner
 *   (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-0.96e-34
 *   As prog_w_zero_inf__quad_w1.00 with m = -kMinW * 2^15 * kMinW. Two cyan rectangles fill the top-right corner
 *   (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-1.50e-36
 *   As prog_w_zero_inf__quad_w1.00 with m = -kMinW * 2^9 * kMinW. Two cyan rectangles fill the top-right corner
 *   (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-7.52e-37
 *   As prog_w_zero_inf__quad_w1.00 with m = -kMinW * 2^8 * kMinW. Two cyan rectangles fill the top-right corner
 *   (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-3.76e-37
 *   As prog_w_zero_inf__quad_w1.00 with m = -kMinW * 2^7 * kMinW. Two cyan rectangles fill the top-right corner
 *   (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc prog_w_zero_inf__quad_w-1.88e-37
 *   As prog_w_zero_inf__quad_w1.00 with m = -kMinW * 2^6 * kMinW. Two cyan rectangles fill the top-right corner
 *   (right of x = 480, above y = 70) and the bottom-left corner (left of x = 160, below y = 390).
 *
 * @tc rcc_w_zero_inf__z0.00
 *   As rcc_w_zero_inf__z1.00 with m = 0. The red corner sits at the top-left corner of the screen and the
 *   gradient fills a large shape that reaches the right and bottom edges of the screen.
 *
 * @tc rcc_w_zero_inf__z0.25
 *   As rcc_w_zero_inf__z1.00 with m = 0.25. As rcc_w_zero_inf__z0.00, a large gradient reaching from near the
 *   top left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z0.50
 *   As rcc_w_zero_inf__z1.00 with m = 0.5. As rcc_w_zero_inf__z0.00, a large gradient reaching from near the top
 *   left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z1.00
 *   A vertex program that replaces z with RCC(z) and multiplies x and y by it, with texture perspective enabled,
 *   additive (ONE, ONE) blending and no texture. Two triangles cover the screen square from (160, 70) to (480,
 *   390). The first triangle has red, yellow and cyan corners with x and y prescaled by kMinW, z = kMinW / m at
 *   the red top-left corner and z = kMinW elsewhere. The second has green, cyan and yellow corners with x and y
 *   prescaled by kMaxW, z = kMaxW * m at the green bottom-right corner and z = kMaxW elsewhere. kMinW =
 *   5.421011e-20, kMaxW = 1.8446744e19 and the multiplier m is 1. A corner whose z is negative has its x and y
 *   negated. All w = 1, and the z values are printed on screen. A square from (160, 70) to (480, 390) is shaded
 *   red at the top left, yellow at the top right, green at the bottom right and cyan at the bottom left.
 *
 * @tc rcc_w_zero_inf__z2.00
 *   As rcc_w_zero_inf__z1.00 with m = 2. A square from (160, 70) to (480, 390) is shaded red at the top left,
 *   yellow at the top right, green at the bottom right and cyan at the bottom left.
 *
 * @tc rcc_w_zero_inf__z4.00
 *   As rcc_w_zero_inf__z1.00 with m = 4. A square from (160, 70) to (480, 390) is shaded red at the top left,
 *   yellow at the top right, green at the bottom right and cyan at the bottom left.
 *
 * @tc rcc_w_zero_inf__zinf
 *   As rcc_w_zero_inf__z1.00 with m = inf. A square from (160, 70) to (480, 390) is shaded red at the top left,
 *   yellow at the top right, green at the bottom right and cyan at the bottom left.
 *
 * @tc rcc_w_zero_inf__z-inf
 *   As rcc_w_zero_inf__z1.00 with m = -inf. A square from (160, 70) to (480, 390) is shaded red at the top left,
 *   yellow at the top right, green at the bottom right and cyan at the bottom left.
 *
 * @tc rcc_w_zero_inf__z-4.00
 *   As rcc_w_zero_inf__z1.00 with m = -4. A square from (160, 70) to (480, 390) is shaded red at the top left,
 *   yellow at the top right, green at the bottom right and cyan at the bottom left.
 *
 * @tc rcc_w_zero_inf__z-2.00
 *   As rcc_w_zero_inf__z1.00 with m = -2. A square from (160, 70) to (480, 390) is shaded red at the top left,
 *   yellow at the top right, green at the bottom right and cyan at the bottom left.
 *
 * @tc rcc_w_zero_inf__z-1.00
 *   As rcc_w_zero_inf__z1.00 with m = -1. A square from (160, 70) to (480, 390) is shaded red at the top left,
 *   yellow at the top right, green at the bottom right and cyan at the bottom left.
 *
 * @tc rcc_w_zero_inf__z-0.50
 *   As rcc_w_zero_inf__z1.00 with m = -0.5. As rcc_w_zero_inf__z0.00, a large gradient reaching from near the
 *   top left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z-0.25
 *   As rcc_w_zero_inf__z1.00 with m = -0.25. As rcc_w_zero_inf__z0.00, a large gradient reaching from near the
 *   top left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z-0.00
 *   As rcc_w_zero_inf__z1.00 with m = -0. As rcc_w_zero_inf__z0.00, a large gradient reaching from near the top
 *   left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z-3.08e-33
 *   As rcc_w_zero_inf__z1.00 with m = -kMinW * 2^20 * kMinW. As rcc_w_zero_inf__z0.00, a large gradient reaching
 *   from near the top left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z-0.96e-34
 *   As rcc_w_zero_inf__z1.00 with m = -kMinW * 2^15 * kMinW. As rcc_w_zero_inf__z0.00, a large gradient reaching
 *   from near the top left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z-1.50e-36
 *   As rcc_w_zero_inf__z1.00 with m = -kMinW * 2^9 * kMinW. As rcc_w_zero_inf__z0.00, a large gradient reaching
 *   from near the top left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z-7.52e-37
 *   As rcc_w_zero_inf__z1.00 with m = -kMinW * 2^8 * kMinW. As rcc_w_zero_inf__z0.00, a large gradient reaching
 *   from near the top left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z-3.76e-37
 *   As rcc_w_zero_inf__z1.00 with m = -kMinW * 2^7 * kMinW. As rcc_w_zero_inf__z0.00, a large gradient reaching
 *   from near the top left of the screen to its right and bottom edges.
 *
 * @tc rcc_w_zero_inf__z-1.88e-37
 *   As rcc_w_zero_inf__z1.00 with m = -kMinW * 2^6 * kMinW. As rcc_w_zero_inf__z0.00, a large gradient reaching
 *   from near the top left of the screen to its right and bottom edges.
 *
 * @tc corner_w_ff_fixed_w1
 *   Control for the corner_w tests. Fixed function with identity model view and projection matrices, viewport offset
 *   (320, 240), texture perspective enabled and blending disabled. One triangle with clip positions (-200, -140, 0, 1),
 *   (200, -140, 0, 1) and (100, 100, 0, 1), which land at screen (120, 100), (520, 100) and (420, 340). The corners are
 *   red, green and blue, modulated by a 4x4 white and grey checkerboard texture that spans the triangle. The triangle
 *   is drawn between the three screen positions with the colours and the checkerboard interpolated across it.
 *
 * @tc corner_w_ff_fixed_w2^-20
 *   As corner_w_ff_fixed_w1 with the third corner at clip (100, 100, 0, 2^-20), so its x / w and y / w are 100 * 2^20.
 *   The edges from the red and green corners run parallel, down and to the right at 45 degrees, and leave the screen.
 *   The checkerboard rows grow taller away from the red-green edge and the colour fades to blue along the band.
 *
 * @tc corner_w_ff_fixed_w2^-40
 *   As corner_w_ff_fixed_w1 with the third corner at clip (100, 100, 0, 2^-40), so its x / w and y / w are 100 * 2^40.
 *   The result matches corner_w_ff_fixed_w2^-20.
 *
 * @tc corner_w_ff_fixed_w2^-64
 *   As corner_w_ff_fixed_w1 with the third corner at clip (100, 100, 0, 2^-64), so its x / w and y / w are 100 * 2^64.
 *   The result is identical to corner_w_ff_fixed_w2^-40.
 *
 * @tc corner_w_ff_fixed_w-2^-20
 *   As corner_w_ff_fixed_w1 with the third corner at clip (100, 100, 0, -2^-20), so its x / w and y / w are
 *   -100 * 2^20. The triangle is drawn the same as corner_w_ff_fixed_w2^-20, as a band running down and to the right
 *   from the red and green corners.
 *
 * @tc corner_w_ff_fixed_w-1
 *   As corner_w_ff_fixed_w1 with the third corner at clip (100, 100, 0, -1), so its x / w and y / w are -100. Nothing
 *   is drawn below the edge between the red and green corners. Above it, the triangle's edges run outward along the
 *   lines from screen (220, 140) through the red and green corners, reaching the left of the screen at y = 52 and the
 *   right at y = 84, and the triangle fills to the top of the screen.
 *
 * @tc corner_w_ff_scaled_w2^-20
 *   As corner_w_ff_fixed_w1 with the third corner at clip (100 * 2^-20, 100 * 2^-20, 0, 2^-20), so its x / w and
 *   y / w stay 100. No red, green or checkerboard is visible. The triangle is bright blue (0, 1, 254) on the left and
 *   dark blue (0, 1, 127) on the right, with a jagged boundary near x = 320.
 *
 * @tc corner_w_ff_scaled_w2^-40
 *   As corner_w_ff_fixed_w1 with the third corner at clip (100 * 2^-40, 100 * 2^-40, 0, 2^-40), so its x / w and
 *   y / w stay 100. Every pixel in the triangle is dark blue (0, 0, 128).
 *
 * @tc corner_w_prog_w1
 *   As corner_w_ff_fixed_w1, drawn with a passthrough vertex program whose output positions are screen (120, 100),
 *   (520, 100) and (420, 340), all with w = 1. The result is identical to corner_w_ff_fixed_w1.
 *
 * @tc corner_w_prog_w2^-20
 *   As corner_w_prog_w1 with the third corner's w = 2^-20. The result is identical to corner_w_ff_scaled_w2^-20.
 *
 * @tc corner_w_prog_w2^-40
 *   As corner_w_prog_w1 with the third corner's w = 2^-40. The result is identical to corner_w_ff_scaled_w2^-40.
 *
 * @tc w_mixed_join_tstrip
 *   Passthrough vertex program, filled-only with face culling disabled. A triangle strip draws five separated
 *   coloured rectangles across Y = 120..300 (cyan, yellow, green, blue, magenta) whose vertices have w = +inf,
 *   +inf, +inf, 1 and 1, joined by four zero-area degenerate joins coloured red. Each join vertex shares its screen
 *   position with its neighbour in the rectangle it is attached to, but the two vertices of a join carry w values of
 *   opposite sign: (-8.24472, 0.980577), (16.2343, -0.579905), (-7.37773, 0x00100B80 denormal) with a +1/64-pixel
 *   sub-pixel offset, and (0.601793, -7.44445). These are leftover values found in the joins of the Counter-Terrorist
 *   Special Forces loading spinner (xemu #665). Only the five coloured rectangles are drawn; no red wedges or lines
 *   extend from the joins.
 *
 * @tc w_mixed_join_tlist
 *   As w_mixed_join_tstrip, emitting every triangle of the strip explicitly as PRIMITIVE_TRIANGLES. Only the five
 *   coloured rectangles are drawn; no red wedges or lines extend from the degenerate join triangles.
 *
 * @tc w_mixed_join_tfan
 *   As w_mixed_join_tstrip, drawn as PRIMITIVE_TRIANGLE_FAN from a shared light grey hub at (320, 300) with
 *   w = +inf to five separated top edges along Y = 120, connected by zero-area degenerate join triangles using
 *   the same join values. Five triangular wedges converge on the hub. The cyan, yellow and green wedges (all
 *   w = +inf) shade linearly from their top colour to light grey at the hub. The blue and magenta wedges (rim w = 1)
 *   are solid all the way to the hub, which receives no weight in the perspective-correct interpolation. No red
 *   wedges or lines extend from the joins.
 *
 * @tc w_all_neg_join_tstrip
 *   As w_mixed_join_tstrip, but all vertices have negative w: the five rectangles use w = -1, -1, -1, -2^127 and
 *   -2^127 and the joins use (-2^127, -2^127), (-8.24472, -0.579905), (-2^127, -2^127) with a +1/64-pixel offset,
 *   and (-1, -2^127). The second join, between w = -1 rectangles, uses ordinary finite values as found in geometry
 *   behind the eye, while the others saturate. A dark grey w = 1 control panel is drawn first behind the shapes,
 *   spanning X = 50..590 and Y = 110..310, to show that the draw path runs. Only the grey panel is drawn; none of
 *   the negative-w shapes or joins appear on it, so triangles whose vertices all have negative w are not rasterized
 *   even though their screen positions are valid. An emulator that flips the sign of w on degenerate joins to avoid
 *   xemu #665 must keep this result.
 *
 * @tc w_zero_len_line_list
 *   Passthrough vertex program drawing eight isolated zero-length PRIMITIVE_LINES segments in a 4x2 grid (X = 137,
 *   251, 389, 503; Row A Y = 131, Row B Y = 263), each inside a dim-grey corner bracket. Row A (red) uses the four
 *   CTSF opposite-sign w pairs (-8.24472, 0.980577), (16.2343, -0.579905), (-7.37773, 0x00100B80 denormal) with a
 *   +1/64-pixel offset, and (0.601793, -7.44445) at (503.25, 131.75). Row B tests (1, -1) yellow, (+inf, -1) magenta,
 *   (1, 1) cyan and (-1, -8.24472) blue. Only the eight brackets are drawn; all eight zero-length lines produce zero
 *   pixels.
 *
 * @tc w_zero_len_poly_line
 *   Passthrough vertex program drawing PRIMITIVE_TRIANGLES with front and back polygon modes set to
 *   NV097_SET_FRONT_POLYGON_MODE_V_LINE. Row A (Y = 131, red) draws four collapsed triangles inside dim-grey brackets
 *   using the four CTSF w pairs from w_zero_len_line_list with w2 = 1 at (x0, y0). Row B draws a triangle from
 *   (137, 300, w = 1) green to coincident (217, 220) vertices with w = 1 green and w = -0.579905 red, and an
 *   all-negative blue control from (389, 300, w = -1) to (469, 220) with w = -1 and -8.24472, both bracketed at their
 *   coincident vertices. Only the six brackets and the two non-zero edges of the left Row B triangle are drawn: a green
 *   diagonal from (137, 300) to (216, 220) and a green-to-olive ray from (136, 300) to (0, 436).
 *
 * @tc w_zero_len_line_strip
 *   Passthrough vertex program drawing a seven-vertex PRIMITIVE_LINE_STRIP along Y = 160 with dim-grey vertical tick
 *   brackets at X = 220 and X = 420: (100, 160, w = 1) green, (220, 160, w = 1) green, (220, 160, w = -8.24472) red,
 *   (420, 160, w = 0.980577) red, (420, 160, w = -0.579905) red, (420, 160, w = 1) cyan and (540, 160, w = 1) cyan.
 *   Along Y = 159, draws green across X = 100..219, cyan across X = 420..539 and a red ray across X = 540..639 from
 *   the opposite-sign bridge v2 -> v3 extending rightward from X = 420 (overdrawn across X = 420..539 by the cyan
 *   segment). The zero-length opposite-sign steps at X = 220 and X = 420 produce no stray pixels.
 *
 * @tc w_far_vertex_first_ff
 *   As corner_w_ff_fixed_w2^-40, emitting the far w = 2^-40 corner first as a cyclic permutation (v2, v0, v1) so
 *   float32 edge vectors e1 = p1 - p0 and e2 = p2 - p0 round identically. The result matches corner_w_ff_fixed_w2^-40:
 *   the checkerboard band runs down and to the right at 45 degrees from the red and green corners and leaves the right
 *   and bottom edges of the screen, fading to blue.
 *
 * @tc w_far_vertex_first_prog
 *   Passthrough vertex program drawing two all-w = 1 triangles whose first vertex is far off-screen so float32 edge
 *   subtraction rounds e1 and e2 identically: a yellow triangle with vertices (2^27, 2^27), (96, 96) and (98, 96), and
 *   a cyan triangle with vertices (2^34, 2^34), (240, 100) and (440, 100). Both bands are drawn at 45 degrees down and
 *   to the right: a thin yellow band from (96, 96) to (481, 479) and a 200-pixel-wide cyan band from (240, 100) to
 *   (440, 100) leaving the right and bottom edges of the screen.
 *
 * @tc tiny_w_readout
 *   Reads the perspective-interpolated texture coordinate and colour of triangles with one tiny-w corner to 12 and 8
 *   bits per pixel. Passthrough vertex program, texture perspective enabled, blending disabled. Each cell is one
 *   triangle with screen corners (x0, y0 + 30) and (x0 + 56, y0 + 30) at w = 1 and (x0 + 28, y0) at w = 2^-k, for
 *   k = 8, 12, 16, 20, 24, 28, 32, 36 and 40 in the columns. x0 = 76 + 62 * column and y0 = 42 + 37 * row.
 *   Rows 1 - 4 sample a point sampled 4096 x 1 linear A8R8G8B8 texture whose texel i has red i / 16, green
 *   16 * (i % 16) + 8 and blue 0x80, so every pixel shows its texel index, floor(s), to 12 bits. The w = 1 corners
 *   have s = 0 and s = 4096 and t = 0.5 everywhere; the tiny-w corner has s = 2048.5 (row "c", texel centre),
 *   2048 + 2^-12 (row "+1u", one ulp above the texel 2048 edge), 2048 - 2^-13 (row "-1u", one ulp below it) and
 *   2048 - 2^-9 (row "-16u", 16 ulps below it). Exact perspective interpolation gives
 *   s = s2 + w2 * (l0 * (s0 - s2) + l1 * (s1 - s2)) / (l2 + w2 * (l0 + l1)) for screen barycentrics l0, l1, l2.
 *   Row 5 ("rgb") draws the same triangles with diffuse red, green and blue corners (blue at the tiny-w corner), as
 *   in corner_w_prog. Row 6 ("ramp") uses diffuse red 0, 1 and 128.5 / 255 and green 1, 0 and 128.5 / 255, with blue
 *   0, 0 and 1. The texture is not used in rows 5 and 6.
 *   Below the cells, one line per row prints, for every column, the value at pixel (x0 + 8, y0 + 29): the texel index
 *   in rows 1 - 4 (? if the pixel is not a texel colour) and green and blue in hex in rows 5 and 6. At that pixel
 *   centre the screen barycentrics are l2 = 1 / 60, l1 = (8.5 - 28 l2) / 56 and l0 = 1 - l1 - l2.
 *   On hardware every pixel of rows 1 - 4 is a texel colour, purple for texel 2048 and green for 2047 near the
 *   tiny-w corner. The readouts for k = 8 to 40 are:
 *   c: 1776 2027 2047 2048 2048 2048 2048 2048 2048 (exact floor(s) at every pixel).
 *   +1u: 1776 2027 2046 2047 2047 2048 2048 2048 2048.
 *   -1u: 1776 2027 2046 2047 2047 2048 2048 2048 2048 (the exact s is below 2048 in every column).
 *   -16u: 1776 2027 2046 2047 2047 2047 2047 2047 2047.
 *   The texel index is never below floor(exact s). Where it differs, it is one higher: the exact s is just below an
 *   integer, by up to about 0.00085 (3.5 * 2^-12), yet pixels with s as little as 0.00042 (1.7 * 2^-12) below 2048
 *   still read 2047. The -1u cells for k >= 28 are entirely texel 2048 (purple), although the exact s is below 2048
 *   everywhere except at the bottom right; the -16u cells for k >= 28 and the +1u cells for k >= 32 match
 *   floor(exact s) at every pixel.
 *   rgb: 08CF 01FB 01FE 01FE 01FE 01FE 00FF 00FF 00FF. The k = 16 cell is entirely (0, 1, 254), although the exact
 *   colour rounds to (0, 0, 255) everywhere in it. (0, 0, 255) first appears at the tiny-w corner at k = 20, covers
 *   roughly the top two thirds of the cell at k = 24 and all but the bottom row at k = 28, and fills the cell for
 *   k >= 32.
 *   ramp: 90CF 81FB 80FE 80FE 80FE 80FE 80FF 80FF 80FF. The tiny-w corner's 128.5 / 255 reads 128 in red and green;
 *   blue follows the rgb row.
 *
 * @tc tiny_w_weights
 *   Shows how the three vertex values are combined next to a tiny-w corner: whether an attribute that is the same at
 *   all three corners stays constant, and whether the stray weight seen in tiny_w_readout belongs to a vertex slot or
 *   to a screen position. Same cells and state as tiny_w_readout (passthrough vertex program, texture perspective
 *   enabled, blending disabled; corners (x0, y0 + 30) and (x0 + 56, y0 + 30) at w = 1 and (x0 + 28, y0) at w = 2^-k),
 *   for k = 12, 16, 20, 24, 28, 32, 36 and 40 in the columns, at the x0 that tiny_w_readout uses for the same k
 *   (x0 = 76 + 62 * (k - 8) / 4, y0 = 42 + 37 * row). The rows are:
 *   s=: the tiny_w_readout 4096 x 1 texture, with s = 2048 at all three corners. Every pixel shows its texel index;
 *   exact interpolation gives texel 2048 everywhere.
 *   s-: as s= with s = 2048 - 2^-13 (one ulp below 2048) at all three corners. Exact interpolation gives texel 2047
 *   everywhere.
 *   con: no texture, diffuse (1, 128 / 255, 1 / 255) at all three corners. Exact interpolation gives (255, 128, 1)
 *   everywhere.
 *   v2: no texture, diffuse red at the left corner, green at the right corner and blue at the tiny-w corner, emitted
 *   left, right, tiny (the rgb row of tiny_w_readout).
 *   v0: the v2 triangle emitted tiny, left, right, so the tiny-w corner is the first vertex.
 *   v1: the v2 triangle emitted right, tiny, left, so the tiny-w corner is the second vertex.
 *   The three vertex orders have the same winding, and each corner keeps its position and colour.
 *   Below the cells, one line per row prints, for every column, the value at pixel (x0 + 8, y0 + 29), the pixel that
 *   tiny_w_readout reads: the texel index in the s rows (? if the pixel is not a texel colour) and red, green and blue
 *   in hex in the other rows.
 */
WParamTests::WParamTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "W param", config) {
  for (auto texture_perspective_enable : {false, true}) {
    auto fullname = [texture_perspective_enable](const std::string &test_name) {
      return AugmentTestName(test_name, texture_perspective_enable);
    };

    tests_[fullname(kTestWGaps)] = [this, texture_perspective_enable]() { TestWGaps(texture_perspective_enable); };
    tests_[fullname(kTestWPositiveTriangleStrip)] = [this, texture_perspective_enable]() {
      TestPositiveWTriangleStrip(texture_perspective_enable);
    };
    tests_[fullname(kTestWNegativeTriangleStrip)] = [this, texture_perspective_enable]() {
      TestNegativeWTriangleStrip(texture_perspective_enable);
    };

    for (auto quad : {false, true}) {
      tests_[MakeFFZeroWTestName(quad, texture_perspective_enable)] = [this, quad, texture_perspective_enable]() {
        TestFixedFunctionZeroW(quad, texture_perspective_enable);
      };
    }
  }

  for (auto quad : {false, true}) {
    for (auto w_multiplier : {0.0f,
                              0.25f,
                              0.5f,
                              1.0f,
                              2.0f,
                              4.0f,
                              INFINITY,
                              -INFINITY,
                              -4.0f,
                              -2.0f,
                              -1.0f,
                              -0.5f,
                              -0.25f,
                              -0.0f,
                              -kMinW * (1048576.0f * kMinW),
                              -kMinW * (32768.0f * kMinW),
                              -kMinW * (512.0f * kMinW),
                              -kMinW * (256.0f * kMinW),
                              -kMinW * (128.0f * kMinW),
                              -kMinW * (64.0f * kMinW)}) {
      tests_[MakeFFZeroInfWTestName(quad, w_multiplier)] = [this, quad, w_multiplier]() {
        this->TestFixedFunctionZeroInfW(quad, w_multiplier);
      };
      tests_[MakeProgZeroInfWTestName(quad, w_multiplier)] = [this, quad, w_multiplier]() {
        this->TestProgZeroInfW(quad, w_multiplier);
      };
      if (!quad) {
        tests_[MakeRccZeroInfWTestName(w_multiplier)] = [this, w_multiplier]() { this->TestRccZeroInfW(w_multiplier); };
      }
    }
  }

  static constexpr CornerW kW1{1.0f, "1"};
  static constexpr CornerW kW2PowNeg20{0x1p-20f, "2^-20"};
  static constexpr CornerW kW2PowNeg40{0x1p-40f, "2^-40"};
  static constexpr CornerW kW2PowNeg64{0x1p-64f, "2^-64"};
  static constexpr CornerW kWNeg2PowNeg20{-0x1p-20f, "-2^-20"};
  static constexpr CornerW kWNeg1{-1.0f, "-1"};

  auto add_corner_w_test = [this](CornerWMode mode, const CornerW &corner) {
    tests_[MakeCornerWTestName(mode, corner)] = [this, mode, corner]() { this->TestCornerW(mode, corner); };
  };
  for (const auto &corner : {kW1, kW2PowNeg20, kW2PowNeg40, kW2PowNeg64, kWNeg2PowNeg20, kWNeg1}) {
    add_corner_w_test(CornerWMode::FF_FIXED, corner);
  }
  for (const auto &corner : {kW2PowNeg20, kW2PowNeg40}) {
    add_corner_w_test(CornerWMode::FF_SCALED, corner);
  }
  for (const auto &corner : {kW1, kW2PowNeg20, kW2PowNeg40}) {
    add_corner_w_test(CornerWMode::PROG, corner);
  }

  for (auto prim : {NegJoinPrimitive::TSTRIP, NegJoinPrimitive::TLIST, NegJoinPrimitive::TFAN}) {
    tests_[MakeNegJoinTestName(prim, NegJoinMode::MIXED_SIGN)] = [this, prim]() {
      this->TestNegativeWJoin(prim, NegJoinMode::MIXED_SIGN);
    };
  }
  tests_[MakeNegJoinTestName(NegJoinPrimitive::TSTRIP, NegJoinMode::ALL_NEGATIVE)] = [this]() {
    this->TestNegativeWJoin(NegJoinPrimitive::TSTRIP, NegJoinMode::ALL_NEGATIVE);
  };

  tests_[kTestWZeroLenLineList] = [this]() { this->TestZeroLenLineList(); };
  tests_[kTestWZeroLenPolyLine] = [this]() { this->TestZeroLenPolyLine(); };
  tests_[kTestWZeroLenLineStrip] = [this]() { this->TestZeroLenLineStrip(); };
  tests_[kTestWFarVertexFirstFF] = [this]() { this->TestCornerW(CornerWMode::FF_FIXED, kW2PowNeg40, true); };
  tests_[kTestWFarVertexFirstProg] = [this]() { this->TestFarVertexFirstProg(); };
  tests_[kTestTinyWReadout] = [this]() { this->TestTinyWReadout(); };
  tests_[kTestTinyWWeights] = [this]() { this->TestTinyWWeights(); };
}

void WParamTests::Initialize() {
  TestSuite::Initialize();
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
}

void WParamTests::Deinitialize() {
  triangle_strip_.reset();
  triangles_.reset();
  TestSuite::Deinitialize();
}

void WParamTests::CreateGeometryWGaps() {
  auto fb_width = static_cast<float>(host_.GetFramebufferWidth());
  auto fb_height = static_cast<float>(host_.GetFramebufferHeight());

  const float left = floorf(fb_width / 5.0f);
  const float top = floorf(fb_height / 6.0f);
  const float bottom = top + (fb_height - top * 2.0f);
  const float right = left + (fb_width - left * 2.0f);
  float width = right - left;
  float mid_height = top + (bottom - top) * 0.5f - 4;

  triangle_strip_ = host_.AllocateVertexBuffer(40);

  triangle_strip_->SetPositionIncludesW();
  auto vertex = triangle_strip_->Lock();

  auto add_vertex = [&vertex](float x, float y, float w, float r, float g, float b) {
    vertex->SetPosition(x, y, 0.0, w);
    vertex->SetDiffuse(r, g, b);
    ++vertex;
  };

  float x = left;
  const float inc = width / 14.0f;

  auto add_visible_quad = [add_vertex, &x, mid_height, top, inc](float r, float g, float b) {
    add_vertex(x, mid_height, INFINITY, 0.75, 0.75, 0.75);
    add_vertex(x, top, INFINITY, 1.0, 1.0, 1.0);
    x += inc;
    add_vertex(x, mid_height, INFINITY, 0.5, 0.5, 0.5);
    add_vertex(x, top, INFINITY, r, g, b);
  };

  add_visible_quad(0.0f, 1.0f, 1.0f);

  // Invisible quad with 0 w.
  add_vertex(x, top, 0.0, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 0.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.75f, 0.75f, 0.1f);

  // Invisible quad with 1 > w > 0.
  add_vertex(x, top, 0.9, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 0.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.0f, 1.0f, 0.0f);

  // Invisible quad with w > 1.
  add_vertex(x, top, 10.9, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 0.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.0f, 0.0f, 1.0f);

  // Invisible quad with 0 > w > -1.
  add_vertex(x, top, -0.9, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 0.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.0f, 0.5, 1.0f);

  // Invisible quad with -1 > w.
  add_vertex(x, top, -10.9, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, 10.0, 0.5, 0.0, 0.0);

  add_visible_quad(0.5f, 0.5f, 0.5f);

  // Invisible quad with INFINITE w.
  add_vertex(x, top, INFINITY, 1.0, 0.0, 0.0);
  x += inc;
  add_vertex(x, mid_height, INFINITY, 0.5, 0.0, 0.0);

  add_visible_quad(0.3f, 1.0f, 0.3f);

  triangle_strip_->Unlock();

  triangles_ = triangle_strip_->ConvertFromTriangleStripToTriangles();
  triangles_->Translate(-6.0f, 6.0f + (bottom - top) * 0.5f, 0.0f, 0.0f);
}

void WParamTests::TestWGaps(bool texture_perspective_enable) {
  CreateGeometryWGaps();
  host_.PrepareDraw();

  if (!texture_perspective_enable) {
    host_.SetupControl0(true, false, false);
  }

  host_.SetVertexBuffer(triangle_strip_);
  host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  // Note: This shouldn't strictly be necessary, but at the moment xemu disallows different fill modes for front and
  // back.
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  Pushbuffer::Push(NV097_SET_DIFFUSE_COLOR4I, 0xFFFFFFFF);
  Pushbuffer::End();

  host_.DrawArrays(TestHost::POSITION, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::End();

  host_.SetVertexBuffer(triangles_);
  host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  // Note: This shouldn't strictly be necessary, but at the moment xemu disallows different fill modes for front and
  // back.
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  Pushbuffer::Push(NV097_SET_DIFFUSE_COLOR4I, 0xFFFFFFFF);
  Pushbuffer::End();

  host_.DrawArrays(TestHost::POSITION);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::End();

  pb_printat(5, 0, (char *)"Strip");
  pb_printat(12, 0, (char *)"Tris");
  pb_printat(1, 14, (char *)"0,0");
  pb_printat(15, 18, (char *)"0.9,0");
  pb_printat(1, 23, (char *)"10.9,0");
  pb_printat(15, 28, (char *)"-0.9,0");
  pb_printat(1, 33, (char *)"-10.9,10");
  pb_printat(15, 39, (char *)"inf,inf");
  pb_draw_text_screen();

  host_.SetupControl0();
  FinishDraw(AugmentTestName(kTestWGaps, texture_perspective_enable));
}

void WParamTests::CreateGeometryPositiveWTriangleStrip() {
  auto fb_width = static_cast<float>(host_.GetFramebufferWidth());
  auto fb_height = static_cast<float>(host_.GetFramebufferHeight());

  const float left = floorf(fb_width / 5.0f);
  const float top = floorf(fb_height / 6.0f);
  const float bottom = top + (fb_height - top * 2.0f);
  const float right = left + (fb_width - left * 2.0f);
  float width = right - left;
  float mid_width = left + width * 0.5f;

  triangle_strip_ = host_.AllocateVertexBuffer(6);

  triangle_strip_->SetPositionIncludesW();
  auto vertex = triangle_strip_->Lock();

  auto add_vertex = [&vertex](float x, float y, float w, float r, float g, float b) {
    vertex->SetPosition(x, y, 0.0, w);
    vertex->SetDiffuse(r, g, b);
    ++vertex;
  };

  add_vertex(left, bottom, 0.0f, 0.75f, 0.75f, 0.75f);
  add_vertex(left, top, INFINITY, 0.0f, 1.0f, 0.0f);
  add_vertex(mid_width, bottom, 0.1f, 1.0f, 0.0f, 0.0f);
  add_vertex(mid_width, top, 0.5, 0.0f, 0.0f, 1.0f);
  add_vertex(right, bottom, 1.5, 0.0f, 0.5f, 0.75f);
  add_vertex(right, top, 10.5, 0.7f, 0.9f, 0.2f);
}

void WParamTests::TestPositiveWTriangleStrip(bool texture_perspective_enable) {
  CreateGeometryPositiveWTriangleStrip();
  host_.SetVertexBuffer(triangle_strip_);
  host_.PrepareDraw();
  if (!texture_perspective_enable) {
    host_.SetupControl0(true, false, false);
  }

  host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  host_.SetupControl0();
  FinishDraw(AugmentTestName(kTestWPositiveTriangleStrip, texture_perspective_enable));
}

void WParamTests::CreateGeometryNegativeWTriangleStrip() {
  auto fb_width = static_cast<float>(host_.GetFramebufferWidth());
  auto fb_height = static_cast<float>(host_.GetFramebufferHeight());

  const float left = floorf(fb_width / 5.0f);
  const float top = floorf(fb_height / 6.0f);
  const float bottom = top + (fb_height - top * 2.0f);
  const float right = left + (fb_width - left * 2.0f);
  float width = right - left;
  float mid_width = left + width * 0.5f;

  triangle_strip_ = host_.AllocateVertexBuffer(6);

  triangle_strip_->SetPositionIncludesW();
  auto vertex = triangle_strip_->Lock();

  auto add_vertex = [&vertex](float x, float y, float w, float r, float g, float b) {
    vertex->SetPosition(x, y, 0.0, w);
    vertex->SetDiffuse(r, g, b);
    ++vertex;
  };

  const float w = 1.0f;
  add_vertex(left, bottom, w, 0.75, 0.75, 0.75);
  add_vertex(left, top, w, 1.0, 1.0, 1.0);
  add_vertex(mid_width, bottom, w, 0.5, 0.5, 0.5);
  add_vertex(mid_width, top, w, 0.0f, 1.0f, 0.0f);

  add_vertex(mid_width, top, -0.1, 1.0, 0.0, 0.0);
  add_vertex(right, bottom, w, 0.0, 0.5, 0.5);

  triangle_strip_->Unlock();
}

void WParamTests::TestNegativeWTriangleStrip(bool texture_perspective_enable) {
  CreateGeometryNegativeWTriangleStrip();
  host_.SetVertexBuffer(triangle_strip_);
  host_.PrepareDraw();

  if (!texture_perspective_enable) {
    host_.SetupControl0(true, false, false);
  }

  host_.DrawArrays(TestHost::POSITION | TestHost::DIFFUSE, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  // Note: This shouldn't strictly be necessary, but at the moment xemu disallows different fill modes for front and
  // back.
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  Pushbuffer::Push(NV097_SET_DIFFUSE_COLOR4I, 0xFFFFFFFF);
  Pushbuffer::End();

  host_.DrawArrays(TestHost::POSITION, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::End();

  host_.SetupControl0();
  FinishDraw(AugmentTestName(kTestWNegativeTriangleStrip, texture_perspective_enable));
}

void WParamTests::TestFixedFunctionZeroW(bool draw_quad, bool texture_perspective_enable) {
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  host_.PrepareDraw(0xFE251135);

  // Generate a distinct texture.
  constexpr uint32_t kTextureSize = 256;
  {
    memset(host_.GetTextureMemory(), 0, host_.GetTextureMemorySize());
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
  }

  if (!texture_perspective_enable) {
    host_.SetupControl0(true, false, false);
  }

  {
    const float left = -1.75f;
    const float top = 1.75f;
    const float right = 1.75f;
    const float bottom = -1.75f;
    const auto depth = 0.0f;

    if (draw_quad) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetTexCoord0(0.0f, 0.0f);
      host_.SetVertex(left, top, depth, 0.0f);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      host_.SetVertex(right, bottom, depth, 1.0f);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);
      host_.End();
    } else {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetTexCoord0(0.0f, 0.0f);
      host_.SetVertex(left, top, depth, 0.0f);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      host_.SetVertex(right, bottom, depth, 1.0f);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.End();
    }
  }

  host_.SetupControl0();
  FinishDraw(MakeFFZeroWTestName(draw_quad, texture_perspective_enable));

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void WParamTests::TestFixedFunctionZeroInfW(bool draw_quad, float w_multiplier) {
  host_.SetVertexShaderProgram(nullptr);
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetViewportOffset(320, 240, 0, 0);
  host_.SetViewportScale(0, 0, 0, 0);

  {
    matrix4_t matrix;
    MatrixSetIdentity(matrix);
    host_.SetFixedFunctionModelViewMatrix(matrix);
    host_.SetFixedFunctionProjectionMatrix(matrix);
  }
  host_.PrepareDraw(0xFE251135);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100001);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();
  }

  // Generate a distinct texture.
  constexpr uint32_t kTextureSize = 256;
  {
    memset(host_.GetTextureMemory(), 0, host_.GetTextureMemorySize());
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4, 0xFF00FFFF,
                             0xFFFF0000);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

    host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);
  }

  const float top_left_w = kMinW / w_multiplier;
  const float bottom_right_w = kMaxW * w_multiplier;

  {
    const float left = -80.0f;
    const float top = -80.0f;
    const float right = 80.0f;
    const float bottom = 80.0f;
    const auto depth = 0.0f;

    if (draw_quad) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetTexCoord0(0.0f, 0.0f);
      host_.SetVertex(left * kMinW, top * kMinW, depth, top_left_w);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      host_.SetVertex(right * kMaxW, bottom * kMaxW, depth, bottom_right_w);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);
      host_.End();

      pb_print("Quad ");
    } else {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetTexCoord0(0.0f, 0.0f);
      host_.SetVertex(left * kMinW, top * kMinW, depth, top_left_w);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      host_.SetVertex(right * kMaxW, bottom * kMaxW, depth, bottom_right_w);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.End();
      pb_print("Bitri ");
    }
  }

  pb_print("FixedF");
  pb_printat(1, 0, "W=");
  pb_print("%e / ", kMinW);
  print_negzero_sign(w_multiplier);
  pb_print("%f = ", w_multiplier);
  print_negzero_sign(top_left_w);
  pb_print("%e", top_left_w);
  print_precision_warning();
  pb_printat(15, 11, "W=");
  pb_print("%e * ", kMaxW);
  print_negzero_sign(w_multiplier);
  pb_print("%f = ", w_multiplier);
  print_negzero_sign(bottom_right_w);
  pb_print("%e", bottom_right_w);
  pb_draw_text_screen();

  FinishDraw(MakeFFZeroInfWTestName(draw_quad, w_multiplier));

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void WParamTests::TestProgZeroInfW(bool draw_quad, float w_multiplier) {
  {
    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
  }
  host_.PrepareDraw(0xFE251135);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100001);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();
  }

  // Generate a distinct texture.
  constexpr uint32_t kTextureSize = 256;
  {
    memset(host_.GetTextureMemory(), 0, host_.GetTextureMemorySize());
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4, 0xFF00C0C0,
                             0xFFC00000);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);

    host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);
  }

  const float top_left_w = kMinW / w_multiplier;
  const float bottom_right_w = kMaxW * w_multiplier;

  {
    const float left = 160.0f;
    const float top = 70.0f;
    const float right = 480.0f;
    const float bottom = 390.0f;
    const auto depth = 0.0f;

    if (draw_quad) {
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetTexCoord0(0.0f, 0.0f);
      if (IsNegative(top_left_w)) {
        host_.SetVertex(right, bottom, depth, top_left_w);
      } else {
        host_.SetVertex(left, top, depth, top_left_w);
      }

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, 1.0f);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      if (IsNegative(bottom_right_w)) {
        host_.SetVertex(left, top, depth, bottom_right_w);
      } else {
        host_.SetVertex(right, bottom, depth, bottom_right_w);
      }

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, 1.0f);
      host_.End();

      pb_print("Quad ");
    } else {
      host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
      host_.SetTexCoord0(0.0f, 0.0f);
      if (IsNegative(top_left_w)) {
        host_.SetVertex(right, bottom, depth, top_left_w);
      } else {
        host_.SetVertex(left, top, depth, top_left_w);
      }

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, kMinW);

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, kMinW);

      host_.SetTexCoord0(kTextureSize, kTextureSize);
      if (IsNegative(bottom_right_w)) {
        host_.SetVertex(left, top, depth, bottom_right_w);
      } else {
        host_.SetVertex(right, bottom, depth, bottom_right_w);
      }

      host_.SetTexCoord0(0.0f, kTextureSize);
      host_.SetVertex(left, bottom, depth, kMaxW);

      host_.SetTexCoord0(kTextureSize, 0.0f);
      host_.SetVertex(right, top, depth, kMaxW);

      host_.End();
      pb_print("Bitri ");
    }
  }

  pb_print("Prog");
  pb_printat(1, 0, "W=");
  pb_print("%e / ", kMinW);
  print_negzero_sign(w_multiplier);
  pb_print("%e = ", w_multiplier);
  print_negzero_sign(top_left_w);
  pb_print("%e", top_left_w);
  print_precision_warning();
  pb_printat(15, 11, "W=");
  pb_print("%e * ", kMaxW);
  print_negzero_sign(w_multiplier);
  pb_print("%e = ", w_multiplier);
  print_negzero_sign(bottom_right_w);
  pb_print("%e", bottom_right_w);
  pb_draw_text_screen();

  FinishDraw(MakeProgZeroInfWTestName(draw_quad, w_multiplier));

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

void WParamTests::TestRccZeroInfW(float w_multiplier) {
  {
    auto shader = std::make_shared<VertexShaderProgram>();
    shader->SetShader(kRccTestVsh, sizeof(kRccTestVsh));
    host_.SetVertexShaderProgram(shader);
  }
  host_.PrepareDraw(0xFE251135);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_CONTROL0, 0x100001);
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();

    host_.SetTextureStageEnabled(0, false);
    host_.SetShaderStageProgram(TestHost::STAGE_NONE);
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
    host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE,
                   NV097_SET_BLEND_FUNC_DFACTOR_V_ONE);
  }

  const float top_left_z = kMinW / w_multiplier;
  const float bottom_right_z = kMaxW * w_multiplier;

  {
    const float left = 160.0f;
    const float top = 70.0f;
    const float right = 480.0f;
    const float bottom = 390.0f;

    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);

    host_.SetDiffuse(1.0f, 0.0f, 0.0f);
    if (IsNegative(top_left_z)) {
      host_.SetVertex(-left * kMinW, -top * kMinW, top_left_z, 1.0f);
    } else {
      host_.SetVertex(left * kMinW, top * kMinW, top_left_z, 1.0f);
    }

    host_.SetDiffuse(1.0f, 1.0f, 0.0f);
    host_.SetVertex(right * kMinW, top * kMinW, kMinW, 1.0f);

    host_.SetDiffuse(0.0f, 1.0f, 1.0f);
    host_.SetVertex(left * kMinW, bottom * kMinW, kMinW, 1.0f);

    host_.SetDiffuse(0.0f, 1.0f, 0.0f);
    if (IsNegative(bottom_right_z)) {
      host_.SetVertex(-right * kMaxW, -bottom * kMaxW, bottom_right_z, 1.0f);
    } else {
      host_.SetVertex(right * kMaxW, bottom * kMaxW, bottom_right_z, 1.0f);
    }

    host_.SetDiffuse(0.0f, 1.0f, 1.0f);
    host_.SetVertex(left * kMaxW, bottom * kMaxW, kMaxW, 1.0f);

    host_.SetDiffuse(1.0f, 1.0f, 0.0f);
    host_.SetVertex(right * kMaxW, top * kMaxW, kMaxW, 1.0f);

    host_.End();
  }

  pb_print("RCC calculates 1/Z and multiplies");
  pb_printat(1, 0, "Z=");
  pb_print("%e / ", kMinW);
  print_negzero_sign(w_multiplier);
  pb_print("%e = ", w_multiplier);
  print_negzero_sign(top_left_z);
  pb_print("%e", top_left_z);
  print_precision_warning();
  pb_printat(15, 11, "Z=");
  pb_print("%e * ", kMaxW);
  print_negzero_sign(w_multiplier);
  pb_print("%e = ", w_multiplier);
  print_negzero_sign(bottom_right_z);
  pb_print("%e", bottom_right_z);
  pb_draw_text_screen();

  FinishDraw(MakeRccZeroInfWTestName(w_multiplier));

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

std::string WParamTests::MakeCornerWTestName(CornerWMode mode, const CornerW &corner) {
  const char *mode_name = "?";
  switch (mode) {
    case CornerWMode::FF_SCALED:
      mode_name = "ff_scaled";
      break;
    case CornerWMode::FF_FIXED:
      mode_name = "ff_fixed";
      break;
    case CornerWMode::PROG:
      mode_name = "prog";
      break;
  }
  return std::string(kTestCornerW) + mode_name + "_w" + corner.label;
}

void WParamTests::TestCornerW(CornerWMode mode, const CornerW &corner, bool far_vertex_first) {
  const bool fixed_function = mode != CornerWMode::PROG;
  const float w = corner.w;

  if (fixed_function) {
    host_.SetVertexShaderProgram(nullptr);
    host_.SetViewportOffset(320, 240, 0, 0);
    host_.SetViewportScale(0, 0, 0, 0);

    matrix4_t matrix;
    MatrixSetIdentity(matrix);
    host_.SetFixedFunctionModelViewMatrix(matrix);
    host_.SetFixedFunctionProjectionMatrix(matrix);
  } else {
    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
  }
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetBlend(false);
  host_.PrepareDraw(0xFE251135);

  // A 4x4 checkerboard over the whole triangle.
  static constexpr uint32_t kTextureSize = 32;
  {
    memset(host_.GetTextureMemory(), 0, kTextureSize * kTextureSize * 4);
    GenerateRGBACheckerboard(host_.GetTextureMemory(), 0, 0, kTextureSize, kTextureSize, kTextureSize * 4, 0xFFFFFFFF,
                             0xFF808080, kTextureSize / 4);

    host_.SetTextureStageEnabled(0, true);
    host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
    host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
    texture_stage.SetImageDimensions(kTextureSize, kTextureSize);
    host_.SetupTextureStages();

    host_.SetFinalCombiner0(TestHost::SRC_TEX0, false, false, TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  }

  host_.SetupControl0(true, false, true);
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();
  }

  {
    const auto depth = 0.0f;
    auto emit_red = [this, fixed_function, depth]() {
      host_.SetDiffuse(1.0f, 0.0f, 0.0f);
      host_.SetTexCoord0(0.0f, 0.0f);
      if (fixed_function) {
        host_.SetVertex(-200.0f, -140.0f, depth, 1.0f);
      } else {
        host_.SetVertex(120.0f, 100.0f, depth, 1.0f);
      }
    };
    auto emit_green = [this, fixed_function, depth]() {
      host_.SetDiffuse(0.0f, 1.0f, 0.0f);
      host_.SetTexCoord0(kTextureSize, 0.0f);
      if (fixed_function) {
        host_.SetVertex(200.0f, -140.0f, depth, 1.0f);
      } else {
        host_.SetVertex(520.0f, 100.0f, depth, 1.0f);
      }
    };
    auto emit_blue = [this, mode, w, depth]() {
      host_.SetDiffuse(0.0f, 0.0f, 1.0f);
      host_.SetTexCoord0(kTextureSize * 0.5f, kTextureSize);
      switch (mode) {
        case CornerWMode::FF_SCALED:
          host_.SetVertex(100.0f * w, 100.0f * w, depth, w);
          break;
        case CornerWMode::FF_FIXED:
          host_.SetVertex(100.0f, 100.0f, depth, w);
          break;
        case CornerWMode::PROG:
          host_.SetVertex(420.0f, 340.0f, depth, w);
          break;
      }
    };

    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    if (far_vertex_first) {
      emit_blue();
      emit_red();
      emit_green();
    } else {
      emit_red();
      emit_green();
      emit_blue();
    }
    host_.End();
  }

  // The bottom left corner of the screen stays clear of the triangle in every mode.
  const auto name = far_vertex_first ? std::string(kTestWFarVertexFirstFF) : MakeCornerWTestName(mode, corner);
  pb_printat(13, 0, "%s", name.c_str());
  switch (mode) {
    case CornerWMode::FF_SCALED:
      pb_printat(14, 0, "FF clip xy = (100, 100) * w");
      break;
    case CornerWMode::FF_FIXED:
      pb_printat(14, 0, "FF clip xy = (100, 100)");
      break;
    case CornerWMode::PROG:
      pb_printat(14, 0, "Prog screen xy = (420, 340)");
      break;
  }
  pb_printat(15, 0, "far corner w = ");
  pb_print("%e", w);
  pb_draw_text_screen();

  FinishDraw(name);

  // Restore the suite's default state so later tests are unaffected.
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetBlend();
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                     NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                     NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
    Pushbuffer::End();
  }

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

std::string WParamTests::MakeNegJoinTestName(NegJoinPrimitive prim, NegJoinMode mode) {
  const char *prim_name = "?";
  switch (prim) {
    case NegJoinPrimitive::TSTRIP:
      prim_name = "tstrip";
      break;
    case NegJoinPrimitive::TLIST:
      prim_name = "tlist";
      break;
    case NegJoinPrimitive::TFAN:
      prim_name = "tfan";
      break;
  }
  return std::string(mode == NegJoinMode::ALL_NEGATIVE ? kTestWAllNegJoin : kTestWMixedJoin) + prim_name;
}

void WParamTests::TestNegativeWJoin(NegJoinPrimitive prim, NegJoinMode mode) {
  const bool all_negative = mode == NegJoinMode::ALL_NEGATIVE;
  {
    auto shader = std::make_shared<PassthroughVertexShader>();
    host_.SetVertexShaderProgram(shader);
  }
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetBlend(false);
  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.PrepareDraw(0xFE251135);

  host_.SetupControl0(true, false, true);
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();
  }

  struct JoinVertex {
    float x;
    float y;
    float w;
    float r;
    float g;
    float b;
  };
  struct JoinSpec {
    float w0;
    float w1;
    float eps;
  };
  struct ColorRGB {
    float r;
    float g;
    float b;
  };

  static constexpr int kNumShapes = 5;
  static constexpr float kLeftMargin = 60.0f;
  static constexpr float kShapeWidth = 72.0f;
  static constexpr float kGapWidth = 40.0f;
  static constexpr float kTop = 120.0f;
  static constexpr float kBottom = 300.0f;
  static constexpr float kSubpixelEps = 0.015625f;

  static constexpr ColorRGB kShapeColors[kNumShapes] = {
      {0.0f, 0.9f, 0.9f}, {0.9f, 0.9f, 0.1f}, {0.1f, 0.9f, 0.2f}, {0.2f, 0.4f, 1.0f}, {0.9f, 0.2f, 0.9f},
  };
  static constexpr ColorRGB kJoinColor = {1.0f, 0.0f, 0.0f};

  const float shape_w[kNumShapes] = {
      all_negative ? -1.0f : INFINITY,    all_negative ? -1.0f : INFINITY,    all_negative ? -1.0f : INFINITY,
      all_negative ? kNegW2Pow127 : 1.0f, all_negative ? kNegW2Pow127 : 1.0f,
  };
  static constexpr JoinSpec kAllNegativeJoins[kNumShapes - 1] = {
      {kNegW2Pow127, kNegW2Pow127, 0.0f},
      {-8.24472f, -0.579905f, 0.0f},
      {kNegW2Pow127, kNegW2Pow127, kSubpixelEps},
      {-1.0f, kNegW2Pow127, 0.0f},
  };
  // Leftover w values found in the degenerate joins of a Counter-Terrorist Special Forces loading spinner strip.
  static constexpr JoinSpec kMixedSignJoins[kNumShapes - 1] = {
      {-8.24472f, 0.980577f, 0.0f},
      {16.2343f, -0.579905f, 0.0f},
      {-7.37773f, 0x100B80p-149f, kSubpixelEps},
      {0.601793f, -7.44445f, 0.0f},
  };
  const JoinSpec *joins = all_negative ? kAllNegativeJoins : kMixedSignJoins;

  std::vector<JoinVertex> verts;
  auto push_vertex = [&verts](float x, float y, float w, const ColorRGB &c, float eps = 0.0f) {
    verts.push_back({x + eps, y + eps, w, c.r, c.g, c.b});
  };
  auto shape_left = [](int i) { return kLeftMargin + static_cast<float>(i) * (kShapeWidth + kGapWidth); };

  if (prim == NegJoinPrimitive::TSTRIP || prim == NegJoinPrimitive::TLIST) {
    for (int i = 0; i < kNumShapes; ++i) {
      const float lx = shape_left(i);
      const float rx = lx + kShapeWidth;
      push_vertex(lx, kBottom, shape_w[i], kShapeColors[i]);
      push_vertex(lx, kTop, shape_w[i], kShapeColors[i]);
      push_vertex(rx, kBottom, shape_w[i], kShapeColors[i]);
      push_vertex(rx, kTop, shape_w[i], kShapeColors[i]);
      if (i + 1 < kNumShapes) {
        const float next_lx = shape_left(i + 1);
        const auto &j = joins[i];
        push_vertex(rx, kTop, j.w0, kJoinColor, j.eps);
        push_vertex(next_lx, kBottom, j.w1, kJoinColor, j.eps);
      }
    }
  } else {
    const float hub_x = 320.0f;
    const float hub_y = kBottom;
    const float hub_w = all_negative ? -1.0f : INFINITY;
    push_vertex(hub_x, hub_y, hub_w, {0.8f, 0.8f, 0.8f});
    for (int i = 0; i < kNumShapes; ++i) {
      const float lx = shape_left(i);
      const float rx = lx + kShapeWidth;
      push_vertex(lx, kTop, shape_w[i], kShapeColors[i]);
      push_vertex(rx, kTop, shape_w[i], kShapeColors[i]);
      if (i + 1 < kNumShapes) {
        const auto &j = joins[i];
        push_vertex(rx, kTop, j.w0, kJoinColor, j.eps);
        push_vertex(hub_x, hub_y, j.w1, kJoinColor, j.eps);
      }
    }
  }

  auto emit_vertex = [this](const JoinVertex &v) {
    host_.SetDiffuse(v.r, v.g, v.b);
    host_.SetVertex(v.x, v.y, 0.0f, v.w);
  };

  if (all_negative) {
    // Positive-w control panel behind the shapes so that a blank result cannot pass by drawing nothing at all.
    static constexpr float kPanelMargin = 10.0f;
    const float left = kLeftMargin - kPanelMargin;
    const float right = shape_left(kNumShapes - 1) + kShapeWidth + kPanelMargin;
    const float top = kTop - kPanelMargin;
    const float bottom = kBottom + kPanelMargin;
    host_.Begin(TestHost::PRIMITIVE_TRIANGLE_STRIP);
    emit_vertex({left, bottom, 1.0f, 0.3f, 0.3f, 0.3f});
    emit_vertex({left, top, 1.0f, 0.3f, 0.3f, 0.3f});
    emit_vertex({right, bottom, 1.0f, 0.3f, 0.3f, 0.3f});
    emit_vertex({right, top, 1.0f, 0.3f, 0.3f, 0.3f});
    host_.End();
  }

  if (prim == NegJoinPrimitive::TLIST) {
    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    for (size_t i = 0; i + 2 < verts.size(); ++i) {
      if ((i & 1) == 0) {
        emit_vertex(verts[i]);
        emit_vertex(verts[i + 1]);
        emit_vertex(verts[i + 2]);
      } else {
        emit_vertex(verts[i + 1]);
        emit_vertex(verts[i]);
        emit_vertex(verts[i + 2]);
      }
    }
    host_.End();
  } else {
    TestHost::DrawPrimitive draw_prim = TestHost::PRIMITIVE_TRIANGLE_STRIP;
    if (prim == NegJoinPrimitive::TFAN) {
      draw_prim = TestHost::PRIMITIVE_TRIANGLE_FAN;
    }
    host_.Begin(draw_prim);
    for (const auto &v : verts) {
      emit_vertex(v);
    }
    host_.End();
  }

  const auto name = MakeNegJoinTestName(prim, mode);
  pb_printat(0, 0, "%s", name.c_str());
  if (all_negative) {
    pb_printat(14, 0, "Shapes w: -1, -1, -1, -2^127, -2^127");
    pb_printat(15, 0, "Joins w: -2^127 | -8.2,-.58 | -2^127(+1/64px) | -1,-2^127");
  } else {
    pb_printat(14, 0, "Shapes w: +inf, +inf, +inf, 1, 1");
    pb_printat(15, 0, "Joins w: -8.2,.98 | 16,-.58 | -7.4,dnrm(+1/64) | .6,-7.4");
  }
  pb_draw_text_screen();

  FinishDraw(name);

  host_.SetBlend();
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                     NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                     NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
    Pushbuffer::End();
  }

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetDefaultViewportAndFixedFunctionMatrices();

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

static void SetupZeroLenLineState(TestHost &host) {
  host.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host.SetWindowClip(host.GetFramebufferWidth(), host.GetFramebufferHeight());
  host.SetBlend(false);
  host.SetTextureStageEnabled(0, false);
  host.SetShaderStageProgram(TestHost::STAGE_NONE);
  host.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host.PrepareDraw(0xFE251135);

  host.SetupControl0(true, false, true);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::End();
}

static void RestoreZeroLenLineState(TestHost &host) {
  host.SetBlend();
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                   NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                   NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::End();

  host.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host.SetDefaultViewportAndFixedFunctionMatrices();

  host.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
}

static void DrawProbeBracket(TestHost &host, float px, float py) {
  static constexpr float kOuter = 12.0f;
  static constexpr float kInner = 8.0f;
  static constexpr float kTickOffsets[4][4] = {
      {-kOuter, -kOuter, -kInner, -kInner},
      {kOuter, -kOuter, kInner, -kInner},
      {-kOuter, kOuter, -kInner, kInner},
      {kOuter, kOuter, kInner, kInner},
  };

  host.Begin(TestHost::PRIMITIVE_LINES);
  host.SetDiffuse(0.35f, 0.35f, 0.35f);
  for (const auto &t : kTickOffsets) {
    host.SetVertex(px + t[0], py + t[1], 0.0f, 1.0f);
    host.SetVertex(px + t[2], py + t[3], 0.0f, 1.0f);
  }
  host.End();
}

static void DrawVerticalTickBracket(TestHost &host, float px, float py) {
  host.Begin(TestHost::PRIMITIVE_LINES);
  host.SetDiffuse(0.35f, 0.35f, 0.35f);
  host.SetVertex(px, py - 12.0f, 0.0f, 1.0f);
  host.SetVertex(px, py - 6.0f, 0.0f, 1.0f);
  host.SetVertex(px, py + 6.0f, 0.0f, 1.0f);
  host.SetVertex(px, py + 12.0f, 0.0f, 1.0f);
  host.End();
}

void WParamTests::TestZeroLenLineList() {
  SetupZeroLenLineState(host_);

  struct LineProbe {
    float x0;
    float y0;
    float x1;
    float y1;
    float w0;
    float w1;
    float r;
    float g;
    float b;
  };

  static constexpr float kSubpixelEps = 0.015625f;
  static constexpr LineProbe kProbes[] = {
      {137.0f, 131.0f, 137.0f, 131.0f, -8.24472f, 0.980577f, 1.0f, 0.0f, 0.0f},
      {251.0f, 131.0f, 251.0f, 131.0f, 16.2343f, -0.579905f, 1.0f, 0.0f, 0.0f},
      {389.0f, 131.0f, 389.0f + kSubpixelEps, 131.0f + kSubpixelEps, -7.37773f, 0x100B80p-149f, 1.0f, 0.0f, 0.0f},
      {503.25f, 131.75f, 503.25f, 131.75f, 0.601793f, -7.44445f, 1.0f, 0.0f, 0.0f},
      {137.0f, 263.0f, 137.0f, 263.0f, 1.0f, -1.0f, 1.0f, 1.0f, 0.0f},
      {251.0f, 263.0f, 251.0f, 263.0f, INFINITY, -1.0f, 1.0f, 0.0f, 1.0f},
      {389.0f, 263.0f, 389.0f, 263.0f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f},
      {503.0f, 263.0f, 503.0f, 263.0f, -1.0f, -8.24472f, 0.2f, 0.4f, 1.0f},
  };

  for (const auto &p : kProbes) {
    DrawProbeBracket(host_, p.x0, p.y0);
  }

  host_.Begin(TestHost::PRIMITIVE_LINES);
  for (const auto &p : kProbes) {
    host_.SetDiffuse(p.r, p.g, p.b);
    host_.SetVertex(p.x0, p.y0, 0.0f, p.w0);
    host_.SetVertex(p.x1, p.y1, 0.0f, p.w1);
  }
  host_.End();

  pb_printat(0, 0, "%s", kTestWZeroLenLineList);
  pb_printat(14, 0, "Row A (red): -8.2,.98 | 16,-.58 | -7.4,dnrm+e | .6,-7.4");
  pb_printat(15, 0, "Row B: +1,-1(Y) | +inf,-1(M) | +1,+1(C) | -1,-8.2(B)");
  pb_draw_text_screen();

  FinishDraw(kTestWZeroLenLineList);
  RestoreZeroLenLineState(host_);
}

void WParamTests::TestZeroLenPolyLine() {
  SetupZeroLenLineState(host_);

  struct CollapsedTri {
    float x0;
    float y0;
    float x1;
    float y1;
    float w0;
    float w1;
  };

  static constexpr float kSubpixelEps = 0.015625f;
  static constexpr CollapsedTri kRowATris[] = {
      {137.0f, 131.0f, 137.0f, 131.0f, -8.24472f, 0.980577f},
      {251.0f, 131.0f, 251.0f, 131.0f, 16.2343f, -0.579905f},
      {389.0f, 131.0f, 389.0f + kSubpixelEps, 131.0f + kSubpixelEps, -7.37773f, 0x100B80p-149f},
      {503.25f, 131.75f, 503.25f, 131.75f, 0.601793f, -7.44445f},
  };

  for (const auto &t : kRowATris) {
    DrawProbeBracket(host_, t.x0, t.y0);
  }
  DrawProbeBracket(host_, 217.0f, 220.0f);
  DrawProbeBracket(host_, 469.0f, 220.0f);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_LINE);
  Pushbuffer::End();

  host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
  host_.SetDiffuse(1.0f, 0.0f, 0.0f);
  for (const auto &t : kRowATris) {
    host_.SetVertex(t.x0, t.y0, 0.0f, t.w0);
    host_.SetVertex(t.x1, t.y1, 0.0f, t.w1);
    host_.SetVertex(t.x0, t.y0, 0.0f, 1.0f);
  }

  // Row B left: distinct v0 -> coincident (v1, v2) with opposite-sign w.
  host_.SetDiffuse(0.0f, 1.0f, 0.0f);
  host_.SetVertex(137.0f, 300.0f, 0.0f, 1.0f);
  host_.SetDiffuse(0.0f, 1.0f, 0.0f);
  host_.SetVertex(217.0f, 220.0f, 0.0f, 1.0f);
  host_.SetDiffuse(1.0f, 0.0f, 0.0f);
  host_.SetVertex(217.0f, 220.0f, 0.0f, -0.579905f);

  // Row B right: all-negative control.
  host_.SetDiffuse(0.2f, 0.4f, 1.0f);
  host_.SetVertex(389.0f, 300.0f, 0.0f, -1.0f);
  host_.SetVertex(469.0f, 220.0f, 0.0f, -1.0f);
  host_.SetVertex(469.0f, 220.0f, 0.0f, -8.24472f);
  host_.End();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::End();

  pb_printat(0, 0, "%s", kTestWZeroLenPolyLine);
  pb_printat(14, 14, "Row A: collapsed tris (CTSF w + w2=1)");
  pb_printat(15, 14, "Row B: L(1,1,-.58) G/R | R(-1,-1,-8.2) B");
  pb_draw_text_screen();

  FinishDraw(kTestWZeroLenPolyLine);
  RestoreZeroLenLineState(host_);
}

void WParamTests::TestZeroLenLineStrip() {
  SetupZeroLenLineState(host_);

  DrawVerticalTickBracket(host_, 220.0f, 160.0f);
  DrawVerticalTickBracket(host_, 420.0f, 160.0f);

  struct StripVertex {
    float x;
    float y;
    float w;
    float r;
    float g;
    float b;
  };
  static constexpr StripVertex kStrip[] = {
      {100.0f, 160.0f, 1.0f, 0.0f, 1.0f, 0.0f},       {220.0f, 160.0f, 1.0f, 0.0f, 1.0f, 0.0f},
      {220.0f, 160.0f, -8.24472f, 1.0f, 0.0f, 0.0f},  {420.0f, 160.0f, 0.980577f, 1.0f, 0.0f, 0.0f},
      {420.0f, 160.0f, -0.579905f, 1.0f, 0.0f, 0.0f}, {420.0f, 160.0f, 1.0f, 0.0f, 1.0f, 1.0f},
      {540.0f, 160.0f, 1.0f, 0.0f, 1.0f, 1.0f},
  };

  host_.Begin(TestHost::PRIMITIVE_LINE_STRIP);
  for (const auto &v : kStrip) {
    host_.SetDiffuse(v.r, v.g, v.b);
    host_.SetVertex(v.x, v.y, 0.0f, v.w);
  }
  host_.End();

  pb_printat(0, 0, "%s", kTestWZeroLenLineStrip);
  pb_printat(14, 0, "Y=160: G(100..220 w=1) | R(bridge) | C(420..540 w=1)");
  pb_printat(15, 0, "w: 1, 1, -8.24, 0.98, -0.58, 1, 1 (ticks x=220,420)");
  pb_draw_text_screen();

  FinishDraw(kTestWZeroLenLineStrip);
  RestoreZeroLenLineState(host_);
}

void WParamTests::TestFarVertexFirstProg() {
  SetupZeroLenLineState(host_);

  host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
  // 2 px yellow diagonal band: 96 - 2^27 and 98 - 2^27 both round to -134217632.0f.
  host_.SetDiffuse(1.0f, 1.0f, 0.0f);
  host_.SetVertex(134217728.0f, 134217728.0f, 0.0f, 1.0f);
  host_.SetVertex(96.0f, 96.0f, 0.0f, 1.0f);
  host_.SetVertex(98.0f, 96.0f, 0.0f, 1.0f);

  // 200 px cyan diagonal band: 240 - 2^34 and 440 - 2^34 both round to -2^34.
  host_.SetDiffuse(0.0f, 0.9f, 0.9f);
  host_.SetVertex(0x1p34f, 0x1p34f, 0.0f, 1.0f);
  host_.SetVertex(240.0f, 100.0f, 0.0f, 1.0f);
  host_.SetVertex(440.0f, 100.0f, 0.0f, 1.0f);
  host_.End();

  pb_printat(0, 0, "%s", kTestWFarVertexFirstProg);
  pb_printat(14, 0, "Y: (2^27,2^27),(96,96),(98,96) w=1");
  pb_printat(15, 0, "C: (2^34,2^34),(240,100),(440,100)");
  pb_draw_text_screen();

  FinishDraw(kTestWFarVertexFirstProg);
  RestoreZeroLenLineState(host_);
}

void WParamTests::TestTinyWReadout() {
  static constexpr int kExponents[] = {8, 12, 16, 20, 24, 28, 32, 36, 40};
  static constexpr int kNumColumns = sizeof(kExponents) / sizeof(kExponents[0]);
  //! s at the tiny-w corner for the texture rows.
  struct TextureRow {
    const char *label;
    float s;
  };
  static constexpr TextureRow kTextureRows[] = {
      {"c", 2048.5f},
      {"+1u", 2048.0f + 0x1p-12f},
      {"-1u", 2048.0f - 0x1p-13f},
      {"-16u", 2048.0f - 0x1p-9f},
  };
  static constexpr int kNumTextureRows = sizeof(kTextureRows) / sizeof(kTextureRows[0]);
  static constexpr int kNumRows = kNumTextureRows + 2;
  static constexpr uint32_t kTextureWidth = 4096;
  static constexpr int kCellLeft = 76;
  static constexpr int kCellPitchX = 62;
  static constexpr int kCellTop = 42;
  static constexpr int kCellPitchY = 37;
  static constexpr int kCellWidth = 56;
  static constexpr int kCellHeight = 30;
  static constexpr int kSampleDX = 8;
  static constexpr int kFirstReadoutTextRow = 10;
  static constexpr uint32_t kTexelMarker = 0x80;

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetBlend(false);
  host_.PrepareDraw(0xFF000000);

  {
    auto texels = reinterpret_cast<uint32_t *>(host_.GetTextureMemory());
    for (uint32_t i = 0; i < kTextureWidth; ++i) {
      texels[i] = 0xFF000000 | ((i >> 4) << 16) | ((((i & 0x0F) << 4) | 0x08) << 8) | kTexelMarker;
    }
  }
  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetTextureDimensions(kTextureWidth, 1);
  texture_stage.SetImageDimensions(kTextureWidth, 1);
  host_.SetupTextureStages();
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  host_.SetupControl0(true, false, true);
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();
  }

  auto cell_left = [](int column) { return kCellLeft + kCellPitchX * column; };
  auto cell_top = [](int row) { return kCellTop + kCellPitchY * row; };

  struct Corner {
    float s;
    float r;
    float g;
    float b;
  };
  auto draw_cell = [this, &cell_left, &cell_top](int row, int column, const Corner corners[3]) {
    const auto left = static_cast<float>(cell_left(column));
    const auto top = static_cast<float>(cell_top(row));
    const auto bottom = top + static_cast<float>(kCellHeight);
    const float w = ldexpf(1.0f, -kExponents[column]);
    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    host_.SetDiffuse(corners[0].r, corners[0].g, corners[0].b);
    host_.SetTexCoord0(corners[0].s, 0.5f);
    host_.SetVertex(left, bottom, 0.0f, 1.0f);
    host_.SetDiffuse(corners[1].r, corners[1].g, corners[1].b);
    host_.SetTexCoord0(corners[1].s, 0.5f);
    host_.SetVertex(left + static_cast<float>(kCellWidth), bottom, 0.0f, 1.0f);
    host_.SetDiffuse(corners[2].r, corners[2].g, corners[2].b);
    host_.SetTexCoord0(corners[2].s, 0.5f);
    host_.SetVertex(left + static_cast<float>(kCellWidth / 2), top, 0.0f, w);
    host_.End();
  };

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  for (int row = 0; row < kNumTextureRows; ++row) {
    const Corner corners[3] = {{0.0f, 0.0f, 0.0f, 0.0f},
                               {static_cast<float>(kTextureWidth), 0.0f, 0.0f, 0.0f},
                               {kTextureRows[row].s, 0.0f, 0.0f, 0.0f}};
    for (int column = 0; column < kNumColumns; ++column) {
      draw_cell(row, column, corners);
    }
  }

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  {
    static constexpr float kMid = 128.5f / 255.0f;
    const Corner rgb[3] = {{0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    const Corner ramp[3] = {{0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, kMid, kMid, 1.0f}};
    for (int column = 0; column < kNumColumns; ++column) {
      draw_cell(kNumTextureRows, column, rgb);
      draw_cell(kNumTextureRows + 1, column, ramp);
    }
  }

  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;

    // Prints a texture row value as the texel index, a colour row value as green and blue.
    auto format_pixel = [](char *buf, size_t size, uint32_t pixel, bool texture_row) {
      if (!texture_row) {
        snprintf(buf, size, "%02X%02X", (pixel >> 8) & 0xFF, pixel & 0xFF);
      } else if ((pixel & 0xFF) != kTexelMarker || (pixel & 0x0F00) != 0x0800) {
        snprintf(buf, size, "?");
      } else {
        snprintf(buf, size, "%u", (((pixel >> 16) & 0xFF) << 4) | ((pixel >> 12) & 0x0F));
      }
    };

    static constexpr const char *kColourRowLabels[] = {"rgb", "ramp"};
    for (int row = 0; row < kNumRows; ++row) {
      const bool texture_row = row < kNumTextureRows;
      const char *label = texture_row ? kTextureRows[row].label : kColourRowLabels[row - kNumTextureRows];
      // Row label beside the cells and in front of its readout line.
      pb_printat((cell_top(row) + kCellHeight / 2 - 21) / 25, 0, "%s", label);
      pb_printat(kFirstReadoutTextRow + row, 0, "%s", label);
      PrintMsg("tiny_w_readout row %s:", label);
      const int y = cell_top(row) + kCellHeight - 1;
      for (int column = 0; column < kNumColumns; ++column) {
        char buf[16];
        format_pixel(buf, sizeof(buf), fb[y * pitch_pixels + cell_left(column) + kSampleDX], texture_row);
        pb_printat(kFirstReadoutTextRow + row, 5 + 6 * column, "%s", buf);
        PrintMsg(" %s", buf);
      }
      PrintMsg("\n");

      for (int column = 0; column < kNumColumns; ++column) {
        PrintMsg("  k %d bottom row:", kExponents[column]);
        for (int x = cell_left(column); x < cell_left(column) + kCellWidth; ++x) {
          char buf[16];
          format_pixel(buf, sizeof(buf), fb[y * pitch_pixels + x], texture_row);
          PrintMsg(" %s", buf);
        }
        PrintMsg("\n");
      }
    }
  }

  pb_printat(0, 0, "k");
  for (int column = 0; column < kNumColumns; ++column) {
    pb_printat(0, (cell_left(column) + kCellWidth / 2 - 25) / 10, "%d", kExponents[column]);
  }
  pb_draw_text_screen();

  FinishDraw(kTestTinyWReadout);

  host_.SetupControl0();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetBlend();
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                     NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                     NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
    Pushbuffer::End();
  }
}

void WParamTests::TestTinyWWeights() {
  static constexpr int kExponents[] = {12, 16, 20, 24, 28, 32, 36, 40};
  static constexpr int kNumColumns = sizeof(kExponents) / sizeof(kExponents[0]);
  static constexpr int kNumTextureRows = 2;
  static constexpr int kNumRows = 6;
  static constexpr const char *kRowLabels[kNumRows] = {"s=", "s-", "con", "v2", "v0", "v1"};
  static constexpr float kTextureS[kNumTextureRows] = {2048.0f, 2048.0f - 0x1p-13f};
  static constexpr uint32_t kTextureWidth = 4096;
  // Cell geometry of tiny_w_readout, whose first column is k = 8.
  static constexpr int kCellLeft = 76 + 62;
  static constexpr int kCellPitchX = 62;
  static constexpr int kCellTop = 42;
  static constexpr int kCellPitchY = 37;
  static constexpr int kCellWidth = 56;
  static constexpr int kCellHeight = 30;
  static constexpr int kSampleDX = 8;
  static constexpr int kFirstReadoutTextRow = 10;
  static constexpr uint32_t kTexelMarker = 0x80;

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  host_.SetBlend(false);
  host_.PrepareDraw(0xFF000000);

  {
    auto texels = reinterpret_cast<uint32_t *>(host_.GetTextureMemory());
    for (uint32_t i = 0; i < kTextureWidth; ++i) {
      texels[i] = 0xFF000000 | ((i >> 4) << 16) | ((((i & 0x0F) << 4) | 0x08) << 8) | kTexelMarker;
    }
  }
  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetTextureFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetTextureDimensions(kTextureWidth, 1);
  texture_stage.SetImageDimensions(kTextureWidth, 1);
  host_.SetupTextureStages();
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  host_.SetupControl0(true, false, true);
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
    Pushbuffer::End();
  }

  auto cell_left = [](int column) { return kCellLeft + kCellPitchX * column; };
  auto cell_top = [](int row) { return kCellTop + kCellPitchY * row; };

  //! Corner 0 is the left corner, 1 the right corner and 2 the tiny-w corner.
  struct Corner {
    float s;
    float r;
    float g;
    float b;
  };
  auto draw_cell = [this, &cell_left, &cell_top](int row, int column, const Corner corners[3], const int order[3]) {
    const auto left = static_cast<float>(cell_left(column));
    const auto top = static_cast<float>(cell_top(row));
    const auto bottom = top + static_cast<float>(kCellHeight);
    const float positions[3][3] = {{left, bottom, 1.0f},
                                   {left + static_cast<float>(kCellWidth), bottom, 1.0f},
                                   {left + static_cast<float>(kCellWidth / 2), top, ldexpf(1.0f, -kExponents[column])}};
    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    for (int i = 0; i < 3; ++i) {
      const auto &corner = corners[order[i]];
      const auto &position = positions[order[i]];
      host_.SetDiffuse(corner.r, corner.g, corner.b);
      host_.SetTexCoord0(corner.s, 0.5f);
      host_.SetVertex(position[0], position[1], 0.0f, position[2]);
    }
    host_.End();
  };

  static constexpr int kOrderV2[3] = {0, 1, 2};
  static constexpr int kOrderV0[3] = {2, 0, 1};
  static constexpr int kOrderV1[3] = {1, 2, 0};

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  for (int row = 0; row < kNumTextureRows; ++row) {
    const float s = kTextureS[row];
    const Corner corners[3] = {{s, 0.0f, 0.0f, 0.0f}, {s, 0.0f, 0.0f, 0.0f}, {s, 0.0f, 0.0f, 0.0f}};
    for (int column = 0; column < kNumColumns; ++column) {
      draw_cell(row, column, corners, kOrderV2);
    }
  }

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  {
    static constexpr float kConstG = 128.0f / 255.0f;
    static constexpr float kConstB = 1.0f / 255.0f;
    const Corner constant[3] = {
        {0.0f, 1.0f, kConstG, kConstB}, {0.0f, 1.0f, kConstG, kConstB}, {0.0f, 1.0f, kConstG, kConstB}};
    const Corner rgb[3] = {{0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    for (int column = 0; column < kNumColumns; ++column) {
      draw_cell(kNumTextureRows, column, constant, kOrderV2);
      draw_cell(kNumTextureRows + 1, column, rgb, kOrderV2);
      draw_cell(kNumTextureRows + 2, column, rgb, kOrderV0);
      draw_cell(kNumTextureRows + 3, column, rgb, kOrderV1);
    }
  }

  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;

    // Prints a texture row value as the texel index, a colour row value as red, green and blue.
    auto format_pixel = [](char *buf, size_t size, uint32_t pixel, bool texture_row) {
      if (!texture_row) {
        snprintf(buf, size, "%06X", pixel & 0xFFFFFF);
      } else if ((pixel & 0xFF) != kTexelMarker || (pixel & 0x0F00) != 0x0800) {
        snprintf(buf, size, "?");
      } else {
        snprintf(buf, size, "%u", (((pixel >> 16) & 0xFF) << 4) | ((pixel >> 12) & 0x0F));
      }
    };

    for (int row = 0; row < kNumRows; ++row) {
      const bool texture_row = row < kNumTextureRows;
      const char *label = kRowLabels[row];
      pb_printat((cell_top(row) + kCellHeight / 2 - 21) / 25, 0, "%s", label);
      pb_printat(kFirstReadoutTextRow + row, 0, "%s", label);
      PrintMsg("tiny_w_weights row %s:", label);
      const int y = cell_top(row) + kCellHeight - 1;
      for (int column = 0; column < kNumColumns; ++column) {
        char buf[16];
        format_pixel(buf, sizeof(buf), fb[y * pitch_pixels + cell_left(column) + kSampleDX], texture_row);
        pb_printat(kFirstReadoutTextRow + row, 4 + 7 * column, "%s", buf);
        PrintMsg(" %s", buf);
      }
      PrintMsg("\n");
    }
  }

  pb_printat(0, 0, "k");
  for (int column = 0; column < kNumColumns; ++column) {
    pb_printat(0, (cell_left(column) + kCellWidth / 2 - 25) / 10, "%d", kExponents[column]);
  }
  pb_draw_text_screen();

  FinishDraw(kTestTinyWWeights);

  host_.SetupControl0();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.SetBlend();
  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                     NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                     NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
    Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
    Pushbuffer::End();
  }
}
