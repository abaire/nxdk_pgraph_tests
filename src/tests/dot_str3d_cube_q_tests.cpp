#include "dot_str3d_cube_q_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <memory>
#include <vector>

#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "texture_format.h"
#include "xbox-swizzle/swizzle.h"

namespace {

constexpr uint32_t kTextureSize = 64;
constexpr uint32_t kTexturePitch = kTextureSize * 4;
constexpr uint32_t kCubeFaceBytes = kTexturePitch * kTextureSize;
constexpr uint32_t kVolumeDepth = 16;
constexpr uint32_t kBackgroundColor = 0xFE141414;

// Stage 0 is white, so under dotmap_zero_to_one (NV097_SET_DOT_RGBMAPPING 0) the dot input is N = (1, 1, 1), as in
// Texture_cubemap DotSTRCubeZeroVector. Only the x component of texcoords 1-3 is non-zero, so dot1 = s, dot2 = t and
// dot3 = r.
constexpr uint32_t kDotInputTexel = 0xFFFFFFFF;

// Cube face order +X, -X, +Y, -Y, +Z, -Z. Only +X is encoded (R = x * 4, G = y * 4, B = 0). The other faces are flat
// and each has a channel at 255, which the encoding never produces, so a flat face is always recognisable.
constexpr uint32_t Rgba(uint32_t r, uint32_t g, uint32_t b) { return 0xFF000000 | (b << 16) | (g << 8) | r; }
constexpr uint32_t kFlatFaceColors[6] = {
    0,                  // +X: encoded, unused here
    Rgba(255, 0, 0),    // -X: red
    Rgba(0, 255, 0),    // +Y: green
    Rgba(0, 0, 255),    // -Y: blue
    Rgba(255, 255, 0),  // +Z: yellow
    Rgba(0, 255, 255),  // -Z: cyan
};

// Quad corners in order: (0,0), (1,0), (1,1), (0,1), each a fraction of the cell.
constexpr float kCornerFraction[4][2] = {{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}};

constexpr float kCellWidth = 190.f;
constexpr float kCellHeight = 180.f;
constexpr float kCellLeft0 = 20.f;
constexpr float kCellSpacing = 210.f;
constexpr float kCellTop = 150.f;
constexpr uint32_t kCellTextColumn[3] = {0, 20, 40};

// Sample points inside each cell (x, y fractions) whose pixels are read back. They are off the diagonals and use
// different magnitudes so an axis swap or sign flip changes the printed texel. On the cube pages A is t = -0.375,
// r = 0.25 and B is t = 0.25, r = -0.375; on the volume page A is s = 0.125, t = 0.75 and B is s = 0.75, t = 0.125.
// All are away from face and wrap edges.
constexpr float kProbeFraction[2][2] = {{0.3125f, 0.625f}, {0.625f, 0.3125f}};

// q per cell. A cube map lookup only uses the direction of (s, t, r), so dividing by q = 2 would not change the texel;
// q = -1 flips the direction if q divides. The volume page uses q = 2, where a divide halves the coordinates.
constexpr int32_t kCubeCellQ[3] = {0, 1, -1};
constexpr int32_t kVolumeCellQ[3] = {0, 1, 2};

void ConfigureStage(TestHost &host, uint32_t stage, uint32_t depth, bool cube) {
  auto &st = host.GetTextureStage(stage);
  st.SetFormat(GetTextureFormatInfo(NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8));
  st.SetTextureDimensions(kTextureSize, kTextureSize, depth);
  st.SetImageDimensions(kTextureSize, kTextureSize, depth);
  st.SetCubemapEnable(cube);
  st.SetMipMapLevels(1);
  st.SetLODClamp(0, 4095);
  st.SetFilter();
  st.SetUWrap(TextureStage::WRAP_REPEAT);
  st.SetVWrap(TextureStage::WRAP_REPEAT);
  st.SetPWrap(TextureStage::WRAP_REPEAT);
}

// Stages 0, 1 and 2 hold a flat 2D texture. Stage 0 supplies the dot input, and stages 1 and 2 are DOT_PRODUCT stages
// that never sample their own texture, so they only need valid, flat contents.
void LoadFlatStage(TestHost &host, uint32_t stage) {
  std::vector<uint32_t> linear(kTextureSize * kTextureSize, kDotInputTexel);
  swizzle_rect(reinterpret_cast<const uint8_t *>(linear.data()), kTextureSize, kTextureSize,
               host.GetTextureMemoryForStage(stage), kTexturePitch, 4);
  ConfigureStage(host, stage, 1, false);
}

// Stage 3 as a 64x64 cube map. +X encodes its texel position, the other faces are flat.
void LoadCubeStage3(TestHost &host) {
  auto *memory = host.GetTextureMemoryForStage(3);
  std::vector<uint32_t> linear(kTextureSize * kTextureSize);
  for (uint32_t face = 0; face < 6; ++face) {
    for (uint32_t y = 0; y < kTextureSize; ++y) {
      for (uint32_t x = 0; x < kTextureSize; ++x) {
        linear[y * kTextureSize + x] = face == 0 ? Rgba(x * 4, y * 4, 0) : kFlatFaceColors[face];
      }
    }
    swizzle_rect(reinterpret_cast<const uint8_t *>(linear.data()), kTextureSize, kTextureSize,
                 memory + face * kCubeFaceBytes, kTexturePitch, 4);
  }
  ConfigureStage(host, 3, 1, true);
}

// Stage 3 as a 64x64x16 volume (256 KiB; each stage's texture memory is 1 MiB, and SetRawTexture asserts below
// that). Each texel encodes its position: R = x * 4, G = y * 4, B = z * 16.
void LoadVolumeStage3(TestHost &host) {
  std::vector<uint32_t> linear(kTextureSize * kTextureSize * kVolumeDepth);
  for (uint32_t z = 0; z < kVolumeDepth; ++z) {
    for (uint32_t y = 0; y < kTextureSize; ++y) {
      for (uint32_t x = 0; x < kTextureSize; ++x) {
        linear[(z * kTextureSize + y) * kTextureSize + x] = Rgba(x * 4, y * 4, z * 16);
      }
    }
  }
  host.SetRawTexture(reinterpret_cast<const uint8_t *>(linear.data()), kTextureSize, kTextureSize, kVolumeDepth,
                     kTexturePitch, 4, true, 3);
  ConfigureStage(host, 3, kVolumeDepth, false);
}

// Reads the 32-bit back buffer word at (x, y). The pitch is in bytes, so the offset is applied to a uint8_t pointer.
uint32_t ReadBackBufferWord(const uint8_t *base, uint32_t pitch, uint32_t x, uint32_t y) {
  uint32_t word = 0;
  std::memcpy(&word, base + y * pitch + x * 4, sizeof(word));
  return word;
}
}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * Each page draws three cells side by side with q (texcoord3.w) set to 0, 1 and -1 (cube pages) or 0, 1 and 2
 * (volume page), all with WRAP addressing, point sampling and the same DOT_STR_3D stage setup. The dot products are
 * s = dot1 (texcoord1.x), t = dot2 (texcoord2.x) and r = dot3 (texcoord3.x): stage 0 is white and
 * NV097_SET_DOT_RGBMAPPING is dotmap_zero_to_one, so the dot input is (1, 1, 1). Two probe pixels per cell are read
 * back from the back buffer and printed as RGB hex: A at (0.3125, 0.625) and B at (0.625, 0.3125) of the cell.
 *
 * @tc DotSTR3D_CubeQ_PlusX
 *   Cube map on stage 3 whose +X face encodes R = x * 4, G = y * 4, B = 0 and whose other faces are flat red (-X),
 *   green (+Y), blue (-Y), yellow (+Z) and cyan (-Z). s = +1, t = -1 .. 1 across each cell and r = -1 .. 1 down it.
 *   All three cells (q = 0, 1, -1) are identical: no flat face color appears, R is 0 everywhere and nothing varies
 *   down the cell. G falls from about 0xFC at the left edge to 0x00 at the right edge, i.e. the texel read is +X face
 *   column 0, row (1 - t) * 32. Probe A reads 00AC00 and probe B reads 006000 in every cell.
 *
 * @tc DotSTR3D_CubeQ_MinusX
 *   As DotSTR3D_CubeQ_PlusX with s = -1. The output is identical to DotSTR3D_CubeQ_PlusX: the +X face encoding is
 *   read, with R = 0, G = (1 - t) * 128 across the cell, and the same texels for q = 0, 1 and -1. Probe A reads
 *   00AC00 and probe B reads 006000 in every cell.
 *
 * @tc DotSTR3D_Volume_Q
 *   Volume texture (64x64x16) on stage 3, each texel R = x * 4, G = y * 4, B = z * 16. s = -0.5 .. 1.5 across each
 *   cell, t = -0.5 .. 1.5 down it and r = 0.25. All three cells (q = 0, 1, 2) are identical: the texel read is
 *   (s, t, r) wrapped into the texture, unaffected by q. Each axis spans two wrap periods: a full tile of the x/y
 *   gradients in the center with half tiles around it, R and G resetting to 0 where s and t cross 0 and 1 (at 1/4
 *   and 3/4 of the cell), and B = 0x40 (z = 4) throughout. Probe A reads 20C040 (texel 8, 48, 4) and probe B reads
 *   BC2040 (texel 47, 8, 4) in every cell.
 */
DotSTR3DCubeQTests::DotSTR3DCubeQTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Dot STR 3D cube q", config) {
  tests_["DotSTR3D_CubeQ_PlusX"] = [this]() { TestPage("DotSTR3D_CubeQ_PlusX", false, 1.f); };
  tests_["DotSTR3D_CubeQ_MinusX"] = [this]() { TestPage("DotSTR3D_CubeQ_MinusX", false, -1.f); };
  tests_["DotSTR3D_Volume_Q"] = [this]() { TestPage("DotSTR3D_Volume_Q", true, 0.f); };
}

void DotSTR3DCubeQTests::TestPage(const std::string &name, bool volume, float s_value) {
  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());

  LoadFlatStage(host_, 0);
  LoadFlatStage(host_, 1);
  LoadFlatStage(host_, 2);
  if (volume) {
    LoadVolumeStage3(host_);
  } else {
    LoadCubeStage3(host_);
  }

  for (uint32_t stage = 0; stage < 4; ++stage) {
    host_.SetTextureStageEnabled(stage, true);
  }
  host_.SetShaderStageProgram(TestHost::STAGE_2D_PROJECTIVE, TestHost::STAGE_DOT_PRODUCT, TestHost::STAGE_DOT_PRODUCT,
                              TestHost::STAGE_DOT_STR_3D);
  host_.SetupTextureStages();

  host_.SetFinalCombiner0Just(TestHost::SRC_TEX3);
  host_.SetFinalCombiner1Just(TestHost::SRC_TEX3, true);

  host_.PrepareDraw(kBackgroundColor);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DOT_RGBMAPPING, 0);
  Pushbuffer::End();

  for (uint32_t cell = 0; cell < 3; ++cell) {
    const float left = kCellLeft0 + kCellSpacing * static_cast<float>(cell);
    const float top = kCellTop;
    const int32_t *cell_q = volume ? kVolumeCellQ : kCubeCellQ;
    const float q = static_cast<float>(cell_q[cell]);

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    for (auto &corner : kCornerFraction) {
      const float cx = corner[0];
      const float cy = corner[1];
      float s = 0.f;
      float t = 0.f;
      float r = 0.f;
      if (volume) {
        s = -0.5f + 2.f * cx;
        t = -0.5f + 2.f * cy;
        r = 0.25f;
      } else {
        s = s_value;
        t = -1.f + 2.f * cx;
        r = -1.f + 2.f * cy;
      }
      host_.SetTexCoord0(0.5f, 0.5f);
      host_.SetTexCoord1(s, 0.f, 0.f, 0.f);
      host_.SetTexCoord2(t, 0.f, 0.f, 0.f);
      host_.SetTexCoord3(r, 0.f, 0.f, q);
      host_.SetVertex(left + cx * kCellWidth, top + cy * kCellHeight, 0.f, 1.f);
    }
    host_.End();
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::End();

  // Readback after the GPU is idle. The back buffer is read through a byte pointer and its pitch.
  TestHost::PBKitBusyWait();
  auto *base = reinterpret_cast<const uint8_t *>(pb_back_buffer());
  const uint32_t pitch = pb_back_buffer_pitch();

  pb_printat(0, 0, "%s", volume ? "3D texture, WRAP" : "Cube +X encoded, WRAP");
  pb_printat(1, 0, "%s", volume ? "stage 3 volume 64x64x16" : "-X red, +Y grn, -Y blu, +Z yel, -Z cyan");
  for (uint32_t cell = 0; cell < 3; ++cell) {
    const uint32_t column = kCellTextColumn[cell];
    pb_printat(2, column, "q=%d", (volume ? kVolumeCellQ : kCubeCellQ)[cell]);
    if (volume) {
      pb_printat(3, column, "s=-0.5..1.5");
      pb_printat(4, column, "t=-0.5..1.5 r=.25");
    } else {
      pb_printat(3, column, "s=%+d", s_value > 0 ? 1 : -1);
      pb_printat(4, column, "t=-1..1 r=-1..1");
    }

    const float left = kCellLeft0 + kCellSpacing * static_cast<float>(cell);
    for (uint32_t probe = 0; probe < 2; ++probe) {
      const auto px = static_cast<uint32_t>(left + kProbeFraction[probe][0] * kCellWidth);
      const auto py = static_cast<uint32_t>(kCellTop + kProbeFraction[probe][1] * kCellHeight);
      const uint32_t word = ReadBackBufferWord(base, pitch, px, py);
      const uint32_t rgb = word & 0x00FFFFFF;
      pb_printat(13 + probe, column, "%c %06X", probe == 0 ? 'A' : 'B', rgb);
    }
  }
  pb_draw_text_screen();

  FinishDraw(name);

  host_.SetShaderStageProgram(TestHost::STAGE_NONE);
  for (uint32_t stage = 0; stage < 4; ++stage) {
    host_.SetTextureStageEnabled(stage, false);
  }
  host_.SetupTextureStages();
}
