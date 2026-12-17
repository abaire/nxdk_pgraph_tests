#ifndef NXDK_PGRAPH_TESTS_FOG_EYE_SPACE_W_TESTS_H
#define NXDK_PGRAPH_TESTS_FOG_EYE_SPACE_W_TESTS_H

#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests fixed function fog generation when the eye-space position has a w component other than 1.0.
 *
 * A model view matrix whose w column is not (0, 0, 0, 1) (e.g., a planar projected shadow matrix folded into the world
 * transform) or a vertex position with w != 1 produces a homogeneous eye-space position. The screen position is
 * unaffected since the composite matrix and perspective divide cancel the scale, but the fog distance may or may not
 * be computed from the dehomogenized position.
 *
 * Reproduces https://github.com/xemu-project/xemu/issues/3135 (Hunter: The Reckoning - Redeemer shadows rendered in the
 * fog color).
 *
 * Each test draws a series of horizontal strips. Every strip covers the same screen area at the same eye-space depths
 * (3.0 at the left edge to 40.0 at the right) and the composite matrix is never altered, so only the eye-space
 * position used for fog generation differs between strips. The first strip is the w = 1 reference. Strips blend from
 * a dark diffuse color toward a yellow fog color.
 *
 * Observations from HW:
 * - The eye-space position is divided by its w component before fog generation in planar, absolute planar, and radial
 *   modes. Uniformly scaling the model view matrix or the vertex position (including by a negative value) has no
 *   effect on fog, while altering only the eye-space w changes the fog distance to (eye.xyz / eye.w).
 * - Eye-space w of +0 and -0 behave identically. For planar and absolute planar generation the result matches a very
 *   large negative distance (no fog in linear and exp modes, full fog in exp2). For radial generation the result
 *   matches a distance of 0 (no fog in every mode).
 * - An eye-space position of (0, 0, 0, 0) produces no fog in every mode.
 * - Absolute planar generation does not discard the sign of a tiny negative w (-1e-6 matches planar, not radial).
 * - With a constant eye position (0, 0, z, w), absolute planar generation matches planar for every sign combination of
 *   z and w, including tiny and fractional w. The distance is the signed z / w, with no absolute value applied to z, w,
 *   or the quotient.
 * - The *_ABS fog modes take the absolute value of the planar distance before the fog factor is computed, regardless
 *   of the fog generation mode. With fog plane (0, 0, 1, plane_w) the distance is z / w + plane_w, so the absolute
 *   value is taken after the plane's w is added: |z / w + plane_w|.
 * - An eye position of (0, 0, 0, 0) produces a distance of 0 even when the fog plane's w is nonzero.
 * - With w = +0 or -0 and z != 0, the linear, linear_abs and exp fog modes produce no fog, while exp_abs, exp2 and
 *   exp2_abs produce full fog.
 * - With FOG_X and SPEC_ALPHA generation the *_ABS fog modes take the absolute value of the fog coordinate or specular
 *   alpha. Specular alpha is used unclamped, so both generation modes produce the same fog for the same value.
 * - When the planar distance changes sign across a primitive, absolute planar generation still matches planar. The
 *   *_ABS fog modes take the absolute value of the distance interpolated at each pixel, not at each vertex.
 * - The exp and exp2 fog factors are computed at each pixel from the interpolated distance, so a quad whose distance
 *   ranges from 0 to 30 follows the exp or exp2 curve across its width rather than a linear ramp between its edges.
 */
class FogEyeSpaceWTests : public TestSuite {
 public:
  enum class Variant {
    //! The model view matrix is uniformly scaled, so eye-space position = k * (x, y, z, 1).
    MV_SCALE,
    //! Vertices are submitted as k * (x, y, z, 1) with the default matrices.
    VERTEX_W,
    //! The model view w column is modified so that eye-space w = 1 + a * eye_x, leaving xyz unchanged.
    MV_PROJECTIVE,
    //! The model view w column is replaced with (0, 0, 0, w) for w at or near zero, leaving xyz unchanged.
    MV_ZERO_W,
  };

  struct EyePosition {
    float z;
    float w;
    const char* label;
    //! w component of the fog plane (0, 0, 1, plane_w).
    float plane_w = 0.f;
  };

  //! A column of quads drawn with one fog gen mode and fog mode.
  struct FogModeColumn {
    uint32_t fog_gen_mode;
    uint32_t fog_mode;
    //! Text column at which the column's quads start.
    uint32_t text_col;
    //! Header text printed in text rows 0 and 1 above the column; may be nullptr.
    const char* header[2];
  };

  //! Eye z at the left and right edges of a gradient quad.
  struct EyeGradientRange {
    float left_z;
    float right_z;
    const char* label;
  };

  //! A gradient quad drawn with one fog gen mode and fog mode.
  struct EyeGradientMode {
    uint32_t fog_gen_mode;
    uint32_t fog_mode;
    const char* label;
  };

  FogEyeSpaceWTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;

 private:
  void Test(const std::string& name, Variant variant, uint32_t fog_gen_mode, uint32_t fog_mode);
  void TestConstantEyePosition(const std::string& name, const EyePosition* positions, uint32_t num_positions,
                               const FogModeColumn* columns, uint32_t num_columns, uint32_t quad_width_cols,
                               const char* label_header = nullptr);
  //! Draws quads whose fog distance comes directly from a vertex attribute (the fog coordinate for FOG_X, or the
  //! specular alpha for SPEC_ALPHA) under each fog mode.
  void TestDirectFogValue(const std::string& name, uint32_t fog_gen_mode);
  //! Draws one quad per range and mode, whose eye z changes linearly across its width.
  void TestEyeGradient(const std::string& name, const EyeGradientRange* ranges, uint32_t num_ranges,
                       const EyeGradientMode* modes, uint32_t num_modes);
  //! Sweeps the fog coordinate in small steps under the exp, exp2 and linear fog modes and reads back every factor.
  void TestFactorCurves(const std::string& name);
};

#endif  // NXDK_PGRAPH_TESTS_FOG_EYE_SPACE_W_TESTS_H
