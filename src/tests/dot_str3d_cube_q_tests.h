#ifndef NXDK_PGRAPH_TESTS_DOT_STR3D_CUBE_Q_TESTS_H
#define NXDK_PGRAPH_TESTS_DOT_STR3D_CUBE_Q_TESTS_H

#include <string>

#include "test_suite.h"

/**
 * Tests how PS_TEXTUREMODES_DOT_STR_3D on stage 3 samples a cube map or a volume texture as the q (texcoord3.w)
 * value changes, and which texel is read for a given sign of s. Each page is self contained.
 */
class DotSTR3DCubeQTests : public TestSuite {
 public:
  DotSTR3DCubeQTests(TestHost &host, std::string output_dir, const Config &config);

 private:
  void TestPage(const std::string &name, bool volume, float s_value);
};

#endif  // NXDK_PGRAPH_TESTS_DOT_STR3D_CUBE_Q_TESTS_H
