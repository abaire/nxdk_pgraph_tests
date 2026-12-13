#include "screen_z_precision_tests.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <windows.h>
#pragma clang diagnostic pop

#include <xboxkrnl/xboxkrnl.h>

#include <memory>
#include <utility>

#include "debug_output.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "third_party/gpu_m2m.h"
#include "xbox_math_matrix.h"

namespace {

constexpr uint32_t kCellsPerRow = 8;
constexpr uint32_t kNumRows = 4;

constexpr float kTwo22 = 4194304.f;
constexpr float kTwo23 = 8388608.f;
constexpr float kTwo24 = 16777216.f;

struct Row {
  const char* label;
  float first;
  float step;
};

// Every value is exactly representable as a 32-bit float.
constexpr Row kRows[kNumRows] = {
    {"2^23 - 4 .. 2^23 + 3, step 1", kTwo23 - 4.f, 1.f},
    {"2^24 - 8 .. 2^24 - 1, step 1", kTwo24 - 8.f, 1.f},
    {"2^24 .. 2^24 + 14, step 2", kTwo24, 2.f},
    {"2^22 .. 2^22 + 3.5, step 0.5", kTwo22, 0.5f},
};

constexpr float kCellWidth = 40.f;
constexpr float kCellHeight = 20.f;
constexpr uint32_t kRowTextStride = 3;
constexpr uint32_t kFirstTextRow = 2;

// Text row of the label of data row `row`; the values are on the next row and the cells are on the one after that.
constexpr uint32_t LabelTextRow(uint32_t row) { return kFirstTextRow + kRowTextStride * row; }
constexpr float CellTop(uint32_t row) { return static_cast<float>(25 + 25 * (LabelTextRow(row) + 2) + 2); }
constexpr float CellLeft(uint32_t cell) { return static_cast<float>(20 + 10 * (1 + 7 * cell)); }

// ScreenZ_FloatZeta_Ramps: each row draws an 8 pixel and a 64 pixel wide quad whose screen z goes from the left word to
// the right word, both given as 24-bit float zeta words (e8m16) so the values are exact.
struct FloatRamp {
  const char* label;
  uint32_t left_word;
  uint32_t right_word;
};

constexpr uint32_t kNumFloatRamps = 7;
constexpr FloatRamp kFloatRamps[kNumFloatRamps] = {
    {"0 .. 2^-17", 0x000000, 0x6E0000},     {"2^-37 .. 0.5", 0x5A0000, 0x7E0000}, {"0.5 .. 2^-37", 0x7E0000, 0x5A0000},
    {"2^-17 .. 2^-16", 0x6E0000, 0x6F0000}, {"0.25 .. 0.75", 0x7D0000, 0x7E8000}, {"1 .. 2^16", 0x7F0000, 0x8F0000},
    {"0 .. 1", 0x000000, 0x7F0000},
};

constexpr uint32_t kFloatRampFirstTextRow = 1;
constexpr uint32_t kFloatRampHeight = 8;
constexpr uint32_t kFloatRampNarrowLeft = 400;
constexpr uint32_t kFloatRampNarrowWidth = 8;
constexpr uint32_t kFloatRampWideLeft = 424;
constexpr uint32_t kFloatRampWideWidth = 64;

// Text row of the label of ramp `row`; the words of the narrow quad are printed on the next text row.
constexpr uint32_t FloatRampTextRow(uint32_t row) { return kFloatRampFirstTextRow + 2 * row; }
constexpr uint32_t FloatRampTop(uint32_t row) { return 25 + 25 * FloatRampTextRow(row) + 8; }

constexpr uint32_t kDepthClearValue = 0x123456;

void SetupDepthWriteState(TestHost& host, float max_depth) {
  host.SetupControl0(false, false);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, true);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);
  Pushbuffer::Push(NV097_SET_COMPRESS_ZBUFFER_EN, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CLAMP);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_BIAS, 0.f);
  Pushbuffer::PushF(NV097_SET_POLYGON_OFFSET_SCALE_FACTOR, 0.f);
  Pushbuffer::Push(NV097_SET_POLY_OFFSET_FILL_ENABLE, false);
  Pushbuffer::End();
  host.SetDepthClip(0.0f, max_depth);

  host.SetTextureStageEnabled(0, false);
  host.SetShaderStageProgram(TestHost::STAGE_NONE);
  host.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
}

void RestoreDepthState() {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_LESS);
  Pushbuffer::Push(NV097_SET_STENCIL_MASK, 0xFF);
  Pushbuffer::Push(NV097_SET_ZMIN_MAX_CONTROL, NV097_SET_ZMIN_MAX_CONTROL_CULL_NEAR_FAR_EN_TRUE |
                                                   NV097_SET_ZMIN_MAX_CONTROL_ZCLAMP_EN_CULL |
                                                   NV097_SET_ZMIN_MAX_CONTROL_CULL_IGNORE_W_FALSE);
  Pushbuffer::End();
}

void RestoreSurfaceAndMatrices(TestHost& host) {
  host.SetDepthBufferFloatMode(false);
  host.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z16, host.GetFramebufferWidth(),
                        host.GetFramebufferHeight());
  host.SetupControl0();
  host.SetVertexShaderProgram(nullptr);
  host.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

//! Copies the framebuffer zeta surface to CPU memory with M2M.
class ZetaReadback {
 public:
  explicit ZetaReadback(uint32_t height) : pitch_(pb_depth_stencil_pitch()) {
    const uint32_t size = pitch_ * height;
    buffer_ = static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(size, 0, MAXRAM, 0, PAGE_READWRITE));
    ASSERT(buffer_ && "Failed to allocate contiguous buffer for depth readback");
    ASSERT(gpum_copy(buffer_, pb_depth_stencil_buffer(), size) && "Failed to copy depth buffer with M2M");
  }
  ~ZetaReadback() { MmFreeContiguousMemory(buffer_); }
  ZetaReadback(const ZetaReadback&) = delete;
  ZetaReadback& operator=(const ZetaReadback&) = delete;

  //! Returns the 24-bit depth word at the given pixel.
  [[nodiscard]] uint32_t Word(uint32_t x, uint32_t y) const {
    return *reinterpret_cast<const uint32_t*>(buffer_ + y * pitch_ + x * 4) >> 8;
  }

 private:
  uint32_t pitch_;
  uint8_t* buffer_;
};

//! Prints `label` and the depth word at the center of each cell of data row `row`.
void PrintCellWords(const ZetaReadback& zeta, uint32_t row, const char* label) {
  pb_printat(LabelTextRow(row), 1, "%s", label);
  const auto y = static_cast<uint32_t>(CellTop(row) + kCellHeight * 0.5f);
  for (uint32_t cell = 0; cell < kCellsPerRow; ++cell) {
    const auto x = static_cast<uint32_t>(CellLeft(cell) + kCellWidth * 0.5f);
    pb_printat(LabelTextRow(row) + 1, 1 + 7 * cell, "%06X", zeta.Word(x, y));
  }
}

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * Every page clears depth to 0x123456, a word that no cell produces, so an undrawn cell is recognizable.
 *
 * @tc ScreenZ_Precision_FixedFunction
 *   Draws 4 rows of 8 flat quads on a 24-bit fixed point zeta surface (depth test ALWAYS, depth clip 0..2^26 with
 *   clamping, no polygon offset), each quad at a different constant screen space z, and prints the zeta word at the
 *   center of each quad as 24-bit hex. The fixed function pipeline is used with identity model view, a composite
 *   matrix that produces screen coordinates with a z scale of 1 (vertex w = 1) and a zero viewport offset.
 *   Expected words:
 *   2^23 - 4 .. 2^23 + 3, step 1: 7FFFFC 7FFFFD 7FFFFE 7FFFFF 800000 800001 800002 800003 (z is exact through 2^23).
 *   2^24 - 8 .. 2^24 - 1, step 1: FFFFF8 .. FFFFFF, one word per unit up to the largest 24-bit word.
 *   2^24 .. 2^24 + 14, step 2: FFFFFF for every cell (z at or above 2^24 saturates).
 *   2^22 .. 2^22 + 3.5, step 0.5: 400000 400000 400001 400001 400002 400002 400003 400003 (fractional z truncates).
 *
 * @tc ScreenZ_Precision_Program
 *   As ScreenZ_Precision_FixedFunction using the passthrough vertex program, which outputs the vertex z unchanged. The
 *   words are identical to ScreenZ_Precision_FixedFunction.
 *
 * @tc ScreenZ_FixedFunction_Assumptions
 *   Shows which viewport state the fixed function path applies to screen z. Four rows of 8 flat quads at
 *   z = 2^23 + 0 .. 7 on the fixed function path, with the x/y viewport offset 0 on every row:
 *   row 1: viewport z scale 0, viewport z offset 0, composite z scale 1;
 *   row 2: as row 1 with viewport z scale 16777215;
 *   row 3: as row 1 with viewport z offset 1000;
 *   row 4: composite z scale 256 with vertex z = z / 256.
 *   Rows 1, 2 and 4 read 800000 .. 800007: the viewport z scale is not applied and the composite matrix z row is
 *   applied exactly. Row 3 reads 8003E8 .. 8003EF: the viewport z offset is added. (The x/y viewport offset is added
 *   as well, which is why every page that draws through the fixed function path here sets it to 0.)
 *
 * @tc ScreenZ_FloatZeta_Ramps
 *   Draws 7 rows on a 24-bit float zeta surface (Z24S8 with NV097_SET_CONTROL0_Z_FORMAT_FLOAT, depth test ALWAYS,
 *   clip range 0 .. 1e30) with the passthrough vertex program. Each row has an 8x8 quad and a 64x8 quad whose left
 *   corners have the row's first z and whose right corners have its second z, both given as exact float zeta words
 *   (exponent in bits 23..16, 16 bit mantissa). The CPU then paints every pixel of both quads with its stored word as
 *   the color (red = bits 23..16, green = 15..8, blue = 7..0) and prints the words at the center row of the 8x8 quad,
 *   x = 0 .. 7. Every printed word is z interpolated linearly in screen space at the pixel center, x + 0.5, with the
 *   mantissa truncated to 16 bits:
 *   0 .. 2^-17: 6A0000 6B8000 6C4000 6CC000 6D2000 6D6000 6DA000 6DE000.
 *   2^-37 .. 0.5: 7A0000 7B8000 7C4000 7CC000 7D2000 7D6000 7DA000 7DE000.
 *   0.5 .. 2^-37: the same words as 2^-37 .. 0.5 in reverse order.
 *   2^-17 .. 2^-16: 6E1000 6E3000 6E5000 6E7000 6E9000 6EB000 6ED000 6EF000.
 *   0.25 .. 0.75: 7D2000 7D6000 7DA000 7DE000 7E1000 7E3000 7E5000 7E7000.
 *   1 .. 2^16: 8B000F 8C8006 8D4002 8DC002 8E2000 8E6000 8EA000 8EE000.
 *   0 .. 1: 7B0000 7C8000 7D4000 7DC000 7E2000 7E6000 7EA000 7EE000.
 */
ScreenZPrecisionTests::ScreenZPrecisionTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Screen z precision", config) {
  tests_["ScreenZ_Precision_FixedFunction"] = [this]() { Test("ScreenZ_Precision_FixedFunction", true); };
  tests_["ScreenZ_Precision_Program"] = [this]() { Test("ScreenZ_Precision_Program", false); };
  tests_["ScreenZ_FixedFunction_Assumptions"] = [this]() {
    TestFixedFunctionAssumptions("ScreenZ_FixedFunction_Assumptions");
  };
  tests_["ScreenZ_FloatZeta_Ramps"] = [this]() { TestFloatZetaRamps("ScreenZ_FloatZeta_Ramps"); };
}

void ScreenZPrecisionTests::Test(const std::string& name, bool fixed_function) {
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(false);

  if (fixed_function) {
    host_.SetVertexShaderProgram(nullptr);
    host_.SetDefaultViewportAndFixedFunctionMatrices();
    // Keep the default projection but make the z row an identity so that screen z equals vertex z.
    matrix4_t projection;
    MatrixCopyMatrix(projection, host_.GetFixedFunctionProjectionMatrix());
    projection[2][2] = 1.f;
    host_.SetFixedFunctionProjectionMatrix(projection);
    // The composite matrix already produces screen coordinates and the fixed function path adds the viewport offset.
    host_.SetViewportOffset(0.f, 0.f, 0.f, 0.f);
  } else {
    host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  }

  host_.PrepareDraw(0xFF222222, kDepthClearValue);
  SetupDepthWriteState(host_, kTwo24 * 4.f);

  for (uint32_t row = 0; row < kNumRows; ++row) {
    for (uint32_t cell = 0; cell < kCellsPerRow; ++cell) {
      const float z = kRows[row].first + kRows[row].step * static_cast<float>(cell);
      const float left = CellLeft(cell);
      const float top = CellTop(row);
      const float right = left + kCellWidth;
      const float bottom = top + kCellHeight;

      host_.SetDiffuse(0.4f + 0.07f * static_cast<float>(cell), 0.3f + 0.15f * static_cast<float>(row), 0.8f, 1.f);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      if (fixed_function) {
        vector_t world;
        const float xy[4][2] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
        for (auto& corner : xy) {
          vector_t screen{corner[0], corner[1], z, 1.f};
          host_.UnprojectPoint(world, screen, z);
          // Pass the exact value rather than whatever the inverse matrix produced.
          world[2] = z;
          host_.SetVertex(world);
        }
      } else {
        host_.SetVertex(left, top, z, 1.f);
        host_.SetVertex(right, top, z, 1.f);
        host_.SetVertex(right, bottom, z, 1.f);
        host_.SetVertex(left, bottom, z, 1.f);
      }
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  {
    ZetaReadback zeta(host_.GetFramebufferHeight());
    for (uint32_t row = 0; row < kNumRows; ++row) {
      PrintCellWords(zeta, row, kRows[row].label);
    }
  }

  RestoreDepthState();

  pb_printat(0, 0, "%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name, true);

  RestoreSurfaceAndMatrices(host_);
}

void ScreenZPrecisionTests::TestFixedFunctionAssumptions(const std::string& name) {
  struct RowSetup {
    const char* label;
    float viewport_scale_z;
    float viewport_offset_z;
    float composite_scale_z;
  };
  static constexpr RowSetup kSetups[kNumRows] = {
      {"vp scale 0, composite 1", 0.f, 0.f, 1.f},
      {"vp scale 16777215, composite 1", 16777215.f, 0.f, 1.f},
      {"vp offset z 1000, composite 1", 0.f, 1000.f, 1.f},
      {"vp scale 0, composite 256, z/256", 0.f, 0.f, 256.f},
  };

  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.SetDepthBufferFloatMode(false);
  host_.SetVertexShaderProgram(nullptr);
  host_.SetDefaultViewportAndFixedFunctionMatrices();
  host_.PrepareDraw(0xFF222222, kDepthClearValue);
  SetupDepthWriteState(host_, kTwo24 * 4.f);

  matrix4_t base_projection;
  MatrixCopyMatrix(base_projection, host_.GetFixedFunctionProjectionMatrix());

  for (uint32_t row = 0; row < kNumRows; ++row) {
    const RowSetup& setup = kSetups[row];
    host_.SetViewportScale(320.f, -240.f, setup.viewport_scale_z, 0.f);
    // The composite matrix already produces screen x and y.
    host_.SetViewportOffset(0.f, 0.f, setup.viewport_offset_z, 0.f);
    matrix4_t projection;
    MatrixCopyMatrix(projection, base_projection);
    projection[2][2] = setup.composite_scale_z;
    host_.SetFixedFunctionProjectionMatrix(projection);

    for (uint32_t cell = 0; cell < kCellsPerRow; ++cell) {
      const float z = kTwo23 + static_cast<float>(cell);
      const float world_z = z / setup.composite_scale_z;
      const float left = CellLeft(cell);
      const float top = CellTop(row);
      const float right = left + kCellWidth;
      const float bottom = top + kCellHeight;

      host_.SetDiffuse(0.4f + 0.07f * static_cast<float>(cell), 0.3f + 0.15f * static_cast<float>(row), 0.8f, 1.f);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      vector_t world;
      const float xy[4][2] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
      for (auto& corner : xy) {
        vector_t screen{corner[0], corner[1], z, 1.f};
        host_.UnprojectPoint(world, screen, world_z);
        world[2] = world_z;
        host_.SetVertex(world);
      }
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  {
    ZetaReadback zeta(host_.GetFramebufferHeight());
    for (uint32_t row = 0; row < kNumRows; ++row) {
      PrintCellWords(zeta, row, kSetups[row].label);
    }
  }

  RestoreDepthState();

  pb_printat(0, 0, "%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name, true);

  RestoreSurfaceAndMatrices(host_);
}

void ScreenZPrecisionTests::TestFloatZetaRamps(const std::string& name) {
  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.SetDepthBufferFloatMode(true);
  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight());
  host_.PrepareDraw(0xFF222222, kDepthClearValue);
  SetupDepthWriteState(host_, host_.GetMaxDepthBufferValue());
  host_.SetDiffuse(0.5f, 0.5f, 0.5f, 1.f);

  for (uint32_t row = 0; row < kNumFloatRamps; ++row) {
    const float z_left = z24_to_float(kFloatRamps[row].left_word);
    const float z_right = z24_to_float(kFloatRamps[row].right_word);
    const auto top = static_cast<float>(FloatRampTop(row));
    const auto bottom = top + static_cast<float>(kFloatRampHeight);
    for (auto [x, width] :
         {std::pair{kFloatRampNarrowLeft, kFloatRampNarrowWidth}, std::pair{kFloatRampWideLeft, kFloatRampWideWidth}}) {
      const auto left = static_cast<float>(x);
      const auto right = static_cast<float>(x + width);
      host_.Begin(TestHost::PRIMITIVE_QUADS);
      host_.SetVertex(left, top, z_left, 1.f);
      host_.SetVertex(right, top, z_right, 1.f);
      host_.SetVertex(right, bottom, z_right, 1.f);
      host_.SetVertex(left, bottom, z_left, 1.f);
      host_.End();
    }
  }

  host_.PBKitBusyWait();

  {
    ZetaReadback zeta(host_.GetFramebufferHeight());

    // Paint both quads of every row with their stored words.
    const uint32_t framebuffer_pitch = pb_back_buffer_pitch();
    auto framebuffer = reinterpret_cast<uint8_t*>(pb_back_buffer());
    for (uint32_t row = 0; row < kNumFloatRamps; ++row) {
      const uint32_t top = FloatRampTop(row);
      for (uint32_t y = top; y < top + kFloatRampHeight; ++y) {
        auto dst = reinterpret_cast<uint32_t*>(framebuffer + y * framebuffer_pitch);
        for (uint32_t x = kFloatRampNarrowLeft; x < kFloatRampWideLeft + kFloatRampWideWidth; ++x) {
          if (x >= kFloatRampNarrowLeft + kFloatRampNarrowWidth && x < kFloatRampWideLeft) {
            continue;
          }
          dst[x] = 0xFF000000 | zeta.Word(x, y);
        }
      }

      pb_printat(FloatRampTextRow(row), 1, "%s", kFloatRamps[row].label);
      const uint32_t center_y = top + kFloatRampHeight / 2;
      for (uint32_t i = 0; i < kFloatRampNarrowWidth; ++i) {
        pb_printat(FloatRampTextRow(row) + 1, 1 + 7 * i, "%06X", zeta.Word(kFloatRampNarrowLeft + i, center_y));
      }
    }
  }

  RestoreDepthState();

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(0, 30, "word = RGB");
  pb_draw_text_screen();

  FinishDraw(name, true);

  RestoreSurfaceAndMatrices(host_);
}
