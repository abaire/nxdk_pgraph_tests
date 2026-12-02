#ifndef NXDK_PGRAPH_TESTS_VERTEX_SHADER_ILU_PRECISION_TESTS_H
#define NXDK_PGRAPH_TESTS_VERTEX_SHADER_ILU_PRECISION_TESTS_H

#include <memory>
#include <string>
#include <vector>

#include "test_host.h"
#include "test_suite.h"

/**
 * Records the raw result bits of the reduced precision vertex program ILU operations (EXPP.z, LOGP.z, LIT.z, RSQ and
 * RCP) over dense input sweeps. The exceptional value suites pin the special cases of these operations, but a handful
 * of sample points cannot determine the approximation tables, so these tests make every result readable bit-exactly
 * from the output image.
 *
 * Each input is drawn as two adjacent 8x8 cells by a program that computes the operation into r10 and then encodes
 * one lane of it using exact operations only (power of two scaling selected by SGE / SLT, and EXPP.y fractions of
 * small non-negative values):
 *  - Left cell: RGB = the three bytes of the 23-bit mantissa (R = bits 22..16, G = 15..8, B = 7..0).
 *  - Right cell: R = biased exponent (exponent + 128), G = 255 if the value is zero, B = 255 if it is negative.
 * Nonzero magnitudes from 2^-127 up to (but not including) 2^128 are encoded.
 * The float is therefore sign << 31 | (R_right - 1) << 23 | R_left << 16 | G_left << 8 | B_left, or zero. Colors are
 * emitted as (byte + 0.25) / 255 so that either rounding or truncation to 8 bits yields the byte.
 *
 * Sweep pages lay out up to 512 inputs as 16 rows of 32 values, left to right then top to bottom, in the order given
 * by each test's description. The Known page draws single inputs and prints the bits decoded from their cells next to
 * them, so the image can be checked against the printed values.
 */
class VertexShaderILUPrecisionTests : public TestSuite {
 public:
  //! One input of a sweep: the texcoord 0 value seen by the program as v9, and the lane of r10 to encode.
  struct Input {
    float v9[4];
    uint32_t lane;
  };

  VertexShaderILUPrecisionTests(TestHost &host, std::string output_dir, const Config &config);

  void Initialize() override;

 private:
  void TestSweep(const std::string &name, const uint32_t *shader, uint32_t shader_size,
                 const std::vector<Input> &inputs, const char *const *legend, uint32_t legend_lines);
  void TestKnown();

  void ActivateShader(const uint32_t *shader, uint32_t shader_size);
  void DrawEncodedValue(float left, float top, const Input &input);
};

#endif  // NXDK_PGRAPH_TESTS_VERTEX_SHADER_ILU_PRECISION_TESTS_H
