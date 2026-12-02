#include "vertex_shader_ilu_precision_tests.h"

#include <pbkit/pbkit.h>

#include <algorithm>
#include <cstring>
#include <utility>

#include "pbkit_ext.h"
#include "shaders/vertex_shader_program.h"
#include "test_host.h"

static const uint32_t kExppShader[] = {
#include "vertex_shader_ilu_precision/expp.vshinc"
};
static const uint32_t kLogpShader[] = {
#include "vertex_shader_ilu_precision/logp.vshinc"
};
static const uint32_t kLitShader[] = {
#include "vertex_shader_ilu_precision/lit.vshinc"
};
static const uint32_t kRsqShader[] = {
#include "vertex_shader_ilu_precision/rsq.vshinc"
};
static const uint32_t kRcpShader[] = {
#include "vertex_shader_ilu_precision/rcp.vshinc"
};

static constexpr char kExppTest[] = "EXPP_Z";
static constexpr char kExppRangeTest[] = "EXPP_Z_Range";
static constexpr char kLogpTest[] = "LOGP_Z";
static constexpr char kLogpPlusTest[] = "LOGP_Z_Plus";
static constexpr char kLogpExponentTest[] = "LOGP_Z_Exponent";
static constexpr char kLitTest[] = "LIT_Z";
static constexpr char kRsqTest[] = "RSQ";
static constexpr char kRsqUlpsTest[] = "RSQ_Ulps";
static constexpr char kRsqFineTest[] = "RSQ_Fine";
static constexpr char kRcpTest[] = "RCP";
static constexpr char kRcpUlpsTest[] = "RCP_Ulps";
static constexpr char kRcpFineTest[] = "RCP_Fine";
static constexpr char kKnownTest[] = "Known";

// Constant slots used by the shaders.
static constexpr uint32_t kSlotDownSteps = 100;
static constexpr uint32_t kSlotUpSteps = 107;
static constexpr uint32_t kSlotMantissaScale = 114;
static constexpr uint32_t kSlotBias = 115;
static constexpr uint32_t kSlotColorScale = 116;
static constexpr uint32_t kSlotLaneSelect = 117;
static constexpr uint32_t kSlotOneZero = 118;

// Sweep layout: 32 values per row, each value is a mantissa cell followed by an exponent cell.
static constexpr uint32_t kCellSize = 8;
static constexpr uint32_t kValuesPerRow = 32;
static constexpr uint32_t kMaxValues = kValuesPerRow * 16;
static constexpr float kGridLeft = 64.f;
static constexpr float kGridTop = 100.f;
static constexpr uint32_t kFirstLegendRow = 10;

static constexpr uint32_t kLaneX = 0;
static constexpr uint32_t kLaneY = 1;
static constexpr uint32_t kLaneZ = 2;

static float FromBits(uint32_t bits) {
  float ret;
  memcpy(&ret, &bits, sizeof(ret));
  return ret;
}

//! Returns 2^exponent for -126 <= exponent <= 127 (nxdk's exp2f is not implemented).
static float Pow2(int exponent) { return FromBits(static_cast<uint32_t>(exponent + 127) << 23); }

static float NextUp(float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  return FromBits(bits + 1);
}

static float NextDown(float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  return FromBits(bits - 1);
}

static void SetConstantF(uint32_t slot, float x, float y, float z, float w) {
  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_TRANSFORM_CONSTANT_LOAD, slot);
  Pushbuffer::PushF(NV097_SET_TRANSFORM_CONSTANT, x, y, z, w);
  Pushbuffer::End();
}

static void SetLane(uint32_t lane) {
  SetConstantF(kSlotLaneSelect, lane == 0 ? 1.f : 0.f, lane == 1 ? 1.f : 0.f, lane == 2 ? 1.f : 0.f,
               lane == 3 ? 1.f : 0.f);
}

static VertexShaderILUPrecisionTests::Input Scalar(float x, uint32_t lane = kLaneZ) {
  return {{x, 0.f, 0.f, 0.f}, lane};
}

static VertexShaderILUPrecisionTests::Input LitInput(float y, float power) { return {{1.f, y, 0.f, power}, kLaneZ}; }

//! Decodes the two cells of an encoded value from the backbuffer. The caller must wait for the GPU to finish first.
static uint32_t ReadEncodedValue(uint32_t left, uint32_t top) {
  auto fb = static_cast<const uint32_t *>(pb_agp_access(pb_back_buffer()));
  const uint32_t pitch_pixels = pb_back_buffer_pitch() / 4;
  const uint32_t y = top + kCellSize / 2;
  const uint32_t mantissa = fb[y * pitch_pixels + left + kCellSize / 2] & 0x00FFFFFF;
  const uint32_t flags = fb[y * pitch_pixels + left + kCellSize + kCellSize / 2];
  const uint32_t biased_exponent = (flags >> 16) & 0xFF;
  const uint32_t is_zero = (flags >> 8) & 0xFF;
  const uint32_t sign = flags & 0xFF;

  uint32_t ret = sign ? 0x80000000 : 0;
  if (is_zero) {
    return ret;
  }
  return ret | ((biased_exponent - 1) << 23) | (mantissa & 0x7FFFFF);
}

/**
 * Initializes the test suite and creates test cases.
 *
 * @tc EXPP_Z
 *   EXPP.z (the reduced precision 2^x) for x = k/256, k = 0..255 (rows 0-7); x = 1 + k/64, k = 0..63 (rows 8-9); then
 *   for each boundary b = k/32, k = 1..32, the four inputs b - 2^-12, b - 1 ulp, b + 1 ulp and b + 2^-12, followed by
 *   1 ulp and 2^-12 (rows 10-14).
 *   On hardware every value is 2^floor(x) * (1 + (E[j] + (E[j + 1] - E[j]) * r / 256) / 2^23), where frac(x) is
 *   truncated to a multiple of 2^-13 and j and r are the top 5 and low 8 bits of that 13-bit fraction. E[j] is the
 *   value at x = j/32 (every eighth value of rows 0-7), and E[32] = 0x7FFE00:
 *   000000 02CE00 05AA00 089800 0B9600 0EA400 11C400 14F600 183800 1B8E00 1EF600 227000 25FE00 29A200 2D5800 312400
 *   350600 38FC00 3D0800 412C00 456800 49BA00 4E2400 52A800 574600 5BFC00 60CE00 65B800 6AC200 6FE400 752600 7A8800
 *   7FFE00. Rows 8-9 are exactly twice the matching values of rows 0-7, b + 1 ulp gives the value at b, b - 1 ulp
 *   gives the value at b - 2^-13, and 1 ulp gives 1.0.
 *
 * @tc EXPP_Z_Range
 *   EXPP.z for x = n + k/32, k = 0..31 in each row, with n = -128, -127, -126, -125, -64, -32, -8, -2, -1, 2, 8, 32,
 *   64, 125, 126 and 127 for rows 0-15.
 *   On hardware rows n = -128 and -127 are all zero. Every other value follows the EXPP_Z formula, from 0x00800000 at
 *   x = -126 to 0x7F7A8800 at x = 127 + 31/32.
 *
 * @tc LOGP_Z
 *   LOGP.z (the reduced precision log2 of the mantissa) for mantissas m = 1 + k/256, k = 0..255 (rows 0-7), then
 *   1 + k/256 - 1 ulp for k = 1..255 (rows 8-15).
 *   On hardware every value is (L[j] + (L[j + 1] - L[j]) * r / 256) / 2^18 truncated to a float, where the 23-bit
 *   mantissa fraction is truncated to 13 bits and j and r are its top 5 and low 8 bits. L[j] is the value at
 *   m = 1 + j/32 (every eighth value of rows 0-7), and L[32] = 0x3FFFF:
 *   00000 02DB6 059BD 08493 0AE2D 0D6A6 0FE20 12468 149CE 16E47 191DF 1B4A1 1D696 1F7C9 2183F 23804 2571E 27592 2936B
 *   2B0AB 2CD5A 2E97C 3051A 32035 33AD3 354F7 36EA9 387E9 3A0BD 3B928 3D12B 3E8D5 3FFFF. 1 + k/256 - 1 ulp gives the
 *   value at 1 + k/256 - 2^-13.
 *
 * @tc LOGP_Z_Plus
 *   LOGP.z for 1 + k/256 + 1 ulp, k = 0..255 (rows 0-7), and for 2 - 1 ulp (first value of row 8).
 *   On hardware 1 + k/256 + 1 ulp gives the value at 1 + k/256, and 2 - 1 ulp gives 0x3F7FF9F5, matching the LOGP_Z
 *   formula.
 *
 * @tc LOGP_Z_Exponent
 *   LOGP.z for (1 + k/32) * 2^e, k = 0..31 in each row, with e = -126, -125, -64, -63, -32, -16, -8, -1, 1, 8, 16, 32,
 *   63, 64, 126 and 127 for rows 0-15.
 *   On hardware every value is e plus the LOGP_Z fraction of the mantissa, computed exactly and then truncated toward
 *   zero to a float. For example, (1 + 2/32) * 2^-126 gives 0xC2FBD321 where rounding to nearest would give
 *   0xC2FBD322.
 *
 * @tc LIT_Z
 *   LIT.z (the specular power term) with v9 = (1, y, 0, w): rows 0-7 use y = 1 + k/64, k = 0..63, for w = 0.5, 2, 3
 *   and 7.5 (two rows per w); rows 8-15 use y = (k + 1)/64 for the same powers.
 *   On hardware every value equals the EXPP_Z formula applied to w times the LOGP_Z_Exponent value for y. The
 *   smallest results, for w = 7.5 and y = 1/64, 2/64 and 3/64 (start of row 14), are 0x29000000 (2^-45), 0x2CB50600
 *   and 0x2EECE736.
 *
 * @tc RSQ
 *   RSQ.x for x = 1 + k/256 (rows 0-7) and x = 2 + k/128 (rows 8-15), k = 0..255.
 *   On hardware RSQ(1) is 1.0 and RSQ(2) is 0x3F3504F3. Of the 512 values, 139 equal the correctly rounded result, 356
 *   are 1 ulp below it and 17 are 2 ulp below it; none is above it.
 *
 * @tc RCP
 *   RCP.x for x = 1 + k/256 (rows 0-7) and x = 2 + k/128 (rows 8-15), k = 0..255.
 *   On hardware rows 8-15 are exactly half of rows 0-7. Of the 512 values, 146 equal the correctly rounded result, 364
 *   are 1 ulp below it and 2 are 2 ulp below it; none is above it.
 *
 * @tc RSQ_Ulps
 *   RSQ.x for 256 consecutive floats starting at 1.0 (rows 0-7) and 256 starting at 1.5 (rows 8-15).
 *   On hardware RSQ(1) is 1.0 and RSQ(1 + k ulp) is exactly 1 - (k + 1) * 2^-24 for k = 1..255, one ulp below the
 *   exact result truncated to a float. From 1.5, 198 values equal the truncated exact result and 58 are one ulp below
 *   it. Every value is below the exact result by at most 1.25 ulp.
 *
 * @tc RSQ_Fine
 *   RSQ.x for x = 1 + k/8192, k = 0..511 (rows 0-15).
 *   On hardware 384 values equal the exact result truncated to a float and 128 are one ulp below it. Every value is
 *   below the exact result by at most 1.85 ulp.
 *
 * @tc RCP_Ulps
 *   RCP.x for 256 consecutive floats starting at 1.0 (rows 0-7) and 256 starting at 1.5 (rows 8-15).
 *   On hardware RCP(1) is 1.0 and RCP(1 + k ulp) is exactly 1 - (2k + 1) * 2^-24 for k = 1..255, one ulp below the
 *   exact result truncated to a float. From 1.5, 227 values equal the truncated exact result and 29 are one ulp below
 *   it. Every value is below the exact result by at most 1.02 ulp.
 *
 * @tc RCP_Fine
 *   RCP.x for x = 1 + k/8192, k = 0..511 (rows 0-15).
 *   On hardware 431 values equal the exact result truncated to a float and 81 are one ulp below it. Every value is
 *   below the exact result by at most 1.37 ulp.
 *
 * @tc Known
 *   Single inputs, each with the bits decoded from its cells read back from the framebuffer and printed next to its
 *   label: EXPP.z of 0.5, 0.5 - 1 ulp, 1 - 1 ulp and 1 - 2^-20; LOGP.z of 1.5; LIT.z for y = 3 and 1.5 with w = 2; RSQ
 *   of 14; and EXPP x / y / z of -2 and -1.
 *   On hardware the printed values are 0x3FB50600, 0x3FB5021E, 0x3FFFF88A, 0x3FFFF88A, 0x3F15C780, 0x41100520,
 *   0x40100520 and 0x3E88D676, then 0.25, 0, 0.25 for -2 and 0.5, 0, 0.5 for -1, and they match the cells.
 */
VertexShaderILUPrecisionTests::VertexShaderILUPrecisionTests(TestHost &host, std::string output_dir,
                                                             const Config &config)
    : TestSuite(host, std::move(output_dir), "Vertex shader ILU precision", config) {
  tests_[kExppTest] = [this]() {
    std::vector<Input> inputs;
    for (uint32_t k = 0; k < 256; ++k) {
      inputs.push_back(Scalar(static_cast<float>(k) / 256.f));
    }
    for (uint32_t k = 0; k < 64; ++k) {
      inputs.push_back(Scalar(1.f + static_cast<float>(k) / 64.f));
    }
    for (uint32_t k = 1; k <= 32; ++k) {
      const float boundary = static_cast<float>(k) / 32.f;
      inputs.push_back(Scalar(boundary - 1.f / 4096.f));
      inputs.push_back(Scalar(NextDown(boundary)));
      inputs.push_back(Scalar(NextUp(boundary)));
      inputs.push_back(Scalar(boundary + 1.f / 4096.f));
    }
    inputs.push_back(Scalar(NextUp(0.f)));
    inputs.push_back(Scalar(1.f / 4096.f));
    static constexpr const char *kLegend[] = {
        "Rows 0-7: x = k/256. Rows 8-9: x = 1 + k/64.",
        "Rows 10-14: b = k/32, k=1..32: b-2^-12, b-ulp, b+ulp,",
        "b+2^-12; then ulp(0), 2^-12.",
    };
    TestSweep(kExppTest, kExppShader, sizeof(kExppShader), inputs, kLegend, 3);
  };

  tests_[kExppRangeTest] = [this]() {
    static constexpr int kIntegerParts[] = {-128, -127, -126, -125, -64, -32, -8, -2, -1, 2, 8, 32, 64, 125, 126, 127};
    std::vector<Input> inputs;
    for (auto n : kIntegerParts) {
      for (uint32_t k = 0; k < kValuesPerRow; ++k) {
        inputs.push_back(Scalar(static_cast<float>(n) + static_cast<float>(k) / 32.f));
      }
    }
    static constexpr const char *kLegend[] = {
        "Value k of each row: x = n + k/32, with n per row:",
        "-128 -127 -126 -125 -64 -32 -8 -2 -1 2 8 32 64 125 126 127",
    };
    TestSweep(kExppRangeTest, kExppShader, sizeof(kExppShader), inputs, kLegend, 2);
  };

  tests_[kLogpTest] = [this]() {
    std::vector<Input> inputs;
    for (uint32_t k = 0; k < 256; ++k) {
      inputs.push_back(Scalar(1.f + static_cast<float>(k) / 256.f));
    }
    for (uint32_t k = 1; k < 256; ++k) {
      inputs.push_back(Scalar(NextDown(1.f + static_cast<float>(k) / 256.f)));
    }
    static constexpr const char *kLegend[] = {
        "Rows 0-7: m = 1 + k/256.",
        "Rows 8-15: 1 + k/256 - ulp, k = 1..255.",
    };
    TestSweep(kLogpTest, kLogpShader, sizeof(kLogpShader), inputs, kLegend, 2);
  };

  tests_[kLogpPlusTest] = [this]() {
    std::vector<Input> inputs;
    for (uint32_t k = 0; k < 256; ++k) {
      inputs.push_back(Scalar(NextUp(1.f + static_cast<float>(k) / 256.f)));
    }
    inputs.push_back(Scalar(NextDown(2.f)));
    static constexpr const char *kLegend[] = {
        "Rows 0-7: 1 + k/256 + ulp.",
        "Row 8: 2 - ulp.",
    };
    TestSweep(kLogpPlusTest, kLogpShader, sizeof(kLogpShader), inputs, kLegend, 2);
  };

  tests_[kLogpExponentTest] = [this]() {
    static constexpr int kExponents[] = {-126, -125, -64, -63, -32, -16, -8, -1, 1, 8, 16, 32, 63, 64, 126, 127};
    std::vector<Input> inputs;
    for (auto e : kExponents) {
      for (uint32_t k = 0; k < kValuesPerRow; ++k) {
        inputs.push_back(Scalar((1.f + static_cast<float>(k) / 32.f) * Pow2(e)));
      }
    }
    static constexpr const char *kLegend[] = {
        "Value k of each row: (1 + k/32) * 2^e, with e per row:",
        "-126 -125 -64 -63 -32 -16 -8 -1 1 8 16 32 63 64 126 127",
    };
    TestSweep(kLogpExponentTest, kLogpShader, sizeof(kLogpShader), inputs, kLegend, 2);
  };

  tests_[kLitTest] = [this]() {
    static constexpr float kPowers[] = {0.5f, 2.f, 3.f, 7.5f};
    std::vector<Input> inputs;
    for (auto power : kPowers) {
      for (uint32_t k = 0; k < 64; ++k) {
        inputs.push_back(LitInput(1.f + static_cast<float>(k) / 64.f, power));
      }
    }
    for (auto power : kPowers) {
      for (uint32_t k = 0; k < 64; ++k) {
        inputs.push_back(LitInput(static_cast<float>(k + 1) / 64.f, power));
      }
    }
    static constexpr const char *kLegend[] = {
        "v9 = (1, y, 0, w), two rows per w = 0.5, 2, 3, 7.5.",
        "Rows 0-7: y = 1 + k/64. Rows 8-15: y = (k+1)/64.",
    };
    TestSweep(kLitTest, kLitShader, sizeof(kLitShader), inputs, kLegend, 2);
  };

  auto reciprocal_inputs = []() {
    std::vector<Input> inputs;
    for (uint32_t k = 0; k < 256; ++k) {
      inputs.push_back(Scalar(1.f + static_cast<float>(k) / 256.f, kLaneX));
    }
    for (uint32_t k = 0; k < 256; ++k) {
      inputs.push_back(Scalar(2.f + static_cast<float>(k) / 128.f, kLaneX));
    }
    return inputs;
  };
  static constexpr const char *kReciprocalLegend[] = {
      "Rows 0-7: x = 1 + k/256. Rows 8-15: x = 2 + k/128.",
  };
  tests_[kRsqTest] = [this, reciprocal_inputs]() {
    TestSweep(kRsqTest, kRsqShader, sizeof(kRsqShader), reciprocal_inputs(), kReciprocalLegend, 1);
  };
  tests_[kRcpTest] = [this, reciprocal_inputs]() {
    TestSweep(kRcpTest, kRcpShader, sizeof(kRcpShader), reciprocal_inputs(), kReciprocalLegend, 1);
  };

  auto ulp_inputs = []() {
    std::vector<Input> inputs;
    for (float start : {1.f, 1.5f}) {
      float x = start;
      for (uint32_t k = 0; k < 256; ++k) {
        inputs.push_back(Scalar(x, kLaneX));
        x = NextUp(x);
      }
    }
    return inputs;
  };
  static constexpr const char *kUlpLegend[] = {
      "Rows 0-7: x = 1 + k ulp. Rows 8-15: x = 1.5 + k ulp.",
  };
  tests_[kRsqUlpsTest] = [this, ulp_inputs]() {
    TestSweep(kRsqUlpsTest, kRsqShader, sizeof(kRsqShader), ulp_inputs(), kUlpLegend, 1);
  };
  tests_[kRcpUlpsTest] = [this, ulp_inputs]() {
    TestSweep(kRcpUlpsTest, kRcpShader, sizeof(kRcpShader), ulp_inputs(), kUlpLegend, 1);
  };

  auto fine_inputs = []() {
    std::vector<Input> inputs;
    for (uint32_t k = 0; k < kMaxValues; ++k) {
      inputs.push_back(Scalar(1.f + static_cast<float>(k) / 8192.f, kLaneX));
    }
    return inputs;
  };
  static constexpr const char *kFineLegend[] = {
      "x = 1 + k/8192, k = 0..511.",
  };
  tests_[kRsqFineTest] = [this, fine_inputs]() {
    TestSweep(kRsqFineTest, kRsqShader, sizeof(kRsqShader), fine_inputs(), kFineLegend, 1);
  };
  tests_[kRcpFineTest] = [this, fine_inputs]() {
    TestSweep(kRcpFineTest, kRcpShader, sizeof(kRcpShader), fine_inputs(), kFineLegend, 1);
  };

  tests_[kKnownTest] = [this]() { TestKnown(); };
}

void VertexShaderILUPrecisionTests::Initialize() {
  TestSuite::Initialize();

  host_.SetTextureStageEnabled(0, false);
  host_.SetShaderStageProgram(TestHost::STAGE_NONE);

  Pushbuffer::Begin();
  Pushbuffer::Push(NV097_SET_LIGHTING_ENABLE, false);
  Pushbuffer::Push(NV097_SET_SPECULAR_ENABLE, true);
  Pushbuffer::Push(NV097_SET_DEPTH_TEST_ENABLE, false);
  Pushbuffer::Push(NV097_SET_DEPTH_MASK, false);
  Pushbuffer::Push(NV097_SET_STENCIL_TEST_ENABLE, false);
  Pushbuffer::End();
}

void VertexShaderILUPrecisionTests::ActivateShader(const uint32_t *shader, uint32_t shader_size) {
  host_.SetVertexShaderProgram(std::make_shared<VertexShaderProgram>(shader, shader_size));

  // Each step multiplies by 1 + selected * (factor - 1). 2^-64 - 1 and 2^-32 - 1 are not exactly representable, so the
  // 2^64 and 2^32 steps hold the 2^16 factor and the shaders apply it four times and twice.
  static constexpr int kSteps[] = {64, 32, 16, 8, 4, 2, 1};
  for (uint32_t i = 0; i < 7; ++i) {
    const int step = kSteps[i];
    const int factor_exponent = step > 16 ? 16 : step;
    const auto j = static_cast<float>(step);
    SetConstantF(kSlotDownSteps + i, Pow2(step), Pow2(-factor_exponent) - 1.f, j, 0.f);
    SetConstantF(kSlotUpSteps + i, Pow2(1 - step), Pow2(factor_exponent) - 1.f, -j, 0.f);
  }
  SetConstantF(kSlotMantissaScale, 8388608.f, 1.f / 65536.f, 256.f, 0.f);
  SetConstantF(kSlotBias, 0.25f, 0.25f, 0.25f, 128.25f);
  SetConstantF(kSlotColorScale, 1.f / 255.f, 1.f / 255.f, 1.f / 255.f, 1.f);
  SetConstantF(kSlotOneZero, 1.f, 0.f, 255.f, 0.f);
}

void VertexShaderILUPrecisionTests::DrawEncodedValue(float left, float top, const Input &input) {
  SetLane(input.lane);

  auto draw_cell = [this, &input](float cell_left, float cell_top) {
    const float right = cell_left + kCellSize;
    const float bottom = cell_top + kCellSize;
    host_.Begin(TestHost::PRIMITIVE_QUADS);
    host_.SetTexCoord0(input.v9[0], input.v9[1], input.v9[2], input.v9[3]);
    host_.SetVertex(cell_left, cell_top, 0.1f, 1.f);
    host_.SetVertex(right, cell_top, 0.1f, 1.f);
    host_.SetVertex(right, bottom, 0.1f, 1.f);
    host_.SetVertex(cell_left, bottom, 0.1f, 1.f);
    host_.End();
  };

  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  draw_cell(left, top);
  host_.SetFinalCombiner0Just(TestHost::SRC_SPECULAR);
  draw_cell(left + kCellSize, top);
}

void VertexShaderILUPrecisionTests::TestSweep(const std::string &name, const uint32_t *shader, uint32_t shader_size,
                                              const std::vector<Input> &inputs, const char *const *legend,
                                              uint32_t legend_lines) {
  host_.PrepareDraw(0xFF404040);
  host_.SetBlend(false);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);
  ActivateShader(shader, shader_size);

  const uint32_t count = std::min(static_cast<uint32_t>(inputs.size()), kMaxValues);
  for (uint32_t i = 0; i < count; ++i) {
    const float left = kGridLeft + static_cast<float>((i % kValuesPerRow) * 2 * kCellSize);
    const float top = kGridTop + static_cast<float>((i / kValuesPerRow) * kCellSize);
    DrawEncodedValue(left, top, inputs[i]);
  }

  host_.SetVertexShaderProgram(nullptr);
  host_.SetBlend(true);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);

  pb_printat(0, 0, "%s", name.c_str());
  pb_printat(1, 0, "Per value: mantissa cell RGB = bits 22-16, 15-8, 7-0;");
  pb_printat(2, 0, "flag cell R = exponent + 128, G = zero, B = negative.");
  for (uint32_t i = 0; i < legend_lines; ++i) {
    pb_printat(kFirstLegendRow + i, 0, "%s", legend[i]);
  }
  pb_draw_text_screen();

  FinishDraw(name);
}

void VertexShaderILUPrecisionTests::TestKnown() {
  struct KnownInput {
    const char *label;
    const uint32_t *shader;
    uint32_t shader_size;
    Input input;
  };

  const KnownInput kInputs[] = {
      {"EXPP z 0.5", kExppShader, sizeof(kExppShader), Scalar(0.5f)},
      {"EXPP z 0.5-ulp", kExppShader, sizeof(kExppShader), Scalar(NextDown(0.5f))},
      {"EXPP z 1-ulp", kExppShader, sizeof(kExppShader), Scalar(NextDown(1.f))},
      {"EXPP z 1-2^-20", kExppShader, sizeof(kExppShader), Scalar(1.f - 1.f / 1048576.f)},
      {"LOGP z 1.5", kLogpShader, sizeof(kLogpShader), Scalar(1.5f)},
      {"LIT z y=3 w=2", kLitShader, sizeof(kLitShader), LitInput(3.f, 2.f)},
      {"LIT z y=1.5 w=2", kLitShader, sizeof(kLitShader), LitInput(1.5f, 2.f)},
      {"RSQ x 14", kRsqShader, sizeof(kRsqShader), Scalar(14.f, kLaneX)},
      {"EXPP x -2", kExppShader, sizeof(kExppShader), Scalar(-2.f, kLaneX)},
      {"EXPP y -2", kExppShader, sizeof(kExppShader), Scalar(-2.f, kLaneY)},
      {"EXPP z -2", kExppShader, sizeof(kExppShader), Scalar(-2.f, kLaneZ)},
      {"EXPP x -1", kExppShader, sizeof(kExppShader), Scalar(-1.f, kLaneX)},
      {"EXPP y -1", kExppShader, sizeof(kExppShader), Scalar(-1.f, kLaneY)},
      {"EXPP z -1", kExppShader, sizeof(kExppShader), Scalar(-1.f, kLaneZ)},
  };
  static constexpr uint32_t kCellColumn = 20;
  static constexpr uint32_t kValueColumn = 24;

  host_.PrepareDraw(0xFF404040);
  host_.SetBlend(false);
  host_.SetFinalCombiner1Just(TestHost::SRC_ZERO, true, true);

  uint32_t row = 2;
  for (auto &known : kInputs) {
    ActivateShader(known.shader, known.shader_size);
    DrawEncodedValue(static_cast<float>(20 + 10 * kCellColumn), static_cast<float>(25 + 25 * row + 4), known.input);
    ++row;
  }

  host_.SetVertexShaderProgram(nullptr);
  host_.SetBlend(true);
  host_.SetFinalCombiner0Just(TestHost::SRC_DIFFUSE);
  host_.SetFinalCombiner1Just(TestHost::SRC_DIFFUSE, true);
  host_.PBKitBusyWait();

  pb_printat(0, 0, "%s", kKnownTest);
  pb_printat(1, 0, "Input");
  pb_printat(1, kValueColumn, "Decoded bits");
  row = 2;
  for (auto &known : kInputs) {
    const uint32_t bits = ReadEncodedValue(20 + 10 * kCellColumn, 25 + 25 * row + 4);
    pb_printat(row, 0, "%s", known.label);
    pb_printat(row, kValueColumn, "0x%08X", bits);
    ++row;
  }
  pb_draw_text_screen();

  FinishDraw(kKnownTest);
}
