<div align="center">

# Sakura Infinite (`Sakura♾️`)

**A 60 fps M3 Sakura & Nintendo 3DS-inspired launcher for DSpico, M3 DS Real, and Pico-Loader flashcarts.**

<p>
  <img src="docs/screenshots/01-home-grid-dark.png" width="240" alt="Sakura Infinite Twilight Grid" />
  <img src="docs/screenshots/02-home-grid-light.png" width="240" alt="Sakura Infinite Light Mode" />
  <img src="docs/screenshots/04-coverflow.png" width="240" alt="Sakura Infinite 3DS CoverFlow" />
</p>

[![License: Apache 2.0](https://img.shields.io/badge/License-Apache_2.0-f48fb1.svg)](LICENSE)
[![Platform: Nintendo DS / DSi / 3DS](https://img.shields.io/badge/Platform-NDS%20%2F%20DSi%20%2F%203DS-9c64a6.svg)](#quick-start)

</div>

---

Sakura Infinite reimagines `LNH-team/pico-launcher` around the fluid stylus ergonomics of **M3 Sakura** and the playful polish of the **Nintendo 3DS Home Menu**. Browse huge ROM libraries with inertial flick-scrolling, inspect any title via a slide-left contextual drawer, juggle up to 4 save slots per game, sketch 16-page Game Notes, track playtime in a 3DS-style Activity Log, and jump straight to [Hydra Switcher](../hydra-switcher/README.md) with one chord.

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

### Option A — One-Click Setup via DS Doctor (Recommended)
1. Open **[DS Doctor](../ds-doctor/README.md)** on macOS and insert your **DSpico**, **M3 DS Real**, or compatible Pico-Loader microSD card.
2. Open the **Hydra Switcher** tab and click **Install / Add Sakura Infinite** — DS Doctor automatically installs Pico-Loader, `HYDRA_SWITCHER.nds`, Sakura Infinite, and all 10+ built-in themes.

### Option B — Manual SD Card Install
1. Copy `LAUNCHER.nds` to your flashcart boot location (for example `/_picoboot.nds` on DSpico/M3DS Real or `/_switcher/shells/sakura-infinite/boot.nds` when paired with Hydra Switcher).
2. Copy `_pico/themes/` onto `/_pico/themes/` on your microSD root.
3. Place your `.nds` games in `/roms/nds/` and optional 128×96 8bpp covers in `/_pico/covers/nds/<GAME_CODE>.bmp`.

---

## License

Sakura Infinite is licensed under the **Apache License, Version 2.0** — see [LICENSE](LICENSE) and [NOTICE](NOTICE).  
Derived from `LNH-team/pico-launcher` (zlib License, preserved in [licenses/pico-launcher.txt](licenses/pico-launcher.txt)).
