#include "ub_attribute_fill_tests.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "pushbuffer.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"

namespace {

struct Format {
  const char* label;
  uint32_t type;
};

constexpr Format kFormats[] = {
    {"UB_D3D", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D},
    {"UB_OGL", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL},
};

// The 4 component cell is the reference that shows how the bytes map to color channels.
constexpr uint32_t kComponentCounts[] = {1, 2, 3, 4};

// Bytes supplied for components 0..3. Every value is distinct and neither 0x00 nor 0xFF, so each channel of a cell
// identifies the byte (or the fill value) that reached it.
constexpr uint8_t kComponentBytes[] = {0x40, 0x80, 0xC0, 0xE0};

// Unused bytes in the 4 byte slot of an attribute with fewer than 4 components.
constexpr uint8_t kSlotPadByte = 0x5A;

// Cells are laid out in a 4x2 grid aligned to the pbkit text grid (column c is at X = 20 + 10c, row r at Y = 25 + 25r).
constexpr uint32_t kCellsPerRow = 4;
constexpr uint32_t kCellTextColumns = 15;
constexpr uint32_t kCellFirstTextColumn = 1;
constexpr uint32_t kCellLabelTextRows[] = {2, 9};
constexpr uint32_t kCellReadbackTextRows[] = {8, 15};
constexpr uint32_t kCellQuadsTop[] = {100, 280};
constexpr uint32_t kCellQuadWidth = 58;
constexpr uint32_t kCellQuadHeight = 100;
constexpr uint32_t kCellQuadGap = 8;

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

void AppendFloat(std::vector<uint8_t>& buffer, float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  for (uint32_t i = 0; i < 4; ++i) {
    buffer.push_back(static_cast<uint8_t>(bits >> (i * 8)));
  }
}

// Draws one quad whose four vertices carry the same UB attribute in the diffuse slot.
void DrawQuad(uint32_t left, uint32_t top, uint32_t type, uint32_t count) {
  ClearVertexAttributes();
  SetVertexAttribute(NV2A_VERTEX_ATTR_POSITION, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F, 3);
  SetVertexAttribute(NV2A_VERTEX_ATTR_DIFFUSE, type, count);

  static constexpr uint32_t kCornerX[] = {0, kCellQuadWidth, kCellQuadWidth, 0};
  static constexpr uint32_t kCornerY[] = {0, 0, kCellQuadHeight, kCellQuadHeight};

  std::vector<uint8_t> data;
  for (uint32_t corner = 0; corner < 4; ++corner) {
    AppendFloat(data, static_cast<float>(left + kCornerX[corner]));
    AppendFloat(data, static_cast<float>(top + kCornerY[corner]));
    AppendFloat(data, 0.f);
    for (uint32_t i = 0; i < 4; ++i) {
      data.push_back(i < count ? kComponentBytes[i] : kSlotPadByte);
    }
  }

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
 * @tc UB_Attribute_Fill
 *   Draws 8 cells via NV097_INLINE_ARRAY: UB_D3D (top row) and UB_OGL (bottom row), each declared with 1, 2, 3 and 4
 *   components in the diffuse slot (passthrough vertex shader). Each cell has two quads that use the same attribute
 *   data. The data is the first N of the bytes 0x40, 0x80, 0xC0, 0xE0, followed by 0x5A bytes up to the 4-byte
 *   boundary.
 *   The left quad of a cell shows the diffuse RGB (final combiner outputs diffuse, alpha forced to 1). The right
 *   quad shows the diffuse alpha as a gray level (final combiner outputs diffuse alpha in all channels).
 *   The 4 component cells show which byte reaches which channel for each type. In the 1, 2 and 3 component cells the
 *   channels that the supplied bytes do not reach show what the hardware fills in for the missing components. Each
 *   cell is independent of the others: vertex attribute formats and the combiner are set again before every quad.
 *   The page also prints, under every cell, the 24-bit color read back from the center of the left quad and the gray
 *   level (the alpha) read from the center of the right quad. UB_D3D with 1 to 3 components is not known to be a
 * defined combination; the cells record whatever the hardware does with it (a normal color, a different channel order,
 * a background-colored cell when nothing is drawn, or a garbled draw).
 */
UBAttributeFillTests::UBAttributeFillTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "UB attribute fill", config) {
  tests_["UB_Attribute_Fill"] = [this]() { Test("UB_Attribute_Fill"); };
}

void UBAttributeFillTests::Initialize() {
  TestSuite::Initialize();
  host_.SetCombinerControl(1);
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
}

void UBAttributeFillTests::TearDownTest() {
  ClearVertexAttributes();
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  TestSuite::TearDownTest();
}

void UBAttributeFillTests::Test(const std::string& name) {
  host_.PrepareDraw(0xFF202020);

  struct Probe {
    uint32_t text_row;
    uint32_t text_col;
    uint32_t rgb_x;
    uint32_t alpha_x;
    uint32_t y;
  };
  Probe probes[sizeof(kFormats) / sizeof(kFormats[0]) * sizeof(kComponentCounts) / sizeof(kComponentCounts[0])];

  uint32_t cell = 0;
  for (const auto& format : kFormats) {
    for (auto count : kComponentCounts) {
      const uint32_t cell_col = cell % kCellsPerRow;
      const uint32_t cell_row = cell / kCellsPerRow;
      const uint32_t text_col = kCellFirstTextColumn + cell_col * kCellTextColumns;
      const uint32_t cell_left = 20 + 10 * text_col;
      const uint32_t quads_top = kCellQuadsTop[cell_row];

      // RGB of the attribute, alpha forced to 1.
      host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
      host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
      DrawQuad(cell_left, quads_top, format.type, count);

      // Alpha of the attribute as gray.
      host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE, true);
      host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
      DrawQuad(cell_left + kCellQuadWidth + kCellQuadGap, quads_top, format.type, count);

      pb_printat(kCellLabelTextRows[cell_row], text_col, "%s x%u", format.label, count);
      probes[cell] = {kCellReadbackTextRows[cell_row], text_col, cell_left + kCellQuadWidth / 2,
                      cell_left + kCellQuadWidth + kCellQuadGap + kCellQuadWidth / 2, quads_top + kCellQuadHeight / 2};
      ++cell;
    }
  }

  // Print the pixel read back from the center of each quad: left RGB (24 bits), right the gray level of the alpha.
  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    for (const auto& probe : probes) {
      const uint32_t rgb = fb[probe.y * pitch_pixels + probe.rgb_x] & 0xFFFFFF;
      const uint32_t alpha_gray = (fb[probe.y * pitch_pixels + probe.alpha_x] >> 8) & 0xFF;
      pb_printat(probe.text_row, probe.text_col, "%06X a%02X", rgb, alpha_gray);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Left: RGB, right: alpha. Below: RGB hex, alpha gray (background 202020)");
  pb_draw_text_screen();

  FinishDraw(name);
}
