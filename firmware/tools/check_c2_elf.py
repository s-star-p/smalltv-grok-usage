#!/usr/bin/env python3
"""Fail if the ESP32-C2 app was not built for this chip.

The crystal must be 26 MHz, the console 115200, and the ELF RV32IMC.
ESP32-C2 has no atomic or floating-point instructions. amoadd.w is the
crash at MEPC 0x4201d6e2 on the 26 MHz SDC2.
"""

import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".pio" / "build" / "esp32c2"
ELF = BUILD / "firmware.elf"
TOOL = Path.home() / ".platformio" / "tools" / "toolchain-riscv32-esp" / "bin"


def read_configs():
    paths = [
        ROOT / "sdkconfig.esp32c2",
        BUILD / "sdkconfig",
        BUILD / "config" / "sdkconfig",
        BUILD / "bootloader" / "sdkconfig",
        BUILD / "bootloader" / "config" / "sdkconfig",
    ]
    found = []
    for path in paths:
        if path.is_file():
            found.append((path, path.read_text(errors="replace")))
    # Also pick up any sdkconfig the IDF build dropped under the env.
    for path in BUILD.rglob("sdkconfig"):
        if path.is_file() and all(path != got for got, _ in found):
            found.append((path, path.read_text(errors="replace")))
    return found


def require(text, needle, label):
    if needle not in text:
        sys.exit(f"{label} is missing {needle}")


def main():
    if not ELF.is_file():
        sys.exit(f"missing {ELF}")
    readelf = TOOL / "riscv32-esp-elf-readelf"
    objdump = TOOL / "riscv32-esp-elf-objdump"
    arch = subprocess.check_output([str(readelf), "-A", str(ELF)], text=True)
    print(arch)
    for bad_arch in ("zaamo", "a2p1", "f2p2", "d2p2", "_a2p"):
        if bad_arch in arch:
            sys.exit(f"ELF arch includes {bad_arch}; ESP32-C2 is RV32IMC")
    if "rv32i" not in arch:
        sys.exit("ELF is not RISC-V")
    dump = subprocess.check_output([str(objdump), "-d", str(ELF)], text=True, errors="replace")
    bad = [w for w in ("amoadd", "amoswap", "amoxor", "amoand", "amoor", "\tlr.w", "\tsc.w") if w in dump]
    if bad:
        sys.exit("ELF contains atomic instructions " + ", ".join(bad))
    clk = subprocess.check_output(
        [str(objdump), "-d", "--disassemble=esp_clk_init", str(ELF)], text=True, errors="replace"
    )
    if "li\ta5,26" not in clk and "li a5,26" not in clk:
        sys.exit("esp_clk_init does not compare the crystal against 26 MHz:\n" + clk[:500])
    print("esp_clk_init expects 26 MHz")

    configs = read_configs()
    if not configs:
        sys.exit("no sdkconfig written by the esp32c2 build")
    app = None
    boot = None
    for path, text in configs:
        print(f"sdkconfig {path}")
        if "bootloader" in path.parts:
            boot = (path, text)
        elif path.name == "sdkconfig.esp32c2":
            app = (path, text)
    if app is None:
        sys.exit("app sdkconfig.esp32c2 not found")
    checked = [("app", app)]
    if boot is not None:
        checked.append(("bootloader", boot))
    else:
        print("bootloader sdkconfig is not in the app build tree; check the bootloader image separately")
    for label, (_, text) in checked:
        require(text, "CONFIG_XTAL_FREQ_26=y", label)
        require(text, "CONFIG_XTAL_FREQ=26", label)
        if "CONFIG_XTAL_FREQ_40=y" in text:
            sys.exit(f"{label} sdkconfig selects a 40 MHz crystal")
        require(text, "CONFIG_ESP_CONSOLE_UART_BAUDRATE=115200", label)
        for flash in (
            "CONFIG_ESPTOOLPY_FLASHMODE_DIO=y",
            "CONFIG_ESPTOOLPY_FLASHFREQ_60M=y",
            "CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y",
        ):
            require(text, flash, label)
    if "CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH=y" in app[1]:
        sys.exit("app sdkconfig still writes core dumps to flash")
    require(app[1], "CONFIG_ESP_COREDUMP_ENABLE_TO_NONE=y", "app")
    print("c2 elf ok")


if __name__ == "__main__":
    main()
