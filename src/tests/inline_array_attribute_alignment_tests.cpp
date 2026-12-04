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

constexpr char kControlTestName[] = "Control";

constexpr uint32_t kGridSize = 4;
constexpr float kGridLeft = 128.f;
constexpr float kGridTop = 96.f;
constexpr float kCellWidth = 96.f;
constexpr float kCellHeight = 88.f;
constexpr float kQuadWidth = 80.f;
constexpr float kQuadHeight = 72.f;

// Spacer and color bytes avoid 0x7F and 0xFF so that misaligned reads of the packed layouts do not produce NaN/Inf
// positions.
constexpr uint8_t kSpacerByte = 0x10;
constexpr uint8_t kAlphaByte = 0xC0;

struct SpacerTestCase {
  const char* name;
  InlineArrayAttributeAlignmentTests::Spacer spacer;
};

constexpr SpacerTestCase kSpacerTestCases[] = {
    {"Mid_UB1", {NV2A_VERTEX_ATTR_WEIGHT, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 1}},
    {"Mid_UB2", {NV2A_VERTEX_ATTR_WEIGHT, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 2}},
    {"Mid_UB3", {NV2A_VERTEX_ATTR_WEIGHT, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 3}},
    {"Mid_S1_1", {NV2A_VERTEX_ATTR_WEIGHT, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S1, 1}},
    {"Mid_S1_3", {NV2A_VERTEX_ATTR_WEIGHT, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S1, 3}},
    {"Mid_S32K_1", {NV2A_VERTEX_ATTR_WEIGHT, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K, 1}},
    {"Mid_S32K_3", {NV2A_VERTEX_ATTR_WEIGHT, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K, 3}},
    {"End_UB1", {NV2A_VERTEX_ATTR_15, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 1}},
    {"End_UB2", {NV2A_VERTEX_ATTR_15, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 2}},
    {"End_UB3", {NV2A_VERTEX_ATTR_15, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL, 3}},
    {"End_S1_1", {NV2A_VERTEX_ATTR_15, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S1, 1}},
    {"End_S1_3", {NV2A_VERTEX_ATTR_15, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S1, 3}},
    {"End_S32K_1", {NV2A_VERTEX_ATTR_15, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K, 1}},
    {"End_S32K_3", {NV2A_VERTEX_ATTR_15, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K, 3}},
};

void SetVertexAttribute(uint32_t index, uint32_t format, uint32_t size) {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_VERTEX_DATA_ARRAY_FORMAT + index * 4,
                   MASK(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE, format) |
                       MASK(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_SIZE, size) |
                       MASK(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_STRIDE, 0));
  Pushbuffer::End();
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

void AppendSpacer(std::vector<uint8_t>& buffer, const InlineArrayAttributeAlignmentTests::Spacer& spacer, bool padded) {
  const uint32_t component_size = ComponentSize(spacer.format);
  // Packed layouts align each attribute to its component size, matching xemu's original implementation.
  PadTo(buffer, padded ? 4 : component_size);
  buffer.insert(buffer.end(), component_size * spacer.count, kSpacerByte);
}

}  // namespace

InlineArrayAttributeAlignmentTests::InlineArrayAttributeAlignmentTests(TestHost& host, std::string output_dir,
                                                                       const Config& config)
    : TestSuite(host, std::move(output_dir), "Inline array attribute alignment", config) {
  tests_[kControlTestName] = [this]() { Test(kControlTestName, nullptr, true); };

  for (auto& test_case : kSpacerTestCases) {
    for (auto padded : {true, false}) {
      std::string name = std::string(test_case.name) + (padded ? "_Padded" : "_Packed");
      tests_[name] = [this, name, &test_case, padded]() { Test(name, &test_case.spacer, padded); };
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
  for (uint32_t i = 0; i < 16; ++i) {
    SetVertexAttribute(i, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F, 0);
  }
  TestSuite::TearDownTest();
}

void InlineArrayAttributeAlignmentTests::Test(const std::string& name, const Spacer* spacer, bool padded) {
  host_.PrepareDraw(0xFF202020);

  for (uint32_t i = 0; i < 16; ++i) {
    SetVertexAttribute(i, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F, 0);
  }
  SetVertexAttribute(NV2A_VERTEX_ATTR_POSITION, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F, 3);
  SetVertexAttribute(NV2A_VERTEX_ATTR_DIFFUSE, NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D, 4);
  if (spacer) {
    SetVertexAttribute(spacer->slot, spacer->format, spacer->count);
  }

  const bool spacer_before_diffuse = spacer && spacer->slot < NV2A_VERTEX_ATTR_DIFFUSE;

  std::vector<uint8_t> data;
  static constexpr float kCornerX[] = {0.f, kQuadWidth, kQuadWidth, 0.f};
  static constexpr float kCornerY[] = {0.f, 0.f, kQuadHeight, kQuadHeight};

  for (uint32_t row = 0; row < kGridSize; ++row) {
    for (uint32_t col = 0; col < kGridSize; ++col) {
      const float left = kGridLeft + static_cast<float>(col) * kCellWidth;
      const float top = kGridTop + static_cast<float>(row) * kCellHeight;
      const auto red = static_cast<uint8_t>(0x30 + col * 0x30);
      const auto green = static_cast<uint8_t>(0x30 + row * 0x30);

      for (uint32_t corner = 0; corner < 4; ++corner) {
        AppendFloat(data, left + kCornerX[corner]);
        AppendFloat(data, top + kCornerY[corner]);
        AppendFloat(data, 0.f);

        if (spacer_before_diffuse) {
          AppendSpacer(data, *spacer, padded);
        }

        // UB_D3D components are stored as BGRA.
        PadTo(data, padded ? 4 : 1);
        data.push_back(static_cast<uint8_t>(0x20 + corner * 0x30));
        data.push_back(green);
        data.push_back(red);
        data.push_back(kAlphaByte);

        if (spacer && !spacer_before_diffuse) {
          AppendSpacer(data, *spacer, padded);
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

  pb_print("%s\n", name.c_str());
  pb_print("Vertex data: %u bytes\n", static_cast<uint32_t>(data.size()));
  pb_draw_text_screen();

  FinishDraw(name);
}
