#!/bin/sh
# Build and run the host logic tests and the 240x240 PNG previews.
set -eu
cd "$(dirname "$0")/../.."
g++ -std=c++17 -O2 -Wall -Wextra -Werror -I firmware/src/logic \
  firmware/host/test_logic.cpp \
  firmware/src/logic/london.cpp \
  firmware/src/logic/usage.cpp \
  firmware/src/logic/remote.cpp \
  firmware/src/logic/night.cpp \
  firmware/src/logic/sha256.cpp \
  -o /tmp/usage_logic_test
/tmp/usage_logic_test usage.example.json

g++ -std=c++17 -O2 -Wall -Wextra -Werror -I firmware/src/logic -I firmware/host \
  firmware/host/preview.cpp \
  firmware/host/png.cpp \
  firmware/src/logic/london.cpp \
  firmware/src/logic/usage.cpp \
  firmware/src/logic/font.cpp \
  firmware/src/logic/render.cpp \
  -o /tmp/usage_preview
mkdir -p firmware/previews
/tmp/usage_preview firmware/previews

python3 - << 'PY'
import struct, sys, zlib, pathlib
root = pathlib.Path("firmware/previews")
names = [
    "screen_82.png", "screen_100.png", "screen_30.png", "screen_07.png",
    "screen_stale.png",     "screen_no_data.png",
    "screen_overnight.png",
    "screen_used_13.png", "screen_used_65.png", "screen_used_90.png",
]
for name in names:
    data = (root / name).read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", name
    length, kind = struct.unpack(">I4s", data[8:16])
    assert kind == b"IHDR" and length == 13, name
    w, h, depth, color = struct.unpack(">IIBB", data[16:26])
    assert (w, h, depth, color) == (240, 240, 8, 2), (name, w, h, depth, color)
    # Inflate every IDAT to prove the file is a real PNG.
    pos = 8
    idat = b""
    while pos + 8 <= len(data):
        n, typ = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + n]
        if typ == b"IDAT":
            idat += chunk
        pos += 12 + n
        if typ == b"IEND":
            break
    raw = zlib.decompress(idat)
    assert len(raw) == 240 * (1 + 240 * 3), name
print("png files ok")
PY

python3 firmware/tools/check_c2_image.py --source
if [ -f firmware/.pio/build/esp32c2/firmware.bin ]; then
  python3 firmware/tools/check_c2_image.py firmware/.pio/build/esp32c2/firmware.bin
fi
