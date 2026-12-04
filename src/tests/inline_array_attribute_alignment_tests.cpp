#include "inline_array_attribute_alignment_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "pushbuffer.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"

namespace {

struct Spacer {
  const char* label;
  uint32_t format;
  // 0 indicates that the spacer is disabled.
  uint32_t count;
};

constexpr Spacer kSpacers[] = {
    {"None", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F, 0},
    {"UB_OGL x1", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 1},
    {"UB_OGL x2", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 2},
    {"UB_OGL x3", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 3},
    {"S1 x1", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S1, 1},
    {"S1 x3", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S1, 3},
    {"S32K x1", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K, 1},
    {"S32K x3", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K, 3},
};

// Cells are laid out in a 4x2 grid aligned to the pbkit text grid (column c is at X = 20 + 10c, row r at Y = 25 + 25r).
constexpr uint32_t kCellsPerRow = 4;
constexpr uint32_t kCellTextColumns = 15;
constexpr uint32_t kCellFirstTextColumn = 1;
constexpr uint32_t kCellLabelTextRows[] = {2, 9};
constexpr uint32_t kCellQuadsTop[] = {100, 280};
constexpr uint32_t kCellQuadsLeftInset = 9;
constexpr uint32_t kCellClipWidth = 140;
constexpr uint32_t kCellClipHeight = 130;
constexpr uint32_t kCellClipMargin = 4;

// Each cell renders a kQuadsPerSide x kQuadsPerSide grid of quads.
constexpr uint32_t kQuadsPerSide = 4;
constexpr uint32_t kQuadPitch = 32;
constexpr uint32_t kQuadSize = 26;

// Spacer and color bytes avoid 0x7F and 0xFF so that misaligned reads of the packed layouts are unlikely to produce
// NaN/Inf positions.
constexpr uint8_t kSpacerByte = 0x10;
constexpr uint8_t kAlphaByte = 0xC0;

constexpr uint32_t kSpacerSlots[] = {NV2A_VERTEX_ATTR_WEIGHT, NV2A_VERTEX_ATTR_15};

void SetVertexAttribute(uint32_t index, uint32_t format, uint32_t size) {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_VERTEX_DATA_ARRAY_FORMAT + index * 4,
                   MASK(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE, format) |
                       MASK(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_SIZE, size) |
                       MASK(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_STRIDE, 0));
  Pushbuffer::End();
}

void ClearVertexAttributes() {
  for (uint32_t i = 0; i < 16; ++i) {
    SetVertexAttribute(i, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F, 0);
  }
}

uint32_t ComponentSize(uint32_t format) {
  switch (format) {
    case NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S1:
    case NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K:
      return 2;
    case NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D:
    case NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL:
      return 1;
    default:
      return 4;
  }
}

void PadTo(std::vector<uint8_t>& buffer, uint32_t alignment) {
  while (buffer.size() % alignment) {
    buffer.push_back(0);
  }
}

void AppendFloat(std::vector<uint8_t>& buffer, float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  for (uint32_t i = 0; i < 4; ++i) {
    buffer.push_back(static_cast<uint8_t>(bits >> (i * 8)));
  }
}

void AppendSpacer(std::vector<uint8_t>& buffer, const Spacer& spacer, bool padded) {
  if (!spacer.count) {
    return;
  }
  const uint32_t component_size = ComponentSize(spacer.format);
  // Packed layouts align each attribute to its component size, matching xemu's original implementation.
  PadTo(buffer, padded ? 4 : component_size);
  buffer.insert(buffer.end(), component_size * spacer.count, kSpacerByte);
}

void DrawCell(uint32_t left, uint32_t top, uint32_t spacer_slot, const Spacer& spacer, bool padded) {
  ClearVertexAttributes();
  SetVertexAttribute(NV2A_VERTEX_ATTR_POSITION, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F, 3);
  SetVertexAttribute(NV2A_VERTEX_ATTR_DIFFUSE, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D, 4);
  if (spacer.count) {
    SetVertexAttribute(spacer_slot, spacer.format, spacer.count);
  }

  const bool spacer_before_diffuse = spacer_slot < NV2A_VERTEX_ATTR_DIFFUSE;

  static constexpr uint32_t kCornerX[] = {0, kQuadSize, kQuadSize, 0};
  static constexpr uint32_t kCornerY[] = {0, 0, kQuadSize, kQuadSize};

  std::vector<uint8_t> data;
  for (uint32_t row = 0; row < kQuadsPerSide; ++row) {
    for (uint32_t col = 0; col < kQuadsPerSide; ++col) {
      const uint32_t quad_left = left + col * kQuadPitch;
      const uint32_t quad_top = top + row * kQuadPitch;
      const auto red = static_cast<uint8_t>(0x30 + col * 0x30);
      const auto green = static_cast<uint8_t>(0x30 + row * 0x30);

      for (uint32_t corner = 0; corner < 4; ++corner) {
        AppendFloat(data, static_cast<float>(quad_left + kCornerX[corner]));
        AppendFloat(data, static_cast<float>(quad_top + kCornerY[corner]));
        AppendFloat(data, 0.f);

        if (spacer_before_diffuse) {
          AppendSpacer(data, spacer, padded);
        }

        // UB_D3D components are stored as BGRA.
        PadTo(data, padded ? 4 : 1);
        data.push_back(static_cast<uint8_t>(0x20 + corner * 0x30));
        data.push_back(green);
        data.push_back(red);
        data.push_back(kAlphaByte);

        if (!spacer_before_diffuse) {
          AppendSpacer(data, spacer, padded);
        }

        if (padded) {
          PadTo(data, 4);
        }
      }
    }
  }
  PadTo(data, 4);

  std::vector<DWORD> dwords(data.size() / 4);
  memcpy(dwords.data(), data.data(), data.size());

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_BEGIN_END, TestHost::PRIMITIVE_QUADS);
  Pushbuffer::PushN(NV2A_SUPPRESS_COMMAND_INCREMENT(NV097_INLINE_ARRAY), dwords.size(), dwords.data());
  Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
  Pushbuffer::End();
}

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc Mid_Padded
 *   Draws 8 cells via NV097_INLINE_ARRAY, each a 4x4 grid of quads with a float3 screen-space position and a UB_D3D
 *   x4 diffuse color (passthrough vertex shader, final combiner outputs diffuse). Every cell except "None" also
 *   enables a "spacer" attribute in the weight slot, which sits between position and diffuse and is ignored by the
 *   shader: UB_OGL x1, x2, x3, S1 x1, x3, or S32K x1, x3. Each cell is confined to its own region via the window
 *   clip. The spacer is zero-padded to a 4-byte boundary, so diffuse starts at byte 16 (byte 20 for the 6-byte
 *   spacers) and the vertex stride is 20 or 24 bytes.
 *   All 8 cells are identical to the "None" cell, showing that the hardware starts each inline array attribute on a
 *   4-byte boundary.
 *
 * @tc Mid_Packed
 *   Same as Mid_Padded, but the spacer is not padded. Diffuse immediately follows the spacer at byte 13, 14, 15, or 18,
 *   and the vertex stride is 17, 18, 19, or 22 bytes. This matches xemu's layout prior to
 *   https://github.com/xemu-project/xemu/commit/0a43ed5f33a866fdd0d6921d3e266fa44e382d39
 *   The "None" cell renders the 4x4 grid. Every other cell is garbled (wrong colors and exploded geometry, clipped to
 *   the cell) because the hardware reads the data as if every attribute were padded to 4 bytes.
 *
 * @tc End_Padded
 *   Same as Mid_Padded, but the spacer is placed in slot 15, after diffuse, so it only affects the vertex stride.
 *   The spacer is zero-padded to a 4-byte boundary, giving a vertex stride of 20 or 24 bytes.
 *   All 8 cells are identical to the "None" cell, showing that the hardware rounds the inline array vertex stride up
 *   to a multiple of 4 bytes.
 *
 * @tc End_Packed
 *   Same as End_Padded, but the spacer is not padded, giving a vertex stride of 17, 18, 19, or 22 bytes. This matches
 *   xemu's layout prior to https://github.com/xemu-project/xemu/commit/0a43ed5f33a866fdd0d6921d3e266fa44e382d39
 *   (the cause of the vertex explosion in NHL Hitz Pro, xemu#1850).
 *   The "None" cell renders the 4x4 grid. Every other cell is garbled (exploded geometry, clipped to the cell)
 *   because the hardware reads each vertex after the first from the wrong offset.
 */
InlineArrayAttributeAlignmentTests::InlineArrayAttributeAlignmentTests(TestHost& host, std::string output_dir,
                                                                       const Config& config)
    : TestSuite(host, std::move(output_dir), "Inline array attribute alignment", config) {
  for (auto spacer_slot : kSpacerSlots) {
    for (auto padded : {true, false}) {
      std::string name =
          std::string(spacer_slot == NV2A_VERTEX_ATTR_WEIGHT ? "Mid" : "End") + (padded ? "_Padded" : "_Packed");
      tests_[name] = [this, name, spacer_slot, padded]() { Test(name, spacer_slot, padded); };
    }
  }
}

void InlineArrayAttributeAlignmentTests::Initialize() {
  TestSuite::Initialize();
  host_.SetCombinerControl(1);
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
}

void InlineArrayAttributeAlignmentTests::TearDownTest() {
  ClearVertexAttributes();
  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());
  TestSuite::TearDownTest();
}

void InlineArrayAttributeAlignmentTests::Test(const std::string& name, uint32_t spacer_slot, bool padded) {
  host_.PrepareDraw(0xFF202020);

  for (uint32_t i = 0; i < sizeof(kSpacers) / sizeof(kSpacers[0]); ++i) {
    const uint32_t cell_col = i % kCellsPerRow;
    const uint32_t cell_row = i / kCellsPerRow;
    const uint32_t text_col = kCellFirstTextColumn + cell_col * kCellTextColumns;
    const uint32_t cell_left = 20 + 10 * text_col;
    const uint32_t quads_top = kCellQuadsTop[cell_row];
    const uint32_t clip_top = quads_top - kCellClipMargin;

    host_.SetWindowClip(cell_left + kCellClipWidth, clip_top + kCellClipHeight, cell_left, clip_top);
    DrawCell(cell_left + kCellQuadsLeftInset, quads_top, spacer_slot, kSpacers[i], padded);

    pb_printat(kCellLabelTextRows[cell_row], text_col, "%s", kSpacers[i].label);
  }

  host_.SetWindowClip(host_.GetFramebufferWidth(), host_.GetFramebufferHeight());

  pb_printat(0, 0, "%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}
