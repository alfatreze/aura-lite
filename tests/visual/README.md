# Aura Lite screen checks

Run `make -C tests visual` from the Aura Lite root with Python 3, a C compiler and a C++20 compiler supporting AddressSanitizer and UndefinedBehaviorSanitizer. The regular `make -C tests test` target also runs these checks.

The six Activity Log images each stack both 256 × 192 RGB555 buffers. Cases cover empty history, an unavailable profile, light and dark themes, long titles, scrolling, adding minutes and maximum launch counts. The separate `profile-labels.png` contact sheet shows the actual 4-bit Noto Sans JP label tiles against black for a long profile name, zero through three masked keys and the return to Owner.

The test drives tab edges, touch dragging, row selection, simultaneous navigation and tab changes, chip hit areas, the portrait shortcut, PIN cancellation and submission. It uses synthetic data and a model that records requests in memory.

`native.py` extracts the production drawing and input routines at build time. It omits device startup and storage, widens pointer arithmetic for the host and fails if a source boundary is renamed. The host checks pixels before DMA and isolates label tiles from hardware sprite composition. Verify actual screen timing, sprite limits, theme colors, stylus calibration and profile persistence on hardware.

Inspect generated images in `tests/build/visual/` alongside the tracked images in `tests/visual/golden/`. After reviewing an intentional change, run `make -C tests visual VISUAL_ARGS=--update`, review the PNG diff and rerun without the flag.
