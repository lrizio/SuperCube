# SuperCube

A pocket digital-voice hotspot with no Raspberry Pi: a **Waveshare ESP32-S3-Touch-LCD-2** (2 inch touch screen) drives an
**MMDVM_HS_Hat** radio modem, with Wi-Fi and a web page. D-STAR, YSF/FCS, DMR, P25, NXDN and M17, one mode at a time.
Optional: a lithium battery, and an INA219 sensor that shows battery volts, mA and watts.

Firmware version 0.1.43. On the web page (System tab) you can type a **label** for the hotspot; apps such as
[ShackDash](https://github.com/lrizio/ShackDash) and [Hotspot Control](https://github.com/lrizio/HotspotControl) show it with the hotspot name,
or the linked reflector while it is blank.

## What is here

| File | What it is |
|---|---|
| [`SuperCube Build Package.md`](SuperCube%20Build%20Package.md) | **start here to build one**: parts, wiring, writing the modem firmware with an ST-Link, build and flash, first set-up, case, troubleshooting |
| `SuperCube User Guide.pdf` | every screen, the wiring, battery and current sensor, the web page, troubleshooting |
| `WIRING.md` | the connections |
| `source/` | the firmware (PlatformIO project) |
| `case/` | 3D-print files (.3MF) for three cases, two with room for a battery |
| `modem_firmware/` | MMDVM_HS v1.6.0 for the single-radio MMDVM_HS_Hat (14.7456 MHz), with notes |

## Build and flash (Windows)

1. Install Python, then run `python -m pip install platformio`
2. Copy `source` to a short path, for example `C:\SuperCube`
3. In `include`: copy `secrets.example.h` to `secrets.h`
   (needed to build), and copy `dmr_secrets.example.h` to `dmr_secrets.h` if you will use DMR.
4. Wire the hat (see `WIRING.md`).
5. Plug in the board's USB-C and run `pio run -e ws2 -t upload --upload-port COMn` (the full steps, including the modem firmware, are in the Build Package)
6. Join your Wi-Fi on the touch screen, open `http://supercube.local/`, **enter your callsign, locator and DMR ID** on the System tab ("Your station"), **change the web login** (it starts as admin / admin),
   set your frequency and link a reflector.

The `cores3` build (M5Stack CoreS3) is included but not recommended: the author's unit switched itself off with the modem hat
attached, and that was not resolved.

## Disclaimer

A personal project shared as it is, with **no warranty** of any kind. You use it at your own risk: that includes damage to
boards, modems, batteries or radios. Lithium batteries can catch fire if wired wrongly or short-circuited. You need an amateur
radio licence to transmit, and you are responsible for the frequency and mode you use. Reflector lists come from third-party
sources (the Pi-Star host files) and this project is not affiliated with them. Never publish your `secrets.h` or `dmr_secrets.h`.

## Licence

GNU GPL version 2 (see `LICENSE`). Parts derive from GPL code (G4KLX MMDVM, MMDVM_HS).
