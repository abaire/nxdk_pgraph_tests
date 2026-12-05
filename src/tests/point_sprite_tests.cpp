#include "point_sprite_tests.h"

#include "shaders/passthrough_vertex_shader.h"
#include "shaders/perspective_vertex_shader_no_lighting.h"
#include "test_host.h"
#include "texture_generator.h"
#include "xbox-swizzle/swizzle.h"
#include "xbox_math_vector.h"

static constexpr char kAlphaTestTest[] = "AlphaTest";
static constexpr char kAlphaMaskTest[] = "AlphaMask";
static constexpr char kPolygonModePointTest[] = "PolygonMode_Point";
static constexpr char kLinearTextureTest[] = "LinearTexture";
static constexpr char kAntiAliasedSurfaceTest[] = "AntiAliasedSurface";

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc AlphaTest
 *   Basic test of POINT_SMOOTH_ENABLE true behavior. Renders a textured point, then the same point with the color
 *   combiner set to just diffuse, then the same pair again with point scaling enabled. The second row is the same
 *   rendering with alpha testing enabled.
 *
 * @tc AlphaMask_FF
 *   Tests point sprite alpha masking behavior using the fixed function pipeline matching hardware usage where diffuse
 *   RGB (black) is passed through, diffuse alpha is modulated with texture alpha on stage 3, and alpha testing
 *   (GREATER than 1) is applied with SRC_ALPHA / ONE_MINUS_SRC_ALPHA blending and point smoothing/scaling.
 *
 * @tc AlphaMask_VS
 *   Tests point sprite alpha masking behavior using a perspective vertex shader (programmable pipeline) matching
 *   hardware usage where diffuse RGB (black) is passed through, diffuse alpha is modulated with texture alpha on
 *   stage 3, and alpha testing (GREATER than 1) is applied with SRC_ALPHA / ONE_MINUS_SRC_ALPHA blending and point
 *   smoothing/scaling.
 *
 * @tc PolygonMode_Point
 *   Demonstrates that setting NV097_SET_FRONT_POLYGON_MODE to NV097_SET_FRONT_POLYGON_MODE_V_POINT produces textured
 *   point sprites honoring point smoothing when rendering non-point geometry (e.g. quads/triangles) except for lines.
 *
 * @tc LinearTexture
 *   Renders point sprites using a non-square (64x32) opaque linear (non-swizzled/rect) A8R8G8B8 texture on stage 3,
 *   which would normally require texel-space texture coordinates. The top row renders sprites of 16, 32, and 64
 *   pixels with point params disabled, the second row with point params enabled (which clamps all three to 64px).
 *   The bottom row contains reference quads (not point sprites) sampling the same texture with texel-space (0-64,
 *   0-32; "Linear") and normalized (0-1; "Normalized") texture coordinates to show which addressing mode the
 *   generated point sprite coordinates match.
 *
 * @tc AntiAliasedSurface
 *   Renders textured point sprites into three 96x108 offscreen surfaces using (left to right)
 *   ANTI_ALIASING_CENTER_CORNER_2, ANTI_ALIASING_SQUARE_OFFSET_4, and ANTI_ALIASING_CENTER_1, then displays each
 *   panel at 192x216 with nearest filtering so that every sample of the AA surfaces is visible. Row 1 uses a vertex
 *   program that writes oPts = 8 with point params enabled. Row 2 uses the fixed function pipeline with
 *   SET_POINT_SIZE = 8 and point params disabled. Row 3 uses a vertex program that writes oPts = 8 with point params
 *   disabled and SET_POINT_SIZE = 12. Row 4 uses the fixed function pipeline with point params enabled (A = 1, B = C =
 *   0, max size 8) and SET_POINT_SIZE = 12. The non-AA panel is rendered last to catch stale AA-derived point scaling.
 *
 *   Point size is in pixels regardless of the AA mode, so all three panels are identical on hardware. Rows 1 and 2
 *   produce 8x8 pixel (16x16 on screen) sprites and row 3 produces 12x12 pixel (24x24 on screen) sprites, the
 *   SET_POINT_SIZE value overriding oPts when point params are disabled. Row 4 produces 7x7 pixel (14x14 on screen)
 *   sprites, one pixel smaller than the 8 pixel size range. Every sprite shows the full 2x2 quadrant texture.
 *   Reproduces xemu-project/xemu#3215.
 */
PointSpriteTests::PointSpriteTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Point sprite", config) {
  tests_[kAlphaTestTest] = [this]() { TestAlphaTest(); };
  for (auto use_shader : {false, true}) {
    std::string name = kAlphaMaskTest;
    name += use_shader ? "_VS" : "_FF";
    tests_[name] = [this, use_shader]() { TestAlphaMasking(use_shader); };
  }
  tests_[kPolygonModePointTest] = [this]() { TestPolygonModePoint(); };
  tests_[kLinearTextureTest] = [this]() { TestLinearTexture(); };
  tests_[kAntiAliasedSurfaceTest] = [this]() { TestAntiAliasedSurface(); };
}

void PointSpriteTests::Initialize() {
  TestSuite::Initialize();
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

void PointSpriteTests::TestAlphaTest() {
  static constexpr uint32_t kTextureSize = 64;
  GenerateSwizzledRGBRadialATestPattern(host_.GetTextureMemoryForStage(3), kTextureSize, kTextureSize);

  host_.PrepareDraw(0xFF333333);

  auto &texture_stage = host_.GetTextureStage(3);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  texture_stage.SetEnabled(true);
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  host_.SetupTextureStages();

  host_.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_NONE, TestHost::STAGE_NONE,
                              TestHost::STAGE_2D_PROJECTIVE);

  host_.SetPointSize(64.f);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, true);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_A, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_B, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_C, 2.7125650614578944e-09);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE, 0.9999799728393555);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_1, 0.9999799728393555);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_2, 0.9999799728393555);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_BIAS, -2.0000399672426283e-05);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_MIN_SIZE, 1.9999999494757503e-05);
  Pushbuffer::End();

  static constexpr float kMargin = 180.f;
  static constexpr float kTop = 96.f;
  static constexpr float kSpacing = 96.f;

  host_.SetDiffuse(0xFFFFFFFF);
  host_.SetBlend();

  auto render_row = [this](float left, float top) {
    auto draw_point = [this](float cx, float cy) {
      host_.Begin(TestHost::PRIMITIVE_POINTS);
      vector_t screen_point{cx, cy, 1.f, 1.f};
      vector_t transformed;
      host_.UnprojectPoint(transformed, screen_point);
      VectorCopyVector(screen_point, transformed);
      host_.SetVertex(screen_point);
      host_.End();
    };

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
    Pushbuffer::End();

    // Render a normal textured point sprite.
    {
      host_.SetFinalCombiner0Just(TestHost::SRC_TEX3);
      host_.SetFinalCombiner1Just(TestHost::SRC_TEX3, true);

      draw_point(left, top);
      left += kSpacing;
    }

    // Render the diffuse color with the point sprite texture still enabled but not referenced at all.
    {
      host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
      host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

      draw_point(left, top);
      left += kSpacing;
    }

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, true);
    Pushbuffer::End();
    // Render a normal textured point sprite.
    {
      host_.SetFinalCombiner0Just(TestHost::SRC_TEX3);
      host_.SetFinalCombiner1Just(TestHost::SRC_TEX3, true);

      draw_point(left, top);
      left += kSpacing;
    }

    // Render the diffuse color with the point sprite texture still enabled but not referenced at all.
    {
      host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
      host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

      draw_point(left, top);
      left += kSpacing;
    }
  };

  float top = kTop;
  render_row(kMargin, top);
  top += kSpacing;

  // Enable alpha testing for alpha > 0 and do the same
  host_.SetAlphaFunc(true, NV097_SET_ALPHA_FUNC_V_GREATER);
  host_.SetAlphaReference(0x7F);
  render_row(kMargin, top);

  {
    // Cleanup
    host_.SetAlphaFunc(false);
    host_.SetPointSize(1.f);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
    Pushbuffer::End();
  }
  pb_print("%s\n", kAlphaTestTest);
  pb_printat(3, 0, "No test");
  pb_printat(7, 0, "Test 0x7f");
  pb_draw_text_screen();

  FinishDraw(kAlphaTestTest);
}

static std::shared_ptr<PerspectiveVertexShader> SetupVertexShader(TestHost &host) {
  float depth_buffer_max_value = host.GetMaxDepthBufferValue();
  auto shader = std::make_shared<PerspectiveVertexShaderNoLighting>(
      host.GetFramebufferWidth(), host.GetFramebufferHeight(), 0.f, depth_buffer_max_value, M_PI * 0.25f, 1.f, 200.f);
  shader->SetUseD3DStyleViewport();
  vector_t camera_position = {0.f, 0.f, -7.f, 1.f};
  vector_t camera_look_at = {0.f, 0.f, 0.f, 1.f};
  shader->LookAt(camera_position, camera_look_at);

  return shader;
}

void PointSpriteTests::TestAlphaMasking(bool use_shader) {
  std::string test_name = std::string(kAlphaMaskTest) + (use_shader ? "_VS" : "_FF");

  std::shared_ptr<PerspectiveVertexShader> shader = use_shader ? SetupVertexShader(host_) : nullptr;
  host_.SetVertexShaderProgram(shader);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  static constexpr uint32_t kTextureWidth = 32;
  static constexpr uint32_t kTextureHeight = 32;

  // Generate a 32x32 swizzled texture with black RGB and alpha stripes/gradients.
  {
    uint32_t temp_pixels[kTextureWidth * kTextureHeight];
    auto pixel = &temp_pixels[0];
    for (uint32_t y = 0; y < kTextureHeight; ++y) {
      for (uint32_t x = 0; x < kTextureWidth; ++x) {
        // Vary alpha across both dimensions (e.g. horizontal bands with vertical ramp)
        // producing a rich mix of low, intermediate, and high alpha values.
        auto alpha = static_cast<uint8_t>(((x * 8) ^ (y * 8)) & 0xFF);
        *pixel++ = static_cast<uint32_t>(alpha) << 24;
      }
    }
    swizzle_rect(reinterpret_cast<const uint8_t *>(temp_pixels), kTextureWidth, kTextureHeight,
                 host_.GetTextureMemoryForStage(3), kTextureWidth * 4, 4);
  }

  // Draw against a light background to clearly see the black masking / alpha blend.
  host_.PrepareDraw(0xFFAACCCC);

  auto &texture_stage = host_.GetTextureStage(3);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  texture_stage.SetEnabled(true);
  texture_stage.SetTextureDimensions(kTextureWidth, kTextureHeight);
  texture_stage.SetUWrap(TextureStage::WRAP_CLAMP_TO_EDGE, false);
  texture_stage.SetVWrap(TextureStage::WRAP_CLAMP_TO_EDGE, false);
  texture_stage.SetPWrap(TextureStage::WRAP_REPEAT, false);
  texture_stage.SetFilter(0x1012000);  // Quincunx, BoxLOD0 min/mag

  host_.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_NONE, TestHost::STAGE_NONE,
                              TestHost::STAGE_2D_PROJECTIVE);
  host_.SetupTextureStages();

  host_.ClearInputColorCombiners();
  host_.ClearInputAlphaCombiners();
  host_.ClearOutputColorCombiners();
  host_.ClearOutputAlphaCombiners();

  {
    // Combiner from the start screen of "Triangle Again 2"
    host_.SetCombinerControl(2);

    // Stage 0 Alpha: Diffuse.a * Tex3.a -> R0.a
    host_.SetInputAlphaCombiner(0, TestHost::AlphaInput(TestHost::SRC_DIFFUSE),
                                TestHost::AlphaInput(TestHost::SRC_TEX3));
    host_.SetOutputAlphaCombiner(0, TestHost::DST_R0);

    // Stage 1 Color: Diffuse.rgb * 1 -> R0.rgb
    host_.SetInputColorCombiner(1, TestHost::ColorInput(TestHost::SRC_DIFFUSE), TestHost::OneInput());
    host_.SetOutputColorCombiner(1, TestHost::DST_R0);

    // Final Combiner: R0.rgb, R0.a
    host_.SetFinalCombiner0Just(TestHost::SRC_R0);
    host_.SetFinalCombiner1Just(TestHost::SRC_R0, true);
  }

  // Blend: SRC_ALPHA, ONE_MINUS_SRC_ALPHA
  host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
                 NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_SRC_ALPHA);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, true);
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, true);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_A, 0.0204081628f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_B, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_C, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE, 64.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_1, 64.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_2, 64.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_BIAS, -0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_MIN_SIZE, 0.f);
  Pushbuffer::End();

  // Diffuse: RGB = 0, Alpha = 1.0 (0xFF)
  host_.SetDiffuse(0.f, 0.f, 0.f, 1.f);

  auto unproject = [this, shader, use_shader](vector_t &world_point, float x, float y, float z) {
    vector_t screen_point{x, y, z, 1.f};
    if (!use_shader) {
      host_.UnprojectPoint(world_point, screen_point, z);
    } else {
      shader->UnprojectPoint(world_point, screen_point, z);
    }
  };

  auto draw_point = [this, &unproject, use_shader](float cx, float cy, float point_size) {
    vector_t world_point{0.f, 0.f, 0.f, 1.f};
    unproject(world_point, cx, cy, 1.f);

    if (use_shader) {
      // In programmable shader mode, NV097_SET_POINT_SIZE does not populate v6 (iPts).
      // Vertex attribute v6 must be supplied via a vertex array.
      auto buffer = host_.AllocateVertexBuffer(1);
      auto vertex = buffer->Lock();
      vertex->SetDiffuse(0.f, 0.f, 0.f, 1.f);
      vertex->SetPointSize(point_size);
      vertex->SetPosition(world_point[0], world_point[1], world_point[2], 1.f);
      vertex->SetTexCoord3(0.f, 0.f, 0.f, 1.f);
      buffer->Unlock();

      host_.SetVertexBuffer(buffer);
      host_.DrawArrays(TestHost::POSITION | TestHost::POINT_SIZE | TestHost::DIFFUSE | TestHost::TEXCOORD3,
                       TestHost::PRIMITIVE_POINTS);
      TestHost::PBKitBusyWait();
    } else {
      host_.Begin(TestHost::PRIMITIVE_POINTS);
      host_.SetPointSize(point_size);
      host_.SetVertex(world_point);
      host_.End();
    }
  };

  auto draw_quad = [this, &unproject](float left, float top, float size) {
    const auto right = left + size;
    const auto bottom = top + size;
    const auto world_z = 0.f;
    vector_t world_point{0.f, 0.f, 0.f, 1.f};

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord3(0.f, 0.f);
    unproject(world_point, left, top, world_z);
    host_.SetVertex(world_point);

    host_.SetTexCoord3(1.f, 0.f);
    unproject(world_point, right, top, world_z);
    host_.SetVertex(world_point);

    host_.SetTexCoord3(1.f, 1.f);
    unproject(world_point, right, bottom, world_z);
    host_.SetVertex(world_point);

    host_.SetTexCoord3(0.f, 1.f);
    unproject(world_point, left, bottom, world_z);
    host_.SetVertex(world_point);
    host_.End();
  };

  static constexpr float kColX[4] = {130.f, 250.f, 370.f, 490.f};
  static constexpr float kRowY[3] = {150.f, 250.f, 350.f};
  static constexpr float kSizes[3] = {32.f, 40.f, 48.f};

  for (size_t r = 0; r < 3; ++r) {
    float y = kRowY[r];
    float sz = kSizes[r];

    // Col 0: Alpha test OFF, point sprite
    host_.SetAlphaFunc(false);
    draw_point(kColX[0], y, sz);

    // Col 1: Alpha test GREATER than 1, point sprite
    host_.SetAlphaFunc(true, NV097_SET_ALPHA_FUNC_V_GREATER);
    host_.SetAlphaReference(1);
    draw_point(kColX[1], y, sz);

    // Col 2: Alpha test GREATER than 128, point sprite
    host_.SetAlphaFunc(true, NV097_SET_ALPHA_FUNC_V_GREATER);
    host_.SetAlphaReference(128);
    draw_point(kColX[2], y, sz);

    // Col 3: Comparison textured quad (Alpha test GREATER than 1)
    host_.SetAlphaFunc(true, NV097_SET_ALPHA_FUNC_V_GREATER);
    host_.SetAlphaReference(1);
    draw_quad(kColX[3] - sz * 0.5f, y - sz * 0.5f, sz);
  }

  host_.SetAlphaFunc(false);
  host_.SetPointSize(1.f);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::End();
  host_.SetVertexShaderProgram(nullptr);

  pb_printat(1, 1, "%s", test_name.c_str());
  pb_printat(3, 9, "NoTest      Ref 1      Ref 128      Quad");
  pb_printat(5, 1, "32px");
  pb_printat(9, 1, "40px");
  pb_printat(13, 1, "48px");
  pb_draw_text_screen();

  FinishDraw(test_name);
}

void PointSpriteTests::TestPolygonModePoint() {
  static constexpr uint32_t kTextureSize = 8;

  uint32_t texture_pixels[kTextureSize * kTextureSize];
  for (uint32_t y = 0; y < kTextureSize; ++y) {
    for (uint32_t x = 0; x < kTextureSize; ++x) {
      uint32_t color = 0xFF000000;
      if (y < kTextureSize / 2) {
        if (x < kTextureSize / 2) {
          color |= 0x00FF0000;
        } else {
          color |= 0x0000FF00;
        }
      } else {
        if (x < kTextureSize / 2) {
          color |= 0x00660066;
        } else {
          color |= 0x00666600;
        }
      }
      texture_pixels[y * kTextureSize + x] = color;
    }
  }

  swizzle_rect(reinterpret_cast<const uint8_t *>(texture_pixels), kTextureSize, kTextureSize,
               host_.GetTextureMemoryForStage(3), kTextureSize * 4, 4);

  host_.PrepareDraw(0xFF333333);

  auto &texture_stage = host_.GetTextureStage(3);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  texture_stage.SetEnabled(true);
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  host_.SetupTextureStages();

  host_.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_NONE, TestHost::STAGE_NONE,
                              TestHost::STAGE_2D_PROJECTIVE);

  host_.SetPointSize(8.f);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX3);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX3, true);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_POINT);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_POINT);
  Pushbuffer::End();

  static const struct {
    TestHost::DrawPrimitive type;
    const char *name;
  } kPrimitives[] = {{TestHost::PRIMITIVE_LINES, "Lines"},
                     {TestHost::PRIMITIVE_LINE_STRIP, "LineStrip"},
                     {TestHost::PRIMITIVE_LINE_LOOP, "LineLoop"},
                     {TestHost::PRIMITIVE_TRIANGLES, "Triangles"},
                     {TestHost::PRIMITIVE_TRIANGLE_STRIP, "TriStrip"},
                     {TestHost::PRIMITIVE_TRIANGLE_FAN, "TriFan"},
                     {TestHost::PRIMITIVE_QUADS, "Quads"},
                     {TestHost::PRIMITIVE_QUAD_STRIP, "QuadStrip"}};

  static constexpr float kColX[2] = {200.f, 400.f};

  auto draw_primitive = [this](auto type, float left, float top) {
    host_.Begin(type);

    auto push_vertex = [this](float x, float y, float u, float v) {
      vector_t screen_point{x, y, 1.f, 1.f};
      vector_t transformed;
      host_.SetTexCoord3(u, v);
      host_.UnprojectPoint(transformed, screen_point);
      host_.SetVertex(transformed);
    };

    if (type == TestHost::PRIMITIVE_LINES) {
      push_vertex(left, top, 0.f, 0.f);
      push_vertex(left + 20.f, top + 10.f, 1.f, 1.f);
      push_vertex(left + 40.f, top + 10.f, 0.f, 0.5f);
      push_vertex(left + 60.f, top + 10.f, 1.f, 0.5f);
    } else if (type == TestHost::PRIMITIVE_LINE_STRIP || type == TestHost::PRIMITIVE_LINE_LOOP ||
               type == TestHost::PRIMITIVE_TRIANGLES || type == TestHost::PRIMITIVE_TRIANGLE_STRIP) {
      // Zigzag horizontally
      push_vertex(left, top + 20.f, 0.f, 1.f);
      push_vertex(left + 20.f, top, 0.f, 0.f);
      push_vertex(left + 40.f, top + 20.f, 1.f, 1.f);
      push_vertex(left + 60.f, top, 1.f, 0.f);
    } else if (type == TestHost::PRIMITIVE_TRIANGLE_FAN) {
      push_vertex(left + 30.f, top + 20.f, 0.5f, 1.f);
      push_vertex(left, top, 0.f, 0.f);
      push_vertex(left + 30.f, top, 0.5f, 0.f);
      push_vertex(left + 60.f, top, 1.f, 0.f);
    } else if (type == TestHost::PRIMITIVE_QUAD_STRIP) {
      static constexpr auto kHalfWidth = 30.f;
      const float bottom = top + 20.f;
      push_vertex(left, bottom, 0.f, 1.f);
      push_vertex(left, top, 0.f, 0.f);
      push_vertex(left + kHalfWidth, bottom, 0.5f, 1.f);
      push_vertex(left + kHalfWidth, top, 0.5f, 0.f);
      push_vertex(left + kHalfWidth * 2.f, bottom, 1.f, 1.f);
      push_vertex(left + kHalfWidth * 2.f, top, 1.f, 0.f);
    } else {
      // Quads
      push_vertex(left, top, 0.f, 0.f);
      push_vertex(left + 40.f, top, 1.f, 0.f);
      push_vertex(left + 40.f, top + 20.f, 1.f, 1.f);
      push_vertex(left, top + 20.f, 0.f, 1.f);
    }

    host_.End();
  };

  for (int col = 0; col < 2; ++col) {
    bool smooth = (col == 1);
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, smooth);
    Pushbuffer::End();

    for (auto i = 0; i < std::size(kPrimitives); ++i) {
      int row = 2 + i * 2;
      float top = 25.f + static_cast<float>(row) * 25.f;
      float left_shift = 40.f * (i & 0x01 ? 1.f : -1.f);
      draw_primitive(kPrimitives[i].type, kColX[col] + left_shift, top);
    }
  }

  // Cleanup
  host_.SetPointSize(1.f);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
  Pushbuffer::Push(NV097_SET_FRONT_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::Push(NV097_SET_BACK_POLYGON_MODE, NV097_SET_FRONT_POLYGON_MODE_V_FILL);
  Pushbuffer::End();

  pb_printat(0, 0, "%s", kPolygonModePointTest);
  pb_printat(1, 18, "Smooth OFF");
  pb_printat(1, 38, "Smooth ON");

  for (auto i = 0; i < std::size(kPrimitives); ++i) {
    int row = (i == 7) ? 15 : (2 + i * 2);
    pb_printat(row, (i & 0x01 ? 2 : 0), "%s", kPrimitives[i].name);
  }

  pb_draw_text_screen();

  FinishDraw(kPolygonModePointTest);
}

void PointSpriteTests::TestLinearTexture() {
  static constexpr uint32_t kTextureWidth = 64;
  static constexpr uint32_t kTextureHeight = 32;
  GenerateRGBTestPattern(host_.GetTextureMemoryForStage(3), kTextureWidth, kTextureHeight);

  host_.PrepareDraw(0xFF333333);

  auto &texture_stage = host_.GetTextureStage(3);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
  texture_stage.SetEnabled(true);
  texture_stage.SetImageDimensions(kTextureWidth, kTextureHeight);
  texture_stage.SetUWrap(TextureStage::WRAP_CLAMP_TO_EDGE, false);
  texture_stage.SetVWrap(TextureStage::WRAP_CLAMP_TO_EDGE, false);
  host_.SetupTextureStages();

  host_.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_NONE, TestHost::STAGE_NONE,
                              TestHost::STAGE_2D_PROJECTIVE);

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX3);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX3, true);
  host_.SetDiffuse(0xFFFFFFFF);
  host_.SetBlend();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, true);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_A, 1.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_B, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_C, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE, 64.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_1, 64.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_2, 64.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_BIAS, 0.f);
  Pushbuffer::PushF(NV097_SET_POINT_PARAMS_MIN_SIZE, 0.f);
  Pushbuffer::End();

  auto draw_point = [this](float cx, float cy, float point_size) {
    vector_t screen_point{cx, cy, 1.f, 1.f};
    vector_t world_point;
    host_.UnprojectPoint(world_point, screen_point);
    host_.SetPointSize(point_size);
    host_.Begin(TestHost::PRIMITIVE_POINTS);
    host_.SetVertex(world_point);
    host_.End();
  };

  auto draw_quad = [this](float cx, float cy, float max_u, float max_v) {
    static constexpr float kHalfWidth = kTextureWidth * 0.5f;
    static constexpr float kHalfHeight = kTextureHeight * 0.5f;

    auto push_vertex = [this](float x, float y, float u, float v) {
      vector_t screen_point{x, y, 1.f, 1.f};
      vector_t world_point;
      host_.SetTexCoord3(u, v);
      host_.UnprojectPoint(world_point, screen_point);
      host_.SetVertex(world_point);
    };

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    push_vertex(cx - kHalfWidth, cy - kHalfHeight, 0.f, 0.f);
    push_vertex(cx + kHalfWidth, cy - kHalfHeight, max_u, 0.f);
    push_vertex(cx + kHalfWidth, cy + kHalfHeight, max_u, max_v);
    push_vertex(cx - kHalfWidth, cy + kHalfHeight, 0.f, max_v);
    host_.End();
  };

  static constexpr float kColX[] = {330.f, 430.f, 530.f};
  static constexpr float kRowY[] = {150.f, 275.f};
  static constexpr float kPointSizes[] = {16.f, 32.f, 64.f};

  for (auto row = 0; row < 2; ++row) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, row == 1);
    Pushbuffer::End();

    for (auto col = 0; col < std::size(kPointSizes); ++col) {
      draw_point(kColX[col], kRowY[row], kPointSizes[col]);
    }
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
  Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
  Pushbuffer::End();
  host_.SetPointSize(1.f);

  static constexpr float kReferenceY = 420.f;
  draw_quad(180.f, kReferenceY, static_cast<float>(kTextureWidth), static_cast<float>(kTextureHeight));
  draw_quad(400.f, kReferenceY, 1.f, 1.f);

  pb_printat(0, 0, "%s", kLinearTextureTest);
  pb_printat(2, 29, "16px");
  pb_printat(2, 39, "32px");
  pb_printat(2, 49, "64px");
  pb_printat(5, 0, "Point params disabled");
  pb_printat(6, 0, "Size from SET_POINT_SIZE");
  pb_printat(10, 0, "Point params enabled");
  pb_printat(11, 0, "Scale A=1, B=C=0, max 64");
  pb_printat(14, 13, "Linear");
  pb_printat(14, 33, "Normalized");
  pb_draw_text_screen();

  FinishDraw(kLinearTextureTest);
}

void PointSpriteTests::TestAntiAliasedSurface() {
  static constexpr uint32_t kSpriteTextureSize = 8;
  static constexpr uint32_t kPanelWidth = 96;
  static constexpr uint32_t kPanelHeight = 108;
  static constexpr float kPanelScale = 2.f;
  static constexpr uint32_t kPanelMemoryStride = 0x40000;
  static constexpr uint32_t kPanelBackground = 0xFF202060;
  static constexpr uint32_t kNumRows = 4;
  static constexpr float kRowY[kNumRows] = {16.f, 41.f, 66.f, 91.f};
  static constexpr float kPointX[] = {20.f, 48.f, 76.f};
  static constexpr uint32_t kPointsPerRow = std::size(kPointX);

  static constexpr struct {
    TestHost::AntiAliasingSetting aa;
    uint32_t scale_x;
    uint32_t scale_y;
    const char *name;
    uint32_t label_col;
  } kPanels[] = {
      {TestHost::AA_CENTER_CORNER_2, 2, 1, "CenterCorner2", 5},
      {TestHost::AA_SQUARE_OFFSET_4, 2, 2, "SquareOffset4", 25},
      {TestHost::AA_CENTER_1, 1, 1, "Center1", 48},
  };

  {
    uint32_t texture_pixels[kSpriteTextureSize * kSpriteTextureSize];
    for (uint32_t y = 0; y < kSpriteTextureSize; ++y) {
      for (uint32_t x = 0; x < kSpriteTextureSize; ++x) {
        uint32_t color;
        if (y < kSpriteTextureSize / 2) {
          color = x < kSpriteTextureSize / 2 ? 0xFFFF0000 : 0xFF00FF00;
        } else {
          color = x < kSpriteTextureSize / 2 ? 0xFFFFFFFF : 0xFFFFFF00;
        }
        texture_pixels[y * kSpriteTextureSize + x] = color;
      }
    }
    swizzle_rect(reinterpret_cast<const uint8_t *>(texture_pixels), kSpriteTextureSize, kSpriteTextureSize,
                 host_.GetTextureMemoryForStage(3), kSpriteTextureSize * 4, 4);
  }

  host_.PrepareDraw(0xFF333333);

  auto passthrough_shader = std::make_shared<PassthroughVertexShader>();

  // Rows 0 and 2 use the vertex shader (screen space positions + iPts), rows 1 and 3 use fixed function.
  std::shared_ptr<VertexBuffer> row_buffers[kNumRows];
  for (uint32_t row = 0; row < kNumRows; ++row) {
    const bool use_shader = !(row & 0x01);
    auto buffer = host_.AllocateVertexBuffer(kPointsPerRow);
    auto vertex = buffer->Lock();
    for (auto x : kPointX) {
      if (use_shader) {
        vertex->SetPosition(x, kRowY[row], 0.1f, 1.f);
        vertex->SetPointSize(8.f);
      } else {
        vector_t screen_point{x, kRowY[row], 1.f, 1.f};
        vector_t world_point;
        host_.UnprojectPoint(world_point, screen_point);
        vertex->SetPosition(world_point[0], world_point[1], world_point[2], 1.f);
      }
      vertex->SetDiffuse(1.f, 1.f, 1.f, 1.f);
      vertex->SetTexCoord3(0.f, 0.f, 0.f, 1.f);
      ++vertex;
    }
    buffer->Unlock();
    row_buffers[row] = buffer;
  }

  auto set_point_params = [](bool enable) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, enable);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_A, 1.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_B, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_FACTOR_C, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE, 8.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_1, 8.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SIZE_RANGE_DUP_2, 8.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_SCALE_BIAS, 0.f);
    Pushbuffer::PushF(NV097_SET_POINT_PARAMS_MIN_SIZE, 0.f);
    Pushbuffer::End();
  };

  auto panel_color = [this](uint32_t index) { return host_.GetTextureMemoryForStage(0) + kPanelMemoryStride * index; };
  auto panel_zeta = [this](uint32_t index) { return host_.GetTextureMemoryForStage(1) + kPanelMemoryStride * index; };

  // All panels are rendered before any are composited so that the non-AA panel immediately follows an AA one.
  for (uint32_t i = 0; i < std::size(kPanels); ++i) {
    const auto &panel = kPanels[i];

    host_.RenderToSurfaceStart(panel_color(i), TestHost::SCF_A8R8G8B8, panel_zeta(i), TestHost::SZF_Z24S8, kPanelWidth,
                               kPanelHeight, false, 0, 0, 0, 0, panel.aa);
    // RenderToSurfaceStart over-allocates the pitch for SQUARE_OFFSET_4, use the minimum pitch as a title would.
    const uint32_t pitch = kPanelWidth * panel.scale_x * 4;
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_SURFACE_PITCH,
                     SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, pitch) | SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, pitch));
    Pushbuffer::End();
    host_.ClearColorRegion(kPanelBackground, 0, 0, kPanelWidth, kPanelHeight);
    host_.ClearDepthStencilRegion(0xFFFFFFFF, 0, 0, 0, kPanelWidth, kPanelHeight);

    auto &texture_stage = host_.GetTextureStage(3);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
    texture_stage.SetEnabled(true);
    texture_stage.SetTextureDimensions(kSpriteTextureSize, kSpriteTextureSize);
    host_.SetupTextureStages();
    host_.SetShaderStageProgram(TestHost::STAGE_NONE, TestHost::STAGE_NONE, TestHost::STAGE_NONE,
                                TestHost::STAGE_2D_PROJECTIVE);
    host_.SetFinalCombiner0Just(TestHost::SRC_TEX3);
    host_.SetFinalCombiner1Just(TestHost::SRC_TEX3, true);

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, true);
    Pushbuffer::End();

    for (uint32_t row = 0; row < kNumRows; ++row) {
      const bool use_shader = !(row & 0x01);
      uint32_t fields = TestHost::POSITION | TestHost::DIFFUSE | TestHost::TEXCOORD3;
      if (use_shader) {
        host_.SetVertexShaderProgram(passthrough_shader);
        fields |= TestHost::POINT_SIZE;
      } else {
        host_.SetVertexShaderProgram(nullptr);
        host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
      }

      switch (row) {
        case 0:
          set_point_params(true);
          host_.SetPointSize(8.f);
          break;
        case 1:
          set_point_params(false);
          host_.SetPointSize(8.f);
          break;
        case 2:
          set_point_params(false);
          host_.SetPointSize(12.f);
          break;
        default:
          set_point_params(true);
          host_.SetPointSize(12.f);
          break;
      }

      host_.SetVertexBuffer(row_buffers[row]);
      host_.DrawArrays(fields, TestHost::PRIMITIVE_POINTS);
    }

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_POINT_SMOOTH_ENABLE, false);
    Pushbuffer::Push(NV097_SET_POINT_PARAMS_ENABLE, false);
    Pushbuffer::End();
    host_.SetPointSize(1.f);

    host_.RenderToSurfaceEnd();
  }
  TestHost::PBKitBusyWait();

  // Composite each panel to the screen with nearest filtering such that each AA sample maps to at least one pixel.
  host_.SetVertexShaderProgram(passthrough_shader);
  host_.DisableTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  static constexpr float kPanelTop = 101.f;
  static constexpr float kPanelLeft[] = {40.f, 240.f, 440.f};
  for (uint32_t i = 0; i < std::size(kPanels); ++i) {
    const auto &panel = kPanels[i];
    const uint32_t backing_width = kPanelWidth * panel.scale_x;
    const uint32_t backing_height = kPanelHeight * panel.scale_y;

    auto &texture_stage = host_.GetTextureStage(0);
    texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8));
    texture_stage.SetImageDimensions(backing_width, backing_height);
    texture_stage.SetFilter();
    host_.SetTextureStageEnabled(0, true);
    host_.SetupTextureStages();
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_TEXTURE_OFFSET, VRAM_ADDR(panel_color(i)));
    Pushbuffer::End();

    const float left = kPanelLeft[i];
    const float right = left + static_cast<float>(kPanelWidth) * kPanelScale;
    const float bottom = kPanelTop + static_cast<float>(kPanelHeight) * kPanelScale;
    const auto max_u = static_cast<float>(backing_width);
    const auto max_v = static_cast<float>(backing_height);

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.f, 0.f);
    host_.SetVertex(left, kPanelTop, 0.1f, 1.f);
    host_.SetTexCoord0(max_u, 0.f);
    host_.SetVertex(right, kPanelTop, 0.1f, 1.f);
    host_.SetTexCoord0(max_u, max_v);
    host_.SetVertex(right, bottom, 0.1f, 1.f);
    host_.SetTexCoord0(0.f, max_v);
    host_.SetVertex(left, bottom, 0.1f, 1.f);
    host_.End();
  }

  host_.SetDefaultTextureParams(0);
  host_.DisableTextureStages();
  host_.SetupTextureStages();
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();

  pb_printat(0, 0, "%s", kAntiAliasedSurfaceTest);
  for (const auto &panel : kPanels) {
    pb_printat(2, panel.label_col, "%s", panel.name);
  }
  pb_printat(4, 0, "1");
  pb_printat(6, 0, "2");
  pb_printat(8, 0, "3");
  pb_printat(10, 0, "4");
  pb_printat(12, 0, "1: VS oPts=8, point params on");
  pb_printat(13, 0, "2: FF SET_POINT_SIZE=8, point params off");
  pb_printat(14, 0, "3: VS oPts=8, point params off, SET_POINT_SIZE=12");
  pb_printat(15, 0, "4: FF point params max 8, SET_POINT_SIZE=12");
  pb_draw_text_screen();

  FinishDraw(kAntiAliasedSurfaceTest);
}
