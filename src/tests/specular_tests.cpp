#include "specular_tests.h"

#include <light.h>
#include <models/light_control_test_mesh_cone_model.h>
#include <models/light_control_test_mesh_cylinder_model.h>
#include <models/light_control_test_mesh_sphere_model.h>
#include <models/light_control_test_mesh_suzanne_model.h>
#include <models/light_control_test_mesh_torus_model.h>
#include <pbkit/pbkit.h>
#include <shaders/perspective_vertex_shader.h>
#include <xbox_math_matrix.h>
#include <xbox_math_vector.h>

#include "debug_output.h"
#include "shaders/perspective_vertex_shader_no_lighting.h"
#include "test_host.h"

static constexpr char kTestControlFlagsLightOffFixedFunction[] = "ControlFlagsLightDisable_FF";
static constexpr char kTestControlLightOffFlagsShader[] = "ControlFlagsLightDisable_VS";
static constexpr char kTestControlFlagsNoLightFixedFunction[] = "ControlFlagsNoLight_FF";
static constexpr char kTestControlNoLightFlagsShader[] = "ControlFlagsNoLight_VS";
static constexpr char kTestControlFlagsFixedFunction[] = "ControlFlags_FF";
static constexpr char kTestControlFlagsShader[] = "ControlFlags_VS";
static constexpr char kTestHalfVectorAttenuation[] = "HalfVectorAttenuation";
static constexpr char kTestLimits[] = "Limits";

static constexpr uint32_t kCheckerboardA = 0xFF202020;
static constexpr uint32_t kCheckerboardB = 0xFF000000;
static constexpr uint32_t kCheckerboardC = 0xFF909090;

static constexpr vector_t kSceneAmbientColor{0.031373f, 0.031373f, 0.031373f, 0.f};

static constexpr vector_t kSpecularUL{1.f, 0.f, 0.f, 0.15f};
static constexpr vector_t kSpecularUR{1.f, 0.f, 0.f, 0.75f};
static constexpr vector_t kSpecularLR{0.f, 1.f, 0.f, 1.f};
static constexpr vector_t kSpecularLL{0.f, 1.f, 0.f, 0.20f};

static constexpr vector_t kDiffuseUL{0.f, 0.f, 0.5f, 1.f};
static constexpr vector_t kDiffuseUR{0.f, 0.f, 0.75f, 1.f};
static constexpr vector_t kDiffuseLR{0.f, 0.f, 1.f, 1.f};
static constexpr vector_t kDiffuseLL{0.f, 0.f, 0.25f, 1.f};

// From the left, pointing right and into the screen.
static constexpr vector_t kDirectionalLightDir{1.f, 0.f, 1.f, 1.f};
static constexpr vector_t kDirectionalLightAmbientColor{0.f, 0.f, 0.05f, 0.f};
static constexpr vector_t kDirectionalLightDiffuseColor{0.25f, 0.f, 0.f, 0.f};
static constexpr vector_t kDirectionalLightSpecularColor{0.f, 0.2f, 0.4f, 0.f};

static constexpr vector_t kPointLightAmbientColor{0.f, 0.f, 0.05f, 0.f};
static constexpr vector_t kPointLightDiffuseColor{0.25f, 0.f, 0.f, 0.f};
static constexpr vector_t kPointLightSpecularColor{0.f, 0.2f, 0.4f, 0.f};

struct SpecularParamTestCase {
  const char name[32];
  const float params[6];
};

// val[2] = 1.f + val[0] - val[1]
// val[5] = 1.f + val[3] - val[4]
// Every time power is doubled, the second triplet of power * 2 == the first triplet of power.
// Values less than 1.0 have the second triplet values close to 1/2 the first triplet, with the third value ~= power.
static constexpr SpecularParamTestCase kSpecularParamSets[]{
    {"MechAssault", {-0.838916f, -2.887156f, 3.048239f, -0.706496f, -2.507095f, 2.800600f}},
    {"NinjaGaidenBlack", {-0.932112f, -3.097628f, 3.165516f, -0.869210f, -2.935466f, 3.066255f}},
    {"AllZero", {0.f, 0.f, 0.f, 0.f, 0.f, 0.f}},
    {"InvMechAssault", {0.838916f, 2.887156f, -3.048239f, 0.706496f, 2.507095f, -2.800600f}},
    {"Pow0_1", {-0.0, 0.9, 0.1, -0.0, 0.95, 0.05}},
    {"Pow1_0", {-0.0, -0.494592, 1.49459, -0.000244, 0.500122, 0.499634}},
    {"Pow2_0", {-0.170208, -0.855843, 1.68563, -0.0, -0.494592, 1.49459}},
    {"Pow4_0", {-0.421539, -1.70592, 2.28438, -0.170208, -0.855842, 1.68563}},
    {"Pow8_0", {-0.64766, -2.36199, 2.71433, -0.421539, -1.70592, 2.28438}},
    {"Pow16_0", {-0.803673, -2.7813, 2.97762, -0.64766, -2.36199, 2.71433}},
    {"Pow24_0", {-0.863702, -2.92701, 3.06331, -0.747554, -2.6184, 2.87085}}};

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc ControlFlagsLightDisable_FF
 * \parblock
 *  Demonstrates that SET_SPECULAR_ENABLE = false forces specular values to {0, 0, 0, 1}. Also demonstrates that failing
 *  to set ALPHA_FROM_MATERIAL_SPECULAR will cause the specular alpha to be set to 1.
 *
 *  Renders two groups of two rows of 4 quads each with the fixed function pipeline. The first row is the specular
 *  component, the second is the diffuse. Lighting is disabled.
 *
 *  Each quad has specular and diffuse colors of:
 *    UL = {1.f, 0.f, 0.f, 0.15f}, {0.f, 0.f, 0.5f, 1.f}
 *    UR = {1.f, 0.f, 0.f, 0.75f}, {0.f, 0.f, 0.75f, 1.f}
 *    LR = {0.f, 1.f, 0.f, 1.f}, {0.f, 0.f, 1.f, 1.f}
 *    LL = {0.f, 1.f, 0.f, 0.2f}, {0.f, 0.f, 0.25f, 1.f}
 *
 *  The upper two rows have SET_SPECULAR_ENABLE = false. The lower rows have it true.
 *  The first column has SET_LIGHT_CONTROL = SEPARATE_SPECULAR + ALPHA_FROM_MATERIAL_SPECULAR
 *  The second has SET_LIGHT_CONTROL = SEPARATE_SPECULAR
 *  The third has SET_LIGHT_CONTROL = ALPHA_FROM_MATERIAL_SPECULAR
 *  The fourth has SET_LIGHT_CONTROL = 0
 * \endparblock
 *
 * @tc ControlFlagsLightDisable_VS
 * \parblock
 *  Demonstrates that SET_SPECULAR_ENABLE = false forces specular values to {0, 0, 0, 1}. Also demonstrates that failing
 *  to set ALPHA_FROM_MATERIAL_SPECULAR will cause the specular alpha to be set to 1.
 *
 *  Renders two groups of two rows of 4 quads each with the fixed function pipeline. The first row is the specular
 *  component, the second is the diffuse. Lighting is disabled.
 *
 *  Each quad has specular and diffuse colors of:
 *    UL = {1.f, 0.f, 0.f, 0.15f}, {0.f, 0.f, 0.5f, 1.f}
 *    UR = {1.f, 0.f, 0.f, 0.75f}, {0.f, 0.f, 0.75f, 1.f}
 *    LR = {0.f, 1.f, 0.f, 1.f}, {0.f, 0.f, 1.f, 1.f}
 *    LL = {0.f, 1.f, 0.f, 0.2f}, {0.f, 0.f, 0.25f, 1.f}
 *
 *  The upper row has SET_SPECULAR_ENABLE = false. The lower row has it true.
 *  The first column has SET_LIGHT_CONTROL = SEPARATE_SPECULAR + ALPHA_FROM_MATERIAL_SPECULAR
 *  The second has SET_LIGHT_CONTROL = SEPARATE_SPECULAR
 *  The third has SET_LIGHT_CONTROL = ALPHA_FROM_MATERIAL_SPECULAR
 *  The fourth has SET_LIGHT_CONTROL = 0
 * \endparblock
 *
 * @tc ControlFlagsNoLight_FF
 * \parblock
 *  Demonstrates that SET_SPECULAR_ENABLE = false forces specular values to {0, 0, 0, 1}. Also demonstrates that failing
 *  to set ALPHA_FROM_MATERIAL_SPECULAR will cause the specular alpha to be set to 1 and failing to set
 *  SEPARATE_SPECULAR will pass through vertex specular RGB instead of performing the light calculation.
 *
 *  Renders two groups of two rows of 4 quads each with the fixed function pipeline. The first row is the specular
 *  component, the second is the diffuse. Lighting is enabled but no light exists.
 *
 *  Each quad has specular and diffuse colors of:
 *    UL = {1.f, 0.f, 0.f, 0.15f}, {0.f, 0.f, 0.5f, 1.f}
 *    UR = {1.f, 0.f, 0.f, 0.75f}, {0.f, 0.f, 0.75f, 1.f}
 *    LR = {0.f, 1.f, 0.f, 1.f}, {0.f, 0.f, 1.f, 1.f}
 *    LL = {0.f, 1.f, 0.f, 0.2f}, {0.f, 0.f, 0.25f, 1.f}
 *
 *  The upper row has SET_SPECULAR_ENABLE = false. The lower row has it true.
 *  The first column has SET_LIGHT_CONTROL = SEPARATE_SPECULAR + ALPHA_FROM_MATERIAL_SPECULAR
 *  The second has SET_LIGHT_CONTROL = SEPARATE_SPECULAR
 *  The third has SET_LIGHT_CONTROL = ALPHA_FROM_MATERIAL_SPECULAR
 *  The fourth has SET_LIGHT_CONTROL = 0
 *
 *  Because lighting is enabled, the diffuse alpha is entirely dictated by SET_MATERIAL_ALPHA, and RGB is entirely set
 *  by the lighting calculations.
 * \endparblock
 *
 * @tc ControlFlagsNoLight_VS
 * \parblock
 *  Demonstrates that SET_SPECULAR_ENABLE = false forces specular values to {0, 0, 0, 1}. Also demonstrates that failing
 *  to set ALPHA_FROM_MATERIAL_SPECULAR will cause the specular alpha to be set to 1 and failing to set
 *  SEPARATE_SPECULAR will pass through vertex specular RGB instead of performing the light calculation.
 *
 *  Renders two groups of two rows of 4 quads each with the fixed function pipeline. The first row is the specular
 *  component, the second is the diffuse. Lighting is enabled but no light exists.
 *
 *  Each quad has specular and diffuse colors of:
 *    UL = {1.f, 0.f, 0.f, 0.15f}, {0.f, 0.f, 0.5f, 1.f}
 *    UR = {1.f, 0.f, 0.f, 0.75f}, {0.f, 0.f, 0.75f, 1.f}
 *    LR = {0.f, 1.f, 0.f, 1.f}, {0.f, 0.f, 1.f, 1.f}
 *    LL = {0.f, 1.f, 0.f, 0.2f}, {0.f, 0.f, 0.25f, 1.f}
 *
 *  The upper row has SET_SPECULAR_ENABLE = false. The lower row has it true.
 *  The first column has SET_LIGHT_CONTROL = SEPARATE_SPECULAR + ALPHA_FROM_MATERIAL_SPECULAR
 *  The second has SET_LIGHT_CONTROL = SEPARATE_SPECULAR
 *  The third has SET_LIGHT_CONTROL = ALPHA_FROM_MATERIAL_SPECULAR
 *  The fourth has SET_LIGHT_CONTROL = 0
 *
 *  Because lighting is enabled, the diffuse alpha is entirely dictated by SET_MATERIAL_ALPHA, and RGB is entirely set
 *  by the lighting calculations.
 * \endparblock
 *
 * @tc ControlFlags_FF
 * \parblock
 *  Demonstrates that SET_SPECULAR_ENABLE = false forces specular values to {0, 0, 0, 1}. Also demonstrates that failing
 *  to set ALPHA_FROM_MATERIAL_SPECULAR will cause the specular alpha to be set to 1 and failing to set
 *  SEPARATE_SPECULAR will pass through vertex specular RGB instead of performing the light calculation.
 *
 *  Renders two groups of two rows of 4 quads each with the fixed function pipeline. The first row is the specular
 *  component, the second is the diffuse. Lighting is enabled but with a directional light pointing at {1, 0, 1}.
 *
 *  Each quad has specular and diffuse colors of:
 *    UL = {1.f, 0.f, 0.f, 0.15f}, {0.f, 0.f, 0.5f, 1.f}
 *    UR = {1.f, 0.f, 0.f, 0.75f}, {0.f, 0.f, 0.75f, 1.f}
 *    LR = {0.f, 1.f, 0.f, 1.f}, {0.f, 0.f, 1.f, 1.f}
 *    LL = {0.f, 1.f, 0.f, 0.2f}, {0.f, 0.f, 0.25f, 1.f}
 *
 *  The upper row has SET_SPECULAR_ENABLE = false. The lower row has it true.
 *  The first column has SET_LIGHT_CONTROL = SEPARATE_SPECULAR + ALPHA_FROM_MATERIAL_SPECULAR
 *  The second has SET_LIGHT_CONTROL = SEPARATE_SPECULAR
 *  The third has SET_LIGHT_CONTROL = ALPHA_FROM_MATERIAL_SPECULAR
 *  The fourth has SET_LIGHT_CONTROL = 0
 *
 *  Because lighting is enabled, the diffuse alpha is entirely dictated by SET_MATERIAL_ALPHA, and RGB is entirely set
 *  by the lighting calculations.
 * \endparblock
 *
 * @tc ControlFlags_VS
 * \parblock
 *  Demonstrates that SET_SPECULAR_ENABLE = false forces specular values to {0, 0, 0, 1}. Also demonstrates that failing
 *  to set ALPHA_FROM_MATERIAL_SPECULAR will cause the specular alpha to be set to 1 and failing to set
 *  SEPARATE_SPECULAR will pass through vertex specular RGB instead of performing the light calculation.
 *
 *  Renders two groups of two rows of 4 quads each with the fixed function pipeline. The first row is the specular
 *  component, the second is the diffuse. Lighting is enabled but with a directional light pointing at {1, 0, 1}.
 *
 *  Each quad has specular and diffuse colors of:
 *    UL = {1.f, 0.f, 0.f, 0.15f}, {0.f, 0.f, 0.5f, 1.f}
 *    UR = {1.f, 0.f, 0.f, 0.75f}, {0.f, 0.f, 0.75f, 1.f}
 *    LR = {0.f, 1.f, 0.f, 1.f}, {0.f, 0.f, 1.f, 1.f}
 *    LL = {0.f, 1.f, 0.f, 0.2f}, {0.f, 0.f, 0.25f, 1.f}
 *
 *  The upper row has SET_SPECULAR_ENABLE = false. The lower row has it true.
 *  The first column has SET_LIGHT_CONTROL = SEPARATE_SPECULAR + ALPHA_FROM_MATERIAL_SPECULAR
 *  The second has SET_LIGHT_CONTROL = SEPARATE_SPECULAR
 *  The third has SET_LIGHT_CONTROL = ALPHA_FROM_MATERIAL_SPECULAR
 *  The fourth has SET_LIGHT_CONTROL = 0
 *
 *  Because lighting is enabled, the diffuse alpha is entirely dictated by SET_MATERIAL_ALPHA, and RGB is entirely set
 *  by the lighting calculations.
 * \endparblock
 *
 * @tc SpecParams_FF_MechAssault
 *  Renders a number of meshes with a directional light and a point light, shading the specular channel only.
 *  LIGHT_CONTROL is set to SEPARATE_SPECULAR and SET_SPECULAR_PARAMS is set to the values displayed in the image.
 *
 *  The specular value is (x + a) / (b * x + c), multiplied with the light's specular color (and the attenuation, for
 *  the point light). It is not clamped to 1 before that. It is 0 if the numerator or the denominator is negative.
 *  For the directional light, a, b and c are params 0 to 2 and x is N.H, where H is SET_LIGHT_INFINITE_HALF_VECTOR.
 *  Params 3 to 5 have no effect on it.
 *  For the point light, a, b and c are params 3 to 5 and x is (N.H)^2. H is the direction to the light, because
 *  SET_EYE_DIRECTION is (0, 0, 0).
 *  The normals of the meshes are not unit length and are used as they are.
 *
 * @tc SpecParams_FF_NinjaGaidenBlack
 *  See SpecParams_FF_MechAssault.
 *
 * @tc SpecParams_FF_InvMechAssault
 *  See SpecParams_FF_MechAssault.
 *
 * @tc SpecParams_FF_Pow0_1
 *  See SpecParams_FF_MechAssault.
 *
 * @tc SpecParams_FF_Pow1_0
 *  See SpecParams_FF_MechAssault.
 *
 * @tc SpecParams_FF_Pow2_0
 *  See SpecParams_FF_MechAssault.
 *
 * @tc SpecParams_FF_Pow4_0
 *  See SpecParams_FF_MechAssault.
 *
 * @tc SpecParams_FF_Pow8_0
 *  See SpecParams_FF_MechAssault.
 *
 * @tc SpecParams_FF_Pow16_0
 *  See SpecParams_FF_MechAssault.
 *
 * @tc SpecParams_FF_Pow24_0
 *  See SpecParams_FF_MechAssault.
 *
 * @tc SpecParams_FF_AllZero
 *  See SpecParams_FF_MechAssault. The denominator is 0 everywhere, which gives the maximum value wherever a light
 *  reaches the surface.
 *
 * @tc NonUnitNormal_0.972
 *  Renders a triangle fan with spherical normals that are scaled to be 0.972 in length. The light is directional and
 *  LOCALEYE is on, so the specular value is (x + a) / (b * x + c) with x = (N.H)^2 and a, b, c = params 3 to 5
 *  (-0.945147, -3.14027, 3.19512).
 *  No pixels are illuminated: x is at most 0.972^2 = 0.944784, so the numerator is negative.
 *
 * @tc NonUnitNormal_0.973
 *  As NonUnitNormal_0.972, with normals that are 0.973 in length. The center pixels are just above 0 because the
 *  numerator is positive there.
 *
 * @tc NonUnitNormal_1.000
 *  As NonUnitNormal_0.972, with unit length normals. This is the control image.
 *
 * @tc NonUnitNormal_1.008
 *  As NonUnitNormal_0.972, with normals that are 1.008 in length. The center is at full intensity.
 *
 * @tc NonUnitNormal_1.009
 *  As NonUnitNormal_0.972, with normals that are 1.009 in length. The center is black because the denominator is
 *  negative for x above 1.01747. The length at which this happens depends on the params.
 *
 * @tc HalfVectorAttenuation
 *  Shows that SET_LIGHT_INFINITE_HALF_VECTOR and SET_LIGHT_LOCAL_ATTENUATION of the same light share their storage:
 *  whichever is written last is used as both.
 *  Each row resets both to (1, 1, 1), then writes the listed registers in order: HALF is the half vector (0.9, 0.6,
 *  0.35), ATTEN is the attenuation (0.2, 0.15, 0.45) and the first number is the light. "others" are the local range,
 *  spot falloff, spot direction, local position and infinite direction.
 *  "Infinite N.H" is the specular color of the light as an infinite light for normals along X, Y and Z (hex), which is
 *  the half vector in use. "Point 1/att" is the diffuse color of the same light as a point light at a distance of 2
 *  with N.L = 1.
 *  Rows where HALF is in use read E5 99 59 and 49, rows where ATTEN is in use read 33 26 73 and 6F.
 *  Writing the other registers, or the attenuation of light 1, does not change light 0.
 *  A write takes effect when component 2 is written: ATTEN[0] or ATTEN[1] alone changes nothing. ATTEN[2] alone keeps
 *  the previous components 0 and 1 (E5 99 73 and 41), and ATTEN[1] followed by ATTEN[2] replaces both of them (E5 26 73
 *  and 55).
 *
 * @tc Limits
 *  Shows the specular value where its inputs reach their limits, with LOCALEYE off and on. The printed values are the
 *  specular value multiplied by 0.45 (hex).
 *  The first rows use an infinite light. With LOCALEYE off the value is (x + a) / (b * x + c) with x = N.H and params 0
 *  to 2, with LOCALEYE on x is (N.H)^2 with params 3 to 5. The rows that vary N.L and N.H use params (1, 0, 1) and (2,
 *  0, 2).
 *  N.L = 0 is lit, N.L < 0 is not. N.H < 0 is black with LOCALEYE on, but with LOCALEYE off the negative N.H is used
 *  like any other value.
 *  The value is 0 if the numerator, the denominator or both are negative.
 *  The "Point" rows use a point light in the direction (0.6, 0, 0.8), normal (0, 0, 1) and the listed
 *  SET_EYE_DIRECTION. The value is (N.H)^2. With LOCALEYE off, H is normalize(L + eye direction), without normalizing
 *  the eye direction, and the value is 0 if N.H < 0. With LOCALEYE on the eye direction has no effect.
 */
SpecularTests::SpecularTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Specular", config) {
  tests_[kTestControlFlagsNoLightFixedFunction] = [this]() {
    TestControlFlags(kTestControlFlagsNoLightFixedFunction, true, true, false);
  };
  tests_[kTestControlNoLightFlagsShader] = [this]() {
    TestControlFlags(kTestControlNoLightFlagsShader, false, true, false);
  };
  tests_[kTestControlFlagsFixedFunction] = [this]() {
    TestControlFlags(kTestControlFlagsFixedFunction, true, true, true);
  };
  tests_[kTestControlFlagsShader] = [this]() { TestControlFlags(kTestControlFlagsShader, false, true, true); };

  tests_[kTestControlFlagsLightOffFixedFunction] = [this]() {
    TestControlFlags(kTestControlFlagsLightOffFixedFunction, true, false, false);
  };
  tests_[kTestControlLightOffFlagsShader] = [this]() {
    TestControlFlags(kTestControlLightOffFlagsShader, false, false, false);
  };

  for (auto& test_case : kSpecularParamSets) {
    std::string name = "SpecParams_FF_";
    name += test_case.name;

    tests_[name] = [this, name, &test_case]() { TestSpecularParams(name, test_case.params); };
  }

  for (auto normal_length : {0.972f, 0.973f, 1.f, 1.008f, 1.009f}) {
    std::string name = "NonUnitNormal_";
    char buf[16];
    snprintf(buf, sizeof(buf), "%.3f", normal_length);
    name += buf;

    tests_[name] = [this, name, normal_length]() { TestNonUnitNormals(name, normal_length); };
  }

  tests_[kTestHalfVectorAttenuation] = [this]() { TestHalfVectorAttenuation(); };
  tests_[kTestLimits] = [this]() { TestLimits(); };
}

void SpecularTests::CreateGeometry() {
  // SET_COLOR_MATERIAL below causes per-vertex diffuse color to be ignored entirely.
  vector_t diffuse{0.f, 0.f, 0.0f, 0.75f};

  // However:
  // 1) the alpha from the specular value is added to the material alpha.
  // 2) the color is added to the computed vertex color if SEPARATE_SPECULAR is OFF
  vector_t specular{0.f, 0.4, 0.f, 0.25f};

  auto construct_model = [this](ModelBuilder& model, std::shared_ptr<VertexBuffer>& vertex_buffer) {
    vertex_buffer = host_.AllocateVertexBuffer(model.GetVertexCount());
    model.PopulateVertexBuffer(vertex_buffer);
  };

  {
    auto model = LightControlTestMeshConeModel(diffuse, specular);
    construct_model(model, vertex_buffer_cone_);
  }
  {
    auto model = LightControlTestMeshCylinderModel(diffuse, specular);
    construct_model(model, vertex_buffer_cylinder_);
  }
  {
    auto model = LightControlTestMeshSphereModel(diffuse, specular);
    construct_model(model, vertex_buffer_sphere_);
  }
  {
    auto model = LightControlTestMeshSuzanneModel(diffuse, specular);
    construct_model(model, vertex_buffer_suzanne_);
  }
  {
    auto model = LightControlTestMeshTorusModel(diffuse, specular);
    construct_model(model, vertex_buffer_torus_);
  }
}

void SpecularTests::Initialize() {
  TestSuite::Initialize();

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);

    Pushbuffer::Push3F(NV097_SET_SCENE_AMBIENT_COLOR, kSceneAmbientColor);

    Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
    Pushbuffer::Push(NV097_SET_MATERIAL_EMISSION, 0x0, 0x0, 0x0);
    Pushbuffer::PushF(NV097_SET_MATERIAL_ALPHA, 0.75f);  // Only affects the diffuse channel alpha.
    Pushbuffer::End();
  }

  // Setup pixel shader to just utilize specular component.
  host_.SetCombinerControl(1);
  host_.SetInputColorCombiner(0, TestHost::SRC_SPECULAR, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  host_.SetInputAlphaCombiner(0, TestHost::SRC_SPECULAR, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  host_.SetOutputColorCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);
  host_.SetOutputAlphaCombiner(0, TestHost::DST_DISCARD, TestHost::DST_DISCARD, TestHost::DST_R0);

  host_.SetFinalCombiner0Just(TestHost::SRC_R0);
  host_.SetFinalCombiner1(TestHost::SRC_ZERO, false, false, TestHost::SRC_ZERO, false, false, TestHost::SRC_R0, true,
                          false, /*specular_add_invert_r0*/ false, /* specular_add_invert_v1*/ false,
                          /* specular_clamp */ true);

  CreateGeometry();
}

void SpecularTests::Deinitialize() {
  vertex_buffer_cone_.reset();
  vertex_buffer_cylinder_.reset();
  vertex_buffer_sphere_.reset();
  vertex_buffer_suzanne_.reset();
  vertex_buffer_torus_.reset();
}

static std::shared_ptr<PerspectiveVertexShader> SetupVertexShader(TestHost& host) {
  // Use a custom shader that approximates the interesting lighting portions of the fixed function pipeline.
  float depth_buffer_max_value = host.GetMaxDepthBufferValue();
  auto shader =
      std::make_shared<PerspectiveVertexShaderNoLighting>(host.GetFramebufferWidth(), host.GetFramebufferHeight(), 0.0f,
                                                          depth_buffer_max_value, M_PI * 0.25f, 1.0f, 200.0f);
  vector_t camera_position = {0.0f, 0.0f, -7.0f, 1.0f};
  vector_t camera_look_at = {0.0f, 0.0f, 0.0f, 1.0f};
  shader->LookAt(camera_position, camera_look_at);

  host.SetVertexShaderProgram(shader);

  return shader;
}

void SpecularTests::TestControlFlags(const std::string& name, bool use_fixed_function, bool enable_lighting,
                                     bool enable_light) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  std::shared_ptr<PerspectiveVertexShader> shader;
  if (use_fixed_function) {
    host_.SetVertexShaderProgram(nullptr);
  } else {
    shader = SetupVertexShader(host_);
  }

  host_.PrepareDraw(0xFE323232);

  host_.DrawCheckerboardUnproject(kCheckerboardA, kCheckerboardB, 14);

  uint32_t light_mode_bitvector = 0;
  if (enable_light) {
    {
      auto light = DirectionalLight(0, kDirectionalLightDir);
      light.SetAmbient(kDirectionalLightAmbientColor);
      light.SetDiffuse(kDirectionalLightDiffuseColor);
      light.SetSpecular(kDirectionalLightSpecularColor);

      vector_t eye{0.0f, 0.0f, -7.0f, 1.0f};
      vector_t at{0.0f, 0.0f, 0.0f, 1.0f};

      vector_t look_dir{0.f, 0.f, 0.f, 1.f};
      VectorSubtractVector(at, eye, look_dir);
      VectorNormalize(look_dir);
      light.Commit(host_, look_dir);

      light_mode_bitvector |= light.light_enable_mask();
    }
  }

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, enable_lighting);
    Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, light_mode_bitvector);

    // Pow 16
    const float specular_params[]{-0.803673, -2.7813, 2.97762, -0.64766, -2.36199, 2.71433};
    for (uint32_t i = 0, offset = 0; i < 6; ++i, offset += 4) {
      Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + offset, specular_params[i]);
    }
    Pushbuffer::End();
  }

  const auto fb_width = host_.GetFramebufferWidthF();
  const auto fb_height = host_.GetFramebufferHeightF();

  const auto quad_spacing = 15.f;
  const auto quad_width = fb_width / 6.f;
  const auto quad_height = fb_height / 6.f;
  static constexpr auto quad_z = 1.f;
  static constexpr auto quad_w = 1.f;

  auto unproject = [this, shader](vector_t& world_point, float x, float y) {
    vector_t screen_point{x, y, quad_z, quad_w};
    if (shader) {
      shader->UnprojectPoint(world_point, screen_point);
    } else {
      host_.UnprojectPoint(world_point, screen_point);
    }
  };

  auto draw_quad = [this, quad_width, quad_height, unproject](float left, float top) {
    const auto right = left + quad_width;
    const auto bottom = top + quad_height;

    host_.Begin(TestHost::PRIMITIVE_QUADS);

    vector_t world_point{0.f, 0.f, 0.f, 1.f};

    host_.SetDiffuse(kDiffuseUL);
    host_.SetSpecular(kSpecularUL);
    host_.SetNormal(-0.099014754297667f, -0.099014754297667, -0.990147542976674f);
    host_.SetTexCoord0(0.f, 0.f);
    unproject(world_point, left, top);
    host_.SetVertex(world_point);

    host_.SetDiffuse(kDiffuseUR);
    host_.SetSpecular(kSpecularUR);
    host_.SetNormal(0.099014754297667f, -0.099014754297667, -0.990147542976674f);
    host_.SetTexCoord0(1.f, 0.f);
    unproject(world_point, right, top);
    host_.SetVertex(world_point);

    host_.SetDiffuse(kDiffuseLR);
    host_.SetSpecular(kSpecularLR);
    host_.SetNormal(0.099014754297667f, 0.099014754297667, -0.990147542976674f);
    host_.SetTexCoord0(1.f, 1.f);
    unproject(world_point, right, bottom);
    host_.SetVertex(world_point);

    host_.SetDiffuse(kDiffuseLL);
    host_.SetSpecular(kSpecularLL);
    host_.SetNormal(-0.099014754297667f, 0.099014754297667, -0.990147542976674f);
    host_.SetTexCoord0(0.f, 1.f);
    unproject(world_point, left, bottom);
    host_.SetVertex(world_point);

    host_.End();
  };

  auto draw_row = [this, quad_width, quad_spacing, draw_quad](float top) {
    auto left = quad_width;
    const auto inc_x = quad_width + quad_spacing;

    // Separate specular + alpha from material.
    {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR |
                                                    NV097_SET_LIGHT_CONTROL_V_ALPHA_FROM_MATERIAL_SPECULAR);
      Pushbuffer::End();
    }
    draw_quad(left, top);
    host_.PBKitBusyWait();
    left += inc_x;

    // Separate specular
    {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR);
      Pushbuffer::End();
    }
    draw_quad(left, top);
    host_.PBKitBusyWait();
    left += inc_x;

    // Alpha from material
    {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_ALPHA_FROM_MATERIAL_SPECULAR);
      Pushbuffer::End();
    }
    draw_quad(left, top);
    host_.PBKitBusyWait();
    left += inc_x;

    // None
    {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, 0);
      Pushbuffer::End();
    }
    draw_quad(left, top);
    host_.PBKitBusyWait();
  };

  // Specular disabled row

  auto top = quad_height + 15.f;
  const auto inc_y = quad_height + quad_spacing;

  host_.SetInputColorCombiner(0, TestHost::SRC_SPECULAR, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  host_.SetInputAlphaCombiner(0, TestHost::SRC_SPECULAR, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, false);
    Pushbuffer::End();
  }
  draw_row(top);
  top += inc_y;

  host_.SetInputColorCombiner(0, TestHost::SRC_DIFFUSE, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  host_.SetInputAlphaCombiner(0, TestHost::SRC_DIFFUSE, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  draw_row(top);
  top += inc_y;

  // Specular enabled row
  host_.SetInputColorCombiner(0, TestHost::SRC_SPECULAR, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  host_.SetInputAlphaCombiner(0, TestHost::SRC_SPECULAR, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);
    Pushbuffer::End();
  }
  draw_row(top);
  top += inc_y;

  host_.SetInputColorCombiner(0, TestHost::SRC_DIFFUSE, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  host_.SetInputAlphaCombiner(0, TestHost::SRC_DIFFUSE, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  draw_row(top);

  pb_print("%s\n", name.c_str());
  pb_printat(4, 0, "SPEC_EN=F");
  pb_printat(1, 10, "SEP_SPEC");
  pb_printat(2, 10, "ALPHA_MAT");
  pb_printat(1, 22, "SEP_SPEC");
  pb_printat(2, 34, "ALPHA_MAT");
  pb_printat(13, 0, "SPEC_EN=T");
  pb_draw_text_screen();

  FinishDraw(name);
}

void SpecularTests::TestSpecularParams(const std::string& name, const float* specular_params) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  std::shared_ptr<PerspectiveVertexShader> shader;
  host_.SetVertexShaderProgram(nullptr);

  host_.PrepareDraw(0xFE313131);
  host_.DrawCheckerboardUnproject(kCheckerboardA, kCheckerboardB, 20);

  host_.SetInputColorCombiner(0, TestHost::SRC_SPECULAR, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  host_.SetInputAlphaCombiner(0, TestHost::SRC_SPECULAR, true, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  {
    uint32_t light_mode_bitvector = 0;
    {
      auto light = DirectionalLight(0, kDirectionalLightDir);
      light.SetAmbient(kDirectionalLightAmbientColor);
      light.SetDiffuse(kDirectionalLightDiffuseColor);
      light.SetSpecular(kDirectionalLightSpecularColor);

      vector_t eye{0.0f, 0.0f, -7.0f, 1.0f};
      vector_t at{0.0f, 0.0f, 0.0f, 1.0f};

      vector_t look_dir{0.f, 0.f, 0.f, 1.f};
      VectorSubtractVector(at, eye, look_dir);
      VectorNormalize(look_dir);
      light.Commit(host_, look_dir);

      light_mode_bitvector |= light.light_enable_mask();
    }

    {
      vector_t position{1.5f, 1.f, -2.5f, 1.f};
      static constexpr auto kRange = 4.f;
      static constexpr auto kAttenuationConstant = 0.025f;
      static constexpr auto kAttentuationLinear = 0.15f;
      static constexpr auto kAttenuationQuadratic = 0.02f;
      auto light = PointLight(1, position, kRange, kAttenuationConstant, kAttentuationLinear, kAttenuationQuadratic);

      light.SetAmbient(kPointLightAmbientColor);
      light.SetDiffuse(kPointLightDiffuseColor);
      light.SetSpecular(kPointLightSpecularColor);
      light.Commit(host_);

      light_mode_bitvector |= light.light_enable_mask();
    }

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, true);
    Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);

    static constexpr vector_t kBrightAmbientColor{0.1f, 0.1f, 0.1f, 0.f};
    Pushbuffer::Push3F(NV097_SET_SCENE_AMBIENT_COLOR, kBrightAmbientColor);

    Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
    Pushbuffer::Push(NV097_SET_MATERIAL_EMISSION, 0x0, 0x0, 0x0);
    Pushbuffer::PushF(NV097_SET_MATERIAL_ALPHA, 0.75f);

    Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR);

    for (uint32_t i = 0, offset = 0; i < 6; ++i, offset += 4) {
      Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + offset, specular_params[i]);
    }

    Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, light_mode_bitvector);

    Pushbuffer::End();
  }

  for (auto& vb : {
           vertex_buffer_cone_,
           vertex_buffer_cylinder_,
           vertex_buffer_sphere_,
           vertex_buffer_suzanne_,
           vertex_buffer_torus_,
       }) {
    host_.SetVertexBuffer(vb);
    host_.DrawArrays(TestHost::POSITION | TestHost::NORMAL | TestHost::DIFFUSE | TestHost::SPECULAR);
  }

  pb_print("%s\n", name.c_str());
  for (auto i = 0; i < 6; ++i) {
    pb_print_with_floats("%f\n", specular_params[i]);
  }
  pb_draw_text_screen();
  FinishDraw(name);
}

void SpecularTests::TestNonUnitNormals(const std::string& name, float normal_length) {
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host_.SetVertexShaderProgram(nullptr);

  host_.PrepareDraw(0xFE323232);
  host_.DrawCheckerboardUnproject(kCheckerboardA, kCheckerboardC, 14);

  {
    vector_t light_direction{0.f, 0.f, 1.f, 1.f};
    auto light = DirectionalLight(0, light_direction);
    vector_t eye{0.0f, 0.0f, -7.0f, 1.0f};
    vector_t at{0.0f, 0.0f, 0.0f, 1.0f};

    vector_t look_dir{0.f, 0.f, 0.f, 1.f};
    VectorSubtractVector(at, eye, look_dir);
    VectorNormalize(look_dir);
    light.Commit(host_, look_dir);

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, light.light_enable_mask());
    Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR |
                                                  NV097_SET_LIGHT_CONTROL_V_LOCALEYE |
                                                  NV097_SET_LIGHT_CONTROL_V_ALPHA_FROM_MATERIAL_SPECULAR);
    Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, true);
    Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);
    Pushbuffer::PushF(NV097_SET_MATERIAL_ALPHA, 1.f);
    Pushbuffer::PushF(NV097_SET_SCENE_AMBIENT_COLOR, 0.f, 0.f, 0.f);
    Pushbuffer::PushF(NV097_SET_LIGHT_AMBIENT_COLOR, 0.f, 0.f, 0.f);
    Pushbuffer::PushF(NV097_SET_LIGHT_DIFFUSE_COLOR, 1.f, 1.f, 1.f);
    Pushbuffer::PushF(NV097_SET_LIGHT_SPECULAR_COLOR, 1.f, 1.f, 1.f);

    // material.Power = 125.0f;
    Pushbuffer::Push(NV097_SET_SPECULAR_PARAMS,
                     0xBF78DF9C,  // -0.972162
                     0xC04D3531,  // -3.20637
                     0x404EFD4A   // 3.23421
    );
    Pushbuffer::Push(NV097_SET_SPECULAR_PARAMS + 0x0C,
                     0xBF71F52E,  // -0.945147
                     0xC048FA21,  // -3.14027
                     0x404C7CD6   // 3.19512
    );

    Pushbuffer::End();
  }

  auto unproject = [this](vector_t& world_point, float x, float y) {
    vector_t screen_point{x, y, 0.f, 1.f};
    host_.UnprojectPoint(world_point, screen_point, 0.f);
  };

  auto set_normal = [this, normal_length](float x, float y, float z) {
    vector_t normal{x, y, z, 1.f};
    ScalarMultVector(normal, normal_length);
    host_.SetNormal(normal);
  };

  host_.SetInputColorCombiner(0, TestHost::SRC_SPECULAR, false, TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO,
                              false, TestHost::MAP_UNSIGNED_INVERT);

  host_.SetInputAlphaCombiner(0, TestHost::SRC_ZERO, true, TestHost::MAP_UNSIGNED_INVERT, TestHost::SRC_ZERO, false,
                              TestHost::MAP_UNSIGNED_INVERT);

  host_.Begin(TestHost::PRIMITIVE_TRIANGLE_FAN);

  vector_t world_point{0.f, 0.f, 0.f, 1.f};

  const auto fb_width = host_.GetFramebufferWidthF();
  const auto fb_height = host_.GetFramebufferHeightF();
  const float cx = floorf(fb_width * 0.5f);
  const float cy = floorf(fb_height * 0.5f);

  set_normal(0.f, 0.f, -1.f);
  unproject(world_point, cx, cy);
  host_.SetVertex(world_point);

  static constexpr auto kNumSegments = 64;
  static constexpr auto kRadius = 128.f;
  float angle_increment = (2.f * M_PI) / static_cast<float>(kNumSegments);

  for (int i = 0; i <= kNumSegments; ++i) {
    auto current_angle = static_cast<float>(i % kNumSegments) * angle_increment;
    auto x = cx + kRadius * cosf(current_angle);
    auto y = cy + kRadius * sinf(current_angle);
    unproject(world_point, x, y);

    vector_t normal{-world_point[0], -world_point[1], -3.f, 1.f};
    VectorNormalize(normal);
    set_normal(normal[0], normal[1], normal[2]);
    host_.SetVertex(world_point);
  }

  host_.End();

  pb_print("%s\n", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}

static constexpr uint32_t kReadbackBackground = 0xFF2A1060;
static constexpr float kReadbackLeft = 40.f;
static constexpr float kReadbackTop = 40.f;
static constexpr float kReadbackSize = 16.f;
static constexpr float kReadbackSpacing = 24.f;

//! Prepares fixed function drawing in screen coordinates where every vertex is lit as if it were at (0, 0, -1), with
//! the eye at the origin. Light 0 through 7 colors and enable mask are left to the caller.
static void BeginReadback(TestHost& host) {
  host.SetVertexShaderProgram(nullptr);
  matrix4_t identity;
  MatrixSetIdentity(identity);
  host.SetFixedFunctionModelViewMatrix(identity);
  host.SetFixedFunctionProjectionMatrix(identity);
  host.SetViewportOffset(0.f, 0.f, 0.f, 0.f);

  host.PrepareDraw(kReadbackBackground);

  host.SetInputAlphaCombiner(0, TestHost::SRC_ZERO, true, TestHost::MAP_UNSIGNED_INVERT, TestHost::SRC_ZERO, false,
                             TestHost::MAP_UNSIGNED_INVERT);

  Pushbuffer::Begin();
  // The composite matrix set above still positions the vertices on screen, this only affects lighting.
  Pushbuffer::PushF(NV097_SET_MODEL_VIEW_MATRIX + 0x00, 0.f, 0.f, 0.f, 0.f);
  Pushbuffer::PushF(NV097_SET_MODEL_VIEW_MATRIX + 0x10, 0.f, 0.f, 0.f, 0.f);
  Pushbuffer::PushF(NV097_SET_MODEL_VIEW_MATRIX + 0x20, 0.f, 0.f, 0.f, -1.f);
  Pushbuffer::PushF(NV097_SET_MODEL_VIEW_MATRIX + 0x30, 0.f, 0.f, 0.f, 1.f);
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_NORMALIZATION_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LIGHT_TWO_SIDE_ENABLE, false);
  Pushbuffer::PushF(NV097_SET_EYE_POSITION, 0.f, 0.f, 0.f, 1.f);
  Pushbuffer::PushF(NV097_SET_EYE_DIRECTION, 0.f, 0.f, 0.f);
  Pushbuffer::Push(NV097_SET_COLOR_MATERIAL, NV097_SET_COLOR_MATERIAL_ALL_FROM_MATERIAL);
  Pushbuffer::PushF(NV097_SET_SCENE_AMBIENT_COLOR, 0.f, 0.f, 0.f);
  Pushbuffer::PushF(NV097_SET_MATERIAL_EMISSION, 0.f, 0.f, 0.f);
  Pushbuffer::PushF(NV097_SET_MATERIAL_ALPHA, 1.f);
  Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR);
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, true);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);
  Pushbuffer::End();
}

//! Draws one readback cell showing the specular or diffuse color of the given normal.
static void DrawReadbackCell(TestHost& host, uint32_t row, uint32_t column, const float* normal, bool diffuse) {
  host.SetInputColorCombiner(0, diffuse ? TestHost::SRC_DIFFUSE : TestHost::SRC_SPECULAR, false,
                             TestHost::MAP_UNSIGNED_IDENTITY, TestHost::SRC_ZERO, false, TestHost::MAP_UNSIGNED_INVERT);
  const float left = kReadbackLeft + static_cast<float>(column) * kReadbackSpacing;
  const float top = kReadbackTop + static_cast<float>(row) * kReadbackSpacing;
  host.Begin(TestHost::PRIMITIVE_QUADS);
  host.SetNormal(normal[0], normal[1], normal[2]);
  host.SetVertex(left, top, 0.f, 1.f);
  host.SetVertex(left + kReadbackSize, top, 0.f, 1.f);
  host.SetVertex(left + kReadbackSize, top + kReadbackSize, 0.f, 1.f);
  host.SetVertex(left, top + kReadbackSize, 0.f, 1.f);
  host.End();
}

//! Returns the red component at the center of the given readback cell. The GPU must be idle.
static uint32_t ReadCell(uint32_t row, uint32_t column) {
  auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  const auto x =
      static_cast<uint32_t>(kReadbackLeft + static_cast<float>(column) * kReadbackSpacing + kReadbackSize * 0.5f);
  const auto y =
      static_cast<uint32_t>(kReadbackTop + static_cast<float>(row) * kReadbackSpacing + kReadbackSize * 0.5f);
  return (fb[y * pitch_pixels + x] >> 16) & 0xFF;
}

//! Restores the state changed for readback and clears the screen for the result table.
static void EndReadback(TestHost& host) {
  // Defaults from TestSuite::Initialize.
  static constexpr float kDefaultSpecularParams[]{-0.803673f, -2.7813f, 2.97762f, -0.64766f, -2.36199f, 2.71433f};
  Pushbuffer::Begin();
  for (uint32_t i = 0; i < 6; ++i) {
    Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + i * 4, kDefaultSpecularParams[i]);
  }
  Pushbuffer::PushF(NV097_SET_EYE_DIRECTION, 0.f, 0.f, 0.f);
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, false);
  Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_OFF);
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::End();
  host.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host.PrepareDraw(kReadbackBackground);
}

void SpecularTests::TestHalfVectorAttenuation() {
  static constexpr float kHalf[] = {0.9f, 0.6f, 0.35f};
  static constexpr float kAttenuation[] = {0.2f, 0.15f, 0.45f};

  enum Write {
    NONE,
    HALF,
    ATTENUATION,
    ATTENUATION_0,
    ATTENUATION_1,
    ATTENUATION_2,
    OTHERS,
    ATTENUATION_NEXT_LIGHT,
  };
  struct Row {
    const char* label;
    uint32_t light;
    Write writes[3];
  };
  static constexpr Row kRows[] = {
      {"0 HALF", 0, {HALF, NONE}},
      {"0 HALF, ATTEN", 0, {HALF, ATTENUATION}},
      {"0 ATTEN, HALF", 0, {ATTENUATION, HALF}},
      {"0 HALF, ATTEN[0]", 0, {HALF, ATTENUATION_0}},
      {"0 HALF, ATTEN[1]", 0, {HALF, ATTENUATION_1}},
      {"0 HALF, ATTEN[2]", 0, {HALF, ATTENUATION_2}},
      {"0 HALF, ATTEN[1], [2]", 0, {HALF, ATTENUATION_1, ATTENUATION_2}},
      {"0 HALF, others", 0, {HALF, OTHERS}},
      {"0 HALF, light 1 ATTEN", 0, {HALF, ATTENUATION_NEXT_LIGHT}},
      {"1 HALF, ATTEN", 1, {HALF, ATTENUATION}},
      {"1 ATTEN, HALF", 1, {ATTENUATION, HALF}},
      {"7 HALF, ATTEN", 7, {HALF, ATTENUATION}},
      {"7 ATTEN, HALF", 7, {ATTENUATION, HALF}},
  };
  static constexpr uint32_t kNumRows = sizeof(kRows) / sizeof(kRows[0]);
  static constexpr float kAxes[3][3] = {{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}};

  BeginReadback(host_);

  // The specular value is N.H.
  Pushbuffer::Begin();
  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS, 0.f, 0.f, 1.f);
  Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + 0x0C, 0.f, 0.f, 1.f);
  Pushbuffer::End();

  for (uint32_t r = 0; r < kNumRows; ++r) {
    const auto& row = kRows[r];
    const uint32_t light = row.light;
    Pushbuffer::Begin();
    Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_AMBIENT_COLOR), 0.f, 0.f, 0.f);
    Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_DIFFUSE_COLOR), 1.f, 1.f, 1.f);
    Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_SPECULAR_COLOR), 1.f, 1.f, 1.f);
    // Start from the same values in every row.
    Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_INFINITE_HALF_VECTOR), 1.f, 1.f, 1.f);
    Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_ATTENUATION), 1.f, 1.f, 1.f);

    for (auto write : row.writes) {
      switch (write) {
        case NONE:
          break;
        case HALF:
          Pushbuffer::Push3F(SET_LIGHT(light, NV097_SET_LIGHT_INFINITE_HALF_VECTOR), kHalf);
          break;
        case ATTENUATION:
          Pushbuffer::Push3F(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_ATTENUATION), kAttenuation);
          break;
        case ATTENUATION_0:
          Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_ATTENUATION) + 0, kAttenuation[0]);
          break;
        case ATTENUATION_1:
          Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_ATTENUATION) + 4, kAttenuation[1]);
          break;
        case ATTENUATION_2:
          Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_ATTENUATION) + 8, kAttenuation[2]);
          break;
        case OTHERS:
          Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_RANGE), 50.f);
          Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_SPOT_FALLOFF), 0.25f, 0.25f, 0.25f);
          Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_SPOT_DIRECTION), 0.25f, 0.25f, 0.25f, 0.25f);
          Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_POSITION), 0.25f, 0.25f, 0.25f);
          Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_INFINITE_DIRECTION), 0.25f, 0.25f, 0.25f);
          break;
        case ATTENUATION_NEXT_LIGHT:
          Pushbuffer::Push3F(SET_LIGHT(light + 1, NV097_SET_LIGHT_LOCAL_ATTENUATION), kAttenuation);
          break;
      }
    }

    // As an infinite light: N.H for each axis is the half vector in use.
    Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_RANGE), 1e30f);
    Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_INFINITE_DIRECTION), 0.5f, 0.5f, 0.5f);
    Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, LIGHT_MODE(light, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_INFINITE));
    Pushbuffer::End();
    for (uint32_t i = 0; i < 3; ++i) {
      DrawReadbackCell(host_, r, i, kAxes[i], false);
    }

    // As a point light at a distance of 2 with N.L = 1: diffuse is 1 / (a0 + 2 * a1 + 4 * a2).
    Pushbuffer::Begin();
    Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_RANGE), 1000.f);
    Pushbuffer::PushF(SET_LIGHT(light, NV097_SET_LIGHT_LOCAL_POSITION), 0.f, 0.f, 1.f);
    Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, LIGHT_MODE(light, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_LOCAL));
    Pushbuffer::End();
    DrawReadbackCell(host_, r, 3, kAxes[2], true);
  }
  host_.PBKitBusyWait();

  uint32_t values[kNumRows][4];
  for (uint32_t r = 0; r < kNumRows; ++r) {
    for (uint32_t c = 0; c < 4; ++c) {
      values[r][c] = ReadCell(r, c);
    }
  }

  EndReadback(host_);
  pb_print("%s\n", kTestHalfVectorAttenuation);
  pb_printat(1, 0, "HALF 0.9 0.6 0.35, ATTEN 0.2 0.15 0.45");
  pb_printat(2, 0, "Light, writes");
  pb_printat(2, 26, "Infinite N.H");
  pb_printat(2, 42, "Point 1/att");
  for (uint32_t r = 0; r < kNumRows; ++r) {
    const int text_row = 3 + static_cast<int>(r);
    pb_printat(text_row, 0, "%s", kRows[r].label);
    pb_printat(text_row, 26, "%02X %02X %02X", values[r][0], values[r][1], values[r][2]);
    pb_printat(text_row, 42, "%02X", values[r][3]);
  }
  pb_draw_text_screen();
  FinishDraw(kTestHalfVectorAttenuation);
}

void SpecularTests::TestLimits() {
  struct Row {
    const char* label;
    bool point_light;
    float params[6];
    float l[3];  // Direction to the light, or position of the point light.
    float h[3];  // normalize(L + (0, 0, 1)), or the eye direction for point lights.
    float n[3];
  };
#define CURVE_PARAMS {1.f, 0.f, 1.f, 2.f, 0.f, 2.f}
#define EYE_PARAMS {0.f, 0.f, 4.f, 0.f, 0.f, 1.f}
#define EYE_POSITION {0.6f, 0.f, -0.2f}
#define Z_AXIS {0.f, 0.f, 1.f}
  static constexpr Row kRows[] = {
      {"N.L 0.5   N.H 0.5", false, CURVE_PARAMS, Z_AXIS, Z_AXIS, {0.f, 0.f, 0.5f}},
      {"N.L 0     N.H 0", false, CURVE_PARAMS, Z_AXIS, Z_AXIS, {1.f, 0.f, 0.f}},
      {"N.L 0     N.H 0.71", false, CURVE_PARAMS, {1.f, 0.f, 0.f}, {0.70710678f, 0.f, 0.70710678f}, Z_AXIS},
      {"N.L 0.47  N.H -0.44", false, CURVE_PARAMS, {0.96f, 0.f, -0.28f}, {0.8f, 0.f, 0.6f}, {0.2f, 0.f, -1.f}},
      {"N.L -0.28 N.H 0.6", false, CURVE_PARAMS, {0.96f, 0.f, -0.28f}, {0.8f, 0.f, 0.6f}, Z_AXIS},
      {"num < 0", false, {-1.4f, 0.f, 0.5f, -1.4f, 0.f, 0.5f}, Z_AXIS, Z_AXIS, Z_AXIS},
      {"den < 0", false, {0.f, -1.f, 0.2f, 0.f, -1.f, 0.2f}, Z_AXIS, Z_AXIS, Z_AXIS},
      {"num, den < 0", false, {-1.4f, -1.f, 0.2f, -1.4f, -1.f, 0.2f}, Z_AXIS, Z_AXIS, Z_AXIS},
      {"eye 0 0 0", true, EYE_PARAMS, EYE_POSITION, {0.f, 0.f, 0.f}, Z_AXIS},
      {"eye 0 0 1", true, EYE_PARAMS, EYE_POSITION, {0.f, 0.f, 1.f}, Z_AXIS},
      {"eye 0 0 0.5", true, EYE_PARAMS, EYE_POSITION, {0.f, 0.f, 0.5f}, Z_AXIS},
      {"eye 0 0.6 0.8", true, EYE_PARAMS, EYE_POSITION, {0.f, 0.6f, 0.8f}, Z_AXIS},
      {"eye 0 0 -2", true, EYE_PARAMS, EYE_POSITION, {0.f, 0.f, -2.f}, Z_AXIS},
  };
#undef CURVE_PARAMS
#undef EYE_PARAMS
#undef EYE_POSITION
#undef Z_AXIS
  static constexpr uint32_t kNumRows = sizeof(kRows) / sizeof(kRows[0]);

  BeginReadback(host_);

  Pushbuffer::Begin();
  Pushbuffer::PushF(NV097_SET_LIGHT_AMBIENT_COLOR, 0.f, 0.f, 0.f);
  Pushbuffer::PushF(NV097_SET_LIGHT_DIFFUSE_COLOR, 0.f, 0.f, 0.f);
  Pushbuffer::PushF(NV097_SET_LIGHT_SPECULAR_COLOR, 0.45f, 0.45f, 0.45f);
  Pushbuffer::End();

  for (uint32_t r = 0; r < kNumRows; ++r) {
    const auto& row = kRows[r];
    Pushbuffer::Begin();
    for (uint32_t i = 0; i < 6; ++i) {
      Pushbuffer::PushF(NV097_SET_SPECULAR_PARAMS + i * 4, row.params[i]);
    }
    if (row.point_light) {
      Pushbuffer::Push3F(NV097_SET_EYE_DIRECTION, row.h);
      Pushbuffer::PushF(NV097_SET_LIGHT_LOCAL_RANGE, 1000.f);
      Pushbuffer::Push3F(NV097_SET_LIGHT_LOCAL_POSITION, row.l);
      Pushbuffer::PushF(NV097_SET_LIGHT_LOCAL_ATTENUATION, 1.f, 0.f, 0.f);
      Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_LOCAL);
    } else {
      Pushbuffer::PushF(NV097_SET_LIGHT_LOCAL_RANGE, 1e30f);
      Pushbuffer::Push3F(NV097_SET_LIGHT_INFINITE_HALF_VECTOR, row.h);
      Pushbuffer::Push3F(NV097_SET_LIGHT_INFINITE_DIRECTION, row.l);
      Pushbuffer::Push(NV097_SET_LIGHT_ENABLE_MASK, NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_INFINITE);
    }
    Pushbuffer::End();

    for (uint32_t local_eye = 0; local_eye < 2; ++local_eye) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_SET_LIGHT_CONTROL, NV097_SET_LIGHT_CONTROL_V_SEPARATE_SPECULAR |
                                                    (local_eye ? NV097_SET_LIGHT_CONTROL_V_LOCALEYE : 0));
      Pushbuffer::End();
      DrawReadbackCell(host_, r, local_eye, row.n, false);
    }
  }
  host_.PBKitBusyWait();

  uint32_t values[kNumRows][2];
  for (uint32_t r = 0; r < kNumRows; ++r) {
    values[r][0] = ReadCell(r, 0);
    values[r][1] = ReadCell(r, 1);
  }

  EndReadback(host_);
  pb_print("%s: specular x 0.45\n", kTestLimits);
  pb_printat(1, 26, "LOCALEYE");
  pb_printat(2, 26, "off");
  pb_printat(2, 32, "on");
  for (uint32_t r = 0; r < kNumRows; ++r) {
    const int text_row = 3 + static_cast<int>(r);
    pb_printat(text_row, 0, "%s%s", kRows[r].point_light ? "Point " : "", kRows[r].label);
    pb_printat(text_row, 26, "%02X", values[r][0]);
    pb_printat(text_row, 32, "%02X", values[r][1]);
  }
  pb_draw_text_screen();
  FinishDraw(kTestLimits);
}
