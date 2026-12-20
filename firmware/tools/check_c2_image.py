#!/usr/bin/env python3
"""Reject an ESP32-C2 app image the SDC2 bootloader would refuse to boot.

The 1.0.7 image that the cube rejected had min_efuse_blk_rev 99. A working
image, including every build from 1.0.1 through 1.0.6, has min 0, max 99 and
MMU page size 16 (64 KB), stored as the bytes 00 00 63 00 10. This check
parses the app descriptor and the image header, asks esptool whether the
checksum is valid, and compares the boot-critical fields with the 1.0.6 app
image when that file is available.

Also locks the OTA, setup, log and clock-sync functions in net.cpp to their
known-good text (1.0.6; run_setup_portal re-locked after its field labels
were made generic for public and private repos). Those functions are how a cube with no serial wires accepts the
next image.
"""

import argparse
import hashlib
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NET = ROOT / "src" / "net.cpp"
SLOT = 0x180000
APP_DESC_MAGIC = 0xABCD5432
IMAGE_MAGIC = 0xE9
CHECKSUM_MAGIC = 0xEF
# <II 8s 32s 32s 16s 16s 32s 32s H H B 3s 72s
APP_DESC_FMT = "<II8s32s32s16s16s32s32sHHB3s72s"
HEADER_FMT = "<BBBBI"
EXT_FMT = "<BBBBHBHH4sB"
SEG_FMT = "<II"

# SHA-256 of the function text in 1.0.6 (43c83bcc). A change here changes
# how the cube joins Wi-Fi, opens setup, or accepts an upload.
NET_FUNCTION_SHA256 = {
    "handle_update_done": "baec94689e00938f3d00d0eb7d2b31c21d6e89b7147a30d6a5315bd4002d2be1",
    "handle_update_body": "2b550b7f879d9044be3ed1714ca4aa86805033fbcf3387b3382a19b61623120c",
    "handle_log": "e121a4047358ee0939cd22e16d70ac43b254f7896c1c5e3f08452c59f7f9aef5",
    "services_start": "6d8d1e11f126aca12032fbc7bf0566c13dce999a63bdc567517be69a348dc086",
    "wifi_hold_setup_ap": "eeb0867ee8077f9f997e72400c7368604b85fa7ca39c472fd55fbd04888c8a61",
    "run_setup_portal": "7fff4f0343804495beb6155dba9a7ce501f9917cb9ea1313daf070e715773103",
    "sync_clock": "77eed16d915f708706ad8a7c8b989d9b61b924a9a1c8dabc3e24eae762765960",
}

REFERENCE_CANDIDATES = [
    Path("/tmp/wt-flash/bin/ota/smalltv-usage_V1.0.6.app.bin"),
    Path("/tmp/smalltv-usage_V1.0.6.app.bin"),
]


def fail(message):
    print("c2 image check failed:", message, file=sys.stderr)
    sys.exit(1)


def cstring(raw):
    return raw.split(b"\0", 1)[0].decode("latin1")


def align_forward(pos):
    return pos + ((16 - 1) - (pos % 16))


def xor_checksum(chunks):
    state = CHECKSUM_MAGIC
    for chunk in chunks:
        for byte in chunk:
            state ^= byte
    return state


def parse_image(path):
    data = Path(path).read_bytes()
    if len(data) < 24 + 8 + 256:
        fail(f"{path} is too small to be an app image")
    magic, segments, flash_mode, flash_size_freq, entry = struct.unpack_from(HEADER_FMT, data, 0)
    if magic != IMAGE_MAGIC:
        fail(f"{path} image magic is 0x{magic:02x}, expected 0xE9")
    ext = struct.unpack_from(EXT_FMT, data, 8)
    wp_pin, drv0, drv1, drv2, chip_id, min_rev, min_rev_full, max_rev_full, _pad, append = ext
    if append not in (0, 1):
        fail(f"{path} append-digest flag is {append}")
    pos = 24
    segs = []
    payloads = []
    for _ in range(segments):
        if pos + 8 > len(data):
            fail(f"{path} segment header runs past the file")
        addr, length = struct.unpack_from(SEG_FMT, data, pos)
        pos += 8
        if pos + length > len(data):
            fail(f"{path} segment at 0x{addr:x} runs past the file")
        payload = data[pos:pos + length]
        segs.append({"addr": addr, "length": length, "file_off": pos})
        payloads.append(payload)
        pos += length
    checksum_at = align_forward(pos)
    if checksum_at >= len(data):
        fail(f"{path} has no checksum byte")
    stored = data[checksum_at]
    calculated = xor_checksum(payloads)
    image_end = checksum_at + 1
    digest = b""
    digest_ok = None
    if append:
        if image_end + 32 > len(data):
            fail(f"{path} claims an appended SHA-256 that is not there")
        digest = data[image_end:image_end + 32]
        digest_ok = hashlib.sha256(data[:image_end]).digest() == digest
        image_end += 32
    desc = None
    for seg in segs:
        blob = data[seg["file_off"]:seg["file_off"] + seg["length"]]
        at = blob.find(struct.pack("<I", APP_DESC_MAGIC))
        if at >= 0 and at + 256 <= len(blob):
            fields = struct.unpack_from(APP_DESC_FMT, blob, at)
            desc = {
                "offset": seg["file_off"] + at,
                "magic": fields[0],
                "secure_version": fields[1],
                "reserv1": fields[2],
                "version": cstring(fields[3]),
                "project_name": cstring(fields[4]),
                "time": cstring(fields[5]),
                "date": cstring(fields[6]),
                "idf_ver": cstring(fields[7]),
                "elf_sha256": fields[8],
                "min_efuse_blk_rev": fields[9],
                "max_efuse_blk_rev": fields[10],
                "mmu_page_size": fields[11],
                "reserv3": fields[12],
                "reserv2": fields[13],
                "tail": blob[at + 176:at + 182],
            }
            break
    if desc is None:
        fail(f"{path} has no esp_app_desc magic")
    return {
        "path": str(path),
        "size": len(data),
        "segments_n": segments,
        "flash_mode": flash_mode,
        "flash_size_freq": flash_size_freq,
        "entry": entry,
        "wp_pin": wp_pin,
        "drv": (drv0, drv1, drv2),
        "chip_id": chip_id,
        "min_rev": min_rev,
        "min_rev_full": min_rev_full,
        "max_rev_full": max_rev_full,
        "append_digest": append,
        "checksum": stored,
        "checksum_calculated": calculated,
        "checksum_ok": stored == calculated,
        "digest": digest,
        "digest_ok": digest_ok,
        "image_end": image_end,
        "segs": segs,
        "desc": desc,
        "header": data[:24],
    }


def require_bootable(image):
    desc = image["desc"]
    if desc["magic"] != APP_DESC_MAGIC:
        fail("app descriptor magic is wrong")
    if desc["min_efuse_blk_rev"] != 0 or desc["max_efuse_blk_rev"] != 99 or desc["mmu_page_size"] != 16:
        fail(
            "efuse/mmu bytes %s (min %d, max %d, mmu %d); "
            "the SDC2 accepts only 00 00 63 00 10 (min 0, max 99, mmu 16)"
            % (
                desc["tail"].hex(),
                desc["min_efuse_blk_rev"],
                desc["max_efuse_blk_rev"],
                desc["mmu_page_size"],
            )
        )
    if image["chip_id"] != 12:
        fail(f"chip id is {image['chip_id']}, expected 12")
    if not image["checksum_ok"]:
        fail(
            "checksum byte 0x%02x does not match calculated 0x%02x"
            % (image["checksum"], image["checksum_calculated"])
        )
    if image["append_digest"] and image["digest_ok"] is not True:
        fail("appended SHA-256 does not match the image bytes")
    if image["size"] > SLOT:
        fail(f"image is {image['size']} bytes, larger than the 0x180000 OTA slot")
    if image["flash_mode"] != 0x02 or image["flash_size_freq"] != 0x2F:
        fail(
            "flash mode/size byte is 0x%02x/0x%02x, expected DIO 60 MHz 4 MB (0x02/0x2f)"
            % (image["flash_mode"], image["flash_size_freq"])
        )
    if not (0x40380000 <= image["entry"] < 0x40390000):
        fail(f"entry point 0x{image['entry']:08x} is outside C2 IRAM")


def show(value):
    if isinstance(value, int) and not isinstance(value, bool):
        return f"0x{value:x}" if value > 9 else str(value)
    if isinstance(value, tuple) and value and all(isinstance(item, int) for item in value):
        return "(" + ", ".join(show(item) for item in value) + ")"
    return repr(value)


def compare(candidate, reference):
    """Fail when a boot-critical field differs. Lengths and the version strings may differ."""
    problems = []
    report = []
    header_fields = (
        "segments_n",
        "flash_mode",
        "flash_size_freq",
        "entry",
        "wp_pin",
        "drv",
        "chip_id",
        "min_rev",
        "min_rev_full",
        "max_rev_full",
        "append_digest",
    )
    for name in header_fields:
        left, right = candidate[name], reference[name]
        same = left == right
        report.append(
            f"header {name}: {show(left)} vs 1.0.6 {show(right)}{'  DIFFERS' if not same else ''}"
        )
        if not same:
            problems.append(name)
    # Load addresses of the mapped regions are fixed by the linker script.
    # The second IRAM chunk starts wherever the first IRAM chunk ends, so its
    # address moves when the IRAM size moves. Lengths move with the code.
    fixed_addrs = {0x3C0F0020, 0x3FCACF80, 0x40380000, 0x42000020}
    cand_addrs = {seg["addr"] for seg in candidate["segs"]}
    ref_addrs = {seg["addr"] for seg in reference["segs"]}
    for addr in sorted(fixed_addrs):
        if (addr in cand_addrs) != (addr in ref_addrs):
            problems.append(f"segment load 0x{addr:08x}")
    for seg_c, seg_r in zip(candidate["segs"], reference["segs"]):
        mark = ""
        if seg_c["addr"] != seg_r["addr"] or seg_c["length"] != seg_r["length"]:
            mark = "  DIFFERS"
        report.append(
            f"segment load 0x{seg_c['addr']:08x} len 0x{seg_c['length']:x} "
            f"vs 1.0.6 load 0x{seg_r['addr']:08x} len 0x{seg_r['length']:x}{mark}"
        )
    ignored = {"version", "time", "date", "elf_sha256", "offset", "tail"}
    for name in reference["desc"]:
        if name in ignored:
            report.append(f"desc {name}: {candidate['desc'][name]!r} (not compared)")
            continue
        left, right = candidate["desc"][name], reference["desc"][name]
        same = left == right
        shown = left.hex() if isinstance(left, (bytes, bytearray)) else show(left)
        other = right.hex() if isinstance(right, (bytes, bytearray)) else show(right)
        report.append(f"desc {name}: {shown} vs 1.0.6 {other}{'  DIFFERS' if not same else ''}")
        if not same:
            problems.append(f"desc {name}")
    print("comparison with", reference["path"])
    for line in report:
        print(" ", line)
    if problems:
        fail("differs from 1.0.6 in " + ", ".join(problems))


def esptool_commands(path):
    pythons = [sys.executable]
    penv = Path.home() / ".platformio" / "penv" / "bin" / "python"
    if penv.is_file():
        pythons.append(str(penv))
    # Prefer an esptool that prints "Chip ID". The v5 tree stays on disk
    # after another PlatformIO platform replaces the default tool.
    env_commands = []
    packages = Path.home() / ".platformio" / "packages"
    if packages.is_dir():
        for init in packages.glob("tool-esptoolpy*/esptool/__init__.py"):
            text = init.read_text(errors="replace")
            if "image-info" not in text:
                continue
            for python in pythons:
                env_commands.append(
                    (
                        {"PYTHONPATH": str(init.parent.parent)},
                        [python, "-m", "esptool", "--chip", "esp32c2", "image-info", str(path)],
                    )
                )
    commands = []
    for python in pythons:
        commands.append(({}, [python, "-m", "esptool", "--chip", "esp32c2", "image-info", str(path)]))
        commands.append(({}, [python, "-m", "esptool", "--chip", "esp32c2", "image_info", str(path)]))
    if packages.is_dir():
        for script in packages.glob("tool-esptoolpy*/esptool.py"):
            for python in pythons:
                commands.append(
                    ({}, [python, str(script), "--chip", "esp32c2", "image-info", str(path)])
                )
                commands.append(
                    ({}, [python, str(script), "--chip", "esp32c2", "image_info", str(path)])
                )
    return env_commands + commands


def run_esptool(path):
    last = ""
    for extra_env, cmd in esptool_commands(path):
        try:
            env = os.environ.copy()
            env.update(extra_env)
            done = subprocess.run(cmd, text=True, capture_output=True, env=env)
        except OSError as exc:
            last = str(exc)
            continue
        text = (done.stdout or "") + (done.stderr or "")
        if done.returncode != 0 and (
            "invalid choice" in text or "No module named" in text or "ModuleNotFoundError" in text
        ):
            last = text
            continue
        if done.returncode != 0:
            last = text
            continue
        if "valid" not in text.lower():
            last = text
            continue
        if re.search(r"Chip ID:\s*(?!12\b)\d+", text):
            fail("esptool chip id is not 12:\n" + text[-2000:])
        if "Chip ID:" not in text and "ESP32-C2" not in text and "esp32c2" not in text.lower():
            # image_info with --chip esp32c2 still proves the tool accepted this chip.
            if "--chip" not in cmd and "esp32c2" not in cmd:
                last = text
                continue
        print(text.strip())
        if "Chip ID: 12" not in text:
            print("esptool accepted --chip esp32c2 and a valid checksum; chip id 12 is in the image header")
        return
    fail("could not run esptool image-info or image_info: " + last[-500:])


def function_text(source, name):
    lines = source.splitlines(True)
    for index, line in enumerate(lines):
        if re.match(rf"^(?:void|bool|int|size_t) {name}\(", line):
            end = index + 1
            while end < len(lines) and not re.match(r"^(?:void|bool|int|size_t) \w+\(", lines[end]):
                end += 1
            return "".join(lines[index:end])
    fail(f"net.cpp has no {name}")


def check_source():
    source = NET.read_text()
    if 'name=firmware' not in source or 'action=/update' not in source:
        fail("the LAN page no longer posts the firmware file to /update")
    if "authenticate" in source or "requestAuthentication" in source:
        fail("net.cpp asks for authentication; /update must stay open")
    if 'g_server.on("/update"' not in source or "handle_update_body" not in source:
        fail("the /update route is missing")
    if "Update.begin" not in source or "Update.write" not in source or "Update.end(true)" not in source:
        fail("the upload handler no longer calls Update.begin/write/end")
    if 'g_server.on("/fetch"' not in source or 'g_server.on("/log"' not in source:
        fail("/fetch or /log is missing")
    for name, digest in NET_FUNCTION_SHA256.items():
        got = hashlib.sha256(function_text(source, name).encode()).hexdigest()
        if got != digest:
            fail(f"{name} no longer matches the 1.0.6 source")
    print("ota source ok: update, log, fetch, setup and ntp match 1.0.6")


def find_reference(explicit):
    if explicit:
        path = Path(explicit)
        if not path.is_file():
            fail(f"reference image is missing: {path}")
        return path
    for path in REFERENCE_CANDIDATES:
        if path.is_file():
            return path
    return None


def check_image(path, reference):
    image = parse_image(path)
    desc = image["desc"]
    print(
        f"{path}: {image['size']} bytes, chip {image['chip_id']}, "
        f"entry 0x{image['entry']:08x}, checksum 0x{image['checksum']:02x} "
        f"({'valid' if image['checksum_ok'] else 'INVALID'}), "
        f"efuse/mmu {desc['tail'].hex()} "
        f"(min {desc['min_efuse_blk_rev']}, max {desc['max_efuse_blk_rev']}, mmu {desc['mmu_page_size']}), "
        f"version {desc['version']!r}"
    )
    require_bootable(image)
    run_esptool(path)
    ref_path = find_reference(reference)
    if ref_path is None:
        print("no 1.0.6 image found; compared the absolute boot fields only")
    else:
        compare(image, parse_image(ref_path))
    print("c2 image ok")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("image", nargs="?")
    parser.add_argument("--reference")
    parser.add_argument("--source", action="store_true")
    args = parser.parse_args()
    if args.source or not args.image:
        check_source()
    if args.image:
        check_image(args.image, args.reference)
    elif not args.source:
        fail("pass an app image, or --source")


if __name__ == "__main__":
    main()
