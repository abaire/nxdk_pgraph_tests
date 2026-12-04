#ifndef NXDK_PGRAPH_TESTS_INLINE_ARRAY_ATTRIBUTE_ALIGNMENT_TESTS_H
#define NXDK_PGRAPH_TESTS_INLINE_ARRAY_ATTRIBUTE_ALIGNMENT_TESTS_H

#include <cstdint>
#include <string>

#include "test_suite.h"

class TestHost;

/**
 * Tests the layout of vertex attributes within NV097_INLINE_ARRAY data when an attribute's total size is not a
 * multiple of 4 bytes. The hardware starts every attribute on a 4-byte boundary, so the vertex stride is always a
 * multiple of 4 bytes.
 *
 * See https://github.com/xemu-project/xemu/issues/1850
 */
class InlineArrayAttributeAlignmentTests : public TestSuite {
 public:
  InlineArrayAttributeAlignmentTests(TestHost& host, std::string output_dir, const Config& config);

  void Initialize() override;
  void TearDownTest() override;

 private:
  void Test(const std::string& name, uint32_t spacer_slot, bool padded);
};

#endif  // NXDK_PGRAPH_TESTS_INLINE_ARRAY_ATTRIBUTE_ALIGNMENT_TESTS_H
