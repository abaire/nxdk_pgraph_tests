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

struct Cell {
  const char* label;
  uint32_t type;
  uint32_t count;
};

// UB_D3D is only valid with 4 components: hardware raises a PGRAPH error on SET_VERTEX_DATA_ARRAY_FORMAT for UB_D3D
// with a size of 1, 2 or 3, which halts the test.
// {"UB_D3D x1", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D, 1},
// {"UB_D3D x2", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D, 2},
// {"UB_D3D x3", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D, 3},
constexpr Cell kCells[] = {
    {"UB_OGL x1", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 1},
    {"UB_OGL x2", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 2},
    {"UB_OGL x3", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 3},
    {"UB_OGL x4", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 4},
    // Reference for the byte to channel mapping of a D3D color.
    {"UB_D3D x4", NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D, 4},
};

// Bytes supplied for components 0..3. Every value is distinct and neither 0x00 nor 0xFF, so each channel of a cell
// identifies the byte (or the fill value) that reached it.
constexpr uint8_t kComponentBytes[] = {0x40, 0x80, 0xC0, 0xE0};

// Unused bytes in the 4 byte slot of an attribute with fewer than 4 components.
constexpr uint8_t kSlotPadByte = 0x5A;

// ARGB diffuse latched before every quad, distinct from the supplied bytes, the pad byte, 0x00/0xFF and the background,
// so that a component carried over from the latched value can be told apart from a filled one.
constexpr uint32_t kLatchedDiffuse = 0x90103060;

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
void DrawQuad(TestHost& host, uint32_t left, uint32_t top, uint32_t type, uint32_t count) {
  ClearVertexAttributes();
  host.SetDiffuse(kLatchedDiffuse);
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
 *   Draws UB_OGL diffuse attributes with 1, 2, 3 and 4 components (top row) and a 4 component UB_D3D reference (bottom
 *   row) via NV097_INLINE_ARRAY, supplying the bytes 0x40, 0x80, 0xC0, 0xE0 (padded with 0x5A to 4 bytes). Diffuse is
 *   latched to 0x90103060 before every quad. In each cell, the left quad shows the diffuse RGB and the right quad shows
 *   the diffuse alpha as gray; the readback printed below each cell is the left quad's RGB and the right quad's gray.
 *   Components that the attribute does not supply read as (0, 0, 0, 1): the latched value and the pad bytes are not
 *   used. Expected readback: UB_OGL x1 400000 aFF, x2 408000 aFF, x3 4080C0 aFF, x4 4080C0 aE0. UB_D3D x4 maps the
 *   bytes to BGRA and reads C08040 aE0.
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
  Probe probes[sizeof(kCells) / sizeof(kCells[0])];

  uint32_t cell = 0;
  for (const auto& c : kCells) {
    const uint32_t cell_col = cell % kCellsPerRow;
    const uint32_t cell_row = cell / kCellsPerRow;
    const uint32_t text_col = kCellFirstTextColumn + cell_col * kCellTextColumns;
    const uint32_t cell_left = 20 + 10 * text_col;
    const uint32_t quads_top = kCellQuadsTop[cell_row];

    // RGB of the attribute, alpha forced to 1.
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
    host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
    DrawQuad(host_, cell_left, quads_top, c.type, c.count);

    // Alpha of the attribute as gray.
    host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE, true);
    host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
    DrawQuad(host_, cell_left + kCellQuadWidth + kCellQuadGap, quads_top, c.type, c.count);

    pb_printat(kCellLabelTextRows[cell_row], text_col, "%s", c.label);
    probes[cell] = {kCellReadbackTextRows[cell_row], text_col, cell_left + kCellQuadWidth / 2,
                    cell_left + kCellQuadWidth + kCellQuadGap + kCellQuadWidth / 2, quads_top + kCellQuadHeight / 2};
    ++cell;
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
  pb_printat(1, 0, "Left RGB, right alpha; readback below. Bg 202020");
  pb_draw_text_screen();

  FinishDraw(name);
}
