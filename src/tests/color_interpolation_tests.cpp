#include "color_interpolation_tests.h"

#include <pbkit/pbkit.h>

#include <algorithm>
#include <cmath>
#include <memory>

#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"

static constexpr char kQuantizationPointTest[] = "QuantizationPoint";
static constexpr char kPerspectiveOffWTest[] = "PerspectiveOff_W";
static constexpr char kVertexOrderTest[] = "VertexOrder";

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
 *
 * @tc PerspectiveOff_W
 *   Tests whether vertex w changes Gouraud colour interpolation, byte for byte, when NV097_SET_CONTROL0 bit 20
 *   (texture perspective) is cleared. A passthrough vertex program draws five 256 x 20 pixel quads (x = 192 to 448)
 *   whose left vertices are green (0, 1, 0) and whose right vertices are red (1, 0, 0); screen x and y do not
 *   depend on w. The label gives the left and right vertex w and whether bit 20 is set. For each quad's middle row
 *   the page prints the red byte at column 128 of the quad, the number of columns (of 256) whose red byte differs
 *   from the "1/1 off" row, and the smallest and largest difference.
 *   Every quad is a smooth green to red gradient. With bit 20 cleared, the 1/4, 0/1 and inf/1 rows are identical to
 *   "1/1 off" in every column (red 129 at column 128, 0 differing columns, +0+0): w does not affect colour. "1/4 on"
 *   is perspective correct: green extends much further to the right, red is 52 at column 128 and all 256 columns
 *   differ from "1/1 off", by -84 to +0.
 *
 * @tc VertexOrder
 *   Shows where the rounding error of an interpolated colour goes. A passthrough vertex program draws the same smooth
 *   shaded triangle (w = 1, culling off) in all six vertex orders. Its corners are pure red, green and blue, so each
 *   channel of a pixel is the weight of one vertex. The label gives the order in which the vertices are emitted: GRB
 *   is green first, red second, blue third.
 *   The table gives, per order, the mean difference of each channel from the exact value in 1/255 and the number of
 *   pixels that do not follow this rule: the weights of the first and the third vertex are rounded down to a multiple
 *   of 1/256, the second vertex gets the rest of 256/256, and the channel is that weight times 255, rounded to nearest.
 *   On hardware the channel of the second vertex is too high by 1.06 to 1.08 on average and the other two are too low
 *   by 0.40 to 0.41, in every order. The rule gives every pixel except one, in GBR, BRG, RBG and BGR: the one centred
 *   on the red - green edge, whose exact weights are 128/256, 128/256 and 0. There 128/256 is rounded down to 127/256.
 */
ColorInterpolationTests::ColorInterpolationTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "Color interpolation", config) {
  tests_[kQuantizationPointTest] = [this]() { TestQuantizationPoint(kQuantizationPointTest); };
  tests_[kPerspectiveOffWTest] = [this]() { TestPerspectiveOffW(kPerspectiveOffWTest); };
  tests_[kVertexOrderTest] = [this]() { TestVertexOrder(kVertexOrderTest); };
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

void ColorInterpolationTests::TestPerspectiveOffW(const std::string& name) {
  struct Band {
    const char* label;
    float left_w;
    float right_w;
    bool perspective;
  };
  // The first band is the reference that every other band is compared against.
  static constexpr Band kBands[] = {
      {"1/1 off", 1.f, 1.f, false},        {"1/4 off", 1.f, 4.f, false}, {"0/1 off", 0.f, 1.f, false},
      {"inf/1 off", INFINITY, 1.f, false}, {"1/4 on", 1.f, 4.f, true},
  };
  static constexpr int kNumBands = sizeof(kBands) / sizeof(kBands[0]);
  static constexpr int kFirstBandTextRow = 3;
  static constexpr uint32_t kBandLeft = 192;
  static constexpr uint32_t kBandWidth = 256;
  static constexpr uint32_t kBandHeight = 20;
  static constexpr uint32_t kProbeColumn = 128;

  host_.PrepareDraw(0xFF323232);

  for (int i = 0; i < kNumBands; ++i) {
    const auto& band = kBands[i];
    // Text row r is at Y = 25 + 25r.
    const auto top = static_cast<float>(25 + 25 * (kFirstBandTextRow + i));
    const auto bottom = top + static_cast<float>(kBandHeight);
    const auto left = static_cast<float>(kBandLeft);
    const auto right = static_cast<float>(kBandLeft + kBandWidth);

    host_.SetupControl0(false, false, band.perspective);
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetDiffuse(0.f, 1.f, 0.f, 1.f);
    host_.SetVertex(left, top, 1.f, band.left_w);
    host_.SetDiffuse(1.f, 0.f, 0.f, 1.f);
    host_.SetVertex(right, top, 1.f, band.right_w);
    host_.SetVertex(right, bottom, 1.f, band.right_w);
    host_.SetDiffuse(0.f, 1.f, 0.f, 1.f);
    host_.SetVertex(left, bottom, 1.f, band.left_w);
    host_.End();

    pb_printat(kFirstBandTextRow + i, 0, "%s", band.label);
  }
  host_.SetupControl0();

  host_.PBKitBusyWait();
  {
    auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
    const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
    auto red_at = [fb, pitch_pixels](int band, uint32_t column) {
      const uint32_t y = 25 + 25 * (kFirstBandTextRow + band) + kBandHeight / 2;
      return static_cast<int>((fb[y * pitch_pixels + kBandLeft + column] >> 16) & 0xFF);
    };

    for (int i = 0; i < kNumBands; ++i) {
      uint32_t differing_columns = 0;
      int min_delta = 0;
      int max_delta = 0;
      for (uint32_t x = 0; x < kBandWidth; ++x) {
        const int delta = red_at(i, x) - red_at(0, x);
        if (delta) {
          ++differing_columns;
        }
        min_delta = std::min(min_delta, delta);
        max_delta = std::max(max_delta, delta);
      }
      pb_printat(kFirstBandTextRow + i, 45, "%3d %3u %+d%+d", red_at(i, kProbeColumn), differing_columns, min_delta,
                 max_delta);
    }
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Green -> red over x 192..448; w left/right, bit 20");
  pb_printat(2, 45, "@128 ndif d");
  pb_draw_text_screen();
  FinishDraw(name);
}

void ColorInterpolationTests::TestVertexOrder(const std::string& name) {
  //! Red, green and blue vertex, relative to the cell. Twice the area is prime, so no weight inside is exactly n / 256.
  static constexpr int kVertices[3][2] = {{0, 3}, {91, 0}, {33, 67}};
  static constexpr int kTwiceArea = 5923;
  static constexpr int kOrders[][3] = {{0, 1, 2}, {1, 2, 0}, {2, 0, 1}, {0, 2, 1}, {2, 1, 0}, {1, 0, 2}};
  static constexpr int kNumOrders = sizeof(kOrders) / sizeof(kOrders[0]);
  static constexpr char kChannelNames[] = "RGB";
  static constexpr int kCellLeft = 24;
  static constexpr int kCellPitch = 100;
  static constexpr int kCellTop = 80;
  static constexpr int kCellWidth = 92;
  static constexpr int kCellHeight = 68;
  static constexpr int kFirstTextRow = 7;

  host_.PrepareDraw(0xFF000000);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::End();

  for (int i = 0; i < kNumOrders; ++i) {
    host_.Begin(TestHost::PRIMITIVE_TRIANGLES);
    for (auto v : kOrders[i]) {
      host_.SetDiffuse(v == 0 ? 1.f : 0.f, v == 1 ? 1.f : 0.f, v == 2 ? 1.f : 0.f, 1.f);
      host_.SetVertex(static_cast<float>(kCellLeft + kCellPitch * i + kVertices[v][0]),
                      static_cast<float>(kCellTop + kVertices[v][1]), 0.1f, 1.f);
    }
    host_.End();
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, true);
  Pushbuffer::End();

  host_.PBKitBusyWait();
  auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;

  for (int i = 0; i < kNumOrders; ++i) {
    const auto& order = kOrders[i];
    int pixels = 0;
    int mismatches = 0;
    double error[3] = {0.0, 0.0, 0.0};
    for (int y = 0; y < kCellHeight; ++y) {
      for (int x = 0; x < kCellWidth; ++x) {
        const uint32_t pixel = fb[(kCellTop + y) * pitch_pixels + kCellLeft + kCellPitch * i + x] & 0xFFFFFF;
        if (!pixel) {
          continue;
        }
        ++pixels;

        // Exact weights at the pixel centre, in units of 1 / (4 * kTwiceArea).
        int weight[3];
        for (int v = 0; v < 3; ++v) {
          const auto& a = kVertices[(v + 1) % 3];
          const auto& b = kVertices[(v + 2) % 3];
          weight[v] = 2 * ((b[0] - a[0]) * (2 * y + 1 - 2 * a[1]) - (b[1] - a[1]) * (2 * x + 1 - 2 * a[0]));
        }

        // The first and third weight are rounded down to 1 / 256 and the second is what remains.
        int expected[3];
        expected[order[0]] = 256 * weight[order[0]] / (4 * kTwiceArea);
        expected[order[2]] = 256 * weight[order[2]] / (4 * kTwiceArea);
        expected[order[1]] = 256 - expected[order[0]] - expected[order[2]];

        bool match = true;
        for (int v = 0; v < 3; ++v) {
          const int value = static_cast<int>((pixel >> (16 - 8 * v)) & 0xFF);
          error[v] += value - 255.0 * weight[v] / (4 * kTwiceArea);
          match = match && value == (255 * expected[v] + 128) / 256;
        }
        mismatches += !match;
      }
    }

    char label[4] = {kChannelNames[order[0]], kChannelNames[order[1]], kChannelNames[order[2]], 0};
    pb_printat(1, (kCellLeft + kCellPitch * i + 10) / 10, "%s", label);
    const int text_row = kFirstTextRow + i;
    pb_printat(text_row, 0, "%s", label);
    for (int v = 0; v < 3; ++v) {
      const int hundredths = pixels ? static_cast<int>(std::floor(100.0 * error[v] / pixels + 0.5)) : 0;
      pb_printat(text_row, 8 + 9 * v, "%c%d.%02d", hundredths < 0 ? '-' : '+', std::abs(hundredths) / 100,
                 std::abs(hundredths) % 100);
    }
    pb_printat(text_row, 36, "%4d of %4d", mismatches, pixels);
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(kFirstTextRow - 1, 0, "Order   R        G        B           Not by rule");
  pb_printat(13, 0, "R G B: mean error of the channel in 1/255");
  pb_printat(14, 0, "Rule: weights 1 and 3 rounded down to 1/256,");
  pb_printat(15, 6, "weight 2 is the rest of 256");
  pb_draw_text_screen();
  FinishDraw(name);
}
