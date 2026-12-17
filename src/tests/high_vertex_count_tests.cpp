#include "high_vertex_count_tests.h"

#include <pbkit/pbkit.h>

#include <cmath>

#include "debug_output.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "vertex_buffer.h"

static constexpr char kLongPrimitivesTest[] = "LongPrimitives";

//! Vertices at or past this index are drawn blue, so that the part of each primitive past the 16-bit index range is
//! visible.
static constexpr uint32_t kFirstHighVertex = 0x10000;

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc LongPrimitives-inlinebuffers
 *   Checks that a triangle strip, a triangle fan and a line loop with more than 65536 vertices are each drawn as one
 *   primitive. Hardware draws them in one pass, but an implementation that has to turn fans and loops into lists
 *   or strips (for example for a host API without them) may build 16-bit indices or split the work, and then lose
 *   the triangles that join the parts, the fan's centre or the loop's closing line. Each primitive is one BEGIN / END
 *   sent with NV097_SET_VERTEX_DATA* methods. Vertices with index 65536 or above are blue.
 *   Top: a triangle strip of 70434 vertices snaking through 117 rows of 2 pixel high bands between x = 20 and 620
 *   (301 vertex columns 2 pixels apart), turning at the end of every row through zero area triangles. The colour
 *   cycles every 16 rows.
 *   Bottom left: a triangle fan of 70002 vertices, a white centre then 70001 points on a circle of radius 75 covering
 *   360 degrees (the last equals the first), coloured by angle. Bottom right: a line loop of 70000 white vertices on a
 *   spiral from radius 20 to 75 over 10 turns.
 *   The strip is a solid band from y 40 to 274 with no background showing through. Its last 8 rows (y 258 to 273)
 *   are blue, as is row 108 from x 539 to the right edge. The fan is a solid disc with a white centre fading to a
 *   green to red colour wheel, with a blue wedge about 23 degrees wide just above the 3 o'clock position. The
 *   spiral's outermost turn is blue and its closing line runs straight along y 389 from the outer end (x 554) to
 *   the inner start (x 500).
 *
 * @tc LongPrimitives-inlinearrays
 *   As LongPrimitives-inlinebuffers with each primitive sent as NV097_INLINE_ARRAY data. The result is identical.
 *
 * @tc LongPrimitives-inlineelements
 *   As LongPrimitives-inlinebuffers with each primitive's vertices in a vertex array, drawn by sending every index
 *   with NV097_ARRAY_ELEMENT32. The result is identical.
 */
HighVertexCountTests::HighVertexCountTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "High vertex count", config) {
  for (auto draw_mode : {DRAW_ARRAYS, DRAW_INLINE_BUFFERS, DRAW_INLINE_ARRAYS, DRAW_INLINE_ELEMENTS}) {
    std::string name = MakeTestName(draw_mode);
    tests_[name] = [this, name, draw_mode]() { Test(name, draw_mode); };
  }

  // NV097_DRAW_ARRAYS is left out: its start index cannot address vertices past 0xFFFF.
  for (auto draw_mode : {DRAW_INLINE_BUFFERS, DRAW_INLINE_ARRAYS, DRAW_INLINE_ELEMENTS}) {
    std::string name = MakeTestName(draw_mode, kLongPrimitivesTest);
    tests_[name] = [this, name, draw_mode]() { TestLongPrimitives(name, draw_mode); };
  }
}

static void CreateGeometry(TestHost& host, std::shared_ptr<VertexBuffer>& vertex_buffer,
                           std::vector<uint32_t>& index_buffer) {
  vertex_buffer.reset();
  index_buffer.clear();

  static constexpr float kInset = 2.f;
  static constexpr float kTop = 48.f;
  static constexpr float kQuadSize = 6.f;
  static constexpr float kQuadZ = 0.f;
  const float framebuffer_width = host.GetFramebufferWidthF();
  const float framebuffer_height = host.GetFramebufferHeightF();

  // Array entries per vertex in test = (4 position, 1 weight, 4 diffuse, 4 specular, 2 texcoord0)
  static constexpr uint32_t kArrayEntriesPerVertex = 15;

  // From King of Fighters 2003, Noah Sky 2 level, at least 0x410FA = 266490 are used, each vertex using 15 entries.
  // static constexpr uint32_t kTargetArrayEntries = 0x410FA;

  // From xemu NV2A_MAX_BATCH_LENGTH = 0x1FFFF = 131071
  // static constexpr uint32_t kTargetArrayEntries = 0x1FFFF - kArrayEntriesPerVertex;

  // Confirmed on Xbox 1.0 that 0x0FFFFF works for draw methods other than DRAW_ARRAYS.
  // static constexpr uint32_t kTargetArrayEntries = 0x0FFFFF;

  // In practice, King of Fighters 2003 seems to be the only game that uses a very large number, to speed up the tests
  // an arbitrary cap higher than KoF2k3 is selected.
  static constexpr uint32_t kTargetArrayEntries = 0x07FFFF;

  // Note, this value will also be under the separate DrawArrays limit of 0xFFFF vertices. That may be a general
  // hardware limit.
  static constexpr uint32_t kTargetQuads = kTargetArrayEntries / (4 * kArrayEntriesPerVertex);

  const auto quads_per_row = static_cast<int>((framebuffer_width - (kInset * 2.f)) / kQuadSize);
  const float bottom_row_y = (framebuffer_height - kQuadSize);

  float red = 0.f;
  float green = 0.5f;
  float blue = 0.75f;

  static constexpr float kRedInc = 0.03f;
  static constexpr float kGreenInc = 0.05f;
  static constexpr float kBlueInc = 0.01f;

  auto increment_colors = [&red, &green, &blue]() {
    red += kRedInc;
    green += kGreenInc;
    blue += kBlueInc;

    if (red > 1.f) {
      red -= 1.f;
    }
    if (green > 1.f) {
      green -= 1.f;
    }
    if (blue > 1.f) {
      blue -= 1.f;
    }
  };

  vertex_buffer = host.AllocateVertexBuffer(kTargetQuads * 4);
  vertex_buffer->SetPositionIncludesW(true);
  auto vertex = vertex_buffer->Lock();
  auto add_quad = [&vertex, &red, &green, &blue, &increment_colors](float left, float top, float alpha) {
    vertex->SetPosition(left, top, kQuadZ);
    vertex->SetDiffuse(red, green, blue, alpha);
    increment_colors();
    vertex->SetSpecular(red, green, blue, alpha);
    increment_colors();
    vertex->SetWeight(0.f);
    vertex->SetTexCoord0(0.f, 0.f);
    ++vertex;

    vertex->SetPosition(left + kQuadSize, top, kQuadZ);
    vertex->SetDiffuse(red, green, blue, alpha);
    increment_colors();
    vertex->SetSpecular(red, green, blue, alpha);
    increment_colors();
    vertex->SetWeight(1.f);
    vertex->SetTexCoord0(1.f, 0.f);
    ++vertex;

    vertex->SetPosition(left + kQuadSize, top + kQuadSize, kQuadZ);
    vertex->SetDiffuse(red, green, blue, alpha);
    increment_colors();
    vertex->SetSpecular(red, green, blue, alpha);
    increment_colors();
    vertex->SetWeight(2.f);
    vertex->SetTexCoord0(1.f, 1.f);
    ++vertex;

    vertex->SetPosition(left, top + kQuadSize, kQuadZ);
    vertex->SetDiffuse(red, green, blue, alpha);
    increment_colors();
    vertex->SetSpecular(red, green, blue, alpha);
    increment_colors();
    vertex->SetWeight(3.f);
    vertex->SetTexCoord0(0.f, 1.f);
    ++vertex;
  };

  uint32_t quad_count = 0;
  uint32_t vertex_index = 0;
  float top = kTop;
  float alpha = 1.f;
  while (quad_count < kTargetQuads) {
    float left = kInset;
    for (auto x = 0; x < quads_per_row && quad_count < kTargetQuads; ++x, left += kQuadSize) {
      add_quad(left, top, alpha);
      ++quad_count;
      index_buffer.emplace_back(vertex_index++);
      index_buffer.emplace_back(vertex_index++);
      index_buffer.emplace_back(vertex_index++);
      index_buffer.emplace_back(vertex_index++);
    }

    top += kQuadSize;
    if (top > bottom_row_y) {
      top = kTop;
      red = 1.f;
      green = 0.f;
      blue = 1.f;
      alpha *= 0.75f;
    }
  }

  vertex_buffer->Unlock();
}

void HighVertexCountTests::Initialize() {
  TestSuite::Initialize();

  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);

  CreateGeometry(host_, vertex_buffer_, index_buffer_);
  host_.SetVertexBuffer(vertex_buffer_);
}

void HighVertexCountTests::Deinitialize() {
  vertex_buffer_.reset();
  index_buffer_.clear();
  host_.ClearVertexBuffer();
  TestSuite::Deinitialize();
}

void HighVertexCountTests::Test(const std::string& name, DrawMode draw_mode) {
  auto shader = host_.GetShaderProgram();

  static constexpr uint32_t kBackgroundColor = 0xFF444444;
  host_.PrepareDraw(kBackgroundColor);

  static constexpr auto kPrimitive = TestHost::PRIMITIVE_QUADS;

  uint32_t attributes = host_.POSITION | host_.DIFFUSE | host_.SPECULAR | host_.WEIGHT | host_.TEXCOORD0;
  switch (draw_mode) {
    case DRAW_ARRAYS:
      host_.DrawArrays(attributes, kPrimitive);
      break;

    case DRAW_INLINE_BUFFERS:
      host_.DrawInlineBuffer(attributes, kPrimitive);
      break;

    case DRAW_INLINE_ELEMENTS:
      host_.DrawInlineElements16(index_buffer_, attributes, kPrimitive);
      break;

    case DRAW_INLINE_ARRAYS:
      host_.DrawInlineArray(attributes, kPrimitive);
      break;
  }

  pb_print("%s", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}

std::string HighVertexCountTests::MakeTestName(DrawMode draw_mode, const char* prefix) {
  std::string ret = prefix;

  switch (draw_mode) {
    case DRAW_ARRAYS:
      ret += "-arrays";
      break;
    case DRAW_INLINE_BUFFERS:
      ret += "-inlinebuffers";
      break;
    case DRAW_INLINE_ARRAYS:
      ret += "-inlinearrays";
      break;
    case DRAW_INLINE_ELEMENTS:
      ret += "-inlineelements";
      break;
  }

  return ret;
}

void HighVertexCountTests::TestLongPrimitives(const std::string& name, DrawMode draw_mode) {
  static constexpr uint32_t kBackgroundColor = 0xFF444444;
  host_.PrepareDraw(kBackgroundColor);

  auto set_color = [](Vertex* vertex, uint32_t index, float phase) {
    if (index >= kFirstHighVertex) {
      vertex->SetDiffuse(0.2f, 0.4f, 1.f, 1.f);
    } else {
      vertex->SetDiffuse(0.25f + 0.75f * phase, 1.f - 0.75f * phase, 0.25f, 1.f);
    }
  };

  auto draw = [this, draw_mode](const std::shared_ptr<VertexBuffer>& buffer, TestHost::DrawPrimitive primitive) {
    host_.SetVertexBuffer(buffer);
    static constexpr uint32_t kAttributes = TestHost::POSITION | TestHost::DIFFUSE;
    switch (draw_mode) {
      case DRAW_INLINE_BUFFERS:
        host_.DrawInlineBuffer(kAttributes, primitive);
        break;
      case DRAW_INLINE_ARRAYS:
        host_.DrawInlineArray(kAttributes, primitive);
        break;
      case DRAW_INLINE_ELEMENTS: {
        std::vector<uint32_t> indices(buffer->GetNumVertices());
        for (uint32_t i = 0; i < indices.size(); ++i) {
          indices[i] = i;
        }
        host_.DrawInlineElements32(indices, kAttributes, primitive);
      } break;
      case DRAW_ARRAYS:
        ASSERT(!"DRAW_ARRAYS cannot address vertices past 0xFFFF");
        break;
    }
    host_.PBKitBusyWait();
  };

  {
    static constexpr uint32_t kColumns = 301;
    static constexpr uint32_t kRows = 117;
    static constexpr float kLeft = 20.f;
    static constexpr float kColumnStep = 2.f;
    static constexpr float kTop = 40.f;
    static constexpr float kRowHeight = 2.f;

    auto buffer = host_.AllocateVertexBuffer(2 * kColumns * kRows);
    auto vertex = buffer->Lock();
    uint32_t index = 0;
    for (uint32_t row = 0; row < kRows; ++row) {
      const float top = kTop + kRowHeight * static_cast<float>(row);
      const float bottom = top + kRowHeight;
      const bool left_to_right = !(row & 1);
      const float phase = static_cast<float>(row % 16) / 16.f;
      for (uint32_t i = 0; i < kColumns; ++i) {
        const uint32_t column = left_to_right ? i : kColumns - 1 - i;
        const float x = kLeft + kColumnStep * static_cast<float>(column);
        // Rows drawn left to right go bottom, top and rows drawn right to left go top, bottom, so every triangle is
        // clockwise (front facing) and each row starts on the edge it shares with the previous one.
        vertex->SetPosition(x, left_to_right ? bottom : top, 0.1f);
        set_color(vertex++, index++, phase);
        vertex->SetPosition(x, left_to_right ? top : bottom, 0.1f);
        set_color(vertex++, index++, phase);
      }
    }
    buffer->Unlock();
    draw(buffer, TestHost::PRIMITIVE_TRIANGLE_STRIP);
  }

  static constexpr float kPi = 3.14159265358979f;
  static constexpr float kCenterY = 390.f;
  {
    static constexpr uint32_t kPerimeterVertices = 70001;
    static constexpr float kCenterX = 160.f;
    static constexpr float kRadius = 75.f;

    auto buffer = host_.AllocateVertexBuffer(kPerimeterVertices + 1);
    auto vertex = buffer->Lock();
    vertex->SetPosition(kCenterX, kCenterY, 0.1f);
    vertex->SetDiffuse(1.f, 1.f, 1.f, 1.f);
    ++vertex;
    for (uint32_t i = 0; i < kPerimeterVertices; ++i, ++vertex) {
      const uint32_t step = i % (kPerimeterVertices - 1);
      const float phase = static_cast<float>(step) / static_cast<float>(kPerimeterVertices - 1);
      const float angle = 2.f * kPi * phase;
      vertex->SetPosition(kCenterX + kRadius * cosf(angle), kCenterY + kRadius * sinf(angle), 0.1f);
      set_color(vertex, i + 1, phase);
    }
    buffer->Unlock();
    draw(buffer, TestHost::PRIMITIVE_TRIANGLE_FAN);
  }

  {
    static constexpr uint32_t kVertices = 70000;
    static constexpr float kCenterX = 480.f;
    static constexpr float kInnerRadius = 20.f;
    static constexpr float kOuterRadius = 75.f;
    static constexpr float kTurns = 10.f;

    auto buffer = host_.AllocateVertexBuffer(kVertices);
    auto vertex = buffer->Lock();
    for (uint32_t i = 0; i < kVertices; ++i, ++vertex) {
      const float t = static_cast<float>(i) / static_cast<float>(kVertices - 1);
      const float angle = 2.f * kPi * kTurns * t;
      const float radius = kInnerRadius + (kOuterRadius - kInnerRadius) * t;
      vertex->SetPosition(kCenterX + radius * cosf(angle), kCenterY + radius * sinf(angle), 0.1f);
      if (i >= kFirstHighVertex) {
        vertex->SetDiffuse(0.2f, 0.4f, 1.f, 1.f);
      } else {
        vertex->SetDiffuse(1.f, 1.f, 1.f, 1.f);
      }
    }
    buffer->Unlock();
    draw(buffer, TestHost::PRIMITIVE_LINE_LOOP);
  }

  host_.SetVertexBuffer(vertex_buffer_);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Strip 70434, fan 70002, loop 70000 vertices");
  pb_printat(11, 0, "Blue: vertex index >= 65536");
  pb_draw_text_screen();

  FinishDraw(name);
}
