#ifndef NXDK_PGRAPH_TESTS_INLINE_ARRAY_ATTRIBUTE_ALIGNMENT_TESTS_H
#define NXDK_PGRAPH_TESTS_INLINE_ARRAY_ATTRIBUTE_ALIGNMENT_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests the layout of vertex attributes within NV097_INLINE_ARRAY data when an attribute's total size is not a
 * multiple of 4 bytes.
 *
 * The hypothesis under test is that every attribute in an inline array vertex starts on a 4-byte boundary (and that
 * the vertex stride is therefore a multiple of 4), regardless of the attribute's component size.
 *
 * Each test renders a 4x4 grid of quads using a float3 position and a UB_D3D x4 diffuse color, along with a "spacer"
 * attribute in a slot that the passthrough vertex shader ignores. The spacer is either placed in the weight slot
 * (between position and diffuse) to test intra-vertex offsets, or in slot 15 (after diffuse) to test the vertex
 * stride.
 *
 * "Padded" tests pad every attribute to a 4-byte boundary. "Packed" tests place attributes immediately after one
 * another, aligned only to their component size, matching xemu's behavior prior to
 * https://github.com/xemu-project/xemu/commit/0a43ed5f33a866fdd0d6921d3e266fa44e382d39
 *
 * See https://github.com/xemu-project/xemu/issues/1850
 *
 * @tc Control
 *   Position and diffuse only, both naturally 4-byte aligned. Renders a 4x4 grid of quads, each with a distinct color.
 *
 * @tc Mid_UB1_Padded
 *   UB_OGL x1 weight spacer padded to 4 bytes. Should match Control.
 *
 * @tc Mid_UB1_Packed
 *   UB_OGL x1 weight spacer without padding. Expected to be garbled on hardware.
 *
 * @tc Mid_UB2_Padded
 *   UB_OGL x2 weight spacer padded to 4 bytes. Should match Control.
 *
 * @tc Mid_UB2_Packed
 *   UB_OGL x2 weight spacer without padding. Expected to be garbled on hardware.
 *
 * @tc Mid_UB3_Padded
 *   UB_OGL x3 weight spacer padded to 4 bytes. Should match Control.
 *
 * @tc Mid_UB3_Packed
 *   UB_OGL x3 weight spacer without padding. Expected to be garbled on hardware.
 *
 * @tc Mid_S1_1_Padded
 *   S1 x1 weight spacer padded to 4 bytes. Should match Control.
 *
 * @tc Mid_S1_1_Packed
 *   S1 x1 weight spacer without padding. Expected to be garbled on hardware.
 *
 * @tc Mid_S1_3_Padded
 *   S1 x3 weight spacer padded to 8 bytes. Should match Control.
 *
 * @tc Mid_S1_3_Packed
 *   S1 x3 weight spacer without padding. Expected to be garbled on hardware.
 *
 * @tc Mid_S32K_1_Padded
 *   S32K x1 weight spacer padded to 4 bytes. Should match Control.
 *
 * @tc Mid_S32K_1_Packed
 *   S32K x1 weight spacer without padding. Expected to be garbled on hardware.
 *
 * @tc Mid_S32K_3_Padded
 *   S32K x3 weight spacer padded to 8 bytes. Should match Control.
 *
 * @tc Mid_S32K_3_Packed
 *   S32K x3 weight spacer without padding. Expected to be garbled on hardware.
 *
 * @tc End_UB1_Padded
 *   UB_OGL x1 spacer in slot 15 padded to 4 bytes (20 byte stride). Should match Control.
 *
 * @tc End_UB1_Packed
 *   UB_OGL x1 spacer in slot 15 without padding (17 byte stride). Expected to be garbled on hardware.
 *
 * @tc End_UB2_Padded
 *   UB_OGL x2 spacer in slot 15 padded to 4 bytes (20 byte stride). Should match Control.
 *
 * @tc End_UB2_Packed
 *   UB_OGL x2 spacer in slot 15 without padding (18 byte stride). Expected to be garbled on hardware.
 *
 * @tc End_UB3_Padded
 *   UB_OGL x3 spacer in slot 15 padded to 4 bytes (20 byte stride). Should match Control.
 *
 * @tc End_UB3_Packed
 *   UB_OGL x3 spacer in slot 15 without padding (19 byte stride). Expected to be garbled on hardware.
 *
 * @tc End_S1_1_Padded
 *   S1 x1 spacer in slot 15 padded to 4 bytes (20 byte stride). Should match Control.
 *
 * @tc End_S1_1_Packed
 *   S1 x1 spacer in slot 15 without padding (18 byte stride). Expected to be garbled on hardware.
 *
 * @tc End_S1_3_Padded
 *   S1 x3 spacer in slot 15 padded to 8 bytes (24 byte stride). Should match Control.
 *
 * @tc End_S1_3_Packed
 *   S1 x3 spacer in slot 15 without padding (22 byte stride). Expected to be garbled on hardware.
 *
 * @tc End_S32K_1_Padded
 *   S32K x1 spacer in slot 15 padded to 4 bytes (20 byte stride). Should match Control.
 *
 * @tc End_S32K_1_Packed
 *   S32K x1 spacer in slot 15 without padding (18 byte stride). Expected to be garbled on hardware.
 *
 * @tc End_S32K_3_Padded
 *   S32K x3 spacer in slot 15 padded to 8 bytes (24 byte stride). Should match Control.
 *
 * @tc End_S32K_3_Packed
 *   S32K x3 spacer in slot 15 without padding (22 byte stride). Expected to be garbled on hardware.
 */
class InlineArrayAttributeAlignmentTests : public TestSuite {
 public:
  struct Spacer {
    uint32_t slot;
    uint32_t format;
    uint32_t count;
  };

  InlineArrayAttributeAlignmentTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void TearDownTest() override;

 private:
  void Test(const std::string& name, const Spacer* spacer, bool padded);
};

#endif  // NXDK_PGRAPH_TESTS_INLINE_ARRAY_ATTRIBUTE_ALIGNMENT_TESTS_H
