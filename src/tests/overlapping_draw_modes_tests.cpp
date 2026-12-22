#include "overlapping_draw_modes_tests.h"

#include <pbkit/pbkit.h>

#include <cstddef>

#include "pbkit_ext.h"
#include "shaders/passthrough_vertex_shader.h"
#include "vertex_buffer.h"

static const char kArrElDrawArrArrElTest[] = "ArrElm_DrwArr_ArrElm";
static const char kDrawArrDrawArrTest[] = "DrwArr_DrwArr";
static const char kXemuSquashOptimizationTest[] = "SquashOpt";
static const char kXemuSquashOptimizationSingleDrawArraysTest[] = "SquashOptSingleArray";
static const char kVertexCacheAcrossDrawsTest[] = "VertexCacheAcrossDraws";
static const char kVertexCacheAcrossDraws17To24Test[] = "VertexCacheAcrossDraws_17_24";
static const char kVertexCacheAcrossDraws25To32Test[] = "VertexCacheAcrossDraws_25_32";
static const char kVertexCacheProbePD208Test[] = "VertexCacheProbe_PD_208";
static const char kVertexCacheProbePDT208Test[] = "VertexCacheProbe_PDT_208";
static const char kVertexCacheProbePD64Test[] = "VertexCacheProbe_PD_64";
static const char kVertexCacheProbePD32Test[] = "VertexCacheProbe_PD_32";

static constexpr float kLeft = -2.75f;
static constexpr float kRight = 2.75f;
static constexpr float kTop = 1.75f;
static constexpr float kBottom = -1.75f;

OverlappingDrawModesTests::OverlappingDrawModesTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Overlapping draw modes", config) {
  tests_[kArrElDrawArrArrElTest] = [this]() { TestArrayElementDrawArrayArrayElement(); };
  tests_[kDrawArrDrawArrTest] = [this]() { TestDrawArrayDrawArray(); };
  tests_[kXemuSquashOptimizationTest] = [this]() { TestXemuSquashOptimization(); };
  tests_[kXemuSquashOptimizationSingleDrawArraysTest] = [this]() { TestXemuSquashOptimizationSingleDrawArrays(); };
  tests_[kVertexCacheAcrossDrawsTest] = [this]() {
    TestVertexCacheAcrossDraws(kVertexCacheAcrossDrawsTest, {0, 2, 4, 8, 12, 16, 24, 32});
  };
  tests_[kVertexCacheAcrossDraws17To24Test] = [this]() {
    TestVertexCacheAcrossDraws(kVertexCacheAcrossDraws17To24Test, {17, 18, 19, 20, 21, 22, 23, 24});
  };
  tests_[kVertexCacheAcrossDraws25To32Test] = [this]() {
    TestVertexCacheAcrossDraws(kVertexCacheAcrossDraws25To32Test, {25, 26, 27, 28, 29, 30, 31, 32});
  };
  {
    static constexpr uint32_t kPD = TestHost::POSITION | TestHost::DIFFUSE;
    static constexpr uint32_t kPDT = kPD | TestHost::TEXCOORD0;
    tests_[kVertexCacheProbePD208Test] = [this]() {
      TestVertexCacheProbe(kVertexCacheProbePD208Test, kPD, sizeof(PBKitPlusPlus::Vertex));
    };
    tests_[kVertexCacheProbePDT208Test] = [this]() {
      TestVertexCacheProbe(kVertexCacheProbePDT208Test, kPDT, sizeof(PBKitPlusPlus::Vertex));
    };
    tests_[kVertexCacheProbePD64Test] = [this]() { TestVertexCacheProbe(kVertexCacheProbePD64Test, kPD, 64); };
    tests_[kVertexCacheProbePD32Test] = [this]() { TestVertexCacheProbe(kVertexCacheProbePD32Test, kPD, 32); };
  }
}

void OverlappingDrawModesTests::Initialize() {
  TestSuite::Initialize();
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

void OverlappingDrawModesTests::CreateTriangleStrip() {
  constexpr int kNumTriangles = 6;
  auto buffer = host_.AllocateVertexBuffer(3 + (kNumTriangles - 1));

  auto vertex = buffer->Lock();
  index_buffer_.clear();
  auto index = 0;

  auto add_vertex = [&vertex, &index, this](float x, float y, float z, float r, float g, float b) {
    vertex->SetPosition(x, y, z);
    vertex->SetDiffuse(r, g, b);
    index_buffer_.push_back(index++);
    ++vertex;
  };

  const float z = 1.0f;
  add_vertex(kLeft, 0.0f, z, 1.0f, 0.0f, 0.0f);
  add_vertex(kLeft + 1.0f, kTop, z, 0.0f, 1.0f, 0.0f);
  add_vertex(kLeft + 0.5f, kBottom, z, 0.0f, 0.0f, 1.0f);

  add_vertex(kLeft + 1.5f, kTop - 0.5f, z, 0.25f, 0.0f, 0.8f);

  add_vertex(kLeft + 2.0f, kBottom + 0.5f, z, 0.75f, 0.0f, 0.25f);

  add_vertex(kLeft + 2.5f, kTop - 1.0f, z, 0.33f, 0.33f, 0.33f);

  add_vertex(kLeft + 3.0f, kBottom + 1.0f, z, 0.7f, 0.7f, 0.7f);

  add_vertex(kLeft + 3.5f, kTop, z, 0.5f, 0.5f, 0.6f);

  buffer->Unlock();
}

static void SetArrayElements(const uint32_t *next_index, uint32_t count) {
  while (count >= 2) {
    uint32_t index_pair = *next_index++ & 0xFFFF;
    index_pair += *next_index++ << 16;
    Pushbuffer::Push(NV097_ARRAY_ELEMENT16, index_pair);
    count -= 2;
  }
  if (count) {
    Pushbuffer::Push(NV097_ARRAY_ELEMENT32, *next_index);
  }
}

void OverlappingDrawModesTests::TestArrayElementDrawArrayArrayElement() {
  CreateTriangleStrip();

  host_.PrepareDraw(0xFE242424);

  host_.SetVertexBufferAttributes(host_.POSITION | host_.DIFFUSE);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_BEGIN_END, TestHost::PRIMITIVE_TRIANGLE_STRIP);

  // Specify the first four indices via ARRAY_ELEMENT invocations.
  {
    const uint32_t indices[] = {0, 1, 2, 3};
    SetArrayElements(indices, sizeof(indices) / sizeof(indices[0]));
  }

  // Then the next 3 via DRAW_ARRAYS
  auto vertex_buffer = host_.GetVertexBuffer();
  Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 2) | MASK(NV097_DRAW_ARRAYS_START_INDEX, 4));

  // And finally the last one via another ARRAY_ELEMENT command.
  {
    const uint32_t indices[] = {7};
    SetArrayElements(indices, sizeof(indices) / sizeof(indices[0]));
  }

  Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
  Pushbuffer::End();

  FinishDraw(kArrElDrawArrArrElTest);
}

void OverlappingDrawModesTests::CreateTriangles() {
  constexpr int kNumTriangles = 4;
  auto buffer = host_.AllocateVertexBuffer(kNumTriangles * 3);

  const float z = 1.0f;

  int index = 0;
  Color color_one, color_two, color_three;
  {
    color_one.SetGrey(0.25f);
    color_two.SetGrey(0.55f);
    color_three.SetGrey(0.75f);

    float one[] = {kLeft, kTop, z};
    float two[] = {0.0f, kTop, z};
    float three[] = {kLeft, 0.0f, z};
    buffer->DefineTriangle(index++, one, two, three, color_one, color_two, color_three);
  }

  {
    color_one.SetRGB(0.8f, 0.25f, 0.10f);
    color_two.SetRGB(0.1f, 0.85f, 0.10f);
    color_three.SetRGB(0.1f, 0.25f, 0.90f);

    float one[] = {kRight, kTop, z};
    float two[] = {0.10f, kBottom, z};
    float three[] = {0.25f, 0.0f, z};
    buffer->DefineTriangle(index++, one, two, three, color_one, color_two, color_three);
  }

  {
    color_one.SetRGB(0.8f, 0.25f, 0.90f);
    color_two.SetRGB(0.1f, 0.85f, 0.90f);
    color_three.SetRGB(0.85f, 0.95f, 0.10f);

    float one[] = {-0.4f, kBottom, z};
    float two[] = {-1.4f, -1.4, z};
    float three[] = {0.0f, 0.0f, z};
    buffer->DefineTriangle(index++, one, two, three, color_one, color_two, color_three);
  }

  {
    color_one.SetRGB(0.2f, 0.4f, 0.8f);
    color_two.SetRGB(0.3f, 0.5f, 0.9f);
    color_three.SetRGB(0.4f, 0.3f, 0.7f);

    float one[] = {kLeft, kBottom, z};
    float two[] = {kLeft, 0.0f, z};
    float three[] = {0.0f, 0.0f, z};
    buffer->DefineTriangle(index++, one, two, three, color_one, color_two, color_three);
  }

  index_buffer_.clear();
  for (auto i = 0; i < buffer->GetNumVertices(); ++i) {
    index_buffer_.push_back(i);
  }
}

void OverlappingDrawModesTests::TestDrawArrayDrawArray() {
  CreateTriangles();

  host_.PrepareDraw(0xFE242424);

  host_.SetVertexBufferAttributes(host_.POSITION | host_.DIFFUSE);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_BEGIN_END, TestHost::PRIMITIVE_TRIANGLES);

  // Draw the first triangle
  auto vertex_buffer = host_.GetVertexBuffer();
  Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 2) | MASK(NV097_DRAW_ARRAYS_START_INDEX, 0));

  // Draw the third triangle
  Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 2) | MASK(NV097_DRAW_ARRAYS_START_INDEX, 6));

  Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
  Pushbuffer::End();

  FinishDraw(kDrawArrDrawArrTest);
}

void OverlappingDrawModesTests::TestXemuSquashOptimization() {
  CreateTriangles();

  host_.PrepareDraw(0xFE242424);

  host_.SetVertexBufferAttributes(host_.POSITION | host_.DIFFUSE);

  Pushbuffer::Begin();
  auto vertex_buffer = host_.GetVertexBuffer();

  // Draw the first triangle as a Begin+DA+End triplet.
  Pushbuffer::Push(NV097_SET_BEGIN_END, TestHost::PRIMITIVE_TRIANGLES);
  Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 2) | MASK(NV097_DRAW_ARRAYS_START_INDEX, 0));
  Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);

  // Draw the second triangle the same way.
  Pushbuffer::Push(NV097_SET_BEGIN_END, TestHost::PRIMITIVE_TRIANGLES);
  Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 2) | MASK(NV097_DRAW_ARRAYS_START_INDEX, 3));
  Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);

  // Draw the third triangle via DRAW_ARRAYS and the fourth via ARRAY_ELEMENT.
  Pushbuffer::Push(NV097_SET_BEGIN_END, TestHost::PRIMITIVE_TRIANGLES);
  Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 2) | MASK(NV097_DRAW_ARRAYS_START_INDEX, 6));

  {
    const uint32_t indices[] = {9, 10, 11};
    SetArrayElements(indices, sizeof(indices) / sizeof(indices[0]));
  }

  Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);

  Pushbuffer::End();

  FinishDraw(kXemuSquashOptimizationTest);
}

void OverlappingDrawModesTests::TestXemuSquashOptimizationSingleDrawArrays() {
  // Tests an edge case in xemu where a single DrawArrays followed by ARRAY_ELEMENTS combines the draws but fails
  // to clear the DrawArrays count, leading to an assert.
  CreateTriangles();

  host_.PrepareDraw(0xFE242424);

  host_.SetVertexBufferAttributes(host_.POSITION | host_.DIFFUSE);

  Pushbuffer::Begin();
  auto vertex_buffer = host_.GetVertexBuffer();

  // Draw the third triangle via DRAW_ARRAYS and the fourth via ARRAY_ELEMENT.
  Pushbuffer::Push(NV097_SET_BEGIN_END, TestHost::PRIMITIVE_TRIANGLES);
  Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 2) | MASK(NV097_DRAW_ARRAYS_START_INDEX, 6));

  {
    const uint32_t indices[] = {9, 10, 11};
    SetArrayElements(indices, sizeof(indices) / sizeof(indices[0]));
  }

  // Then draw the first triangle as another DrawArrays
  Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 2) | MASK(NV097_DRAW_ARRAYS_START_INDEX, 0));

  // Draw the second triangle the same way.
  Pushbuffer::Push(NV097_DRAW_ARRAYS, MASK(NV097_DRAW_ARRAYS_COUNT, 2) | MASK(NV097_DRAW_ARRAYS_START_INDEX, 3));

  Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);

  Pushbuffer::End();

  FinishDraw(kXemuSquashOptimizationSingleDrawArraysTest);
}

/**
 * @tc VertexCacheAcrossDraws
 *   Whether vertex data fetched by one indexed draw is reused by the next draw of the same indices, and how many other
 *   indices evict it. Each column starts with NV097_BREAK_VERTEX_BUFFER_CACHE, draws a quad from indices 0-3
 *   (ARRAY_ELEMENT16, green, top square), then a list of degenerate triangles of N other indices (off screen; N in the
 *   column header), waits for the GPU, rewrites vertices 0-3 in memory to a red square lower down and draws indices
 *   0-3 again with no cache break and no change to the vertex array state. Red in the lower square: the second draw
 *   fetched the vertices again; green in the top square only: it reused the data of the first draw. The first column
 *   ("brk") is a control: no other indices, and a cache break just before the second draw.
 *   Columns N = 0, 2, 4, 8, 12, 16, 24 and 32.
 *   Expected (hardware): the control column draws the red square in the lower position. No other column draws
 *   anything in the lower square. N = 0 to 16: the top square is solid green. N = 24: the top square is green with
 *   its lower right corner (vertex 2) red. N = 32: the top left and lower right corners (vertices 0 and 2) are red.
 *   The positions stay stale while some diffuse colours are fetched again.
 *
 * @tc VertexCacheAcrossDraws_17_24
 *   As VertexCacheAcrossDraws, with N = 17 to 24.
 *   Expected (hardware): the control column draws the red square in the lower position. N = 17 to 22: the top square
 *   is solid green. N = 23 and 24: the lower right corner (vertex 2) is red.
 *
 * @tc VertexCacheAcrossDraws_25_32
 *   As VertexCacheAcrossDraws, with N = 25 to 32.
 *   Expected (hardware): the control column draws the red square in the lower position. N = 25: the lower right
 *   corner (vertex 2) is red. N = 26 to 32: the top left and lower right corners (vertices 0 and 2) are red.
 */
void OverlappingDrawModesTests::TestVertexCacheAcrossDraws(const char *name,
                                                           const std::vector<uint32_t> &fillers_per_column) {
  // Column 0 is the control: no other indices, and a cache break before the second draw.
  const uint32_t kColumns = fillers_per_column.size() + 1;
  static constexpr uint32_t kVerticesPerColumn = 64;
  static constexpr float kSide = 48.f;
  static constexpr float kPitch = 70.f;
  static constexpr float kFirstLeft = 12.f;
  static constexpr float kTop = 120.f;
  static constexpr float kLowerTop = 260.f;

  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.PrepareDraw(0xFE242424);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();

  std::shared_ptr<VertexBuffer> buffer;
  auto set_square = [&buffer](float left, float top, float r, float g, float b) {
    auto vertex = buffer->Lock();
    const float xs[4] = {left, left + kSide, left + kSide, left};
    const float ys[4] = {top, top, top + kSide, top + kSide};
    for (uint32_t i = 0; i < 4; ++i, ++vertex) {
      vertex->SetPosition(xs[i], ys[i], 0.f, 1.f);
      vertex->SetDiffuse(r, g, b);
    }
    buffer->Unlock();
  };

  auto draw_elements = [](const std::vector<uint32_t> &indices) {
    if (indices.empty()) {
      return;
    }
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_BEGIN_END, TestHost::PRIMITIVE_TRIANGLES);
    uint32_t i = 0;
    for (; i + 1 < indices.size(); i += 2) {
      Pushbuffer::Push(NV097_ARRAY_ELEMENT16, (indices[i] & 0xFFFF) | (indices[i + 1] << 16));
    }
    if (i < indices.size()) {
      Pushbuffer::Push(NV097_ARRAY_ELEMENT32, indices[i]);
    }
    Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    Pushbuffer::End();
  };

  for (uint32_t column = 0; column < kColumns; ++column) {
    const float left = kFirstLeft + kPitch * static_cast<float>(column);
    buffer = host_.AllocateVertexBuffer(kVerticesPerColumn);
    set_square(left, kTop, 0.f, 1.f, 0.f);
    {
      auto vertex = buffer->Lock() + 4;
      for (uint32_t i = 4; i < kVerticesPerColumn; ++i, ++vertex) {
        vertex->SetPosition(-64.f, -64.f, 0.f, 1.f);
        vertex->SetDiffuse(1.f, 1.f, 1.f);
      }
      buffer->Unlock();
    }

    std::vector<uint32_t> quad = {0, 1, 2, 0, 2, 3};
    const bool control = column == 0;
    const uint32_t num_fillers = control ? 0 : fillers_per_column[column - 1];
    std::vector<uint32_t> fillers;
    for (uint32_t i = 0; i < num_fillers; ++i) {
      fillers.push_back(4 + i);
    }
    while (fillers.size() % 3) {
      fillers.push_back(fillers.back());
    }

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
    Pushbuffer::End();
    host_.DrawInlineElements16(quad);
    // DrawInlineElements16 re-sends the vertex array state and breaks the cache after a Lock(), so later draws reuse
    // the attribute setup of the first one.
    draw_elements(fillers);
    host_.PBKitBusyWait();

    set_square(left, kLowerTop, 1.f, 0.f, 0.f);
    if (control) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
      Pushbuffer::End();
    }
    draw_elements(quad);
    host_.PBKitBusyWait();

    if (control) {
      pb_printat(3, static_cast<int>(left / 10.f), (char *)"brk");
    } else {
      pb_printat(3, static_cast<int>(left / 10.f), (char *)"%u", static_cast<unsigned>(num_fillers));
    }
  }

  pb_printat(0, 0, (char *)"%s", name);
  pb_printat(1, 0, (char *)"N other indices between the two draws of indices 0-3:");
  pb_printat(2, 0, (char *)"brk: cache break before the second draw (control)");
  pb_draw_text_screen();
  FinishDraw(name);
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}

/**
 * @tc VertexCacheProbe_PD_208
 *   Records, per vertex and attribute, which data an indexed draw takes from the vertex cache after N other indices.
 *   Each of the 33 squares starts with NV097_BREAK_VERTEX_BUFFER_CACHE and draws a green quad from indices 0-3
 *   (0, 1, 2, 0, 2, 3), then degenerate off screen triangles of N other indices (N = 0 to 31, left to right and top to
 *   bottom), waits for the GPU, rewrites vertices 0-3 in memory to a square 40 pixels lower with one diffuse colour per
 *   vertex and draws indices 0-3 again with no cache break. A corner in the lower square: that vertex's position was
 *   fetched again. A corner coloured red (vertex 0), blue (vertex 1), yellow (vertex 2) or magenta (vertex 3): that
 *   vertex's diffuse colour was fetched again; green: it came from the cache. The first square ("brk") is a control
 *   with a cache break before the second draw.
 *   Position and diffuse enabled, 208 byte stride (position at offset 0, diffuse at offset 48).
 *
 * @tc VertexCacheProbe_PDT_208
 *   As VertexCacheProbe_PD_208, with texture coordinate 0 also enabled (offset 144), as in VertexCacheAcrossDraws.
 *
 * @tc VertexCacheProbe_PD_64
 *   As VertexCacheProbe_PD_208, with a 64 byte stride (position at offset 0, diffuse at offset 48).
 *
 * @tc VertexCacheProbe_PD_32
 *   As VertexCacheProbe_PD_208, with a 32 byte stride (position at offset 0, diffuse at offset 48, so vertex i's
 *   diffuse colour follows vertex i + 1's position).
 */
void OverlappingDrawModesTests::TestVertexCacheProbe(const char *name, uint32_t enabled_fields, uint32_t stride) {
  static constexpr uint32_t kSquares = 33;
  static constexpr uint32_t kSquaresPerRow = 11;
  static constexpr uint32_t kVertices = 64;
  static constexpr float kSide = 32.f;
  static constexpr float kPitch = 56.f;
  static constexpr float kFirstLeft = 12.f;
  static constexpr float kFirstTop = 125.f;
  static constexpr float kRowPitch = 125.f;
  static constexpr float kLowerOffset = 40.f;
  static constexpr uint32_t kDiffuseOffset = offsetof(PBKitPlusPlus::Vertex, diffuse);
  static constexpr float kCodes[4][3] = {{1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, {1.f, 1.f, 0.f}, {1.f, 0.f, 1.f}};

  host_.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host_.PrepareDraw(0xFE242424);
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CULL_FACE_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::End();
  host_.OverrideVertexAttributeStride(TestHost::POSITION, stride);
  host_.OverrideVertexAttributeStride(TestHost::DIFFUSE, stride);

  // Vertex i's position is at i * stride, its diffuse colour at i * stride + kDiffuseOffset.
  const uint32_t buffer_vertices =
      (kVertices * stride + sizeof(PBKitPlusPlus::Vertex) - 1) / sizeof(PBKitPlusPlus::Vertex);
  std::shared_ptr<VertexBuffer> buffer;
  auto set_vertex = [stride](uint8_t *base, uint32_t i, float x, float y, const float *rgb) {
    auto pos = reinterpret_cast<float *>(base + i * stride);
    pos[0] = x;
    pos[1] = y;
    pos[2] = 0.f;
    pos[3] = 1.f;
    auto diffuse = reinterpret_cast<float *>(base + i * stride + kDiffuseOffset);
    diffuse[0] = rgb[0];
    diffuse[1] = rgb[1];
    diffuse[2] = rgb[2];
    diffuse[3] = 1.f;
  };
  auto set_square = [&](float left, float top, const float (*colors)[3]) {
    auto base = reinterpret_cast<uint8_t *>(buffer->Lock());
    const float xs[4] = {left, left + kSide, left + kSide, left};
    const float ys[4] = {top, top, top + kSide, top + kSide};
    for (uint32_t i = 0; i < 4; ++i) {
      set_vertex(base, i, xs[i], ys[i], colors[i]);
    }
    buffer->Unlock();
  };

  auto draw_elements = [](const std::vector<uint32_t> &indices) {
    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_SET_BEGIN_END, TestHost::PRIMITIVE_TRIANGLES);
    uint32_t i = 0;
    for (; i + 1 < indices.size(); i += 2) {
      Pushbuffer::Push(NV097_ARRAY_ELEMENT16, (indices[i] & 0xFFFF) | (indices[i + 1] << 16));
    }
    if (i < indices.size()) {
      Pushbuffer::Push(NV097_ARRAY_ELEMENT32, indices[i]);
    }
    Pushbuffer::Push(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    Pushbuffer::End();
  };

  static constexpr float kGreen[4][3] = {{0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}};
  static constexpr float kWhite[3] = {1.f, 1.f, 1.f};
  const std::vector<uint32_t> quad = {0, 1, 2, 0, 2, 3};
  for (uint32_t square = 0; square < kSquares; ++square) {
    const float left = kFirstLeft + kPitch * static_cast<float>(square % kSquaresPerRow);
    const float top = kFirstTop + kRowPitch * static_cast<float>(square / kSquaresPerRow);
    buffer = host_.AllocateVertexBuffer(buffer_vertices);
    set_square(left, top, kGreen);
    {
      auto base = reinterpret_cast<uint8_t *>(buffer->Lock());
      for (uint32_t i = 4; i < kVertices; ++i) {
        set_vertex(base, i, -64.f, -64.f, kWhite);
      }
      buffer->Unlock();
    }

    const bool control = square == 0;
    const uint32_t num_others = control ? 0 : square - 1;
    std::vector<uint32_t> others;
    for (uint32_t i = 0; i < num_others; ++i) {
      others.push_back(4 + i);
    }
    while (others.size() % 3) {
      others.push_back(others.back());
    }

    Pushbuffer::Begin();
    Pushbuffer::Push(NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
    Pushbuffer::End();
    host_.DrawInlineElements16(quad, enabled_fields);
    if (!others.empty()) {
      draw_elements(others);
    }
    host_.PBKitBusyWait();

    set_square(left, top + kLowerOffset, kCodes);
    if (control) {
      Pushbuffer::Begin();
      Pushbuffer::Push(NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
      Pushbuffer::End();
    }
    draw_elements(quad);
    host_.PBKitBusyWait();

    const int label_row = static_cast<int>(top / 25.f) - 2;
    const int label_col = static_cast<int>(left / 10.f);
    if (control) {
      pb_printat(label_row, label_col, (char *)"brk");
    } else {
      pb_printat(label_row, label_col, (char *)"%u", static_cast<unsigned>(num_others));
    }
  }

  pb_printat(0, 0, (char *)"%s", name);
  pb_printat(1, 0, (char *)"N other indices between the two draws of indices 0-3");
  pb_printat(2, 0, (char *)"v0 red v1 blue v2 yellow v3 magenta: fetched again");
  pb_draw_text_screen();
  FinishDraw(name);
  host_.ClearAllVertexAttributeStrideOverrides();
  host_.SetVertexShaderProgram(nullptr);
  host_.SetXDKDefaultViewportAndFixedFunctionMatrices();
}
