#include "two_d_blend_format_tests.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <windows.h>
#pragma clang diagnostic pop

#include <xboxkrnl/xboxkrnl.h>

#include <cstring>

#include "debug_output.h"
#include "nxdk_ext.h"
#include "pbkit_ext.h"
#include "test_host.h"

#define SUBCH_CLASS_9F SUBCH_3
#define SUBCH_CLASS_62 SUBCH_4

// Only subchannels 5..7 are free (NEXT_SUBCH). Each page binds the objects it uses, so the same subchannels are reused.
static constexpr uint32_t SUBCH_CLASS_12 = kNextSubchannel;
static constexpr uint32_t SUBCH_CLASS_42 = kNextSubchannel + 1;
static constexpr uint32_t SUBCH_CLASS_5C = kNextSubchannel + 2;

namespace {

//! Allocates uncached contiguous memory so that CPU reads after PBKitBusyWait see the GPU writes without a cache flush.
uint8_t* AllocBuffer(uint32_t size) {
  auto* p = static_cast<uint8_t*>(MmAllocateContiguousMemoryEx(size, 0, MAXRAM, 0x1000, PAGE_READWRITE | PAGE_NOCACHE));
  ASSERT(p && "Failed to allocate contiguous buffer");
  memset(p, 0, size);
  return p;
}

//! NV012_SET_BETA takes a sign bit and a 31-bit fraction, of which bits 30:23 are used: an 8-bit factor b is b << 23.
//! Negative values clamp to 0.
constexpr uint32_t BetaFromFactor(uint32_t factor) { return factor << 23; }

}  // namespace

/**
 * Initializes the test suite and creates test cases.
 *
 * Every page allocates its own uncached buffers, binds the objects it uses to subchannels 5..7, sets every state it
 * depends on and prints exact read-back words in hex. The framebuffer is only used for the text overlay.
 *
 * BLEND_AND is not supported with the NV062 surface format A8R8G8B8: hardware raises a PGRAPH format exception when
 * the blit is launched (reported at NV09F_SIZE), regardless of whether the destination is the framebuffer or system
 * memory. X8R8G8B8 is accepted and writes 0xFF into the X byte.
 *
 * @tc Blend_16bit_Line_Pack
 *   Two parts on 16 bit surfaces, R5G6B5 (surface format 0x04) and X1R5G5B5 (0x03).
 *   Blend: BLEND_AND blits of a white and a green source pixel onto black destination pixels with beta factors
 *   b = 0x3C and b = 0x80, written as b << 23. The results are
 *   R5G6B5 b=3C: 39E7 01E0, b=80: 7BEF 0400;
 *   X1R5G5B5 b=3C: 9D07 80E0, b=80: BDEF 8200.
 *   The X bit of X1R5G5B5 is written as 1. The green channel of the second pixel differs by 1 LSB from the first even
 *   though both sources have full green.
 *   Line: a 2D solid line (NV05C, colour format X8R8G8B8) with colour 0x00879F87 from (1,1) to (5,1) on each surface.
 *   The word at (3,1) is 84F0 for R5G6B5 and C270 for X1R5G5B5: the 8 bit channels are truncated, and the X bit of
 *   X1R5G5B5 is written as 1.
 *
 * @tc Blend_16bit_Dither_R5G6B5
 *   For each of the 9 factors b = 0x80 .. 0x88 (written as b << 23) a 4 x 4 pixel BLEND_AND blit copies a white
 *   (FFFF) source onto a black (0000) R5G6B5 destination at (0, 0) of a 64 byte pitch system memory surface (source
 *   and destination both at (0, 0) of their own buffers; the destination is cleared before every blit). The page
 *   prints the 16 stored words of each tile, one tile row per text row. One factor step is 1/8 of a 5 bit unit (red,
 *   blue) and 1/4 of a 6 bit unit (green), so the nine tiles cover one full 5 bit step.
 *   Every field of a tile stores one of two adjacent values, so the blend result is dithered over the tile. Red and
 *   blue always store the same pattern. Red and blue are one above 15 in 8, 10, 12 and 14 of the 16 pixels for
 *   b = 80 .. 83, 16 everywhere for b = 84 and one above 16 in 2, 4, 6 and 8 pixels for b = 85 .. 88. Green is one
 *   above 31 in 8 and 12 pixels for b = 80 and 81, 32 everywhere for b = 82, one above 32 in 4, 8 and 12 pixels for
 *   b = 83 .. 85, 33 everywhere for b = 86 and one above 33 in 4 and 8 pixels for b = 87 and 88.
 *   Half coverage is a one pixel checkerboard in every field, incremented where x + y is even. The patterns are not
 *   nested: for b = 85 red and blue are incremented at (2, 0) and (0, 2), for b = 86 at (1, 1), (3, 1), (1, 3) and
 *   (3, 3). Pixels (0, 1) and (1, 1) of the b = 80 tile store 7BEF and 8410, as in Blend_16bit_Line_Pack.
 *
 * @tc Blend_16bit_Dither_X1R5G5B5
 *   As Blend_16bit_Dither_R5G6B5 with the X1R5G5B5 surface format and a 7FFF source; green is a 5 bit field here.
 *   The X bit of every word is 1. Red and blue store the same patterns as in Blend_16bit_Dither_R5G6B5. Green is
 *   incremented in as many pixels as red and blue for every factor, 16 everywhere for b = 84, but in a different
 *   pattern except at half coverage (b = 80 and 88), where all three fields share the checkerboard.
 */
TwoDBlendFormatTests::TwoDBlendFormatTests(TestHost& host, std::string output_dir, const Config& config)
    : TestSuite(host, std::move(output_dir), kSuiteName, config) {
  tests_["Blend_16bit_Line_Pack"] = [this]() { TestBlend16BitAndLine("Blend_16bit_Line_Pack"); };
  tests_["Blend_16bit_Dither_R5G6B5"] = [this]() {
    TestBlend16BitDitherTile("Blend_16bit_Dither_R5G6B5", NV04_SURFACE_2D_FORMAT_R5G6B5, 0xFFFF);
  };
  tests_["Blend_16bit_Dither_X1R5G5B5"] = [this]() {
    TestBlend16BitDitherTile("Blend_16bit_Dither_X1R5G5B5", NV04_SURFACE_2D_FORMAT_X1R5G5B5_X1R5G5B5, 0x7FFF);
  };
}

void TwoDBlendFormatTests::Initialize() {
  TestSuite::Initialize();

  auto channel = kNextContextChannel;

  pb_create_dma_ctx(channel++, DMA_CLASS_3D, 0, MAXRAM, &src_ctx_);
  pb_bind_channel(&src_ctx_);
  pb_create_dma_ctx(channel++, DMA_CLASS_3D, 0, MAXRAM, &dst_ctx_);
  pb_bind_channel(&dst_ctx_);

  pb_create_gr_ctx(channel++, GR_CLASS_30, &null_ctx_);
  pb_bind_channel(&null_ctx_);
  pb_create_gr_ctx(channel++, GR_CLASS_12, &beta_ctx_);
  pb_bind_channel(&beta_ctx_);
  pb_create_gr_ctx(channel++, NV04_CONTEXT_SURFACES_2D, &surface_ctx_);
  pb_bind_channel(&surface_ctx_);
  pb_create_gr_ctx(channel++, NV04_SOLID_LINE, &line_ctx_);
  pb_bind_channel(&line_ctx_);
}

void TwoDBlendFormatTests::BlendAndBlit(uint32_t surface_format, uint32_t beta, uint32_t source_x, uint32_t source_y,
                                        uint32_t destination_x, uint32_t destination_y, uint32_t width, uint32_t height,
                                        uint32_t pitch) const {
  Pushbuffer::Begin();
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV_IMAGE_BLIT_OPERATION, NV09F_SET_OPERATION_BLEND_AND);
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV10_CONTEXT_SURFACES_2D_SET_DMA_IN_MEMORY0, src_ctx_.ChannelID);
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV10_CONTEXT_SURFACES_2D_SET_DMA_IN_MEMORY1, dst_ctx_.ChannelID);
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_COLOR_FORMAT, surface_format);
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_PITCH, pitch | (pitch << 16));
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_OFFSET_SOURCE, 0);
  Pushbuffer::PushTo(SUBCH_CLASS_62, NV062_SET_OFFSET_DESTIN, 0);
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV_IMAGE_BLIT_COLOR_KEY, null_ctx_.ChannelID);
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV_IMAGE_BLIT_CLIP_RECTANGLE, null_ctx_.ChannelID);
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV_IMAGE_BLIT_PATTERN, null_ctx_.ChannelID);
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV_IMAGE_BLIT_ROP5, null_ctx_.ChannelID);
  Pushbuffer::PushTo(SUBCH_CLASS_12, NV012_SET_BETA, beta);
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV_IMAGE_BLIT_SET_BETA, beta_ctx_.ChannelID);
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV_IMAGE_BLIT_SET_BETA4, null_ctx_.ChannelID);
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_CONTROL_POINT_IN, source_x | (source_y << 16));
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_CONTROL_POINT_OUT, destination_x | (destination_y << 16));
  Pushbuffer::PushTo(SUBCH_CLASS_9F, NV09F_SIZE, width | (height << 16));
  Pushbuffer::End();
}

void TwoDBlendFormatTests::TestBlend16BitAndLine(const std::string& name) {
  host_.PrepareDraw(0xFF222222);
  pb_bind_subchannel(SUBCH_CLASS_12, &beta_ctx_);
  pb_bind_subchannel(SUBCH_CLASS_42, &surface_ctx_);
  pb_bind_subchannel(SUBCH_CLASS_5C, &line_ctx_);

  constexpr uint32_t kPitch = 64;  // 32 pixels; 2D surface pitches must be multiples of 64 bytes.
  constexpr uint32_t kSize = kPitch * 4;
  constexpr uint32_t kBetaFactor[2] = {0x3C, 0x80};
  constexpr uint32_t kLineColor = 0x00879F87;

  struct Format16 {
    const char* label;
    uint32_t surface_format;
    uint16_t white;
    uint16_t green;
  };
  constexpr Format16 kFormats[2] = {
      {"R5G6B5", NV04_SURFACE_2D_FORMAT_R5G6B5, 0xFFFF, 0x07E0},
      {"X1R5G5B5", NV04_SURFACE_2D_FORMAT_X1R5G5B5_X1R5G5B5, 0x7FFF, 0x03E0},
  };

  uint16_t blend_result[2][2][2] = {};
  uint16_t line_result[2] = {};

  for (uint32_t f = 0; f < 2; ++f) {
    const Format16& format = kFormats[f];

    // BLEND_AND: row 0 uses beta 3C, row 1 uses beta 80. Destination is black, source is white then green.
    uint8_t* src = AllocBuffer(kSize);
    uint8_t* dst = AllocBuffer(kSize);
    pb_set_dma_address(&src_ctx_, src, kSize - 1);
    pb_set_dma_address(&dst_ctx_, dst, kSize - 1);
    for (uint32_t row = 0; row < 2; ++row) {
      auto* s = reinterpret_cast<uint16_t*>(src + row * kPitch);
      s[0] = format.white;
      s[1] = format.green;
    }
    for (uint32_t row = 0; row < 2; ++row) {
      BlendAndBlit(format.surface_format, BetaFromFactor(kBetaFactor[row]), 0, row, 0, row, 2, 1, kPitch);
    }
    host_.PBKitBusyWait();
    for (uint32_t row = 0; row < 2; ++row) {
      const auto* d = reinterpret_cast<const uint16_t*>(dst + row * kPitch);
      blend_result[f][row][0] = d[0];
      blend_result[f][row][1] = d[1];
    }
    MmFreeContiguousMemory(src);
    MmFreeContiguousMemory(dst);

    // 2D solid line, colour X8R8G8B8, drawn into a zeroed surface of the same format.
    uint8_t* line_dst = AllocBuffer(kSize);
    pb_set_dma_address(&dst_ctx_, line_dst, kSize - 1);
    Pushbuffer::Begin();
    Pushbuffer::PushTo(SUBCH_CLASS_42, NV04_CONTEXT_SURFACES_2D_SET_DMA_IMAGE_DST, dst_ctx_.ChannelID);
    Pushbuffer::PushTo(SUBCH_CLASS_42, NV042_SET_PITCH, (kPitch << 16) | kPitch);
    Pushbuffer::PushTo(SUBCH_CLASS_42, NV042_SET_COLOR_FORMAT, format.surface_format);
    Pushbuffer::PushTo(SUBCH_CLASS_42, NV04_CONTEXT_SURFACES_2D_OFFSET_DST, 0);
    Pushbuffer::PushTo(SUBCH_CLASS_5C, NV04_SOLID_LINE_OPERATION, NV09F_SET_OPERATION_SRCCOPY);
    Pushbuffer::PushTo(SUBCH_CLASS_5C, NV04_SOLID_LINE_COLOR_VALUE, kLineColor);
    Pushbuffer::PushTo(SUBCH_CLASS_5C, NV04_SOLID_LINE_SURFACE, surface_ctx_.ChannelID);
    Pushbuffer::PushTo(SUBCH_CLASS_5C, NV04_SOLID_LINE_COLOR_FORMAT, NV05C_SET_COLOR_FORMAT_LE_X8R8G8B8);
    Pushbuffer::PushTo(SUBCH_CLASS_5C, NV04_SOLID_LINE_START, (1 << 16) | 1);
    Pushbuffer::PushTo(SUBCH_CLASS_5C, NV04_SOLID_LINE_END, (1 << 16) | 5);
    Pushbuffer::End();
    host_.PBKitBusyWait();
    line_result[f] = *reinterpret_cast<const uint16_t*>(line_dst + 1 * kPitch + 3 * 2);
    MmFreeContiguousMemory(line_dst);
  }

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Blend dst 0000; src FFFF/07E0 (or 7FFF/03E0)");
  for (uint32_t f = 0; f < 2; ++f) {
    for (uint32_t row = 0; row < 2; ++row) {
      pb_printat(2 + 2 * f + row, 0, "%-8s b=%02X: %04X %04X", kFormats[f].label, kBetaFactor[row],
                 blend_result[f][row][0], blend_result[f][row][1]);
    }
  }
  pb_printat(7, 0, "Line colour 879F87 (X8R8G8B8), px (3,1):");
  pb_printat(8, 2, "R5G6B5    %04X", line_result[0]);
  pb_printat(9, 2, "X1R5G5B5  %04X", line_result[1]);
  pb_draw_text_screen();
  FinishDraw(name);
}

void TwoDBlendFormatTests::TestBlend16BitDitherTile(const std::string& name, uint32_t surface_format, uint16_t white) {
  host_.PrepareDraw(0xFF222222);
  pb_bind_subchannel(SUBCH_CLASS_12, &beta_ctx_);

  constexpr uint32_t kPitch = 64;
  constexpr uint32_t kTile = 4;
  constexpr uint32_t kSize = kPitch * kTile;
  constexpr uint32_t kFirstFactor = 0x80;
  constexpr uint32_t kNumFactors = 9;
  constexpr uint32_t kTilesPerTextRow = 3;
  constexpr int kTextRowsPerTile = 5;

  uint8_t* src = AllocBuffer(kSize);
  uint8_t* dst = AllocBuffer(kSize);
  pb_set_dma_address(&src_ctx_, src, kSize - 1);
  pb_set_dma_address(&dst_ctx_, dst, kSize - 1);
  for (uint32_t y = 0; y < kTile; ++y) {
    auto* s = reinterpret_cast<uint16_t*>(src + y * kPitch);
    for (uint32_t x = 0; x < kTile; ++x) {
      s[x] = white;
    }
  }

  uint16_t result[kNumFactors][kTile][kTile];
  for (uint32_t i = 0; i < kNumFactors; ++i) {
    memset(dst, 0, kSize);
    BlendAndBlit(surface_format, BetaFromFactor(kFirstFactor + i), 0, 0, 0, 0, kTile, kTile, kPitch);
    host_.PBKitBusyWait();
    for (uint32_t y = 0; y < kTile; ++y) {
      const auto* d = reinterpret_cast<const uint16_t*>(dst + y * kPitch);
      for (uint32_t x = 0; x < kTile; ++x) {
        result[i][y][x] = d[x];
      }
    }
  }
  MmFreeContiguousMemory(src);
  MmFreeContiguousMemory(dst);

  pb_printat(0, 0, "%s, src %04X onto 0000", name.c_str(), white);
  for (uint32_t i = 0; i < kNumFactors; ++i) {
    const int column = static_cast<int>((i % kTilesPerTextRow) * 20);
    const int row = 1 + static_cast<int>(i / kTilesPerTextRow) * kTextRowsPerTile;
    pb_printat(row, column, "b=%02X", kFirstFactor + i);
    for (uint32_t y = 0; y < kTile; ++y) {
      pb_printat(row + 1 + static_cast<int>(y), column, "%04X %04X %04X %04X", result[i][y][0], result[i][y][1],
                 result[i][y][2], result[i][y][3]);
    }
  }
  pb_draw_text_screen();
  FinishDraw(name);
}
