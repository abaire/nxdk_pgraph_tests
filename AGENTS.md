# Agents.md

## Setup

- Install Python 3
- Install `nv2a-vsh` from Pypi (`pip install nv2a-vsh`)
- Install llvm, lld, bison, flex, clang-format

## Building

- Always build via cmake (e.g. `cmake --build cmake-build-debug`)

## Testing

- Final validation requires a physical Microsoft Xbox. Ensure that changes build and allow the user to perform final
  testing.
- To run specific tests and inspect their output, use `utils/run_on_xbox.py` (see README "Running a subset of tests via
  XBDM"), e.g. `utils/run_on_xbox.py --xbox localhost:1731 --build-dir cmake-build-debug "Suite::Test"` against xemu.
  Rebuild first; it deploys `<build-dir>/src/xbe/xbe_file`. Results land in `results/run_on_xbox/<timestamp>`.
- When the test XBE itself must use networking in xemu (e.g. `nxdk-pgraph-test-runner`, which has the XBE upload
  results to an FTP server), **never boot a debug BIOS** (e.g. `Complex_4627Debug.bin`): guest networking from the
  nxdk XBE does not work under it. Use a retail BIOS image, check the `flashrom_path` of the xemu config before
  launching, and pass a separate config via `xemu -config_path <file>` if the default one points at a debug BIOS.
- Interacting with XBDM (the debug monitor, e.g. via the `xbdm` binary or `run_on_xbox.py`) is the exception: XBDM only
  runs under a debug BIOS, and its networking works there. Booting a debug BIOS is required for XBDM-based runs, as long
  as the XBE has networking disabled (`run_on_xbox.py` does this). Use a scratch copy of the xemu config via
  `-config_path` rather than editing the user's configs.

## Code style

- Assume readers are expert C/C++ programmers and avoid unnecessary/obvious comments.
- Run `git clang-format` before any submission
- Add doccomments for all tests, including `@tc <test_name>` tags describing each test case and its expected output.

## Registering Test Suites

- Suites are registered with `REG_TEST(...)` in `src/main.cpp` and run in registration order.
- `REG_TEST(LightingNormalTests)` **must remain the first registration**. Its first test depends on a clean initial
  hardware state, so any suite registered before it invalidates its results. Never add, move, or reorder anything above
  it.
- Every other suite goes between the `// -- Begin REG_TEST --` and `// -- End REG_TEST --` markers, in **alphabetical
  order by class name**. Insert a new suite at its alphabetical position; do not append it at the top, at the bottom,
  or next to a related suite.
- Keep new source files in alphabetical order in `src/CMakeLists.txt` as well.

## On-Screen Text Layout (pbkit)

- The text overlay grid (`pbkit_print.c`) is fixed at **16 rows** (indices `0` to `15`) and **60 columns** (indices `0` to `59`).
- Pixel positioning metrics:
  - Column `c`: $X = 20 + 10 \times c$ (8-pixel glyph + 2-pixel right padding).
  - Row `r`: $Y = 25 + 25 \times r$ (16-pixel glyph height).
- `pb_printat(row, col, ...)` ignores row coordinates $\ge 16$ or column coordinates $\ge 60$, retaining previous cursor state.
- Exceeding column 59 or writing a newline (`\n`) advances `pb_next_row`. When `pb_next_row >= 16`, `pb_scrollup()` is called, which **discards row 0 and scrolls the entire screen up**.
- Do not append trailing `\n` to `pb_printat` calls. Always ensure string length fits within available columns (`col + len <= 60`).
- Plan screen geometry coordinates (640x480 framebuffer) around text row/column spans to prevent primitives from overlapping text.

## Render-to-Texture Surfaces

- `TestSuite::Initialize` configures the framebuffer zeta format as **Z16**. The `RenderToSurfaceStart` overload that
  does not take a zeta address keeps the current zeta format, so rendering to a swizzled 32-bit color target (e.g.
  `SCF_A8R8G8B8`) with it fails the hardware requirement (asserted by pbkitplusplus) that swizzled surfaces use
  identically sized color and zeta formats.
- For swizzled render targets, either use the overload that takes `zeta_address`/`zeta_format` with a zeta format whose
  size matches the color format (`SZF_Z24S8` for 32-bit color, `SZF_Z16` for 16-bit color), or set the surface format
  explicitly beforehand. Point `zeta_address` at an unused, appropriately sized region of texture memory when depth is
  not needed.
- **Any render-to-texture draw with depth or stencil enabled must use the overload that takes `zeta_address` and
  `zeta_format`.** This applies to linear surfaces too. The overload without them leaves the zeta DMA channel and
  offset on the framebuffer's zeta buffer while recomputing the zeta pitch for the new surface. Hardware can then
  raise a zeta buffer limit error that crashes the test run. xemu does not enforce the limit, so passing on xemu proves
  nothing.
- Give the test its own zeta region (e.g. `host_.GetTextureMemoryForStage(1)` when stage 1 is otherwise unused), then
  initialize it with `host_.ClearDepthStencilRegion(...)` after `RenderToSurfaceStart`:
  ```cpp
  host_.RenderToSurfaceStart(surface, TestHost::SCF_A8R8G8B8, host_.GetTextureMemoryForStage(1), TestHost::SZF_Z24S8,
                             kSurfaceWidth, kSurfaceHeight);
  host_.ClearDepthStencilRegion(0xFFFFFFFF, 0, 0, 0, kSurfaceWidth, kSurfaceHeight);
  ```

## Texture Generation

- Always prefer direct texture generation functions (e.g., `GenerateRGBACheckerboard`, `GenerateSwizzledRGBACheckerboard`, `GenerateRGBATestPattern`, `GenerateSwizzledRGBATestPattern`, etc.) that write directly into texture memory (`host_.GetTextureMemory()`, `host_.GetTextureMemoryForStage(...)`).
- Do not use SDL surface versions of texture generator functions (e.g., `GenerateCheckerboardSurface`, `GenerateSurface`, `GenerateColoredCheckerboardSurface`) unless explicitly required.

