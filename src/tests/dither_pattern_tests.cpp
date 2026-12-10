#include "dither_pattern_tests.h"

#include <shaders/passthrough_vertex_shader.h>

#include <cstring>

#define SET_MASK(mask, val) (((val) << (__builtin_ffs(mask) - 1)) & (mask))

// From pbkit.c, DMA_A is set to channel 3 by default
// NV097_SET_CONTEXT_DMA_A == NV20_TCL_PRIMITIVE_3D_SET_OBJECT1
static constexpr uint32_t kDefaultDMAChannelA = 3;

// From pbkit.c, DMA_COLOR is set to channel 9 by default
static constexpr uint32_t kDefaultDMAColorChannel = 9;

// Surface geometry shared by all pages. The block columns start at a multiple of 16 so the surface origin is also a
// block origin (see the anchor page).
static constexpr uint32_t kBlockLeft = 64;
static constexpr uint32_t kBlockSize = 32;
static constexpr uint32_t kBlockPitch = 64;
static constexpr uint32_t kNumBlocks = 8;
//! Distance from the top of a rendered block to the top of its LSB copy.
static constexpr uint32_t kLowBitsOffset = 36;

using BlockOffset = DitherPatternTests::BlockOffset;
using Section = DitherPatternTests::Section;
using Page = DitherPatternTests::Page;

static constexpr BlockOffset kNoOffsets[kNumBlocks] = {};
//! Offsets that are not multiples of 16 in x or y. Block 0 is the reference at its nominal position.
static constexpr BlockOffset kAnchorOffsets[kNumBlocks] = {{0, 0}, {1, 0},  {2, 0}, {4, 0},
                                                           {8, 0}, {12, 0}, {0, 4}, {8, 4}};

static constexpr Section kOpaqueRangesSections[] = {
    {48, 2, "00-7", nullptr, false, 0xFF, 0, 0, 0, 0x00, 1, kNoOffsets},
    {176, 7, "80-7", nullptr, false, 0xFF, 0, 0, 0, 0x80, 1, kNoOffsets},
    {304, 12, "F8-F", nullptr, false, 0xFF, 0, 0, 0, 0xF8, 1, kNoOffsets},
};

static constexpr Section kBlendModelSections[] = {
    {48, 2, "ONE", "d=C0", true, 0xFF, NV097_SET_BLEND_FUNC_SFACTOR_V_ONE, NV097_SET_BLEND_FUNC_DFACTOR_V_ZERO, 0xC0,
     0x80, 1, kNoOffsets},
    {176, 7, "a80", "d=00", true, 0x80, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
     NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_SRC_ALPHA, 0x00, 0x80, 1, kNoOffsets},
    {304, 12, "a80", "d=C0", true, 0x80, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
     NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_SRC_ALPHA, 0xC0, 0x80, 1, kNoOffsets},
};

static constexpr Section kAnchorSections[] = {
    {48, 2, "O41", nullptr, false, 0xFF, 0, 0, 0, 0x41, 0, kAnchorOffsets},
    {176, 7, "a40", "d=00", true, 0x40, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
     NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_SRC_ALPHA, 0x00, 0x41, 0, kAnchorOffsets},
    {304, 12, "aC0", "d=00", true, 0xC0, NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
     NV097_SET_BLEND_FUNC_DFACTOR_V_ONE_MINUS_SRC_ALPHA, 0x00, 0x41, 0, kAnchorOffsets},
};

static constexpr Page kPages[] = {
    {"Dither_Opaque_Ranges", "R/G: min field / 64ths at min+1", false, kOpaqueRangesSections, 3},
    {"Dither_Blend_Model", "R/G: min field / 64ths at min+1", false, kBlendModelSections, 3},
    {"Dither_Anchor", "Dither_Anchor: rel/abs = pixels matching block 0", true, kAnchorSections, 3},
};

struct Rect {
  uint32_t x;
  uint32_t y;
};

//! Packs a grey level into an R5G6B5 word with the low bits dropped (5-bit red and blue, 6-bit green).
static uint16_t PackR5G6B5(uint32_t grey) {
  return static_cast<uint16_t>(((grey >> 3) << 11) | ((grey >> 2) << 5) | (grey >> 3));
}

static uint32_t WordAt(const uint8_t *surface, uint32_t pitch, uint32_t x, uint32_t y) {
  return reinterpret_cast<const uint16_t *>(surface + y * pitch)[x];
}

//! Draws a 32x32 block of the surface into the framebuffer at `dst_y`, one pixel per stored word. With `low_bits` off
//! each field is written as value << 3 (5 bit) or value << 2 (6 bit). With it on, each channel is 0xFF where the lowest
//! bit of its field is set.
static void CopyBlock(const uint8_t *surface, uint32_t pitch, uint8_t *framebuffer, uint32_t framebuffer_pitch,
                      Rect src, uint32_t dst_y, bool low_bits) {
  for (uint32_t row = 0; row < kBlockSize; ++row) {
    const auto *src_line = reinterpret_cast<const uint16_t *>(surface + (src.y + row) * pitch);
    auto *dst_line = reinterpret_cast<uint32_t *>(framebuffer + (dst_y + row) * framebuffer_pitch);
    for (uint32_t col = 0; col < kBlockSize; ++col) {
      const uint32_t word = src_line[src.x + col];
      uint32_t r, g, b;
      if (low_bits) {
        r = (word >> 11) & 1 ? 0xFF : 0;
        g = (word >> 5) & 1 ? 0xFF : 0;
        b = word & 1 ? 0xFF : 0;
      } else {
        r = ((word >> 11) & 0x1F) << 3;
        g = ((word >> 5) & 0x3F) << 2;
        b = (word & 0x1F) << 3;
      }
      dst_line[src.x + col] = 0xFF000000 | (r << 16) | (g << 8) | b;
    }
  }
}

struct FieldStats {
  //! Lowest stored value of the field in the block.
  uint32_t min;
  //! Pixels whose field is min + 1.
  uint32_t plus_one;
  //! Some pixel's field was above min + 1.
  bool other;
};

//! Collects the minimum of a field over the block and the number of pixels one above it. The readout does not assume
//! any blend or dither model: for an opaque grey the minimum is the truncated value.
static FieldStats StatsForField(const uint8_t *surface, uint32_t pitch, Rect rect, uint32_t shift, uint32_t mask) {
  FieldStats stats{mask, 0, false};
  for (uint32_t y = 0; y < kBlockSize; ++y) {
    for (uint32_t x = 0; x < kBlockSize; ++x) {
      const uint32_t value = (WordAt(surface, pitch, rect.x + x, rect.y + y) >> shift) & mask;
      if (value < stats.min) {
        stats.min = value;
      }
    }
  }
  for (uint32_t y = 0; y < kBlockSize; ++y) {
    for (uint32_t x = 0; x < kBlockSize; ++x) {
      const uint32_t value = (WordAt(surface, pitch, rect.x + x, rect.y + y) >> shift) & mask;
      if (value == stats.min + 1) {
        ++stats.plus_one;
      } else if (value != stats.min) {
        stats.other = true;
      }
    }
  }
  return stats;
}

//! Counts the pixels of the block equal to the reference block 0 (whose left edge is kBlockLeft and top edge is
//! `ref_top`). With `absolute` off the comparison is block-relative; with it on the reference is taken at the same
//! surface position modulo 16.
static uint32_t CountMatches(const uint8_t *surface, uint32_t pitch, Rect rect, uint32_t ref_top, bool absolute) {
  uint32_t matches = 0;
  for (uint32_t y = 0; y < kBlockSize; ++y) {
    for (uint32_t x = 0; x < kBlockSize; ++x) {
      const uint32_t word = WordAt(surface, pitch, rect.x + x, rect.y + y);
      uint32_t ref_x = kBlockLeft + x;
      uint32_t ref_y = ref_top + y;
      if (absolute) {
        ref_x = kBlockLeft + ((rect.x + x) & 15);
        ref_y = ref_top + ((rect.y + y) & 15);
      }
      if (word == WordAt(surface, pitch, ref_x, ref_y)) {
        ++matches;
      }
    }
  }
  return matches;
}

//! Text column of the count under block i (text columns are 10 pixels wide from x = 20).
static int CountColumn(uint32_t i) {
  return static_cast<int>((kBlockLeft + i * kBlockPitch + kBlockSize / 2 - 20 - 16) / 10);
}

static Rect BlockRect(const Section &section, uint32_t i) {
  const BlockOffset &offset = section.offsets[i];
  return {static_cast<uint32_t>(static_cast<int32_t>(kBlockLeft + i * kBlockPitch) + offset.dx),
          static_cast<uint32_t>(static_cast<int32_t>(section.top) + offset.dy)};
}

//! Draws a screen space rectangle with a constant diffuse color (ABGR) through the passthrough vertex shader.
static void DrawSolidRect(TestHost &host, uint32_t abgr, float left, float top, float right, float bottom) {
  host.Begin(TestHost::PRIMITIVE_QUADS);
  host.SetDiffuse(abgr);
  host.SetVertex(left, top, 0.1f, 1.f);
  host.SetVertex(right, top, 0.1f, 1.f);
  host.SetVertex(right, bottom, 0.1f, 1.f);
  host.SetVertex(left, bottom, 0.1f, 1.f);
  host.End();
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc Dither_Opaque_Ranges
 *   Renders opaque flat greys 0x00-0x07, 0x80-0x87 and 0xF8-0xFF into an R5G6B5 surface with NV097_SET_DITHER_ENABLE
 *   on and blending off. Each block is decoded 1:1 from the stored words, with an LSB copy drawn 36 pixels below it.
 *   Below each block, R and G give the lowest stored red (5 bit) and green (6 bit) field in hex and, after the slash,
 *   the number of pixels whose field is one above it, in 64ths of the block. For an opaque grey the lowest field is the
 *   truncated value (grey >> 3, grey >> 2). A "!" marks a block with a field more than one above its lowest.
 *   The 0xF8-0xFF section checks saturation at the top of the range.
 *
 * @tc Dither_Blend_Model
 *   Same readout as Dither_Opaque_Ranges, with blending on. The first section is ONE,ZERO over a 0xC0 destination,
 *   which uses the source alone and is the control for the opaque pattern. The second is SRC_ALPHA,
 *   ONE_MINUS_SRC_ALPHA with alpha 0x80 over a 0x00 destination. The third is the same with a 0xC0 destination.
 *   Greys are 0x80-0x87 in every section, and the destination words are written by the CPU before drawing.
 *
 * @tc Dither_Anchor
 *   Tests whether the pattern is anchored to the surface origin or to each block. Every block is grey 0x41: in the
 *   hardware Dither_R5G6B5_On golden, no shift of fewer than 16 pixels maps its red or green pattern onto itself (grey
 *   0x44, a checkerboard, would not separate the hypotheses). Block 0 is at its nominal position, the others are offset
 *   by (dx, dy) of (1, 0), (2, 0), (4, 0), (8, 0), (12, 0), (0, 4) and (8, 4) pixels. The first section is opaque,
 *   the second is SRC_ALPHA alpha 0x40 over a 0x00 destination and the third is alpha 0xC0 over a 0x00 destination.
 *   "rel" is the number of pixels (of 1024) equal to the pixel at the same position inside block 0, which is
 *   block-anchored. "abs" is the number equal to block 0's pixel at the same surface position modulo 16, which is
 *   surface-anchored. Block 0 is 1024 for both by definition.
 */
DitherPatternTests::DitherPatternTests(TestHost &host, std::string output_dir, const Config &config)
    : TestSuite(host, std::move(output_dir), "Dither pattern", config) {
  for (const auto &page : kPages) {
    tests_[page.name] = [this, &page]() { TestPage(page); };
  }
}

void DitherPatternTests::RenderToTextureStart() const {
  const auto texture_memory = host_.GetTextureMemoryForStage(0);
  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;

  // Clear all texture memory so that no earlier page's words remain in the render target.
  memset(texture_memory, 0, host_.GetFramebufferWidth() * host_.GetFramebufferHeight() * 4);

  const uint32_t texture_pitch = TestHost::GetSurfaceColorPitch(TestHost::SCF_R5G6B5, host_.GetFramebufferWidth());

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAChannelA);
  Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, texture_pitch) |
                                                SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
  Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, VRAM_ADDR(reinterpret_cast<uint32_t>(texture_memory)));
  Pushbuffer::End();

  host_.SetBlend(false);
  host_.SetSurfaceFormat(TestHost::SCF_R5G6B5, TestHost::SZF_Z16, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight(), false);
  host_.CommitSurfaceFormat();
}

void DitherPatternTests::RenderToTextureEnd() const {
  const uint32_t kFramebufferPitch = host_.GetFramebufferWidth() * 4;
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_CONTEXT_DMA_COLOR, kDefaultDMAColorChannel);
  Pushbuffer::Push(NV097_SET_SURFACE_COLOR_OFFSET, 0);
  Pushbuffer::Push(NV097_SET_SURFACE_PITCH, SET_MASK(NV097_SET_SURFACE_PITCH_COLOR, kFramebufferPitch) |
                                                SET_MASK(NV097_SET_SURFACE_PITCH_ZETA, kFramebufferPitch));
  Pushbuffer::End();

  host_.SetSurfaceFormat(TestHost::SCF_A8R8G8B8, TestHost::SZF_Z24S8, host_.GetFramebufferWidth(),
                         host_.GetFramebufferHeight(), false);
  host_.CommitSurfaceFormat();

  host_.SetBlend(true);
}

void DitherPatternTests::TestPage(const Page &page) {
  auto shader = std::make_shared<PassthroughVertexShader>();
  host_.SetVertexShaderProgram(shader);
  host_.PrepareDraw(0xFF000000);

  RenderToTextureStart();
  host_.PBKitBusyWait();

  const uint32_t surface_pitch = TestHost::GetSurfaceColorPitch(TestHost::SCF_R5G6B5, host_.GetFramebufferWidth());
  auto *surface = host_.GetTextureMemoryForStage(0);

  // Write each block's destination footprint before any draw, so every blend reads the CPU-written destination.
  for (uint32_t s = 0; s < page.num_sections; ++s) {
    const Section &section = page.sections[s];
    const uint16_t dst_word = PackR5G6B5(section.dst_grey);
    for (uint32_t i = 0; i < kNumBlocks; ++i) {
      const Rect rect = BlockRect(section, i);
      for (uint32_t y = rect.y; y < rect.y + kBlockSize; ++y) {
        auto line = reinterpret_cast<uint16_t *>(surface + y * surface_pitch);
        for (uint32_t x = rect.x; x < rect.x + kBlockSize; ++x) {
          line[x] = dst_word;
        }
      }
    }
  }

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DITHER_ENABLE, true);
  Pushbuffer::End();

  for (uint32_t s = 0; s < page.num_sections; ++s) {
    const Section &section = page.sections[s];
    if (section.blend) {
      host_.SetBlend(true, NV097_SET_BLEND_EQUATION_V_FUNC_ADD, section.sfactor, section.dfactor);
    } else {
      host_.SetBlend(false);
    }
    for (uint32_t i = 0; i < kNumBlocks; ++i) {
      const uint32_t grey = section.grey_base + i * section.grey_step;
      const uint32_t abgr = (section.alpha << 24) | (grey * 0x010101);
      const Rect rect = BlockRect(section, i);
      DrawSolidRect(host_, abgr, static_cast<float>(rect.x), static_cast<float>(rect.y),
                    static_cast<float>(rect.x + kBlockSize), static_cast<float>(rect.y + kBlockSize));
    }
  }

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_DITHER_ENABLE, false);
  Pushbuffer::End();

  RenderToTextureEnd();
  host_.WaitForGPU();
  host_.PBKitBusyWait();

  // Decode the stored words. Each block is copied to its nominal position with its LSB copy 36 pixels below.
  auto *framebuffer = reinterpret_cast<uint8_t *>(pb_back_buffer());
  const uint32_t framebuffer_pitch = host_.GetFramebufferWidth() * 4;
  for (uint32_t s = 0; s < page.num_sections; ++s) {
    const Section &section = page.sections[s];
    for (uint32_t i = 0; i < kNumBlocks; ++i) {
      const Rect rect = BlockRect(section, i);
      CopyBlock(surface, surface_pitch, framebuffer, framebuffer_pitch, rect, rect.y, false);
      CopyBlock(surface, surface_pitch, framebuffer, framebuffer_pitch, rect, rect.y + kLowBitsOffset, true);
    }
  }

  pb_printat(0, 0, "%s", page.header);
  for (uint32_t s = 0; s < page.num_sections; ++s) {
    const Section &section = page.sections[s];
    const int row = static_cast<int>(section.label_row);
    pb_printat(row, 0, "%s", section.label);
    if (section.dst_label) {
      pb_printat(row + 1, 0, "%s", section.dst_label);
    }
    pb_printat(row + 2, 0, "%s", page.anchor ? "rel" : "R");
    pb_printat(row + 3, 0, "%s", page.anchor ? "abs" : "G");

    for (uint32_t i = 0; i < kNumBlocks; ++i) {
      const Rect rect = BlockRect(section, i);
      const int col = CountColumn(i);
      if (page.anchor) {
        const uint32_t rel = CountMatches(surface, surface_pitch, rect, section.top, false);
        const uint32_t abs = CountMatches(surface, surface_pitch, rect, section.top, true);
        pb_printat(row + 2, col, "%4u", rel);
        pb_printat(row + 3, col, "%4u", abs);
      } else {
        // Minimum field in hex, then the pixels one above it in 64ths of the block (1024 pixels).
        const FieldStats red = StatsForField(surface, surface_pitch, rect, 11, 0x1F);
        const FieldStats green = StatsForField(surface, surface_pitch, rect, 5, 0x3F);
        pb_printat(row + 2, col, "%02X/%u", red.min, (red.plus_one + 8) / 16);
        pb_printat(row + 3, col, "%02X/%u", green.min, (green.plus_one + 8) / 16);
        if (red.other || green.other) {
          pb_printat(row + 2, col - 1, "!");
        }
      }
    }
  }
  pb_draw_text_screen();

  FinishDraw(page.name);
}
