#include "fog_eye_pos_sign_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <string>
#include <utility>

#include "test_host.h"
#include "xbox_math_matrix.h"

static constexpr uint32_t kFogColor = 0xFF64B4D2;
static constexpr uint32_t kWhiteFogColor = 0xFFFFFFFF;
static constexpr uint32_t kBackgroundColor = 0xFF402020;

// Same linear parameters as ConstEyePos-lin, so the byte to distance mapping is the one that page fitted to HW.
static constexpr float kLinearBias = 1.5f;
static constexpr float kLinearMultiplier = -1.f / 60.f;

static constexpr char kTestName[] = "ConstEyePosSign-lin";

struct EyePosition {
  float z;
  float w;
  const char *label;
};

static constexpr EyePosition kEyePositions[] = {
    {10.f, 1.f, "z 10 w 1"},          {10.f, -1.f, "z 10 w -1"},    {10.f, 1e-6f, "z 10 w 1e-6"},
    {10.f, -1e-6f, "z 10 w -1e-6"},   {10.f, 0.5f, "z 10 w 0.5"},   {10.f, -0.5f, "z 10 w -0.5"},
    {-10.f, 1.f, "z -10 w 1"},        {-10.f, -1.f, "z -10 w -1"},  {-10.f, 1e-6f, "z -10 w 1e-6"},
    {-10.f, -1e-6f, "z -10 w -1e-6"}, {-10.f, 0.5f, "z -10 w 0.5"}, {-10.f, -0.5f, "z -10 w -0.5"},
};

static constexpr uint32_t kNumEyePositions = sizeof(kEyePositions) / sizeof(kEyePositions[0]);

/**
 * Initializes the test suite and creates test cases.
 *
 * Each row is one eye position. The left column is planar fog generation and the right column is absolute planar fog
 * generation, both with plane (0, 0, 1, 0). Each quad's red channel is printed as a hex byte to the right of it. The
 * predicted bytes below use the planar distance d = z / w unless stated otherwise. Byte 00 means saturated at d <= -30
 * and FF means saturated at d >= 30. A value of D4 or D5 is d = 20 (the byte is 212.5 and can read either way). A value
 * of 2A or 2B is d = -20 (42.5, either way).
 *
 * Hypotheses for the absolute planar column:
 *  H0: no abs. d = z / w (signed). This is the planar result.
 *  H1: abs before the divide. d = |z| / w (sign of w kept).
 *  H2: abs after the divide. d = |z / w|.
 *  H3: abs of w only. d = z / |w|.
 *
 * @tc ConstEyePosSign-lin
 *  Linear planar and absolute planar fog with plane (0, 0, 1, 0), bias 1.5 and multiplier -1/60. Fog color is white and
 *  diffuse black. The model view matrix maps every vertex to eye position (0, 0, z, w). Planar predictions (H0 for the
 *  planar column) are as follows:
 *    z 10 w 1         AA   z -10 w 1         55
 *    z 10 w -1        55   z -10 w -1        AA
 *    z 10 w 1e-6      FF   z -10 w 1e-6      00
 *    z 10 w -1e-6     00   z -10 w -1e-6     FF
 *    z 10 w 0.5       D4/D5   z -10 w 0.5    2A/2B
 *    z 10 w -0.5      2A/2B   z -10 w -0.5   D4/D5
 *  The absolute planar column is predicted as follows (H0 / H1 / H2 / H3):
 *    z 10 w 1         AA / AA / AA / AA    z -10 w 1       55 / AA / AA / 55
 *    z 10 w -1        55 / 55 / AA / AA    z -10 w -1      AA / 55 / AA / 55
 *    z 10 w 1e-6      FF / FF / FF / FF    z -10 w 1e-6    00 / FF / FF / 00
 *    z 10 w -1e-6     00 / 00 / FF / FF    z -10 w -1e-6   FF / 00 / FF / 00
 *    z 10 w 0.5       D4/D5 for all four   z -10 w 0.5    2A/2B / D4/D5 / D4/D5 / 2A/2B
 *    z 10 w -0.5      2A/2B / 2A/2B / D4/D5 / D4/D5   z -10 w -0.5   D4/D5 / 2A/2B / D4/D5 / 2A/2B
 *  Which hypothesis matches is the one whose column of predicted bytes equals the absolute planar column read back.
 *  Tiny w gives |d| = 1e7 under every hypothesis, so those rows saturate to 00 or FF; the sign of the saturated byte is
 *  what separates the hypotheses. A "clamped" tiny w predicts the same bytes as "huge |d|" unless the clamp leaves
 *  |d| inside (0, 30), in which case the row reads an unsaturated byte. The ConstEyePos-lin page already read
 *  abs_planar 85 (55) for (z, w) = (-10, 1) and (10, -1). Only H0 predicts 55 in both rows: H1 (AA) is ruled out at
 *  (-10, 1), and H2 and H3 (AA) at (10, -1). This page therefore mainly shows how tiny and fractional w behave, and
 *  whether z and w both negative agree with H0.
 */
FogEyePosSignTests::FogEyePosSignTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Fog eye pos sign", config) {
  tests_[kTestName] = [this]() { TestConstantEyePositionSign(kTestName); };
}

void FogEyePosSignTests::Initialize() {
  TestSuite::Initialize();

  host_.SetVertexShaderProgram(nullptr);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, false);
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, true);
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kFogColor);
  Pushbuffer::PushF(NV097_SET_FOG_PLANE, 0.f, 0.f, 1.f, 0.f);
  Pushbuffer::End();

  host_.SetFinalCombiner0(TestHost::SRC_FOG, true, false, TestHost::SRC_DIFFUSE, false, false, TestHost::SRC_FOG, false,
                          false);
  host_.SetFinalCombiner1(TestHost::SRC_ZERO, false, false, TestHost::SRC_ZERO, false, false, TestHost::SRC_DIFFUSE,
                          true, false);
}

void FogEyePosSignTests::TestConstantEyePositionSign(const std::string &name) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  // Every state this page depends on is set here, and the fog color that Initialize set is restored at the end.
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, true);
  Pushbuffer::Push(NV097_SET_FOG_MODE, NV097_SET_FOG_MODE_V_LINEAR);
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, kLinearBias, kLinearMultiplier, 0.f);
  Pushbuffer::PushF(NV097_SET_FOG_PLANE, 0.f, 0.f, 1.f, 0.f);
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kWhiteFogColor);
  Pushbuffer::End();

  host_.PrepareDraw(kBackgroundColor);

  // Each quad occupies one text row, starting at text row 2. The planar quad is at column 15 and the absolute planar
  // quad at column 33. Each quad is 12 text columns wide and its hex byte is printed 13 columns to its right.
  static constexpr uint32_t kFirstTextRow = 2;
  static constexpr float kQuadHeight = 20.f;
  static constexpr float kQuadWidth = 120.f;
  static constexpr uint32_t kPlanarCol = 15;
  static constexpr uint32_t kAbsPlanarCol = 33;
  static constexpr uint32_t kHexOffset = 13;
  static constexpr uint32_t kGenModes[] = {NV097_SET_FOG_GEN_MODE_V_PLANAR, NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR};
  static constexpr uint32_t kQuadCols[] = {kPlanarCol, kAbsPlanarCol};

  auto quad_left = [](uint32_t col) { return static_cast<float>(20 + 10 * col); };
  auto quad_top = [](uint32_t row) { return static_cast<float>(25 + 25 * (kFirstTextRow + row)); };

  for (uint32_t mode = 0; mode < 2; ++mode) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, kGenModes[mode]);
    Pushbuffer::End();

    for (uint32_t i = 0; i < kNumEyePositions; ++i) {
      const auto &entry = kEyePositions[i];

      // Every vertex maps to eye position (0, 0, z, w). The composite matrix is left at the default so the screen
      // position is unaffected.
      matrix4_t model_view;
      MatrixSetIdentity(model_view);
      for (auto &row : model_view) {
        row[0] = row[1] = row[2] = row[3] = 0.f;
      }
      model_view[3][2] = entry.z;
      model_view[3][3] = entry.w;
      Pushbuffer::Begin();
      Pushbuffer::PushTransposedMatrix(NV097_SET_MODEL_VIEW_MATRIX, model_view[0]);
      Pushbuffer::End();

      const float left = quad_left(kQuadCols[mode]);
      const float top = quad_top(i);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetDiffuse(0.f, 0.f, 0.f, 1.f);
      host_.SetScreenVertex(left, top, 0.f);
      host_.SetScreenVertex(left + kQuadWidth, top, 0.f);
      host_.SetScreenVertex(left + kQuadWidth, top + kQuadHeight, 0.f);
      host_.SetScreenVertex(left, top + kQuadHeight, 0.f);
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  // Read the back buffer as bytes with the pitch in bytes, then take the red channel of the 32-bit pixel.
  auto fb = static_cast<const uint8_t *>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch = pb_back_buffer_pitch();
  for (uint32_t i = 0; i < kNumEyePositions; ++i) {
    const uint32_t text_row = kFirstTextRow + i;
    pb_printat(text_row, 0, "%s", kEyePositions[i].label);
    for (uint32_t mode = 0; mode < 2; ++mode) {
      const auto x = static_cast<uint32_t>(quad_left(kQuadCols[mode]) + kQuadWidth * 0.5f);
      const auto y = static_cast<uint32_t>(quad_top(i) + kQuadHeight * 0.5f);
      uint32_t pixel = 0;
      std::memcpy(&pixel, fb + y * pitch + x * 4, sizeof(pixel));
      const uint32_t red = (pixel >> 16) & 0xFF;
      pb_printat(text_row, kQuadCols[mode] + kHexOffset, "%02X", red);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, kPlanarCol, "planar");
  pb_printat(1, kAbsPlanarCol, "abs_planar");
  pb_printat(14, 0, "byte = 255 * (0.5 + d / 60), d = z / w (planar)");
  pb_printat(15, 0, "00 saturated (d <= -30), FF saturated (d >= 30)");
  pb_draw_text_screen();

  FinishDraw(name);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_COLOR, kFogColor);
  Pushbuffer::End();
}
