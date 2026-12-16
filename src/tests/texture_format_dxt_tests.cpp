#include "texture_format_dxt_tests.h"

#include <SDL.h>
#include <pbkit/pbkit.h>

#include <memory>
#include <utility>

#include "dds_image.h"
#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"

static constexpr const char kAlphaDXT1[] = "D:\\dxt_images\\plasma_alpha_dxt1.dds";
static constexpr const char kAlphaDXT3[] = "D:\\dxt_images\\plasma_alpha_dxt3.dds";
static constexpr const char kAlphaDXT5[] = "D:\\dxt_images\\plasma_alpha_dxt5.dds";
static constexpr const char kOpaqueDXT1[] = "D:\\dxt_images\\plasma_dxt1.dds";
static constexpr const char kOpaqueDXT3[] = "D:\\dxt_images\\plasma_dxt3.dds";
static constexpr const char kOpaqueDXT5[] = "D:\\dxt_images\\plasma_dxt5.dds";

static constexpr char kDXT1GreenTopEndTest[] = "DXT1_GreenTopEnd";

static constexpr const char kOpaqueDXT1NonSquare[] = "D:\\dxt_images\\64x256_bands_dxt1.dds";
static constexpr const char kOpaqueDXT3NonSquare[] = "D:\\dxt_images\\64x256_bands_dxt3.dds";
static constexpr const char kOpaqueDXT5NonSquare[] = "D:\\dxt_images\\64x256_bands_dxt5.dds";

struct TestCase {
  const char *filename;
  TextureFormatDXTTests::CompressedTextureFormat format;
};

static constexpr TestCase kTestCases[] = {
    {kAlphaDXT1, TextureFormatDXTTests::CompressedTextureFormat::DXT1},
    {kAlphaDXT3, TextureFormatDXTTests::CompressedTextureFormat::DXT3},
    {kAlphaDXT5, TextureFormatDXTTests::CompressedTextureFormat::DXT5},
    {kOpaqueDXT1, TextureFormatDXTTests::CompressedTextureFormat::DXT1},
    {kOpaqueDXT3, TextureFormatDXTTests::CompressedTextureFormat::DXT3},
    {kOpaqueDXT5, TextureFormatDXTTests::CompressedTextureFormat::DXT5},
};

static constexpr TestCase kNonSquareTestCases[] = {
    {kOpaqueDXT1NonSquare, TextureFormatDXTTests::CompressedTextureFormat::DXT1},
    {kOpaqueDXT3NonSquare, TextureFormatDXTTests::CompressedTextureFormat::DXT3},
    {kOpaqueDXT5NonSquare, TextureFormatDXTTests::CompressedTextureFormat::DXT5},
};

static std::string GetFormatName(TextureFormatDXTTests::CompressedTextureFormat texture_format);

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc DXT1_GreenTopEnd
 *   Asks how the DXT1 decoder rounds the interpolated colours (indices 2 and 3 of a four colour block) at the top of
 *   the green range. The plasma and bands images can't pin it: their blocks are arbitrary, and the values that DXT1
 *   decoding gives near 255 (e.g. 252.33 for c0 green 63, c1 green 61, index 2) occur in too few texels to tell a
 *   round-to-nearest decoder from one that dithers per texel position or works in fewer bits.
 *   A 32 x 32 texel DXT1 texture (COLOR_L_DXT1_A1R5G5B5) is generated in memory and drawn point sampled, magnified 8x,
 *   as a 256 x 256 pixel quad, so every texel is an 8 x 8 pixel square. The texture is 8 x 8 blocks; every block is
 *   uniform in one index. Red and blue are 0 in both colours. Block columns: c1 green (6 bit) 56 .. 63, left to right.
 *   Block rows: c0 green 60 .. 63 with index 2 for every texel (top half), then c0 green 60 .. 63 with index 3
 *   (bottom half). Blocks where c1 green >= c0 green (which would select the three colour mode) are solid red markers.
 *   The 5:6:5 green g expands to (g << 2) | (g >> 4), so index 2 is (2 e0 + e1) / 3 and index 3 (e0 + 2 e1) / 3 of the
 *   expanded e0, e1 when the decoder interpolates 8 bit values.
 *   Expected outcomes: a round-to-nearest 8 bit decoder gives one value per block (e.g. 252 for c0 63, c1 61, index
 *   2) in all 16 texels. Values that differ between texels of a block in a pattern anchored to the block show a
 *   per-texel dither, and its top end (whether any texel reads 253 or 254, or values clamp short of 255) follows from
 *   the blocks whose exact value is just below 255. Values that only take steps of 4 (or 8) point to interpolation in
 *   6 (or 5) bit units before expansion.
 */
TextureFormatDXTTests::TextureFormatDXTTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Texture DXT", config) {
  for (auto &test : kTestCases) {
    tests_[MakeTestName(test.filename, test.format)] = [this, &test]() { Test(test.filename, test.format); };
    tests_[MakeTestName(test.filename, test.format, true)] = [this, &test]() {
      TestMipmap(test.filename, test.format);
    };
  }

  tests_[kDXT1GreenTopEndTest] = [this]() { TestDXT1GreenTopEnd(); };

  for (auto &test : kNonSquareTestCases) {
    tests_[MakeTestName(test.filename, test.format, true)] = [this, &test]() {
      TestMipmap(test.filename, test.format);
    };
  }
}

void TextureFormatDXTTests::Initialize() {
  TestSuite::Initialize();

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetTextureStageEnabled(0, true);
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE);
  host_.SetFinalCombiner0Just(TestHost::SRC_TEX0);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX0, true);
}

void TextureFormatDXTTests::Test(const char *filename, CompressedTextureFormat texture_format) {
  host_.PrepareDraw(0xFE101010);

  DDSImage img;
  bool loaded = img.LoadFile(filename);
  ASSERT(loaded && "Failed to load test image from file.");

  auto data = img.GetPrimaryImage();
  uint32_t nv2a_format = 0;
  switch (data->format) {
    case DDSImage::SubImage::Format::DXT1:
      nv2a_format = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5;
      break;

    case DDSImage::SubImage::Format::DXT3:
      nv2a_format = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT23_A8R8G8B8;
      break;

    case DDSImage::SubImage::Format::DXT5:
      nv2a_format = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT45_A8R8G8B8;
      break;

    default:
      ASSERT(!"Unimplemented subimage format.");
  }

  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(nv2a_format));
  texture_stage.SetTextureDimensions(data->width, data->height);
  host_.SetRawTexture(data->data.data(), data->compressed_width, data->compressed_height, data->depth, data->pitch,
                      data->bytes_per_pixel, false);
  host_.SetupTextureStages();

  {
    static constexpr float kOutputSize = 256.0f;
    float left = floorf((host_.GetFramebufferWidthF() - kOutputSize) * 0.5f);
    float right = left + kOutputSize;
    float top = floorf((host_.GetFramebufferHeightF() - kOutputSize) * 0.5f);
    float bottom = top + kOutputSize;

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(left, top, 0.1f, 1.0f);

    host_.SetTexCoord0(1.0f, 0.0f);
    host_.SetVertex(right, top, 0.1f, 1.0f);

    host_.SetTexCoord0(1.0f, 1.0f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);

    host_.SetTexCoord0(0.0f, 1.0f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();
  }
  std::string test_name = MakeTestName(filename, texture_format);
  pb_print("%s\n", test_name.c_str());
  pb_print("FMT: %s\n", GetFormatName(texture_format).c_str());
  pb_draw_text_screen();
  FinishDraw(test_name);
}

void TextureFormatDXTTests::TestMipmap(const char *filename,
                                       TextureFormatDXTTests::CompressedTextureFormat texture_format) {
  host_.PrepareDraw(0xFE101010);

  DDSImage img;
  bool loaded = img.LoadFile(filename, true);
  ASSERT(loaded && "Failed to load test image from file.");

  auto primary_image = img.GetPrimaryImage();
  uint32_t nv2a_format = 0;
  switch (primary_image->format) {
    case DDSImage::SubImage::Format::DXT1:
      nv2a_format = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5;
      break;

    case DDSImage::SubImage::Format::DXT3:
      nv2a_format = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT23_A8R8G8B8;
      break;

    case DDSImage::SubImage::Format::DXT5:
      nv2a_format = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT45_A8R8G8B8;
      break;

    default:
      ASSERT(!"Unimplemented subimage format.");
  }

  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(nv2a_format));
  texture_stage.SetTextureDimensions(primary_image->width, primary_image->height);
  texture_stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_TENT_TENT_LOD);

  texture_stage.SetMipMapLevels(img.NumLevels());

  uint8_t *texture_ram = host_.GetTextureMemoryForStage(0);
  for (auto &subimage : img.GetSubImages()) {
    uint32_t size = subimage->pitch * subimage->compressed_height * subimage->depth;
    memcpy(texture_ram, subimage->data.data(), size);
    texture_ram += size;
  }
  host_.SetupTextureStages();

  auto draw = [this](float left, float top, float size) {
    float right = left + size;
    float bottom = top + size;

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(0.0f, 0.0f);
    host_.SetVertex(left, top, 0.1f, 1.0f);

    host_.SetTexCoord0(1.0f, 0.0f);
    host_.SetVertex(right, top, 0.1f, 1.0f);

    host_.SetTexCoord0(1.0f, 1.0f);
    host_.SetVertex(right, bottom, 0.1f, 1.0f);

    host_.SetTexCoord0(0.0f, 1.0f);
    host_.SetVertex(left, bottom, 0.1f, 1.0f);
    host_.End();
  };

  draw(5.0f, 80.0f, 256.0f);
  draw(270.0f, 80.0f, 128.0f);
  draw(410.0f, 80.0f, 64.0f);
  draw(480.0f, 80.0f, 32.0f);
  draw(520.0f, 80.0f, 16.0f);
  draw(270.0f, 220.0f, 8.0f);
  draw(280.0f, 220.0f, 4.0f);
  draw(290.0f, 220.0f, 2.0f);
  draw(300.0f, 220.0f, 1.0f);

  texture_stage.SetMipMapLevels(1);

  std::string test_name = MakeTestName(filename, texture_format, true);
  pb_print("%s\n", test_name.c_str());
  pb_print("FMT: %s\n", GetFormatName(texture_format).c_str());
  pb_draw_text_screen();
  FinishDraw(test_name);
}

static std::string GetFormatName(TextureFormatDXTTests::CompressedTextureFormat texture_format) {
  switch (texture_format) {
    case TextureFormatDXTTests::CompressedTextureFormat::DXT1:
      return "DXT1";

    case TextureFormatDXTTests::CompressedTextureFormat::DXT3:
      return "DXT3";

    case TextureFormatDXTTests::CompressedTextureFormat::DXT5:
      return "DXT5";
  }
}

std::string TextureFormatDXTTests::MakeTestName(const std::string &filename, CompressedTextureFormat texture_format,
                                                bool mipmap) {
  std::string test_name = mipmap ? "MIP" : "";
  test_name += GetFormatName(texture_format);

  const auto begin = filename.rfind('\\');
  const auto end = filename.rfind('.');
  ASSERT(begin != filename.npos && end != filename.npos && "Invalid filename");
  test_name += "_" + filename.substr(begin + 1, end - begin - 1);

  return std::move(test_name);
}

void TextureFormatDXTTests::TestDXT1GreenTopEnd() {
  static constexpr uint32_t kTextureSize = 32;
  static constexpr uint32_t kBlocksPerRow = kTextureSize / 4;
  static constexpr uint32_t kBlockBytes = 8;
  static constexpr uint32_t kPitch = kBlocksPerRow * kBlockBytes;
  static constexpr uint32_t kFirstC0Green = 60;
  static constexpr uint32_t kFirstC1Green = 56;
  static constexpr uint16_t kMarkerColor = 0xF800;

  uint8_t data[kPitch * kBlocksPerRow];
  for (uint32_t by = 0; by < kBlocksPerRow; ++by) {
    const uint32_t c0_green = kFirstC0Green + (by % 4);
    // 2 bits per texel; 0b10 selects index 2 and 0b11 index 3 for all 16 texels.
    const uint32_t indices = by < 4 ? 0xAAAAAAAA : 0xFFFFFFFF;
    for (uint32_t bx = 0; bx < kBlocksPerRow; ++bx) {
      const uint32_t c1_green = kFirstC1Green + bx;
      uint16_t c0 = c0_green << 5;
      uint16_t c1 = c1_green << 5;
      uint32_t block_indices = indices;
      if (c1_green >= c0_green) {
        c0 = kMarkerColor;
        c1 = 0;
        block_indices = 0;
      }
      uint8_t *block = data + by * kPitch + bx * kBlockBytes;
      block[0] = c0 & 0xFF;
      block[1] = c0 >> 8;
      block[2] = c1 & 0xFF;
      block[3] = c1 >> 8;
      for (uint32_t i = 0; i < 4; ++i) {
        block[4 + i] = (block_indices >> (i * 8)) & 0xFF;
      }
    }
  }

  host_.PrepareDraw(0xFE101010);

  auto &texture_stage = host_.GetTextureStage(0);
  texture_stage.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5));
  texture_stage.SetTextureDimensions(kTextureSize, kTextureSize);
  texture_stage.SetMipMapLevels(1);
  texture_stage.SetFilter(0, TextureStage::K_QUINCUNX, TextureStage::MIN_BOX_LOD0, TextureStage::MAG_BOX_LOD0);
  host_.SetRawTexture(data, kBlocksPerRow, kBlocksPerRow, 1, kPitch, 3, false);
  host_.SetupTextureStages();

  static constexpr float kLeft = 192.f;
  static constexpr float kTop = 128.f;
  static constexpr float kSize = 256.f;
  host_.Begin(TestHost::PRIMITIVE_QUADS);
  host_.SetTexCoord0(0.0f, 0.0f);
  host_.SetVertex(kLeft, kTop, 0.1f, 1.0f);
  host_.SetTexCoord0(1.0f, 0.0f);
  host_.SetVertex(kLeft + kSize, kTop, 0.1f, 1.0f);
  host_.SetTexCoord0(1.0f, 1.0f);
  host_.SetVertex(kLeft + kSize, kTop + kSize, 0.1f, 1.0f);
  host_.SetTexCoord0(0.0f, 1.0f);
  host_.SetVertex(kLeft, kTop + kSize, 0.1f, 1.0f);
  host_.End();

  pb_printat(0, 0, "%s", kDXT1GreenTopEndTest);
  pb_printat(1, 0, "Columns: c1 green 56..63, rows: c0 green 60..63");
  pb_printat(2, 0, "Top half index 2, bottom half index 3; red: n/a");
  // Text column c is at X = 20 + 10c, row r at Y = 25 + 25r; block columns are 32 pixels wide from X = 192.
  for (uint32_t bx = 0; bx < kBlocksPerRow; ++bx) {
    pb_printat(3, static_cast<int>((192 + 32 * bx + 6 - 20) / 10), "%u", kFirstC1Green + bx);
  }
  pb_printat(4, 1, "idx 2, c0 60..63");
  pb_printat(9, 1, "idx 3, c0 60..63");
  pb_draw_text_screen();
  FinishDraw(kDXT1GreenTopEndTest);
}
