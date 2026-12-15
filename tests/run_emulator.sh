#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MELON_BIN="$ROOT/tools/melonDS/melonDS.app/Contents/MacOS/melonDS"
FIXTURE_DIR="$ROOT/tests/fixtures"
SD_DIR="$FIXTURE_DIR/sdcard"
DLDI_IMG="$FIXTURE_DIR/dldi.img"
CFG_DIR="$HOME/Library/Preferences/melonDS"
CFG_FILE="$CFG_DIR/melonDS.toml"
CFG_BAK="$FIXTURE_DIR/melonDS.toml.bak"

ROM_PATH="$ROOT/LAUNCHER.nds"
CAPTURE_PATH=""
RESET_SD=0
WAIT_SECS=5

while [[ $# -gt 0 ]]; do
    case "$1" in
        --switcher)
            ROM_PATH="/Users/abel.santos/Downloads/DEV PROJECTS/DS Updates/packs/ds_switcher/DS_SWITCHER.nds"
            shift
            ;;
        --reset-sd)
            RESET_SD=1
            shift
            ;;
        --capture)
            CAPTURE_PATH="$2"
            shift 2
            ;;
        --wait)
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

mkdir -p "$CFG_DIR"
if [[ -f "$CFG_FILE" && ! -f "$CFG_BAK" ]]; then
    cp "$CFG_FILE" "$CFG_BAK"
fi

cat > "$CFG_FILE" <<EOF
[Emu]
ConsoleType = 0
ExternalBIOSEnable = false
DirectBoot = true

[DLDI]
Enable = true
ImagePath = "$DLDI_IMG"
ImageSize = 2
ReadOnly = false
FolderSync = true
FolderPath = "$SD_DIR"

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

if [[ -n "$CAPTURE_PATH" ]]; then
    mkdir -p "$(dirname "$CAPTURE_PATH")"
    "$MELON_BIN" -b always "$ROM_PATH" >/tmp/melonds_run.log 2>&1 &
    MPID=$!

    sleep "$WAIT_SECS"

    WID="$(swift -e '
import CoreGraphics
let opts = CGWindowListOption(arrayLiteral: .optionOnScreenOnly, .excludeDesktopElements)
if let list = CGWindowListCopyWindowInfo(opts, kCGNullWindowID) as? [[String: Any]] {
    for w in list {
        let owner = w[kCGWindowOwnerName as String] as? String ?? ""
        let pid = w[kCGWindowOwnerPID as String] as? Int32 ?? 0
        let layer = w[kCGWindowLayer as String] as? Int ?? -1
        if (owner == "melonDS" || pid == '"$MPID"') && layer == 0 {
            if let id = w[kCGWindowNumber as String] as? Int {
                print(id)
                break
            }
        }
    }
}
' 2>/dev/null || true)"

    if [[ -n "$WID" ]]; then
        screencapture -x -o -l "$WID" "$CAPTURE_PATH" 2>/dev/null || echo "Note: macOS Screen Recording TCC blocked window capture; check log for boot verification."
    else
        echo "WARNING: could not find melonDS window ID for PID $MPID; log:" >&2
        cat /tmp/melonds_run.log >&2 || true
        kill -TERM "$MPID" 2>/dev/null || true
        sleep 0.3
        kill -KILL "$MPID" 2>/dev/null || true
        wait "$MPID" 2>/dev/null || true
        exit 1
    fi

    kill -TERM "$MPID" 2>/dev/null || true
    sleep 0.3
    kill -KILL "$MPID" 2>/dev/null || true
    wait "$MPID" 2>/dev/null || true
    cat /tmp/melonds_run.log > "${CAPTURE_PATH%.png}.log" 2>/dev/null || true
else
    "$MELON_BIN" -b always "$ROM_PATH"
fi
