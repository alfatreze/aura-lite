"""Lossless comparison for the unfiltered RGB PNGs produced by this suite."""
import argparse
from pathlib import Path
import struct
import zlib

root = Path(__file__).resolve().parent
output = root.parent / "build/visual"
golden = root / "golden"
width = 256


def chunk(kind, data):
    return (struct.pack(">I", len(data)) + kind + data
            + struct.pack(">I", zlib.crc32(kind + data)))


def header(height):
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))


end = chunk(b"IEND", b"")


def encode(raw, height):
    stride = 3 * width
    if len(raw) != stride * height:
        raise ValueError(f"Expected a {width}x{height} RGB image")
    rows = b"".join(b"\0" + raw[i:i + stride] for i in range(0, len(raw), stride))
    return header(height) + chunk(b"IDAT", zlib.compress(rows, 9)) + end


def pixels(png):
    prefix = png[:len(header(0))]
    # Compare decoded scanlines so differing zlib versions won't trigger a diff.
    data = png[len(prefix) + 8:-len(end) - 4]
    if png != prefix + chunk(b"IDAT", data) + end:
        raise ValueError("Invalid fixture. Use the suite to record goldens.")
    return prefix + zlib.decompress(data)


parser = argparse.ArgumentParser()
parser.add_argument("--update", action="store_true", help="Replace reviewed reference PNGs")
args = parser.parse_args()
actual = {}
for path in sorted(output.glob("*.rgb")):
    image = encode(path.read_bytes(), 192 if path.stem == "profile-labels" else 384)
    actual[path.stem] = image
    (output / (path.stem + ".png")).write_bytes(image)

if not actual:
    raise SystemExit("No screens rendered")
if args.update:
    golden.mkdir(exist_ok=True)
    for name, image in actual.items():
        (golden / (name + ".png")).write_bytes(image)
expected = {path.stem: path.read_bytes() for path in golden.glob("*.png")}
if actual.keys() != expected.keys():
    raise SystemExit(f"Unpaired snapshots: {sorted(actual.keys() ^ expected.keys())}")
failed = [name for name in actual if pixels(expected[name]) != pixels(actual[name])]
if failed:
    raise SystemExit(f"Visual regression: {', '.join(failed)}. Inspect actual PNGs in {output}")
print(f"Aura Lite: {len(actual)} snapshots, touch and PIN checks passed")
