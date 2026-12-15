#!/usr/bin/env python3
"""
Headless real-emulator screenshot capture for Lumen and Aura Lite
using melondsds_libretro.dylib via ctypes (zero external Python dependencies).
"""
import argparse
import ctypes
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LUMEN_ROOT = os.environ.get("AURA_LUMEN_ROOT", os.path.join(os.path.dirname(ROOT), "lumen"))
CORE_PATH = os.environ.get("MELONDS_LIBRETRO_PATH", os.path.join(ROOT, "tools", "libretro", "melondsds_libretro.dylib"))

# Libretro constants
RETRO_ENVIRONMENT_SET_PIXEL_FORMAT = 10
RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY = 9
RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY = 31
RETRO_ENVIRONMENT_GET_VARIABLE = 15
RETRO_ENVIRONMENT_SET_VARIABLES = 16
RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE = 17
RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME = 18
RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS = 11
RETRO_ENVIRONMENT_SET_CONTROLLER_INFO = 35
RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2 = 67
RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL = 68
RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION = 52

RETRO_PIXEL_FORMAT_XRGB8888 = 1
RETRO_PIXEL_FORMAT_RGB565 = 2

RETRO_DEVICE_JOYPAD = 1
RETRO_DEVICE_ID_JOYPAD_MASK = 256

# Button indices matching libretro.h
BTN_B = 0
BTN_Y = 1
BTN_SELECT = 2
BTN_START = 3
BTN_UP = 4
BTN_DOWN = 5
BTN_LEFT = 6
BTN_RIGHT = 7
BTN_A = 8
BTN_X = 9
BTN_L = 10
BTN_R = 11


class RetroVariable(ctypes.Structure):
    _fields_ = [
        ("key", ctypes.c_char_p),
        ("value", ctypes.c_char_p),
    ]


class RetroGameInfo(ctypes.Structure):
    _fields_ = [
        ("path", ctypes.c_char_p),
        ("data", ctypes.c_void_p),
        ("size", ctypes.c_size_t),
        ("meta", ctypes.c_char_p),
    ]


class RetroSystemAvInfoGeometry(ctypes.Structure):
    _fields_ = [
        ("base_width", ctypes.c_uint),
        ("base_height", ctypes.c_uint),
        ("max_width", ctypes.c_uint),
        ("max_height", ctypes.c_uint),
        ("aspect_ratio", ctypes.c_float),
    ]


class RetroSystemAvInfoTiming(ctypes.Structure):
    _fields_ = [
        ("fps", ctypes.c_double),
        ("sample_rate", ctypes.c_double),
    ]


class RetroSystemAvInfo(ctypes.Structure):
    _fields_ = [
        ("geometry", RetroSystemAvInfoGeometry),
        ("timing", RetroSystemAvInfoTiming),
    ]


ENV_CB = ctypes.CFUNCTYPE(ctypes.c_bool, ctypes.c_uint, ctypes.c_void_p)
VIDEO_CB = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_size_t)
AUDIO_S_CB = ctypes.CFUNCTYPE(None, ctypes.c_int16, ctypes.c_int16)
AUDIO_B_CB = ctypes.CFUNCTYPE(ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t)
INPUT_POLL_CB = ctypes.CFUNCTYPE(None)
INPUT_STATE_CB = ctypes.CFUNCTYPE(ctypes.c_int16, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint)


def encode_png_rgb(rgb_bytes: bytes, w: int, h: int, scale: int = 2) -> bytes:
    """Writes a crisp integer-scaled 24-bit RGB PNG using stdlib zlib."""
    if scale > 1:
        sw = w * scale
        sh = h * scale
        out_rows = []
        row_stride = w * 3
        for y in range(h):
            src_row = rgb_bytes[y * row_stride:(y + 1) * row_stride]
            scaled_row = bytearray()
            for x in range(w):
                px = src_row[x * 3:(x + 1) * 3]
                scaled_row.extend(px * scale)
            line = b"\x00" + bytes(scaled_row)
            for _ in range(scale):
                out_rows.append(line)
        raw = b"".join(out_rows)
        w, h = sw, sh
    else:
        row_stride = w * 3
        raw = b"".join(b"\x00" + rgb_bytes[y * row_stride:(y + 1) * row_stride] for y in range(h))

    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b"")


class HeadlessMelonDS:
    def __init__(self, work_dir: str):
        self.work_dir = work_dir
        self.sys_dir = os.path.join(work_dir, "system")
        self.save_dir = os.path.join(work_dir, "save")
        os.makedirs(self.sys_dir, exist_ok=True)
        os.makedirs(self.save_dir, exist_ok=True)
        self.sys_dir_b = self.sys_dir.encode("utf-8")
        self.save_dir_b = self.save_dir.encode("utf-8")

        self.pixel_format = RETRO_PIXEL_FORMAT_XRGB8888
        self.last_rgb = None
        self.last_w = 0
        self.last_h = 0
        self.buttons_mask = 0
        self.frame_count = 0
        self.last_saved_digest = None

        self.vars = {
            b"melonds_boot_mode": b"direct",
            b"melonds_console_mode": b"ds",
            b"melonds_render_mode": b"software",
            b"melonds_screen_layout1": b"top-bottom",
            b"melonds_screen_gap": b"4",
            b"melonds_number_of_screen_layouts": b"1",
            b"melonds_show_bios_warnings": b"disabled",
            b"melonds_homebrew_sdcard": b"enabled",
            b"melonds_homebrew_readonly": b"disabled",
            b"melonds_homebrew_sync_sdcard_to_host": b"disabled",
            b"melonds_jit_enable": b"disabled",
            b"melonds_firmware_username": b"Abel",
            b"melonds_firmware_favorite_color": b"8",
            b"melonds_firmware_language": b"1",
            b"melonds_start_time_mode": b"real",
        }
        self._var_refs = [v for v in self.vars.values()]

        if not os.path.isfile(CORE_PATH):
            raise RuntimeError(f"libretro core not found at {CORE_PATH}")
        self.lib = ctypes.CDLL(CORE_PATH)
        self._bind_callbacks()

    def _bind_callbacks(self):
        def env_cb(cmd: int, data: ctypes.c_void_p) -> bool:
            if cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
                fmt = ctypes.cast(data, ctypes.POINTER(ctypes.c_int)).contents.value
                if fmt in (RETRO_PIXEL_FORMAT_XRGB8888, RETRO_PIXEL_FORMAT_RGB565):
                    self.pixel_format = fmt
                    return True
                return False
            if cmd == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_char_p)).contents.value = self.sys_dir_b
                return True
            if cmd == RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_char_p)).contents.value = self.save_dir_b
                return True
            if cmd == RETRO_ENVIRONMENT_GET_VARIABLE:
                var = ctypes.cast(data, ctypes.POINTER(RetroVariable)).contents
                if var.key in self.vars:
                    var.value = self.vars[var.key]
                    return True
                return False
            if cmd == RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_bool)).contents.value = False
                return True
            if cmd in (
                RETRO_ENVIRONMENT_SET_VARIABLES,
                RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS,
                RETRO_ENVIRONMENT_SET_CONTROLLER_INFO,
                RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME,
                RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2,
                RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL,
            ):
                return True
            if cmd == RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_uint)).contents.value = 0
                return True
            return False

        def video_cb(data: ctypes.c_void_p, width: int, height: int, pitch: int):
            if not data or width == 0 or height == 0:
                return
            buf = (ctypes.c_uint8 * (height * pitch)).from_address(data)
            rgb = bytearray(width * height * 3)
            if self.pixel_format == RETRO_PIXEL_FORMAT_XRGB8888:
                for y in range(height):
                    row_off = y * pitch
                    dst_off = y * width * 3
                    for x in range(width):
                        p = row_off + x * 4
                        rgb[dst_off + x * 3 + 0] = buf[p + 2]
                        rgb[dst_off + x * 3 + 1] = buf[p + 1]
                        rgb[dst_off + x * 3 + 2] = buf[p + 0]
            else:
                for y in range(height):
                    row_off = y * pitch
                    dst_off = y * width * 3
                    for x in range(width):
                        px = buf[row_off + x * 2] | (buf[row_off + x * 2 + 1] << 8)
                        r = ((px >> 11) & 0x1F) * 255 // 31
                        g = ((px >> 5) & 0x3F) * 255 // 63
                        b = (px & 0x1F) * 255 // 31
                        rgb[dst_off + x * 3 + 0] = r
                        rgb[dst_off + x * 3 + 1] = g
                        rgb[dst_off + x * 3 + 2] = b
            self.last_rgb = bytes(rgb)
            self.last_w = width
            self.last_h = height
            self.frame_count += 1

        def audio_s_cb(l: int, r: int):
            pass

        def audio_b_cb(data: ctypes.c_void_p, frames: int) -> int:
            return frames

        def input_poll_cb():
            pass

        def input_state_cb(port: int, device: int, index: int, btn_id: int) -> int:
            if port != 0 or device != RETRO_DEVICE_JOYPAD:
                return 0
            if btn_id == RETRO_DEVICE_ID_JOYPAD_MASK:
                return self.buttons_mask
            if 0 <= btn_id < 16:
                return 1 if (self.buttons_mask & (1 << btn_id)) else 0
            return 0

        self._env_cb = ENV_CB(env_cb)
        self._video_cb = VIDEO_CB(video_cb)
        self._audio_s_cb = AUDIO_S_CB(audio_s_cb)
        self._audio_b_cb = AUDIO_B_CB(audio_b_cb)
        self._input_poll_cb = INPUT_POLL_CB(input_poll_cb)
        self._input_state_cb = INPUT_STATE_CB(input_state_cb)

        self.lib.retro_set_environment(self._env_cb)
        self.lib.retro_set_video_refresh(self._video_cb)
        self.lib.retro_set_audio_sample(self._audio_s_cb)
        self.lib.retro_set_audio_sample_batch(self._audio_b_cb)
        self.lib.retro_set_input_poll(self._input_poll_cb)
        self.lib.retro_set_input_state(self._input_state_cb)

        self.lib.retro_load_game.argtypes = [ctypes.POINTER(RetroGameInfo)]
        self.lib.retro_load_game.restype = ctypes.c_bool
        self.lib.retro_get_system_av_info.argtypes = [ctypes.POINTER(RetroSystemAvInfo)]

    def boot(self, rom_path: str, sd_img_path: str):
        os.makedirs(os.path.join(self.save_dir, "melonDS DS"), exist_ok=True)
        shutil.copyfile(sd_img_path, os.path.join(self.save_dir, "melonDS DS", "dldi_sd_card.bin"))
        shutil.copyfile(sd_img_path, os.path.join(self.save_dir, "dldi_sd_card.bin"))
        self.lib.retro_init()
        with open(rom_path, "rb") as f:
            rom_bytes = f.read()
        rom_buf = (ctypes.c_uint8 * len(rom_bytes)).from_buffer_copy(rom_bytes)
        info = RetroGameInfo(
            path=rom_path.encode("utf-8"),
            data=ctypes.cast(rom_buf, ctypes.c_void_p),
            size=len(rom_bytes),
            meta=None,
        )
        ok = self.lib.retro_load_game(ctypes.byref(info))
        if not ok:
            raise RuntimeError(f"retro_load_game failed for {rom_path}")
        av = RetroSystemAvInfo()
        self.lib.retro_get_system_av_info(ctypes.byref(av))
        self._rom_buf_ref = rom_buf

    def run_frames(self, count: int, held_buttons=()):
        mask = 0
        for b in held_buttons:
            mask |= (1 << b)
        self.buttons_mask = mask
        for _ in range(count):
            self.lib.retro_run()

    def tap(self, *buttons, hold: int = 4, settle: int = 24):
        self.run_frames(hold, buttons)
        self.run_frames(settle, ())

    def save_png(self, out_path: str, expect_changed: bool = False):
        os.makedirs(os.path.dirname(out_path), exist_ok=True)
        if not self.last_rgb or self.frame_count == 0:
            raise RuntimeError("No video frame captured")
        if self.last_w != 256 or self.last_h != 384:
            raise RuntimeError(f"Unexpected DS frame dimensions {self.last_w}x{self.last_h}")

        # Semantic check: reject flat single-color / blank black or white frames on either screen
        half = len(self.last_rgb) // 2
        for screen_name, slice_bytes in (("top", self.last_rgb[:half]), ("bottom", self.last_rgb[half:])):
            sampled_colors = set()
            step = max(3, (len(slice_bytes) // 3 // 2048) * 3)
            for off in range(0, len(slice_bytes) - 2, step):
                sampled_colors.add(slice_bytes[off:off + 3])
                if len(sampled_colors) >= 4:
                    break
            if len(sampled_colors) < 2:
                raise RuntimeError(f"Semantic check failed for {out_path}: {screen_name} screen is flat/blank")

        digest = hashlib.sha256(self.last_rgb).hexdigest()
        if expect_changed and self.last_saved_digest is not None and digest == self.last_saved_digest:
            raise RuntimeError(f"Semantic check failed for {out_path}: frame did not change after navigation")

        png = encode_png_rgb(self.last_rgb, self.last_w, self.last_h, scale=2)
        if not png.startswith(b"\x89PNG\r\n\x1a\n") or len(png) < 128:
            raise RuntimeError(f"Encoded PNG invalid for {out_path}")
        with open(out_path, "wb") as f:
            f.write(png)
        self.last_saved_digest = digest
        print(f"Captured {out_path} ({self.last_w * 2}x{self.last_h * 2})")

    def close(self):
        self.lib.retro_unload_game()
        self.lib.retro_deinit()


def make_fat_img(src_dir: str, img_path: str, size_sectors: int = 32768):
    blocksds = os.environ.get("BLOCKSDS", "/opt/wonderful/thirdparty/blocksds/core")
    mkfatimg = os.path.join(blocksds, "tools", "mkfatimg", "mkfatimg")
    if not os.path.isfile(mkfatimg):
        mkfatimg = shutil.which("mkfatimg") or mkfatimg
    if not os.path.isfile(mkfatimg):
        raise RuntimeError(f"mkfatimg not found at {mkfatimg}")
    subprocess.check_call([mkfatimg, "-t", src_dir, img_path, str(size_sectors)], stdout=subprocess.DEVNULL)


def capture_lumen_screenshots():
    lumen_nds = os.path.join(LUMEN_ROOT, "LUMEN_SWITCHER.nds")
    out_dir = os.path.join(LUMEN_ROOT, "docs", "screenshots")

    def run_scenario(cfg_dict, out_name: str, extra_dummy_shells=(), post_steps=None):
        with tempfile.TemporaryDirectory() as td:
            sd = os.path.join(td, "sd")
            os.makedirs(os.path.join(sd, "_pico"), exist_ok=True)
            for rel_path, size_bytes in extra_dummy_shells:
                p = os.path.join(sd, rel_path.lstrip("/"))
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "wb") as f:
                    f.write(b"\x00" * size_bytes)
            if cfg_dict is not None:
                os.makedirs(os.path.join(sd, "_switcher"), exist_ok=True)
                with open(os.path.join(sd, "_switcher", "config.json"), "w") as f:
                    json.dump(cfg_dict, f, indent=2)
            img = os.path.join(td, "dldi.img")
            make_fat_img(sd, img)
            emu = HeadlessMelonDS(os.path.join(td, "emu"))
            try:
                emu.boot(lumen_nds, img)
                emu.run_frames(95)
                if post_steps:
                    post_steps(emu)
                emu.save_png(os.path.join(out_dir, out_name))
            finally:
                emu.close()

    picker_cfg = {
        "schema_version": 1,
        "default_id": "aura-lite",
        "menu_hotkey": "SELECT",
        "autoboot_mode": "menu",
        "countdown_sec": 2,
        "remember_last": False,
        "shells": [
            {"id": "aura-lite", "name": "Aura Lite", "version": "1.0.0", "family": "aura_lite", "nds_path": "/_switcher/shells/aura-lite/boot.nds", "loader_dir": "/_pico", "hotkey": "none", "enabled": True},
            {"id": "akmenu-next", "name": "AKMenu-Next", "version": "v3.2.0", "family": "akmenu_next", "nds_path": "/_switcher/shells/akmenu-next/boot.nds", "loader_dir": "/_pico", "hotkey": "A", "enabled": True},
            {"id": "pico-launcher", "name": "Pico-Launcher", "version": "v1.3.0", "family": "pico_launcher", "nds_path": "/_switcher/shells/pico-launcher/boot.nds", "loader_dir": "/_pico", "hotkey": "R", "enabled": True},
            {"id": "twilight-menu", "name": "TWiLight Menu++", "version": "v27.1.0", "family": "twilight_menu", "nds_path": "/_switcher/shells/twilight/boot.nds", "loader_dir": "/_nds", "hotkey": "Y", "enabled": True},
            {"id": "ysmenu", "name": "YSMenu 7.06", "version": "7.06", "family": "ysmenu", "nds_path": "/_switcher/shells/ysmenu/boot.nds", "loader_dir": "/TTMenu", "hotkey": "L", "enabled": True},
        ],
    }
    dummy_files = [
        ("_switcher/shells/aura-lite/boot.nds", 690 * 1024),
        ("_switcher/shells/akmenu-next/boot.nds", 412 * 1024),
        ("_switcher/shells/pico-launcher/boot.nds", 479 * 1024),
        ("_switcher/shells/twilight/boot.nds", 880 * 1024),
        ("_switcher/shells/ysmenu/boot.nds", 256 * 1024),
    ]
    run_scenario(picker_cfg, "01-shell-picker.png", dummy_files)

    run_scenario(
        picker_cfg,
        "02-tech-details.png",
        dummy_files,
        post_steps=lambda e: e.tap(BTN_SELECT, settle=18),
    )

    countdown_cfg = {
        "schema_version": 1,
        "default_id": "aura-lite",
        "menu_hotkey": "SELECT",
        "autoboot_mode": "countdown",
        "countdown_sec": 3,
        "remember_last": False,
        "shells": picker_cfg["shells"][:3],
    }
    run_scenario(countdown_cfg, "03-countdown-boot.png", dummy_files[:3])

    run_scenario(
        {**picker_cfg, "shells": picker_cfg["shells"][:3]},
        "04-missing-binary.png",
        dummy_files[:2],
        post_steps=lambda e: (e.tap(BTN_RIGHT, settle=14), e.tap(BTN_RIGHT, settle=28)),
    )

    run_scenario({"schema_version": 1, "default_id": None, "menu_hotkey": "SELECT", "autoboot_mode": "menu", "shells": []}, "05-empty-setup.png")


def pack_date(y: int, m: int, d: int) -> int:
    return ((y - 2000) << 9) | (m << 5) | d


def build_rich_sakura_sd(sd_dir: str, theme: str = "sakura", dark_override: int = 0, gift_wrap_mode: bool = False):
    """Creates a realistic SD card fixture showcasing all Sakura Infinite features."""
    import sys
    sys.path.insert(0, os.path.join(ROOT, "tests"))
    import build_fixture_sd as bfs

    os.makedirs(sd_dir, exist_ok=True)
    shutil.copytree(os.path.join(ROOT, "_pico", "themes"), os.path.join(sd_dir, "_pico", "themes"))

    roms_dir = os.path.join(sd_dir, "roms", "nds")
    os.makedirs(os.path.join(roms_dir, "Homebrew"), exist_ok=True)
    os.makedirs(os.path.join(roms_dir, "Demos"), exist_ok=True)

    titles = [
        ("0001 - Chrono Garden (USA).nds", "CHRONOGRDN", "ACGE", "Chrono Garden\nSquare Enix", 0),
        ("0002 - Electroplankton (USA).nds", "ELECTROPLK", "AENE", "Electroplankton\nNintendo", 1),
        ("0003 - Mario Kart DS (USA).nds", "MARIOKART", "AMCE", "Mario Kart DS\nNintendo", 2),
        ("0004 - Neon Rhythm (Japan).nds", "NEONRHYTHM", "ANRJ", "Neon Rhythm\niNiS", 3),
        ("0005 - Pixel Odyssey (Europe).nds", "PIXELODYSY", "APOE", "Pixel Odyssey\nCapcom", 0),
        ("0006 - Sakura Tactics (USA).nds", "SAKURATACT", "ASTE", "Sakura Tactics\nAtlus", 1),
        ("0007 - Skyward Quest (USA).nds", "SKYWARDQST", "ASQE", "Skyward Quest\nLevel-5", 2),
        ("0008 - Starlight Drift (USA).nds", "STARDRIFT", "ASDE", "Starlight Drift\nSega", 3),
    ]
    covers_dir = os.path.join(sd_dir, "_pico", "covers", "nds")
    os.makedirs(covers_dir, exist_ok=True)
    for idx, (fname, t12, code, banner, cidx) in enumerate(titles):
        bfs.write_synthetic_nds(os.path.join(roms_dir, fname), t12, code, banner, cidx)
        # Keep Neon Rhythm (ANRJ) without BMP cover so CoverFlow demonstrates synthesized DS jewel-case fallback
        if code != "ANRJ":
            write_cover_8bpp_bmp(os.path.join(covers_dir, f"{code}.bmp"), idx)
    write_cover_8bpp_bmp(os.path.join(roms_dir, "Demos", "cover.bmp"), 8)
    write_cover_8bpp_bmp(os.path.join(roms_dir, "Homebrew", "cover.bmp"), 9)

    # Rich companion manual for Electroplankton (triggers Read Manual in Drawer)
    with open(os.path.join(roms_dir, "0002 - Electroplankton (USA).txt"), "w", encoding="utf-8") as f:
        f.write(
            "ELECTROPLANKTON — FIELD MANUAL\n"
            "================================\n\n"
            "Welcome to Toshio Iwai's interactive audio playground.\n\n"
            "CONTROLS:\n"
            "• Stylus: Touch or drag across the water surface to\n"
            "  spawn Tracy, Hanenbow, or Luminaria organisms.\n"
            "• L / R: Flip pages inside Sakura Infinite Text Reader.\n"
            "• X: Toggle Reader Dark/Paper theme.\n\n"
            "PERFORMANCE TIPS:\n"
            "• Use Game Notes (L+X) to sketch musical loop patterns\n"
            "  or beat timings per plankton stage.\n"
            "• Pair with Sakura Multi-Slot Saves for 4 distinct\n"
            "  performance arrangements.\n"
        )

    # Colorful 256x168 24-bit BMP artwork (triggers Image Viewer)
    write_pretty_artwork_bmp(os.path.join(roms_dir, "Gallery_Sakura_Art.bmp"))

    # Pre-populated 4bpp Game Note Page 01 at /_pico/notes/note_01.bmp
    bfs.write_sample_4bpp_bmp(os.path.join(sd_dir, "_pico", "notes", "note_01.bmp"))

    # Cheat database matching 0002 - Electroplankton (AENE)
    bfs.write_sample_cheat_db(os.path.join(sd_dir, "_pico", "usrcheat.dat"), os.path.join(roms_dir, "0002 - Electroplankton (USA).nds"))

    # Lumen Switcher config so L+R+SELECT works seamlessly
    os.makedirs(os.path.join(sd_dir, "_switcher", "shells", "aura-lite"), exist_ok=True)
    shutil.copyfile(os.path.join(ROOT, "LAUNCHER.nds"), os.path.join(sd_dir, "_switcher", "shells", "aura-lite", "boot.nds"))
    shutil.copyfile(os.path.join(LUMEN_ROOT, "LUMEN_SWITCHER.nds"), os.path.join(sd_dir, "_picoboot.nds"))
    with open(os.path.join(sd_dir, "_switcher", "config.json"), "w") as f:
        json.dump({
            "schema_version": 1,
            "default_id": "aura-lite",
            "menu_hotkey": "SELECT",
            "autoboot_mode": "instant",
            "shells": [{"id": "aura-lite", "name": "Aura Lite", "version": "1.0.0", "family": "aura_lite", "nds_path": "/_switcher/shells/aura-lite/boot.nds", "loader_dir": "/_pico", "hotkey": "none", "enabled": True}],
        }, f, indent=2)

    d_today = pack_date(2026, 12, 15)
    daily_log = [{"d": pack_date(2026, 12, day), "n": cnt} for day, cnt in [
        (2, 2), (3, 1), (4, 2), (5, 4), (6, 3), (7, 5), (8, 2), (9, 6), (10, 3), (11, 4), (12, 5), (13, 7), (14, 4), (15, 6)
    ]]

    settings = {
        "language": "english",
        "theme": theme,
        "lastUsedFilePath": "/roms/nds",
        "romBrowserLayout": "HorizontalIconGrid",
        "romBrowserSortMode": "NameAscending",
        "accentPreset": 1,
        "darkModeOverride": dark_override,
        "petalDensity": 2,
        "gridRows": 3,
        "themeShuffleMode": 0,
        "giftWrapMode": gift_wrap_mode,
        "uiSoundsEnabled": True,
        "bgmEnabled": True,
        "cleanFilenames": True,
        "showCalendar": True,
        "kioskMode": False,
        "favorites": [
            "fat:/roms/nds/0002 - Electroplankton (USA).nds",
            "fat:/roms/nds/0006 - Sakura Tactics (USA).nds",
        ],
        "recentFiles": [
            "fat:/roms/nds/0002 - Electroplankton (USA).nds",
            "fat:/roms/nds/0003 - Mario Kart DS (USA).nds",
        ],
        "gameMeta": [
            {"path": "fat:/roms/nds/0002 - Electroplankton (USA).nds", "playCount": 18, "firstPlayed": pack_date(2026, 12, 1), "lastPlayed": d_today, "saveSlot": 1, "cheatsEnabled": True, "unwrapped": True, "giftWrapped": False},
            {"path": "fat:/roms/nds/0003 - Mario Kart DS (USA).nds", "playCount": 11, "firstPlayed": pack_date(2026, 12, 3), "lastPlayed": pack_date(2026, 12, 14), "saveSlot": 0, "cheatsEnabled": False, "unwrapped": True, "giftWrapped": False},
            {"path": "fat:/roms/nds/0006 - Sakura Tactics (USA).nds", "playCount": 7, "firstPlayed": pack_date(2026, 12, 5), "lastPlayed": d_today, "saveSlot": 2, "cheatsEnabled": True, "unwrapped": True, "giftWrapped": False},
            {"path": "fat:/roms/nds/0001 - Chrono Garden (USA).nds", "playCount": 3, "firstPlayed": pack_date(2026, 12, 8), "lastPlayed": pack_date(2026, 12, 13), "saveSlot": 0, "cheatsEnabled": False, "unwrapped": True, "giftWrapped": False},
            {"path": "fat:/roms/nds/0005 - Pixel Odyssey (Europe).nds", "playCount": 0, "firstPlayed": 0, "lastPlayed": 0, "saveSlot": 0, "cheatsEnabled": False, "unwrapped": False, "giftWrapped": True},
        ],
        "dailyLog": daily_log,
    }
    with open(os.path.join(sd_dir, "_pico", "settings.json"), "w") as f:
        json.dump(settings, f, indent=2)


def write_cover_8bpp_bmp(path: str, variant: int):
    """Writes a 128x96 8bpp uncompressed BMP cover art matching BmpFileCover."""
    w, h = 128, 96
    bf_off = 0x436
    img_size = w * h
    buf = bytearray(bf_off + img_size)
    buf[0:2] = b"BM"
    struct.pack_into("<III", buf, 2, bf_off + img_size, 0, bf_off)
    struct.pack_into("<IIIHHIIIIII", buf, 14, 40, w, h, 1, 8, 0, img_size, 2835, 2835, 256, 0)

    themes = [
        ((255, 138, 184), (62, 28, 56)),   # Sakura Rose
        ((86, 178, 255), (20, 44, 82)),    # Electro Cobalt
        ((255, 198, 76), (72, 34, 24)),    # Kart Gold
        ((104, 224, 152), (24, 58, 44)),   # Mint Rhythm
        ((196, 134, 255), (44, 24, 72)),   # Twilight Violet
        ((255, 118, 128), (68, 24, 34)),   # Crimson Tactics
        ((96, 222, 232), (22, 54, 68)),    # Sky Cyan
        ((255, 166, 94), (66, 36, 20)),    # Sunset Drift
        ((164, 138, 98), (48, 38, 28)),    # Folder Amber
        ((134, 158, 206), (34, 42, 64)),   # Folder Slate
    ]
    fg, bg = themes[variant % len(themes)]
    # 256-color palette: 0..63 gradient bg->fg, 64 white spine/badge, 65 dark trim
    for i in range(64):
        t = i / 63.0
        r = int(bg[0] * (1 - t) + fg[0] * t)
        g = int(bg[1] * (1 - t) + fg[1] * t)
        b = int(bg[2] * (1 - t) + fg[2] * t)
        struct.pack_into("<BBBB", buf, 54 + i * 4, b, g, r, 0)
    struct.pack_into("<BBBB", buf, 54 + 64 * 4, 248, 244, 252, 0)
    struct.pack_into("<BBBB", buf, 54 + 65 * 4, 28, 20, 34, 0)

    for y in range(h):
        row = bf_off + (h - 1 - y) * w
        for x in range(w):
            if x < 14:
                # DS white spine strip on left edge
                pix = 65 if (x in (0, 13) or y in (0, h - 1)) else 64
            elif x >= w - 2 or y <= 1 or y >= h - 2:
                pix = 65
            else:
                # Diagonal + centered circle emblem
                dx, dy = x - 71, y - 48
                dist2 = dx * dx + dy * dy
                if 20 * 20 <= dist2 <= 24 * 24:
                    pix = 64
                elif dist2 < 20 * 20:
                    pix = min(63, 44 + ((x + y) % 16))
                else:
                    pix = min(63, int((y / float(h)) * 46) + (8 if ((x + y) // 8) % 2 == 0 else 0))
            buf[row + x] = pix
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(buf)


def write_pretty_artwork_bmp(path: str):
    """Writes a colorful 256x168 24-bit BMP artwork for ImageViewerProcess."""
    w, h = 256, 168
    row_bytes = w * 3
    img_size = row_bytes * h
    bf_off = 54
    buf = bytearray(bf_off + img_size)
    buf[0:2] = b"BM"
    struct.pack_into("<III", buf, 2, bf_off + img_size, 0, bf_off)
    struct.pack_into("<IIIHHIIIIII", buf, 14, 40, w, h, 1, 24, 0, img_size, 2835, 2835, 0, 0)
    for y in range(h):
        row = bf_off + (h - 1 - y) * row_bytes
        for x in range(w):
            dx, dy = x - 180, y - 54
            if dx * dx + dy * dy < 24 * 24:
                r, g, b = 255, 232, 244
            elif y > 125 + (x % 16) // 4:
                r, g, b = 46, 26, 62
            else:
                t = y / float(h)
                r = int(38 + t * 140)
                g = int(22 + t * 55)
                b = int(68 + (1.0 - t) * 90)
            buf[row + x * 3 + 0] = b
            buf[row + x * 3 + 1] = g
            buf[row + x * 3 + 2] = r
    with open(path, "wb") as f:
        f.write(buf)


def capture_sakura_screenshots():
    launcher_nds = os.path.join(ROOT, "LAUNCHER.nds")
    out_dir = os.path.join(ROOT, "docs", "screenshots")

    # Sorted order inside /roms/nds:
    # 0: Demos/  1: Homebrew/  2: Chrono Garden  3: Electroplankton  4: Mario Kart
    # 5: Neon Rhythm  6: Pixel Odyssey  7: Sakura Tactics  8: Skyward Quest
    # 9: Starlight Drift  10: 0002 - Electroplankton (USA).txt  11: Gallery_Sakura_Art.bmp
    with tempfile.TemporaryDirectory() as td:
        sd = os.path.join(td, "sd")
        build_rich_sakura_sd(sd, theme="sakura", dark_override=0, gift_wrap_mode=False)
        img = os.path.join(td, "dldi.img")
        make_fat_img(sd, img)

        emu = HeadlessMelonDS(os.path.join(td, "emu"))
        try:
            emu.boot(launcher_nds, img)
            emu.run_frames(150)

            # Move 1 column right to index 3 (Electroplankton)
            emu.tap(BTN_RIGHT, settle=24)
            emu.save_png(os.path.join(out_dir, "01-home-grid-dark.png"))

            # 05-game-drawer (Y on Electroplankton)
            emu.tap(BTN_Y, settle=26)
            emu.save_png(os.path.join(out_dir, "05-game-drawer.png"), expect_changed=True)

            # 17-drawer-details (Row 7: Details & File › DOWN x7 + A)
            for _ in range(7):
                emu.tap(BTN_DOWN, settle=8)
            emu.tap(BTN_A, settle=20)
            emu.save_png(os.path.join(out_dir, "17-drawer-details.png"), expect_changed=True)
            emu.tap(BTN_B, settle=18)  # B returns from Details -> Main Drawer page (Row 0 Play focused)

            # 06-cheats-manager (Row 2: DOWN x2 -> Cheats, then A)
            emu.tap(BTN_DOWN, settle=10)
            emu.tap(BTN_DOWN, settle=10)
            emu.tap(BTN_A, settle=32)
            emu.save_png(os.path.join(out_dir, "06-cheats-manager.png"), expect_changed=True)
            emu.tap(BTN_B, settle=24)

            # 07-display-settings (START)
            emu.tap(BTN_START, settle=26)
            emu.save_png(os.path.join(out_dir, "07-display-settings.png"), expect_changed=True)
            emu.tap(BTN_B, settle=24)

            # 08-search-keyboard (L + SELECT)
            emu.tap(BTN_L, BTN_SELECT, hold=5, settle=24)
            emu.save_png(os.path.join(out_dir, "08-search-keyboard.png"), expect_changed=True)
            emu.tap(BTN_B, settle=24)

            # 04-coverflow (1st SELECT -> CoverFlow; move right x3 to Electroplankton)
            emu.tap(BTN_SELECT, settle=36)
            emu.tap(BTN_RIGHT, settle=16)
            emu.tap(BTN_RIGHT, settle=16)
            emu.tap(BTN_RIGHT, settle=64)
            emu.save_png(os.path.join(out_dir, "04-coverflow.png"), expect_changed=True)

            # 03-banner-list (2nd SELECT -> BannerList; move down x3 to Electroplankton)
            emu.tap(BTN_SELECT, settle=36)
            emu.tap(BTN_DOWN, settle=14)
            emu.tap(BTN_DOWN, settle=14)
            emu.tap(BTN_DOWN, settle=50)
            emu.save_png(os.path.join(out_dir, "03-banner-list.png"), expect_changed=True)

            # Return to HorizontalIconGrid (SELECT x2)
            emu.tap(BTN_SELECT, settle=18)
            emu.tap(BTN_SELECT, settle=24)

            # 15-tools-hub (navigate up to AppBar -> button 4 Tools Hub + A)
            for _ in range(3):
                emu.tap(BTN_UP, settle=8)
            for _ in range(5):
                emu.tap(BTN_RIGHT, settle=8)
            emu.tap(BTN_LEFT, settle=10)
            emu.tap(BTN_A, settle=26)
            emu.save_png(os.path.join(out_dir, "15-tools-hub.png"))
            emu.tap(BTN_B, settle=24)

            # 14-kiosk-lock (L+R+START -> save -> unlock)
            emu.tap(BTN_L, BTN_R, BTN_START, hold=5, settle=20)
            emu.save_png(os.path.join(out_dir, "14-kiosk-lock.png"))
            emu.tap(BTN_L, BTN_R, BTN_START, hold=5, settle=20)

            # Process-switching screens (wait 150 frames after B returns to App!)
            # 16-theme-list (Display Studio -> UP to Themes › -> A)
            emu.tap(BTN_START, settle=26)
            emu.tap(BTN_UP, settle=12)
            emu.tap(BTN_A, settle=115)
            emu.save_png(os.path.join(out_dir, "16-theme-list.png"))
            emu.tap(BTN_B, settle=150)

            # 09-game-notes (L + X) -> shows Note 01 with 4bpp drawing!
            emu.tap(BTN_L, BTN_X, hold=5, settle=50)
            emu.save_png(os.path.join(out_dir, "09-game-notes.png"))
            emu.tap(BTN_B, settle=150)

            # 10-activity-log (L + A)
            emu.tap(BTN_L, BTN_A, hold=5, settle=50)
            emu.save_png(os.path.join(out_dir, "10-activity-log.png"))
            emu.tap(BTN_B, settle=150)

            # 11-text-reader (move right to index 3 Electroplankton -> Y -> DOWN x4 Read Manual -> A)
            emu.tap(BTN_RIGHT, settle=20)
            emu.tap(BTN_Y, settle=24)
            for _ in range(4):
                emu.tap(BTN_DOWN, settle=8)
            emu.tap(BTN_A, settle=50)
            emu.save_png(os.path.join(out_dir, "11-text-reader.png"))
            emu.tap(BTN_B, settle=150)

            # 12-image-viewer (SELECT x2 -> BannerList -> DOWN x11 to Gallery_Sakura_Art.bmp)
            emu.tap(BTN_SELECT, settle=30)
            emu.tap(BTN_SELECT, settle=30)
            for _ in range(11):
                emu.tap(BTN_DOWN, settle=8)
            emu.tap(BTN_A, settle=50)
            emu.save_png(os.path.join(out_dir, "12-image-viewer.png"))
            emu.tap(BTN_B, settle=60)
        finally:
            emu.close()

    # Dedicated clean boot in Sakura Light theme for 02-home-grid-light.png
    with tempfile.TemporaryDirectory() as td:
        sd = os.path.join(td, "sd")
        build_rich_sakura_sd(sd, theme="sakura-light", dark_override=2, gift_wrap_mode=False)
        img = os.path.join(td, "dldi.img")
        make_fat_img(sd, img)
        emu = HeadlessMelonDS(os.path.join(td, "emu"))
        try:
            emu.boot(launcher_nds, img)
            emu.run_frames(150)
            emu.tap(BTN_RIGHT, settle=24)
            emu.save_png(os.path.join(out_dir, "02-home-grid-light.png"))
        finally:
            emu.close()

    # Dedicated clean boot with Gift Wrap ON for 13-gift-wrap.png (mix of unwrapped + gift boxes)
    with tempfile.TemporaryDirectory() as td:
        sd = os.path.join(td, "sd")
        build_rich_sakura_sd(sd, theme="sakura", dark_override=0, gift_wrap_mode=True)
        img = os.path.join(td, "dldi.img")
        make_fat_img(sd, img)
        emu = HeadlessMelonDS(os.path.join(td, "emu"))
        try:
            emu.boot(launcher_nds, img)
            emu.run_frames(150)
            emu.tap(BTN_RIGHT, settle=14)
            emu.tap(BTN_RIGHT, settle=26)  # index 6 = Pixel Odyssey (Gift Wrapped!)
            emu.save_png(os.path.join(out_dir, "13-gift-wrap.png"))
        finally:
            emu.close()


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--target", choices=["all", "lumen", "hydra", "aura-lite", "sakura"], default="all")
    args = p.parse_args()
    if args.target in ("all", "lumen", "hydra"):
        capture_lumen_screenshots()
    if args.target in ("all", "aura-lite", "sakura"):
        capture_sakura_screenshots()


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(1)
