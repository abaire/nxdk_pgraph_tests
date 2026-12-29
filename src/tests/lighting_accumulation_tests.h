#ifndef NXDK_PGRAPH_TESTS_LIGHTING_ACCUMULATION_TESTS_H
#define NXDK_PGRAPH_TESTS_LIGHTING_ACCUMULATION_TESTS_H

#include <memory>
#include <vector>

#include "test_suite.h"

namespace PBKitPlusPlus {
class Light;
class VertexBuffer;
}  // namespace PBKitPlusPlus

class TestHost;

using namespace PBKitPlusPlus;

/**
 * Tests the effects of multiple lights.
 *
 * Each test renders a grid mesh in the center and renders multiple lights with low color multipliers in order to
 * evaluate how they are accumulated into final pixel colors.
 */
class LightingAccumulationTests : public TestSuite {
 public:
  LightingAccumulationTests(TestHost& host, std::string output_dir, const Config& config);

  void Deinitialize() override;
  void Initialize() override;

 private:
  //! Tests the behavior of multiple lights on a mesh.
  void Test(const std::string& name, std::vector<std::shared_ptr<Light>> light);

  //! One column of a color precision test.
  struct ColorPrecisionColumn {
    //! Amount added to the base color to form the scene ambient color, in [0, 1] units.
    float offset;
    //! Text printed above the column.
    const char* label;
  };

  //! Tests the precision of the lit diffuse color as seen by the combiners.
  void TestColorPrecision(const std::string& name, uint32_t base, const std::vector<ColorPrecisionColumn>& columns,
                          const char* offset_description);

  //! Finds the lowest input value that raises the resulting color byte, for various unlit and lit color sources.
  void TestColorThreshold();

  void CreateGeometry();

 private:
  std::shared_ptr<VertexBuffer> vertex_buffer_mesh_;
};

#endif  // NXDK_PGRAPH_TESTS_LIGHTING_ACCUMULATION_TESTS_H
