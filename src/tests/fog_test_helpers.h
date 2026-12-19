#ifndef NXDK_PGRAPH_TESTS_FOG_TEST_HELPERS_H
#define NXDK_PGRAPH_TESTS_FOG_TEST_HELPERS_H

#include <cstdint>

class TestHost;

namespace FogTestHelpers {

const char* FogModeName(uint32_t fog_mode);

uint32_t FloatBits(float value);

//! Sets the fog coordinate attribute from raw bits so that signaling NaNs reach the hardware unaltered.
void SetFogCoordBits(uint32_t bits);

void SetFogParams(float bias, float multiplier);

//! Routes the fog factor to the output as an opaque grey value.
void SetFogAlphaFinalCombiner(TestHost& host);

//! Activates a vertex program that takes screen space positions and copies the fog coordinate attribute to oFog, and
//! routes the fog factor to the output as an opaque grey value.
void SetupVshFogAlpha(TestHost& host, uint32_t fog_mode);

//! Prints the red channel of the given backbuffer pixel, or "?" if the pixel is not grey and therefore was not
//! written by the fog alpha combiner. The caller must wait for the GPU to finish first.
void PrintFogFactor(uint32_t text_row, uint32_t text_col, uint32_t x, uint32_t y);

//! Draws a screen space quad whose left edge vertices have the fog value left_bits and right edge vertices right_bits.
void DrawFogQuad(TestHost& host, float left, float top, float width, float height, uint32_t left_bits,
                 uint32_t right_bits);

}  // namespace FogTestHelpers

#endif  // NXDK_PGRAPH_TESTS_FOG_TEST_HELPERS_H
