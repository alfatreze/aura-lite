#!/usr/bin/env python3
"""Builds the virtual SD card tree + FAT32 DLDI disk image for melonDS testing."""
import os
import shutil
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SDCARD_DIR = os.path.join(ROOT, "tests", "fixtures", "sdcard")
IMG_PATH = os.path.join(ROOT, "tests", "fixtures", "dldi.img")


def write_synthetic_nds(path: str, title12: str, game_code: str, banner_title: str, color_idx: int) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    # 512B header + padding to 0x4000 banner + 0x840 banner
    rom = bytearray(0x4840)
    t_bytes = title12.encode("ascii", "ignore")[:12]
    rom[0x00:0x00 + len(t_bytes)] = t_bytes
    c_bytes = game_code.encode("ascii", "ignore")[:4]
    rom[0x0C:0x0C + len(c_bytes)] = c_bytes
    rom[0x10:0x12] = b"01"
    rom[0x12] = 0x00
    # arm9/arm7 minimal valid offsets inside stub rom
    struct.pack_into("<I", rom, 0x20, 0x0200)  # arm9 rom offset
    struct.pack_into("<I", rom, 0x28, 0x02000000)
    struct.pack_into("<I", rom, 0x2C, 0x0200)  # arm9 size
    struct.pack_into("<I", rom, 0x68, 0x4000)  # banner offset
    struct.pack_into("<I", rom, 0x80, 0x4840)  # total used rom size

    # CRC16 helper
    def crc16(data: bytes) -> int:
        crc = 0xFFFF
        for b in data:
            crc ^= b
            for _ in range(8):
                crc = (crc >> 1) ^ 0xA001 if (crc & 1) else (crc >> 1)
        return crc

    # Header logo/checksum
    struct.pack_into("<H", rom, 0x15E, crc16(rom[0x00:0x15E]))

    # Banner v1 at 0x4000
    b_off = 0x4000
    struct.pack_into("<H", rom, b_off + 0x00, 0x0001)
    # Icon tiles (32x32 4bpp = 512B): solid rounded square using palette index 1 & 2
    for tile in range(16):
        tx = tile % 4
        ty = tile // 4
        for py in range(8):
            for px in range(0, 8, 2):
                gx = tx * 8 + px
                gy = ty * 8 + py
                border = gx < 2 or gx >= 30 or gy < 2 or gy >= 30
                pix = 0 if border else ((1 if ((gx + gy) // 4) % 2 == 0 else 2))
                rom[b_off + 0x20 + tile * 32 + py * 4 + px // 2] = pix | (pix << 4)
    # 16-color RGB555 palette at 0x220
    palettes = [
        (0x0000, 0x7E9F, 0x5DFF),  # sakura pink
        (0x0000, 0x7EE8, 0x61C2),  # cobalt blue
        (0x0000, 0x3FE8, 0x26C2),  # matcha green
        (0x0000, 0x3FBF, 0x22DF),  # sunset amber
    ]
    pal = palettes[color_idx % len(palettes)]
    for i, c in enumerate(pal):
        struct.pack_into("<H", rom, b_off + 0x220 + i * 2, c)
    # UTF-16LE banner title across all 6 language slots (0x240..0x840)
    u16_title = banner_title.encode("utf-16le")[:254]
    for lang in range(6):
        t_off = b_off + 0x240 + lang * 0x100
        rom[t_off:t_off + len(u16_title)] = u16_title
    # Banner CRC16 over 0x20..0x840
    struct.pack_into("<H", rom, b_off + 0x02, crc16(rom[b_off + 0x20:b_off + 0x840]))

    with open(path, "wb") as f:
        f.write(rom)


def write_sample_4bpp_bmp(path: str) -> None:
    """Writes a valid 256x168 4bpp uncompressed BMP matching GameNotesProcess output."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    w, h = 256, 168
    row_bytes = w // 2
    img_size = row_bytes * h
    pal_size = 16 * 4
    bf_off_bits = 14 + 40 + pal_size
    file_size = bf_off_bits + img_size

    buf = bytearray(file_size)
    # BITMAPFILEHEADER
    buf[0:2] = b"BM"
    struct.pack_into("<III", buf, 2, file_size, 0, bf_off_bits)
    # BITMAPINFOHEADER
    struct.pack_into("<IIIHHIIIIII", buf, 14, 40, w, h, 1, 4, 0, img_size, 2835, 2835, 16, 0)
    # Palette (BGRA): index 0 = soft cream paper, 1 = ink navy, 2 = sakura pink, 3 = mint
    colors = [
        (0xF5, 0xF8, 0xFC, 0x00),
        (0x38, 0x24, 0x20, 0x00),
        (0xB8, 0x8D, 0xFF, 0x00),
        (0x9E, 0xD6, 0x86, 0x00),
    ] + [(0x80, 0x80, 0x80, 0x00)] * 12
    for i, c in enumerate(colors):
        struct.pack_into("<BBBB", buf, 54 + i * 4, *c)
    # Draw diagonal pink + navy lines
    for y in range(h):
        row = bf_off_bits + (h - 1 - y) * row_bytes
        for x in range(0, w, 2):
            p0 = 2 if abs(x - y) < 4 else (1 if abs(x + y - 240) < 4 else 0)
            p1 = p0
            buf[row + x // 2] = p0 | (p1 << 4)
    with open(path, "wb") as f:
        f.write(buf)


def write_sample_cheat_db(path: str, rom_path: str) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(rom_path, "rb") as f:
        hdr = f.read(512)
    game_code = struct.unpack_from("<I", hdr, 0x0C)[0]
    crc = 0xFFFFFFFF
    for b in hdr:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xEDB88320 if (crc & 1) else (crc >> 1)

    buf = bytearray(0x120)
    buf[0:12] = b"R4 CheatCode"
    struct.pack_into("<IIII", buf, 0x100, game_code, crc, 0x120, 0)
    struct.pack_into("<IIII", buf, 0x110, 0, 0, 0, 0)

    def add_str(b: bytearray, s: str):
        b.extend(s.encode("ascii") + b"\x00")

    def align4(b: bytearray):
        while len(b) & 3:
            b.append(0)

    add_str(buf, "Electroplankton")
    align4(buf)
    buf.extend(struct.pack("<I", 2))
    buf.extend(b"\x00" * 32)
    buf.extend(struct.pack("<I", (1 << 28) | 1))
    add_str(buf, "Audio Mode")
    add_str(buf, "Sound synthesis options")
    align4(buf)
    buf.extend(struct.pack("<I", 0))
    add_str(buf, "Unlock All Modes")
    add_str(buf, "Enables every performance instrument")
    align4(buf)
    buf.extend(struct.pack("<III", 2, 0x02100000, 0x00000001))
    with open(path, "wb") as f:
        f.write(buf)


def main():
    if "--reset" in sys.argv and os.path.exists(SDCARD_DIR):
        shutil.rmtree(SDCARD_DIR)
    os.makedirs(SDCARD_DIR, exist_ok=True)

    # Copy themes
    src_themes = os.path.join(ROOT, "_pico", "themes")
    dst_themes = os.path.join(SDCARD_DIR, "_pico", "themes")
    if os.path.exists(dst_themes):
        shutil.rmtree(dst_themes)
    shutil.copytree(src_themes, dst_themes)

    # Write rich fixture settings.json
    import json
    settings = {
        "language": "english",
        "theme": "sakura",
        "lastUsedFilePath": "/roms/nds",
        "romBrowserLayout": "HorizontalIconGrid",
        "romBrowserSortMode": "NameAscending",
        "accentPreset": 1,
        "darkModeOverride": 0,
        "petalDensity": 2,
        "gridRows": 3,
        "themeShuffleMode": 0,
        "giftWrapMode": True,
        "uiSoundsEnabled": True,
        "bgmEnabled": True,
        "cleanFilenames": True,
        "showCalendar": True,
        "kioskMode": False,
        "favorites": [
            "/roms/nds/0042 - Electroplankton (USA) (En,Fr,De,Es,It).nds"
        ],
        "recentFiles": [
            "/roms/nds/0042 - Electroplankton (USA) (En,Fr,De,Es,It).nds",
            "/roms/nds/0001 - Mario Kart DS (USA).nds"
        ],
        "gameMeta": [
            {
                "path": "/roms/nds/0042 - Electroplankton (USA) (En,Fr,De,Es,It).nds",
                "playCount": 14,
                "firstPlayedDate": ((2026 - 2000) << 9) | (12 << 5) | 1,
                "lastPlayedDate": ((2026 - 2000) << 9) | (12 << 5) | 15,
                "saveSlot": 1,
                "cheatsEnabled": True,
                "unwrapped": True,
                "giftWrapped": False
            },
            {
                "path": "/roms/nds/0001 - Mario Kart DS (USA).nds",
                "playCount": 6,
                "firstPlayedDate": ((2026 - 2000) << 9) | (12 << 5) | 10,
                "lastPlayedDate": ((2026 - 2000) << 9) | (12 << 5) | 14,
                "saveSlot": 0,
                "cheatsEnabled": True,
                "unwrapped": True,
                "giftWrapped": False
            }
        ],
        "dailyLog": [
            {"date": ((2026 - 2000) << 9) | (12 << 5) | 12, "launches": 2},
            {"date": ((2026 - 2000) << 9) | (12 << 5) | 13, "launches": 4},
            {"date": ((2026 - 2000) << 9) | (12 << 5) | 14, "launches": 3},
            {"date": ((2026 - 2000) << 9) | (12 << 5) | 15, "launches": 5}
        ]
    }
    with open(os.path.join(SDCARD_DIR, "_pico", "settings.json"), "w") as f:
        json.dump(settings, f, indent=2)

    # Multi-shell switcher fixture
    os.makedirs(os.path.join(SDCARD_DIR, "_switcher", "shells", "sakura-infinite"), exist_ok=True)
    launcher_nds = os.path.join(ROOT, "LAUNCHER.nds")
    if os.path.exists(launcher_nds):
        shutil.copyfile(launcher_nds, os.path.join(SDCARD_DIR, "_switcher", "shells", "sakura-infinite", "boot.nds"))
    switcher_cfg = {
        "schema_version": 1,
        "default_id": "sakura-infinite",
        "menu_hotkey": "SELECT",
        "autoboot_mode": "countdown",
        "countdown_sec": 3,
        "remember_last": False,
        "last_booted_id": None,
        "shells": [
            {
                "id": "sakura-infinite",
                "name": "Sakura Infinite",
                "version": "test-harness",
                "family": "sakura_infinite",
                "nds_path": "/_switcher/shells/sakura-infinite/boot.nds",
                "loader_dir": "/_pico",
                "hotkey": "none",
                "enabled": True,
                "notes": "Sakura Infinite (L+R+SELECT to open Switcher)"
            }
        ]
    }
    with open(os.path.join(SDCARD_DIR, "_switcher", "config.json"), "w") as f:
        json.dump(switcher_cfg, f, indent=2)

    # Synthetic ROMs + manual + 4bpp GameNote BMP
    electro_path = os.path.join(SDCARD_DIR, "roms", "nds", "0042 - Electroplankton (USA) (En,Fr,De,Es,It).nds")
    write_synthetic_nds(electro_path, "ELECTROPLANK", "AENE", "Electroplankton\nNintendo", 0)
    write_synthetic_nds(os.path.join(SDCARD_DIR, "roms", "nds", "0001 - Mario Kart DS (USA).nds"), "MARIOKARTDS", "AMCE", "Mario Kart DS\nNintendo", 1)
    write_synthetic_nds(os.path.join(SDCARD_DIR, "roms", "nds", "0002 - Pokemon Black 2 (USA).nds"), "POKEMON B2", "IREO", "Pokemon Black Version 2\nNintendo", 2)
    write_synthetic_nds(os.path.join(SDCARD_DIR, "roms", "nds", "Mr. Bean (Europe).nds"), "MRBEAN", "BMBP", "Mr. Bean's Wacky World\nBlast!", 3)
    write_synthetic_nds(os.path.join(SDCARD_DIR, "roms", "nds", "Nervous Brickdown (USA).nds"), "NERVOUSBRD", "ANBE", "Nervous Brickdown\nEidos", 1)
    os.makedirs(os.path.join(SDCARD_DIR, "roms", "nds", "Homebrew"), exist_ok=True)

    with open(os.path.join(SDCARD_DIR, "roms", "nds", "0042 - Electroplankton (USA) (En,Fr,De,Es,It).txt"), "w") as f:
        f.write(
            "ELECTROPLANKTON — QUICK GUIDE\n"
            "Welcome to Toshio Iwai’s “ambient synthesizer” on Nintendo DS.\n"
            "• Tap plankton with the stylus to spawn harmonic ripples.\n"
            "• Press L/R in Sakura Infinite or tap EXIT to return.\n"
        )
    write_sample_4bpp_bmp(os.path.join(SDCARD_DIR, "roms", "nds", "note_preview_4bpp.bmp"))
    write_sample_cheat_db(os.path.join(SDCARD_DIR, "_pico", "usrcheat.dat"), electro_path)

    # Create FAT32 DLDI image using BlocksDS mkfatimg or hdiutil fallback
    mkfatimg = "/opt/wonderful/thirdparty/blocksds/core/tools/mkfatimg/mkfatimg"
    if os.path.exists(mkfatimg):
        subprocess.check_call([mkfatimg, "-t", SDCARD_DIR, IMG_PATH, "32768"])
    else:
        subprocess.check_call(["hdiutil", "create", "-size", "32m", "-fs", "MS-DOS FAT32", "-volname", "SAKURA", "-srcfolder", SDCARD_DIR, "-ov", IMG_PATH])
    print("Built fixture SD dir and DLDI image:", IMG_PATH)


if __name__ == "__main__":
    main()
