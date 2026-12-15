#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MELON_BIN="$ROOT/tools/melonDS/melonDS.app/Contents/MacOS/melonDS"
FIXTURE_DIR="$ROOT/tests/fixtures"
SD_DIR="$FIXTURE_DIR/sdcard"
DLDI_IMG="$FIXTURE_DIR/dldi.img"

TMP_EMU_HOME="$(mktemp -d "${TMPDIR:-/tmp}/aura_lite_melonds.XXXXXX")"
MPID=""
cleanup() {
    if [[ -n "$MPID" ]] && kill -0 "$MPID" 2>/dev/null; then
        kill -TERM "$MPID" 2>/dev/null || true
        sleep 0.2
        kill -KILL "$MPID" 2>/dev/null || true
        wait "$MPID" 2>/dev/null || true
    fi
    rm -rf "$TMP_EMU_HOME"
}
trap cleanup EXIT INT TERM

CFG_DIR="$TMP_EMU_HOME/Library/Preferences/melonDS"
CFG_FILE="$CFG_DIR/melonDS.toml"
XDG_CFG_DIR="$TMP_EMU_HOME/.config/melonDS"
EMU_LOG="$TMP_EMU_HOME/melonds_run.log"
ISO_SD_DIR="$TMP_EMU_HOME/sdcard"
ISO_DLDI_IMG="$TMP_EMU_HOME/dldi.img"

ROM_PATH="$ROOT/LAUNCHER.nds"
CAPTURE_PATH=""
RESET_SD=0
WAIT_SECS=5

while [[ $# -gt 0 ]]; do
    case "$1" in
        --switcher)
            ROM_PATH="${AURA_SWITCHER_NDS:-$ROOT/../lumen/LUMEN_SWITCHER.nds}"
            shift
            ;;
        --reset-sd)
            RESET_SD=1
            shift
            ;;
        --capture)
            if [[ $# -lt 2 ]]; then
                echo "ERROR: --capture requires a path argument" >&2
                exit 1
            fi
            CAPTURE_PATH="$2"
            shift 2
            ;;
        --wait)
            if [[ $# -lt 2 ]]; then
                echo "ERROR: --wait requires a seconds argument" >&2
                exit 1
            fi
            WAIT_SECS="$2"
            shift 2
            ;;
        *)
            ROM_PATH="$1"
            shift
            ;;
    esac
done

if [[ ! -x "$MELON_BIN" ]]; then
    echo "ERROR: melonDS not found at $MELON_BIN" >&2
    exit 1
fi

if [[ "$RESET_SD" -eq 1 || ! -f "$DLDI_IMG" ]]; then
    python3 "$ROOT/tests/build_fixture_sd.py" --reset
fi

if [[ ! -f "$ROM_PATH" ]]; then
    echo "ERROR: ROM not found: $ROM_PATH" >&2
    exit 1
fi

if [[ -d "$SD_DIR" ]]; then
    cp -R "$SD_DIR" "$ISO_SD_DIR"
else
    mkdir -p "$ISO_SD_DIR"
fi
cp "$DLDI_IMG" "$ISO_DLDI_IMG"

mkdir -p "$CFG_DIR" "$XDG_CFG_DIR"

write_cfg() {
    cat > "$1" <<EOF
[Emu]
ConsoleType = 0
ExternalBIOSEnable = false
DirectBoot = true

[DLDI]
Enable = true
ImagePath = "$ISO_DLDI_IMG"
ImageSize = 2
ReadOnly = false
FolderSync = true
FolderPath = "$ISO_SD_DIR"

[Instance0]
ShowOSD = false

[Instance0.Window0]
Enabled = true
Width = 512
Height = 768
ScreenRotation = 0
ScreenLayout = 1
ScreenSwap = false
ScreenSizing = 0
IntegerScaling = true
EOF
}

write_cfg "$CFG_FILE"
write_cfg "$XDG_CFG_DIR/melonDS.toml"

if [[ -n "$CAPTURE_PATH" ]]; then
    mkdir -p "$(dirname "$CAPTURE_PATH")"
    HOME="$TMP_EMU_HOME" XDG_CONFIG_HOME="$TMP_EMU_HOME/.config" "$MELON_BIN" -b always "$ROM_PATH" >"$EMU_LOG" 2>&1 &
    MPID=$!

    sleep "$WAIT_SECS"
    if ! kill -0 "$MPID" 2>/dev/null; then
        echo "ERROR: melonDS exited before capture; log:" >&2
        cat "$EMU_LOG" >&2 || true
        exit 1
    fi

    WID="$(swift -e '
import CoreGraphics
let opts = CGWindowListOption(arrayLiteral: .optionOnScreenOnly, .excludeDesktopElements)
if let list = CGWindowListCopyWindowInfo(opts, kCGNullWindowID) as? [[String: Any]] {
    for w in list {
        let pid = w[kCGWindowOwnerPID as String] as? Int32 ?? 0
        let layer = w[kCGWindowLayer as String] as? Int ?? -1
        if pid == '"$MPID"' && layer == 0 {
            if let id = w[kCGWindowNumber as String] as? Int {
                print(id)
                break
            }
        }
    }
}
' 2>/dev/null || true)"

    if [[ -z "$WID" ]]; then
        echo "ERROR: could not find melonDS window ID strictly matching PID $MPID; log:" >&2
        cat "$EMU_LOG" >&2 || true
        exit 1
    fi

    if ! screencapture -x -o -l "$WID" "$CAPTURE_PATH"; then
        echo "ERROR: screencapture failed for window $WID (PID $MPID)" >&2
        cat "$EMU_LOG" >&2 || true
        exit 1
    fi
    if [[ ! -s "$CAPTURE_PATH" ]]; then
        echo "ERROR: captured screenshot is missing or empty: $CAPTURE_PATH" >&2
        exit 1
    fi

    cp "$EMU_LOG" "${CAPTURE_PATH%.png}.log" 2>/dev/null || true
else
    HOME="$TMP_EMU_HOME" XDG_CONFIG_HOME="$TMP_EMU_HOME/.config" "$MELON_BIN" -b always "$ROM_PATH"
fi
