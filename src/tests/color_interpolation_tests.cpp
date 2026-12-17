#include "color_interpolation_tests.h"

#include <pbkit/pbkit.h>

#include <memory>

#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"

static constexpr char kQuantizationPointTest[] = "QuantizationPoint";

namespace {

//! Channel values of the left and right vertices, in units of 1/255.
struct Ramp {
  float left;
  float right;
};

struct Row {
  const char* label;
  Ramp channel[3];  // R, G, B
};

// Row "Main": each channel's ends round to adjacent bytes at the vertices but the interpolated value passes the
// rounding threshold well away from the middle of the row.
// Row "Ctrl": every value along the row lies within (99.5, 100.5) / 255, so every pixel reads 100 under either model.
// Row "Sym": the vertices round to 100 and 101 and the interpolated value passes 100.5 at the middle under either
// model.
constexpr Row kRows[] = {
    {"Main", {{99.30f, 100.40f}, {150.70f, 149.60f}, {50.40f, 51.30f}}},
    {"Ctrl", {{100.06f, 100.44f}, {100.44f, 100.06f}, {100.06f, 100.44f}}},
    {"Sym", {{100.45f, 100.55f}, {100.55f, 100.45f}, {100.45f, 100.55f}}},
};
constexpr uint32_t kNumRows = sizeof(kRows) / sizeof(kRows[0]);

constexpr uint32_t kLeft = 64;
constexpr uint32_t kWidth = 512;
constexpr uint32_t kRowHeight = 50;
constexpr int kFirstRowTextRow = 2;
constexpr int kTextRowsPerRow = 3;

// Text row r is at Y = 25 + 25r; the quad for a row starts one text row below its label.
constexpr uint32_t RowTop(uint32_t row) { return 25 + 25 * (kFirstRowTextRow + row * kTextRowsPerRow + 1); }

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc QuantizationPoint
 *   Tests whether a vertex colour is quantized to 8 bits before it is interpolated (at the vertices) or after (per
 *   pixel). A passthrough vertex program draws three smooth shaded 512 x 50 pixel quads (x = 64 to 576, w = 1) into
 *   the A8R8G8B8 framebuffer. The two left vertices and the two right vertices of each quad carry the same colour,
 *   given as floats via NV097_SET_DIFFUSE_COLOR4F in units of 1/255:
 *   Main: R 99.30 -> 100.40, G 150.70 -> 149.60, B 50.40 -> 51.30.
 *   Ctrl: R and B 100.06 -> 100.44, G 100.44 -> 100.06.
 *   Sym: R and B 100.45 -> 100.55, G 100.55 -> 100.45.
 *   Under each label the page prints, per channel, the byte at the left and right ends of the quad's middle row, the
 *   number of columns at which the byte changes and the column (0 - 511, from the quad's left edge) of the first
 *   change. Per pixel rounding would step Main R and G near column 93 and B near column 57; quantizing at the vertices
 *   steps every channel once near column 256.
 *   On hardware the colours are rounded to the nearest byte at the vertices and the rounded bytes are interpolated:
 *   Main reads R 99 > 100 n1 @253, G 151 > 150 n1 @255, B 50 > 51 n1 @253. Ctrl reads 100 > 100 n0 in every channel.
 *   Sym reads R 100 > 101 n1 @253, G 101 > 100 n1 @255, B 100 > 101 n1 @253. A rising channel steps at column 253 and
 *   a falling one at column 255.
 */
ColorInterpolationTests::ColorInterpolationTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Color interpolation", config) {
  tests_[kQuantizationPointTest] = [this]() { TestQuantizationPoint(kQuantizationPointTest); };
}

void ColorInterpolationTests::Initialize() {
  TestSuite::Initialize();
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
}

void ColorInterpolationTests::TestQuantizationPoint(const std::string& name) {
  host_.PrepareDraw(0xFF000000);

  for (uint32_t row = 0; row < kNumRows; ++row) {
    const auto& r = kRows[row];
    const auto left = static_cast<float>(kLeft);
    const auto right = static_cast<float>(kLeft + kWidth);
    const auto top = static_cast<float>(RowTop(row));
    const auto bottom = top + static_cast<float>(kRowHeight);

    auto set_color = [this, &r](bool right_side) {
      auto value = [&r, right_side](uint32_t c) {
        return (right_side ? r.channel[c].right : r.channel[c].left) / 255.f;
      };
      host_.SetDiffuse(value(0), value(1), value(2), 1.f);
    };

    host_.Begin(TestHost::PRIMITIVE_QUADS);
    set_color(false);
    host_.SetVertex(left, top, 0.1f, 1.f);
    set_color(true);
    host_.SetVertex(right, top, 0.1f, 1.f);
    host_.SetVertex(right, bottom, 0.1f, 1.f);
    set_color(false);
    host_.SetVertex(left, bottom, 0.1f, 1.f);
    host_.End();
  }

  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    static constexpr char kChannelNames[] = "RGB";
    for (uint32_t row = 0; row < kNumRows; ++row) {
      const uint32_t y = RowTop(row) + kRowHeight / 2;
      const uint32_t* line = fb + y * pitch_pixels + kLeft;
      const int text_row = kFirstRowTextRow + static_cast<int>(row * kTextRowsPerRow);
      pb_printat(text_row, 0, "%s", kRows[row].label);
      for (uint32_t c = 0; c < 3; ++c) {
        const uint32_t shift = 16 - 8 * c;
        auto byte_at = [line, shift](uint32_t x) { return (line[x] >> shift) & 0xFF; };
        uint32_t changes = 0;
        uint32_t first_change = 0;
        for (uint32_t x = 1; x < kWidth; ++x) {
          if (byte_at(x) != byte_at(x - 1)) {
            if (!changes) {
              first_change = x;
            }
            ++changes;
          }
        }
        pb_printat(text_row, 5 + 18 * static_cast<int>(c), "%c %3u>%3u n%u @%u", kChannelNames[c], byte_at(0),
                   byte_at(kWidth - 1), changes, first_change);
      }
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Smooth quads x 64..576, colours in 1/255; readback mid row");
  pb_printat(12, 0, "Main R 99.30>100.40 G 150.70>149.60 B 50.40>51.30");
  pb_printat(13, 0, "Ctrl R,B 100.06>100.44 G 100.44>100.06");
  pb_printat(14, 0, "Sym  R,B 100.45>100.55 G 100.55>100.45");
  pb_printat(15, 0, "n: byte changes, @: first changed column");
  pb_draw_text_screen();
  FinishDraw(name);
}
