# ESP32-C2 is RV32IMC. The toolchain default is rv32imafdc, whose
# amoadd.w is an illegal instruction on this chip (the LittleFS
# constructor crashed at 0x4201d6e2). Force the matching arch for
# compile and link.
Import("env")

arch = ["-march=rv32imc_zicsr_zifencei", "-mabi=ilp32"]
env.Append(CCFLAGS=arch, LINKFLAGS=arch, ASFLAGS=arch)
