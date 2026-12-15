<div align="center">

# Aura Lite

**A 60 fps Aura-powered Nintendo DS launcher for DSpico, M3 DS Real, and Pico-Loader flashcarts.**

<p>
  <img src="docs/screenshots/01-home-grid-dark.png" width="240" alt="Aura Lite Twilight Grid" />
  <img src="docs/screenshots/02-home-grid-light.png" width="240" alt="Aura Lite Light Mode" />
  <img src="docs/screenshots/04-coverflow.png" width="240" alt="Aura Lite CoverFlow" />
</p>

[![License: Apache 2.0](https://img.shields.io/badge/License-Apache_2.0-f48fb1.svg)](LICENSE)
[![Platform: Nintendo DS / DSi / 3DS](https://img.shields.io/badge/Platform-NDS%20%2F%20DSi%20%2F%203DS-9c64a6.svg)](#quick-start)

</div>

---

**Aura Lite** reimagines `LNH-team/pico-launcher` around fluid stylus ergonomics, tactile Aura 2.0 surfaces, and the playful polish of the 3DS HOME Menu — tuned to run buttery smooth inside the original DS's 4 MB RAM. Browse huge ROM libraries with inertial flick-scrolling, inspect any title via a slide-left contextual drawer, juggle up to 4 save slots per game, sketch 16-page Game Notes, track playtime in an Activity Log, and jump straight to [Lumen](https://github.com/alfatreze/lumen) with one chord.

> **Looking for build steps, button chords, JSON schemas, or the emulator test harness?** See the [**Technical Reference (`docs/TECHNICAL.md`)**](docs/TECHNICAL.md).

---

## Feature Highlights

### Multiple Signature Layouts & 10+ Aura Themes
Switch effortlessly (`SELECT` or the Display Studio button) between **Horizontal Icon Grid** (1–3 zoomable rows), **Vertical Grid**, **Banner List**, and 5-box **3DS-style CoverFlow** with indexed DS box art, live falling sakura petals (scaling automatically for extra density on DSi/3DS hardware), **10+ curated Dark & Light themes** with live synthesized previews, and borderless icons anchored by a roomy touch dock (`Play` + `Options · Y`).

<p align="center">
  <img src="docs/screenshots/03-banner-list.png" width="230" alt="Banner List Layout" />
  <img src="docs/screenshots/07-display-settings.png" width="230" alt="Display Studio" />
  <img src="docs/screenshots/16-theme-list.png" width="230" alt="Curated Theme Browser" />
</p>

### Contextual Slide-Left Game Drawer & Utilities Hub
Press `Y` (or tap **Options · Y**) on any title for instant access without leaving your library, or tap the top-bar **Utilities Hub** button for 1-tap access to every built-in app:
- **Multi-Slot Saves (`Slot 1–4`)** with one-tap **`.sav` Backup**
- **R4 `usrcheat.dat` Cheats Manager** with folder browsing, per-game toggles, and a safe two-press `X` clear confirmation
- **Favorite Hearts**, **4-Beat Gift Unwrap**, **Companion Manual Reader**, and on-demand **Details & File** management (Hide / Delete)

<p align="center">
  <img src="docs/screenshots/05-game-drawer.png" width="230" alt="Slide-Left Game Drawer" />
  <img src="docs/screenshots/17-drawer-details.png" width="230" alt="Drawer Details and File Panel" />
  <img src="docs/screenshots/15-tools-hub.png" width="230" alt="Utilities Hub" />
</p>

<p align="center">
  <img src="docs/screenshots/06-cheats-manager.png" width="230" alt="Cheats Manager" />
  <img src="docs/screenshots/08-search-keyboard.png" width="230" alt="Touch Search Keyboard" />
  <img src="docs/screenshots/13-gift-wrap.png" width="230" alt="3DS Gift Wrap Mode" />
</p>

### Built-In Aura 2.0 Utilities & Media Viewers
Every tool works offline right on original DS (NTR) as well as DSi & 3DS (TWL):
- **Sakura Game Notes (`L + X`)** — 16-page dot-grid stylus sketchpad with circular color swatches, Undo, and `.bmp` export
- **3DS Activity Log (`L + A`)** — 14-day play chart, play counts, first/last played dates, favorites, and Top Ranked titles
- **Proportional Text & Manual Reader** — hinge-safe dual-screen reading with Nunito AA typography and Twilight/Warm Paper/Daylight themes
- **BMP Artwork Viewer** — fit/1x/2x zoom, D-pad & stylus panning, HUD hide toggle, and gallery browsing
- **Kiosk Lock (`L + R + START`)** — kid-safe / showcase lock preventing accidental deletions or setting edits

<p align="center">
  <img src="docs/screenshots/09-game-notes.png" width="200" alt="Sakura Game Notes" />
  <img src="docs/screenshots/10-activity-log.png" width="200" alt="3DS Activity Log" />
  <img src="docs/screenshots/11-text-reader.png" width="200" alt="UTF-8 Text Reader" />
  <img src="docs/screenshots/12-image-viewer.png" width="200" alt="BMP Image Viewer" />
</p>

<details>
<summary>Showcase Kiosk Lock & Additional Gallery Views</summary>
<p align="center">
  <img src="docs/screenshots/14-kiosk-lock.png" width="240" alt="Kiosk Lock Active" />
</p>
</details>

---

## Quick Start

### Option A — One-Click Setup via Aura Lens (Recommended)
1. Open **[Aura Lens](https://github.com/alfatreze/aura-lens)** on macOS and insert your **DSpico**, **M3 DS Real**, or compatible Pico-Loader microSD card.
2. Open the **Lumen Switcher** tab and click **Install / Add Aura Lite** — Aura Lens automatically installs Pico-Loader, `LUMEN_SWITCHER.nds`, Aura Lite, and all 12 built-in themes.

### Option B — Manual SD Card Install
1. Copy `LAUNCHER.nds` to your flashcart boot location (for example `/_picoboot.nds` on DSpico/M3DS Real or `/_switcher/shells/aura-lite/boot.nds` when paired with Lumen).
2. Copy `_pico/themes/` onto `/_pico/themes/` on your microSD root.
3. Place your `.nds` games in `/roms/nds/` and optional 128×96 8bpp covers in `/_pico/covers/nds/<GAME_CODE>.bmp`.

---

## Capability & Verification Status Matrix

| Category | Capability / Component | Current Verification Status | Notes |
| --- | --- | --- | --- |
| **Integrated & Host-Verified** | Layouts, Kinetic Scroll, Input Repeater, Search & Clean Names | **Verified (Host ASan/UBSan + melonDS)** | Native C++20 host harness (`make test`) + headless `melondsds_libretro` capture suite (`make emu`) |
| **Integrated & Host-Verified** | Atomic Settings (`/_aura/settings.json`), Backdrop FX Catalog, Reduced Motion | **Verified (Host ASan/UBSan)** | Validated atomic `.part`/`.bak` writes, drop-in `effect.json` discovery, `dsFallback`, and persistent `reducedMotion` |
| **Integrated & Host-Verified** | Multi-User Profiles, Kid-Lock PIN, Per-Profile FNV-32 Saves & Playtime | **Verified (Host ASan/UBSan)** | Pure-ASCII `/_aura/p/<uid8>/` isolation, `.prev.sav` preservation, idempotent launch-state playtime credit |
| **Integrated & Host-Verified** | Cheats (`usrcheat.dat`), Game Notes, Activity Log, Text/BMP Viewers | **Verified (Host ASan/UBSan + melonDS)** | Streaming cheat parser, atomic `.bmp` notes, dual-screen bitmap viewers |
| **Integrated & Host-Verified** | ARM7 + ARM9 Build (`LAUNCHER.nds`) | **Verified (BlocksDS Toolchain)** | Clean `make -j8` compilation via `arm-none-eabi-gcc` / `libtwl` / `libnds` |
| **External Loader Handoffs** | **Pico-Loader** (`/_pico/picoLoader*.bin`, PLE1 header, DLDI bounds) | **Handoff & Bounds Host-Verified** | Binary/DLDI bounds & PLE1 quick-return header validated on host; execution handed off externally |
| **External Loader Handoffs** | **nds-bootstrap** (`/_nds/nds-bootstrap.ini` transactional staging/restore) | **Tx Staging Host-Verified** | `SAV_PATH` staging, backup, and external-edit preservation tested on host; runtime executed by external `nds-bootstrap` |
| **External Loader Handoffs** | **Lumen** (`/LUMEN_SWITCHER.nds`, `/_picoboot.nds`, `/boot.nds` via `L+R+SELECT`) | **Chainload Staging Implemented** | Writes `/_switcher/force_menu` and invokes external switcher binary |
| **Pending Physical Hardware Gates** | **DS Lite / DSi Hardware** (real flashcart DLDI, DSi internal SD, RTC, backlight, cold quick-return) | **Pending Physical Verification** | Requires real DS Lite (DSpico / M3 DS Real) & DSi hardware run-through |

---

## License

Aura Lite is licensed under the **Apache License, Version 2.0** — see [LICENSE](LICENSE) and [NOTICE](NOTICE).  
Derived from `LNH-team/pico-launcher` (zlib License, preserved in [licenses/pico-launcher.txt](licenses/pico-launcher.txt)).
