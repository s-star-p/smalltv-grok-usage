#!/usr/bin/env python3
"""Name the ESP32-C2 app image and merge a UART factory image.

The app file is what a stock /update_ota form would be given. The factory
file is bootloader + partition table + otadata + app, written at 0x0.
"""

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".pio" / "build" / "esp32c2"
PACKAGES = Path.home() / ".platformio" / "packages"
APP_NAME = "SDC2_smalltv-usage_V1.0.bin"
FACTORY_NAME = "SDC2_smalltv-usage_V1.0.factory.bin"
OUR_SLOT = 0x180000
# Stock SDC2 updater: two 768 KB app slots (smalltv-mod issue #173).
STOCK_OTA_SLOT = 768 * 1024


def find_boot_app0():
    matches = [
        p
        for p in PACKAGES.rglob("boot_app0.bin")
        if "espressif8266" not in str(p)
    ]
    if not matches:
        sys.exit(f"could not find boot_app0.bin under {PACKAGES}")
    return matches[0]


def esptool_cmd():
    penv = Path.home() / ".platformio" / "penv" / "bin" / "python"
    if penv.is_file():
        return [str(penv), "-m", "esptool"]
    tool = PACKAGES / "tool-esptoolpy" / "esptool.py"
    if tool.is_file():
        return [sys.executable, str(tool)]
    sys.exit("esptool with ESP32-C2 support was not found")


def xtal_is_26(path):
    if not path.is_file():
        return False
    text = path.read_text(errors="replace")
    return "CONFIG_XTAL_FREQ_26=y" in text and "CONFIG_XTAL_FREQ=26" in text


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "dist"
    out.mkdir(parents=True, exist_ok=True)
    app = BUILD / "firmware.bin"
    boot = BUILD / "bootloader.bin"
    part = BUILD / "partitions.bin"
    for path in (app, boot, part):
        if not path.is_file() or path.stat().st_size == 0:
            sys.exit(f"missing {path}; build the esp32c2 env first")

    sdkconfigs = [
        BUILD / "config" / "sdkconfig",
        BUILD / "sdkconfig",
        BUILD / "bootloader" / "config" / "sdkconfig",
        BUILD / "bootloader" / "sdkconfig",
        ROOT / "sdkconfig.esp32c2",
        ROOT / "sdkconfig.defaults",
    ]
    found = [p for p in sdkconfigs if xtal_is_26(p)]
    if not found:
        present = [str(p) for p in sdkconfigs if p.is_file()]
        sys.exit("CONFIG_XTAL_FREQ_26 was not set in the build sdkconfig: " + ", ".join(present))
    print("26 MHz crystal confirmed in", found[0])

    app_out = out / APP_NAME
    factory_out = out / FACTORY_NAME
    shutil.copyfile(app, app_out)
    boot_app0 = find_boot_app0()
    cmd = esptool_cmd() + [
        "--chip",
        "esp32c2",
        "merge-bin",
        "-o",
        str(factory_out),
        "--flash-mode",
        "dio",
        "--flash-freq",
        "60m",
        "--flash-size",
        "4MB",
        "0x0",
        str(boot),
        "0x8000",
        str(part),
        "0xe000",
        str(boot_app0),
        "0x10000",
        str(app),
    ]
    print(" ".join(cmd))
    subprocess.check_call(cmd)
    info = subprocess.check_output(
        esptool_cmd() + ["--chip", "esp32c2", "image-info", str(app_out)],
        text=True,
    )
    print(info)
    if "Chip ID: 12" not in info:
        sys.exit("app image chip id is not 12 (ESP32-C2)")

    app_size = app_out.stat().st_size
    print(f"app {app_size} bytes")
    print(f"our ota slot {OUR_SLOT} bytes, free {OUR_SLOT - app_size}")
    over = app_size - STOCK_OTA_SLOT
    print(f"stock SDC2 OTA slot {STOCK_OTA_SLOT} bytes; app is {over} bytes over it")
    print(f"factory image {factory_out.stat().st_size} bytes -> {factory_out}")
    print(f"app image -> {app_out}")
    if app_size > OUR_SLOT:
        sys.exit("app image does not fit the OTA slot")
    if not factory_out.is_file() or factory_out.stat().st_size < app_size:
        sys.exit("factory image was not written")


if __name__ == "__main__":
    main()
