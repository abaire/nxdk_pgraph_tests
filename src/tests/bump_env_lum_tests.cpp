#include "bump_env_lum_tests.h"

#include <SDL.h>
#include <pbkit/pbkit.h>

#include <array>
#include <memory>
#include <utility>
#include <vector>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_format.h"
#include "texture_generator.h"
#include "vertex_buffer.h"
#include "xbox-swizzle/swizzle.h"

static int GenerateBumpMapSurface(SDL_Surface **bump_surface, int width, int height,
                                  const std::array<uint32_t, 4> &colors);

//! Fills a swizzled A8R8G8B8 texture whose texels hold their own coordinates: R = x, G = y, B = 0xFF, A = 0xFF.
static void GenerateSwizzledCoordinateTexture(uint8_t *dest, uint32_t width, uint32_t height) {
  ASSERT(width <= 256 && height <= 256 && "Coordinates must fit in 8 bits");
  std::vector<uint32_t> linear(width * height);
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      linear[y * width + x] = 0xFF0000FF | (x << 16) | (y << 8);
    }
  }
  swizzle_rect(reinterpret_cast<const uint8_t *>(linear.data()), width, height, dest, width * 4, 4);
}

static void ConfigureCoordinateTextureStage(TestHost &host, uint32_t stage_index) {
  const uint32_t width = host.GetMaxTextureWidth();
  const uint32_t height = host.GetMaxTextureHeight();
  GenerateSwizzledCoordinateTexture(host.GetTextureMemoryForStage(stage_index), width, height);

  auto &stage = host.GetTextureStage(stage_index);
  stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8));
  stage.SetTextureDimensions(width, height);
  stage.SetImageDimensions(width, height);
  stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0);
  stage.SetUWrap(TextureStage::WRAP_MIRROR);
  stage.SetVWrap(TextureStage::WRAP_MIRROR);
}

static bool SkipGenericTest(const TextureFormatInfo &format) {
  switch (format.xbox_format) {
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_I8_A8R8G8B8:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R6G5B5:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8:
    case NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FIXED:
    case NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FLOAT:
    case NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_X8_Y24_FIXED:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_DEPTH_Y16_FIXED:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_DEPTH_Y16_FLOAT:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_DEPTH_X8_Y24_FIXED:
    case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_DEPTH_X8_Y24_FLOAT:
    case NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT23_A8R8G8B8:
    case NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT45_A8R8G8B8:
    case NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_A4V6YB6A4U6YA6:
    case NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8Y8:
      return true;

    default:
      return false;
  }
}

/**
 * @brief Constructs the BumpEnvLumTests test suite and creates test cases.
 *
 * @tc BumpEnvLum_A1R5G5B5
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A1R5G5B5 swizzled bump map texture.
 *
 * @tc BumpEnvLum_A1R5G5B5_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A1R5G5B5 linear bump map texture.
 *
 * @tc BumpEnvLum_A4R4G4B4
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A4R4G4B4 swizzled bump map texture.
 *
 * @tc BumpEnvLum_A4R4G4B4_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A4R4G4B4 linear bump map texture.
 *
 * @tc BumpEnvLum_A8
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_A8B8G8R8
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A8B8G8R8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_A8B8G8R8_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A8B8G8R8 linear bump map texture.
 *
 * @tc BumpEnvLum_A8R8G8B8
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A8R8G8B8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_A8R8G8B8_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A8R8G8B8 linear bump map texture.
 *
 * @tc BumpEnvLum_A8Y8
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A8Y8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_A8_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an A8 linear bump map texture.
 *
 * @tc BumpEnvLum_AY8
 *  Exercises BUMPENVMAP_LUMINANCE shading with an AY8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_AY8_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an AY8 linear bump map texture.
 *
 * @tc BumpEnvLum_B8G8R8A8
 *  Exercises BUMPENVMAP_LUMINANCE shading with a B8G8R8A8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_B8G8R8A8_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with a B8G8R8A8 linear bump map texture.
 *
 * @tc BumpEnvLum_DXT1
 *  Exercises BUMPENVMAP_LUMINANCE shading with a DXT1 swizzled bump map texture.
 *
 * @tc BumpEnvLum_G8B8
 *  Exercises BUMPENVMAP_LUMINANCE shading with a G8B8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_G8B8_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with a G8B8 linear bump map texture.
 *
 * @tc BumpEnvLum_R16B16
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R16B16 swizzled bump map texture.
 *
 * @tc BumpEnvLum_R16B16_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R16B16 linear bump map texture.
 *
 * @tc BumpEnvLum_R5G6B5
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R5G6B5 swizzled bump map texture.
 *
 * @tc BumpEnvLum_R5G6B5_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R5G6B5 linear bump map texture.
 *
 * @tc BumpEnvLum_R6G5B5
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R6G5B5 swizzled bump map texture.
 *
 * @tc BumpEnvLum_R6G5B5_B
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R6G5B5 swizzled bump map texture using alternate blue color channel
 *  mapping.
 *
 * @tc BumpEnvLum_R6G5B5_B_R90
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R6G5B5 swizzled bump map texture rotated 90 degrees with alternate
 *  blue mapping.
 *
 * @tc BumpEnvLum_R6G5B5_R90
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R6G5B5 swizzled bump map texture rotated 90 degrees.
 *
 * @tc BumpEnvLum_R8B8
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R8B8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_R8G8B8A8
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R8G8B8A8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_R8G8B8A8_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an R8G8B8A8 linear bump map texture.
 *
 * @tc BumpEnvLum_UYVY_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with a UYVY linear bump map texture.
 *
 * @tc BumpEnvLum_X1R5G5B5
 *  Exercises BUMPENVMAP_LUMINANCE shading with an X1R5G5B5 swizzled bump map texture.
 *
 * @tc BumpEnvLum_X1R5G5B5_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an X1R5G5B5 linear bump map texture.
 *
 * @tc BumpEnvLum_X8R8G8B8
 *  Exercises BUMPENVMAP_LUMINANCE shading with an X8R8G8B8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_X8R8G8B8_B
 *  Exercises BUMPENVMAP_LUMINANCE shading with an X8R8G8B8 swizzled bump map texture using alternate blue color channel
 *  mapping.
 *
 * @tc BumpEnvLum_X8R8G8B8_B_R90
 *  Exercises BUMPENVMAP_LUMINANCE shading with an X8R8G8B8 swizzled bump map texture rotated 90 degrees with alternate
 *  blue mapping.
 *
 * @tc BumpEnvLum_X8R8G8B8_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with an X8R8G8B8 linear bump map texture.
 *
 * @tc BumpEnvLum_X8R8G8B8_R90
 *  Exercises BUMPENVMAP_LUMINANCE shading with an X8R8G8B8 swizzled bump map texture rotated 90 degrees.
 *
 * @tc BumpEnvLum_Y16
 *  Exercises BUMPENVMAP_LUMINANCE shading with a Y16 swizzled bump map texture.
 *
 * @tc BumpEnvLum_Y16_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with a Y16 linear bump map texture.
 *
 * @tc BumpEnvLum_Y8
 *  Exercises BUMPENVMAP_LUMINANCE shading with a Y8 swizzled bump map texture.
 *
 * @tc BumpEnvLum_Y8_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with a Y8 linear bump map texture.
 *
 * @tc BumpEnvLum_YUY2_L
 *  Exercises BUMPENVMAP_LUMINANCE shading with a YUY2 linear bump map texture.
 */
BumpEnvLumTests::BumpEnvLumTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Bump env lum", config) {
  for (auto i = 0; i < kNumFormats; ++i) {
    auto &format = kTextureFormats[i];
    if (!SkipGenericTest(format)) {
      std::string name = MakeTestName(format, false, false);
      tests_[name] = [this, format]() { Test(format, false, false); };
    }
  }

  for (auto nv_texture_format :
       {NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R6G5B5, NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8}) {
    auto &format = GetTextureFormatInfo(nv_texture_format);

    for (auto cross_on_blue : {false, true}) {
      for (auto rotate90 : {false, true}) {
        std::string name = MakeTestName(format, cross_on_blue, rotate90);
        tests_[name] = [this, format, cross_on_blue, rotate90]() { Test(format, cross_on_blue, rotate90); };
      }
    }
  }
}

void BumpEnvLumTests::Initialize() {
  TestSuite::Initialize();

  host_.SetTextureStageEnabled(0, true);
  host_.SetTextureStageEnabled(1, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_BUMPENVMAP_LUMINANCE);
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX1);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX1, true);
}

void BumpEnvLumTests::Test(const TextureFormatInfo &texture_format, bool cross_on_blue, bool rotate90) {
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  std::array<uint32_t, 4> bump_colors = {0x7f014500, 0x80034500, 0x7f014500, 0x80034500};
  if (cross_on_blue) {
    bump_colors = {0x00017f00, 0x00017f00, 0xff038000, 0xff038000};
  }

  SDL_Surface *texture_surface;
  int update_texture_result = GenerateBumpMapSurface(&texture_surface, (int)host_.GetMaxTextureWidth(),
                                                     (int)host_.GetMaxTextureHeight(), bump_colors);
  ASSERT(!update_texture_result && "Failed to generate bump SDL surface");

  host_.SetTextureFormat(texture_format, 0);
  update_texture_result = host_.SetTexture(texture_surface, 0);
  SDL_FreeSurface(texture_surface);
  ASSERT(!update_texture_result && "Failed to bump map texture");

  ConfigureCoordinateTextureStage(host_, 1);

  {
    auto &stage = host_.GetTextureStage(1);
    if (rotate90) {
      stage.SetBumpEnv(0.0, -0.1, 0.3, 0.0, 0.7, 0.3);
    } else {
      stage.SetBumpEnv(0.3, 0.0, 0.0, 5.0, 0.7, 0.3);
    }
    // stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0);
  }

  host_.PrepareDraw(0xFE202020);

  auto draw = [this, texture_format](float left, float top, float right, float bottom) {
    float w = (float)host_.GetMaxTextureWidth();
    float h = (float)host_.GetMaxTextureHeight();

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    if (texture_format.xbox_linear) {
      host_.SetTexCoord0(1.0f, 1.0f);
    } else {
      host_.SetTexCoord0(1.0f / w, 1.0f / h);
    }
    host_.SetTexCoord1(0.0f, 0.0f);
    host_.SetVertex(left, top, 1.0f);

    if (texture_format.xbox_linear) {
      host_.SetTexCoord0(3.0f, 1.0f);
    } else {
      host_.SetTexCoord0(3.0f / w, 1.0f / h);
    }
    host_.SetTexCoord1(1.0f, 0.0f);
    host_.SetVertex(right, top, 1.0f);

    if (texture_format.xbox_linear) {
      host_.SetTexCoord0(3.0f, 3.0f);
    } else {
      host_.SetTexCoord0(3.0f / w, 3.0f / h);
    }
    host_.SetTexCoord1(1.0f, 1.0f);
    host_.SetVertex(right, bottom, 1.0f);

    if (texture_format.xbox_linear) {
      host_.SetTexCoord0(1.0f, 3.0f);
    } else {
      host_.SetTexCoord0(1.0f / w, 3.0f / h);
    }
    host_.SetTexCoord1(0.0f, 1.0f);
    host_.SetVertex(left, bottom, 1.0f);
    host_.End();

    while (pb_busy()) {
      /* Wait for completion... */
    }
  };

  int w = host_.GetFramebufferWidth();
  int h = host_.GetFramebufferHeight();
  int bh = h * 3 / 8;
  int th = bh * 120 / 128;
  int sh = (bh - th) / 2;
  int sx = w / 2 - bh + sh;
  int sy = h / 2 - bh + sh;

  for (auto gsigned : {0, 1}) {
    for (auto bsigned : {0, 1}) {
      {
        bool rsigned = !!bsigned;
        bool asigned = false;
        auto &stage = host_.GetTextureStage(0);
        stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_TENT_LOD0, TextureStage::MAG_TENT_LOD0, asigned,
                        rsigned, !!gsigned, !!bsigned);
      }
      host_.SetupTextureStages();

      int left = sx + bsigned * bh;
      int top = sy + gsigned * bh;
      int right = left + th;
      int bottom = top + th;
      draw(left, top, right, bottom);
      pb_printat(5 + 7 * gsigned, 17 + 20 * bsigned, "B%c G%c", bsigned ? 's' : 'u', gsigned ? 's' : 'u');
    }
  }

  pb_printat(0, 0, "N: %s\n", texture_format.name);
  pb_print("F: 0x%x\n", texture_format.xbox_format);
  pb_print("SZ: %d\n", texture_format.xbox_swizzled);
  pb_print("CrossB: %d\n", cross_on_blue);
  pb_print("Rot90: %d\n", rotate90);
  pb_draw_text_screen();

  std::string test_name = MakeTestName(texture_format, cross_on_blue, rotate90);
  FinishDraw(test_name);
}

std::string BumpEnvLumTests::MakeTestName(const TextureFormatInfo &texture_format, bool cross_on_blue, bool rotate90) {
  std::string test_name = "BumpEnvLum_";

  test_name += texture_format.name;
  if (texture_format.xbox_linear) {
    test_name += "_L";
  }
  if (cross_on_blue) {
    test_name += "_B";
  }
  if (rotate90) {
    test_name += "_R90";
  }

  return test_name;
}

static int GenerateBumpMapSurface(SDL_Surface **bump_surface, int width, int height,
                                  const std::array<uint32_t, 4> &colors) {
  *bump_surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_RGBA8888);
  if (!(*bump_surface)) {
    return 1;
  }

  if (SDL_LockSurface(*bump_surface)) {
    SDL_FreeSurface(*bump_surface);
    *bump_surface = nullptr;
    return 2;
  }

  auto pixels = static_cast<uint32_t *>((*bump_surface)->pixels);
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      *pixels++ = colors[(y >= 2) * 2 + (x >= 2)];
    }
  }

  SDL_UnlockSurface(*bump_surface);

  return 0;
}
