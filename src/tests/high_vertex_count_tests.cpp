#include "high_vertex_count_tests.h"

#include <pbkit/pbkit.h>

#include <cmath>

#include "debug_output.h"
#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"
#include "vertex_buffer.h"

static constexpr char kLongPrimitivesTest[] = "LongStripFanLoop";

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc LongStripFanLoop
 *   Asks whether a single triangle strip, triangle fan and line loop of about 40000 vertices sent with
 *   NV097_SET_VERTEX_DATA* methods (one BEGIN / END each) are drawn as one primitive. The HighVtxCount pages only draw
 *   quads, where any split at a quad boundary looks the same; a strip, fan or loop that is split loses the triangles
 *   or the line that join the parts, and a fan split loses its centre vertex.
 *   Top: one triangle strip of 40166 vertices that snakes through 133 rows of 2 pixel high bands between x = 20 and
 *   620 (151 vertex columns 4 pixels apart), changing direction at the end of every row through a zero area triangle.
 *   The colour changes with the row. Bottom left: one triangle fan of 40002 vertices, the centre then 40001 points on a
 *   circle of radius 75 covering 360 degrees (the last equals the first), coloured by angle. Bottom right: one line
 *   loop of 40000 vertices on a spiral from radius 20 to 75 over 10 turns; the loop's closing line joins the outer end
 *   back to the inner start.
 *   Expected outcome: the strip is a solid band with no background showing through, the fan a solid disc with a
 *   continuous colour wheel, and the spiral has a straight closing line from its outer end to its inner start.
 */
HighVertexCountTests::HighVertexCountTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), "High vertex count", config) {
  tests_[kLongPrimitivesTest] = [this]() { TestLongPrimitives(kLongPrimitivesTest); };
  for (auto draw_mode : {DRAW_ARRAYS, DRAW_INLINE_BUFFERS, DRAW_INLINE_ARRAYS, DRAW_INLINE_ELEMENTS}) {
    std::string name = MakeTestName(draw_mode);
    tests_[name] = [this, name, draw_mode]() { Test(name, draw_mode); };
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

std::string HighVertexCountTests::MakeTestName(DrawMode draw_mode) {
  std::string ret = "HighVtxCount";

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

void HighVertexCountTests::TestLongPrimitives(const std::string& name) {
  static constexpr uint32_t kBackgroundColor = 0xFF444444;
  host_.PrepareDraw(kBackgroundColor);

  auto set_color = [](Vertex* vertex, uint32_t index, uint32_t period) {
    const float phase = static_cast<float>(index % period) / static_cast<float>(period);
    vertex->SetDiffuse(0.25f + 0.75f * phase, 1.f - 0.75f * phase, 0.5f, 1.f);
  };

  {
    static constexpr uint32_t kColumns = 151;
    static constexpr uint32_t kRows = 133;
    static constexpr float kLeft = 20.f;
    static constexpr float kColumnStep = 4.f;
    static constexpr float kTop = 40.f;
    static constexpr float kRowHeight = 2.f;

    auto buffer = host_.AllocateVertexBuffer(2 * kColumns * kRows);
    auto vertex = buffer->Lock();
    for (uint32_t row = 0; row < kRows; ++row) {
      const float top = kTop + kRowHeight * static_cast<float>(row);
      const float bottom = top + kRowHeight;
      for (uint32_t i = 0; i < kColumns; ++i) {
        const bool left_to_right = !(row & 1);
        const uint32_t column = left_to_right ? i : kColumns - 1 - i;
        const float x = kLeft + kColumnStep * static_cast<float>(column);
        // Even rows alternate top, bottom; odd rows bottom, top, so each row starts on the edge shared with the last.
        vertex->SetPosition(x, left_to_right ? top : bottom, 0.1f);
        set_color(vertex, row, 16);
        ++vertex;
        vertex->SetPosition(x, left_to_right ? bottom : top, 0.1f);
        set_color(vertex, row, 16);
        ++vertex;
      }
    }
    buffer->Unlock();
    host_.SetVertexBuffer(buffer);
    host_.DrawInlineBuffer(host_.POSITION | host_.DIFFUSE, TestHost::PRIMITIVE_TRIANGLE_STRIP);
    host_.PBKitBusyWait();
  }

  static constexpr float kPi = 3.14159265358979f;
  static constexpr float kCenterY = 390.f;
  {
    static constexpr uint32_t kPerimeterVertices = 40001;
    static constexpr float kCenterX = 160.f;
    static constexpr float kRadius = 75.f;

    auto buffer = host_.AllocateVertexBuffer(kPerimeterVertices + 1);
    auto vertex = buffer->Lock();
    vertex->SetPosition(kCenterX, kCenterY, 0.1f);
    vertex->SetDiffuse(1.f, 1.f, 1.f, 1.f);
    ++vertex;
    for (uint32_t i = 0; i < kPerimeterVertices; ++i, ++vertex) {
      const uint32_t step = i % (kPerimeterVertices - 1);
      const float angle = 2.f * kPi * static_cast<float>(step) / static_cast<float>(kPerimeterVertices - 1);
      vertex->SetPosition(kCenterX + kRadius * cosf(angle), kCenterY + kRadius * sinf(angle), 0.1f);
      set_color(vertex, step, kPerimeterVertices - 1);
    }
    buffer->Unlock();
    host_.SetVertexBuffer(buffer);
    host_.DrawInlineBuffer(host_.POSITION | host_.DIFFUSE, TestHost::PRIMITIVE_TRIANGLE_FAN);
    host_.PBKitBusyWait();
  }

  {
    static constexpr uint32_t kVertices = 40000;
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
      vertex->SetDiffuse(1.f, 1.f, 1.f, 1.f);
    }
    buffer->Unlock();
    host_.SetVertexBuffer(buffer);
    host_.DrawInlineBuffer(host_.POSITION | host_.DIFFUSE, TestHost::PRIMITIVE_LINE_LOOP);
    host_.PBKitBusyWait();
  }

  host_.SetVertexBuffer(vertex_buffer_);

  pb_printat(0, 0, "%s: strip 40166, fan 40002, loop 40000", name.c_str());
  pb_draw_text_screen();

  FinishDraw(name);
}
