# MMDVM_HS v1.6.0 for the single-radio MMDVM_HS_Hat (14.7456 MHz)

Written for the SuperCube build, but it is a stock MMDVM_HS build for this hat.

- File: `MMDVM_HS_Hat_v1.6.0_14.7456MHz_183a03f.bin` (54,668 bytes, starts at `0x08000000`)
- SHA-256: `8abe0bea0d6f86b80571306b27e9d55189eb44868f9db89820ecfc7749d1c8a9`
- Version text: `MMDVM_HS_Hat-v1.6.0 20210919 14.7456MHz ADF7021 FW by CA6JAU GitID #183a03f` (the date text is old in the source)
- Fits: single-radio MMDVM_HS_Hat with a **14.7456 MHz** reference only. Do not use it on another board or crystal.
- Built 2026-11-28 and written to a hat that reports v1.6.0. On-air tests, M17 included: **[CONFIRM]**.

## Installing it

Use an ST-Link on the hat's STLink pads (GND, CLK, DIO, 3v3). Step by step: `../SuperCube Build Package.md`, section 4. Back up first.
The SuperCube cannot write the modem itself (BOOT0 is deliberately not wired).

## Source and rebuild

Source: <https://github.com/juribeparada/MMDVM_HS> commit `183a03ff036fff4e4bd7db88d4fa1a62833e5ddb` (2026-11-23), with its
`STM32F10X_Lib` submodule (`1debc230`). The only change is `configs/MMDVM_HS_Hat.h` copied over `Config.h`. GPL v2.

Rebuild, in Git Bash:

```sh
git clone https://github.com/juribeparada/MMDVM_HS.git MMDVM_HS
git -C MMDVM_HS checkout 183a03ff036fff4e4bd7db88d4fa1a62833e5ddb
git -C MMDVM_HS submodule update --init
cp MMDVM_HS/configs/MMDVM_HS_Hat.h MMDVM_HS/Config.h
```

then build with the project's `build.sh` or Makefile and the `arm-none-eabi-gcc` 7-2017q4 toolchain. The result is
`MMDVM_HS/bin/mmdvm_f1.bin`. A second build of the same source on 2026-11-28 gave an identical file. The clone steps above have
not been re-run from a clean folder, and the author's `build.sh` was not copied because it holds PC paths: **[CONFIRM]**
re-run once and fix this recipe.
