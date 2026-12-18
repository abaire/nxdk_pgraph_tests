#include "fog_test_helpers.h"

#include <pbkit/pbkit.h>

#include <cstring>
#include <memory>

#include "debug_output.h"
#include "shaders/passthrough_vertex_shader.h"
#include "test_host.h"

namespace FogTestHelpers {

const char* FogModeName(uint32_t fog_mode) {
  switch (fog_mode) {
    case NV097_SET_FOG_MODE_V_LINEAR:
      return "linear";
    case NV097_SET_FOG_MODE_V_EXP:
      return "exp";
    case NV097_SET_FOG_MODE_V_EXP2:
      return "exp2";
    case NV097_SET_FOG_MODE_V_EXP_ABS:
      return "exp_abs";
    case NV097_SET_FOG_MODE_V_EXP2_ABS:
      return "exp2_abs";
    case NV097_SET_FOG_MODE_V_LINEAR_ABS:
      return "linear_abs";
    default:
      ASSERT(!"Unhandled fog mode");
      return "";
  }
}

uint32_t FloatBits(float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  return bits;
}

void SetFogCoordBits(uint32_t bits) {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_FOG_COORD, bits);
  Pushbuffer::End();
}

void SetFogParams(float bias, float multiplier) {
  Pushbuffer::Begin();
  Pushbuffer::PushF(NV097_SET_FOG_PARAMS, bias, multiplier, 0.f);
  Pushbuffer::End();
}

void SetFogAlphaFinalCombiner(TestHost& host) {
  host.SetFinalCombiner0Just(TestHost::SRC_FOG, true);
  host.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
}

void SetupVshFogAlpha(TestHost& host, uint32_t fog_mode) {
  host.SetXDKDefaultViewportAndFixedFunctionMatrices();
  host.SetVertexShaderProgram(std::make_shared<PassthroughVertexShader>());
  host.SetupControl0();

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_FOG_ENABLE, true);
  Pushbuffer::Push(NV097_SET_FOG_COLOR, 0x00000000);
  Pushbuffer::Push(NV097_SET_FOG_GEN_MODE, NV097_SET_FOG_GEN_MODE_V_FOG_X);
  Pushbuffer::Push(NV097_SET_FOG_MODE, fog_mode);
  Pushbuffer::End();

  SetFogAlphaFinalCombiner(host);
}

void PrintFogFactor(uint32_t text_row, uint32_t text_col, uint32_t x, uint32_t y) {
  auto fb = static_cast<const uint32_t*>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  const uint32_t pixel = fb[y * pitch_pixels + x];
  const uint32_t red = (pixel >> 16) & 0xFF;
  const uint32_t green = (pixel >> 8) & 0xFF;
  const uint32_t blue = pixel & 0xFF;
  if (red != green || green != blue) {
    pb_printat(text_row, text_col, "?");
  } else {
    pb_printat(text_row, text_col, "%u", red);
  }
}

void DrawFogQuad(TestHost& host, float left, float top, float width, float height, uint32_t left_bits,
                 uint32_t right_bits) {
  const float right = left + width;
  const float bottom = top + height;
  host.Begin(TestHost::PRIMITIVE_QUADS);
  host.SetDiffuse(1.f, 1.f, 1.f, 1.f);
  SetFogCoordBits(left_bits);
  host.SetVertex(left, top, 1.f, 1.f);
  SetFogCoordBits(right_bits);
  host.SetVertex(right, top, 1.f, 1.f);
  host.SetVertex(right, bottom, 1.f, 1.f);
  SetFogCoordBits(left_bits);
  host.SetVertex(left, bottom, 1.f, 1.f);
  host.End();
}

}  // namespace FogTestHelpers
