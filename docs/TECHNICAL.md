# Sakura Infinite — Technical Documentation

For product overview and screenshots, see [`../README.md`](../README.md).

---

## Architecture Overview

Sakura Infinite builds with **BlocksDS** (`arm-none-eabi-gcc`, `libtwl`, `libnds`, `FatFs R0.13c`, `ArduinoJson`) targeting ARM9 + ARM7 dual-CPU execution on Nintendo DS, DSi, and 3DS hardware.

```text
sakura-infinite/
├── arm9/source/
│   ├── App.cpp                    # Mainloop, VRAM bank mapping, 3D petal compositor, dialog host
│   ├── globalHeap.cpp             # TLSF allocator with lazy pre-main() init & RTOS thread guard
│   ├── romBrowser/                # Scanners, CoverRepository, Banner/Grid/CoverFlow adapters
│   │   └── views/                 # GameContextDrawerView, CheatsBottomSheetView, Search, DisplaySettings
│   ├── themes/sakura/             # SakuraColorPalette & floating petal background renderer
│   ├── viewer/                    # GameNotesProcess, ActivityLogProcess, TextViewer, ImageViewer, DualScreenBitmapDisplay
│   ├── cheats/                    # R4 usrcheat.dat streaming parser & Pico-Loader cheat packet builder
│   └── services/settings/         # Thread-safe JsonAppSettingsService with atomic temp-file writes
├── arm7/                          # Audio/input/RTC IPC & Pico-Loader handoff
├── _pico/themes/                  # sakura, sakura-light, material, raspberry presets
└── tests/                         # Dual-layer host ASan/UBSan + headless melonDS capture suite
```

### Dual-Screen Rendering Pipeline
- **Home Browser (`App.cpp`)**: Bottom screen uses Mode 3 (`0x211F1B`) combining 3D GX quads (`VRAM_A` + `VRAM_D` texture slots) for icons/covers/petals, BG1/BG2 tilemaps (`VRAM_F`/`VRAM_G`) for scrims and slide-left/bottom-sheet panels (`DialogPresenter`), and 2D OBJ sprites (`VRAM_B`). Top screen renders the calendar, selected hero card, and 3D tilted box art (`VRAM_C`/`H`/`I`).
- **Full-Screen Viewers (`DualScreenBitmapDisplay.cpp`)**: Temporarily unmaps `VRAM_F`/`VRAM_G` to `LCDC`, maps `VRAM_A`/`VRAM_C` as linear 16-bit RGB555 BG3 bitmaps with VBlank DMA double-buffered flips, and cleanly zeroes VRAM + resets `REG_BG3CNT` & `REG_BG3PA..PD/X/Y` on exit.

---

## Complete Controls & Chords

| Input | Action |
| :--- | :--- |
| **Stylus Drag / Flick** | Kinetic 60 fps inertial scroll across Grid, List, and CoverFlow |
| **Swipe Left / `Y`** | Open contextual Game Drawer (Launch, Save Slot, Backup, Cheats, Favorite, Manual, Gift Wrap, Hide) |
| **`L + R + SELECT`** | Jump directly to **Hydra Switcher** (writes `/_switcher/force_menu` and chainloads `/_picoboot.nds` or `/boot.nds`) |
| **`L + R + START`** | Toggle **Kiosk Lock** (persists in `_pico/settings.json`) |
| **`L + X`** | Open 16-page **Sakura Game Notes** (`/_pico/notes/note_01..16.bmp`) |
| **`L + A`** | Open **3DS Activity Log** (Most Played, Recent, 14-day bar chart) |
| **`L + SELECT`** | Open Touch **Search Keyboard** (`ABC` / `123` + live filename filter) |
| **`L + Y`** | Cycle hardware backlight brightness (DS Lite / DSi) |
| **`L + Up / Down`** | Zoom Horizontal Grid rows (`2 / 3 / 4` rows) |
| **`R + X`** | Jump to random game ("Surprise Me") |
| **`R + Y`** | Shuffle Sakura accent color preset |
| **`L + R`** *(release)* | Skip to next BGM track |
| **`L` / `R`** *(tap)* | Alphabetical letter jump (`jump_by_letter`) |
| **`SELECT`** | Cycle layout (`Horizontal Grid -> CoverFlow -> Banner List -> Vertical Grid`) |
| **`START`** | Open Display, Sort, Theme & Petal Density Settings |
| **`X` / `Y` / `B`** | Toggle Favorite (`X`), Game Drawer (`Y`), Folder Up / Back (`B`) |

---

## SD Card Layout & Schemas

```text
SD:/
├── _picoboot.nds                  # LAUNCHER.nds (or HYDRA_SWITCHER.nds when multi-booting)
├── _pico/
│   ├── settings.json              # Persisted preferences, favorites, recentFiles, gameMeta, dailyLog
│   ├── usrcheat.dat               # R4 cheat database
│   ├── covers/nds/<GAMEID>.bmp    # 128x96 8bpp uncompressed BMP cover art
│   ├── notes/note_01..16.bmp      # 256x168 4bpp uncompressed BMP Game Notes
│   └── themes/                    # sakura, sakura-light, material, raspberry
└── roms/nds/                      # .nds ROMs, companion <rom>.txt manuals, .bmp/.png images
```

---

## Building from Source

### Prerequisites (macOS)
- [BlocksDS](https://blocksds.skylyrac.net/) + Wonderful Toolchain (`/opt/wonderful`)
- Xcode Command Line Tools (`clang++` with ASan/UBSan for host tests)
- Python 3 (for virtual FAT image creation & headless screenshots)

### Build Commands
```bash
# Build ARM7 + ARM9 and package LAUNCHER.nds
make -j8

# Clean build
make clean && make -j8
```

---

## Dual-Layer Test Harness

Sakura Infinite ships two complementary test layers under [`tests/`](../tests/):

1. **Layer 1 — Native C++20 Host Suite (`make test`)**
   - Compiles core logic (`KineticScroller`, `Animator`, `InputRepeater`, `JsonAppSettingsSerializer`, `SdFolder`, `StringUtil`, `UsrCheatRepository`, `ThemeRepository`, `RomBrowserController`) natively with `-fsanitize=address,undefined` against FatFs/NDS shims.
   - Runs **28 unit & 3-persona end-to-end journey tests** (`tests/build/sakura_tests`).
2. **Layer 2 — Headless Real-Emulator Suite (`capture_screenshots.py` & `make emu`)**
   - `tests/build_fixture_sd.py` builds a synthetic FAT32 DLDI disk image (`dldi.img`) with pixel-art NDS ROMs, `usrcheat.dat`, manuals, covers, and notes.
   - `tests/capture_screenshots.py` drives the real `melondsds_libretro.dylib` ARM9/ARM7 core headlessly via `ctypes`, simulating D-pad, chords, and cold boots to verify zero data aborts and render all 14 feature PNGs under `docs/screenshots/`.

---

## Licensing & Third-Party Attribution

Licensed under the **Apache License, Version 2.0** ([`LICENSE`](../LICENSE), [`NOTICE`](../NOTICE)).  
Derived from `LNH-team/pico-launcher` (zlib License, [`licenses/pico-launcher.txt`](../licenses/pico-launcher.txt)). See [`licenses/`](../licenses/) and [`libs/libtwl/LICENSE.txt`](../libs/libtwl/LICENSE.txt) for bundled libraries (`libtwl`, `ArduinoJson`, `dsi_sdmmc`, `Material`, `mini-printf`, `newlib`, `tlsf`, `FatFs`).
