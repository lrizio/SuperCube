# SuperCube Build Package

Build your own pocket digital-voice hotspot: a 2 inch ESP32-S3 touch-screen board plus an MMDVM_HS_Hat radio modem.
D-STAR, YSF/FCS, DMR, P25, NXDN and M17, one mode at a time, controlled from the touch screen or a web page.

> **DRAFT.** Items marked **[CONFIRM]** are things the author must fill in or check against the real unit before publishing
> (photos, exact part revisions, anything not yet tried). Nothing here has been invented to fill a gap.

**You need an amateur radio licence to transmit.** Use only frequencies and power you are allowed to use, and connect an
antenna or dummy load before the unit can transmit.

## 0. What has and has not been tested

| Item | Status |
|---|---|
| Waveshare board + hat wiring (TX 43 / RX 44), modem answers | verified on the author's unit (firmware 0.1.12, 2026-12-08) |
| Touch screen, web page, Wi-Fi, battery page, INA219 sensor | working on the author's unit |
| On-air operation per mode (D-STAR, YSF, DMR, P25, NXDN, M17) | **[CONFIRM]** list which modes the author has actually worked on air |
| Modem firmware v1.6.0 written with the author's own tool | done 2026-11-30 (SuperSpotX hat) |
| Modem firmware written with an **ST-Link** (section 4) | **[CONFIRM]** not yet tried by the author: do one pass and tick this |
| M5Stack CoreS3 build (`cores3`) | not recommended: the author's unit switched itself off with the hat attached |
| Transmit power, levels and frequency offset against an instrument | not done: you calibrate the receive offset with your own radio (User Guide) |

You are among the first builders: expect rough edges.

## 1. Parts list

Exact names are given because the firmware is written for these boards. Search for the name; no prices or shop links are given
because they cannot be checked.

| # | Part | For | Need |
|---|---|---|---|
| 1 | **Waveshare ESP32-S3-Touch-LCD-2** (ESP32-S3, 16 MB flash, 8 MB PSRAM, 2 inch 320x240 ST7789, CST816D touch). Revision: **[CONFIRM]** | brain, screen, Wi-Fi | required |
| 2 | **MMDVM_HS_Hat**, single radio, ADF7021, STM32F1, **14.7456 MHz** reference. The author's is printed `rev1.7` with a TCXO (photo in `photos/`) | the radio modem | required |
| 3 | Antenna for 70 cm with an SMA plug that fits the hat, or a dummy load | before any transmit | required |
| 4 | 4 jumper wires, female-female or whatever fits the hat's 40-pin header and the Waveshare header pins. **[CONFIRM]** header type on the board | wiring (section 3) | required |
| 5 | USB-C cable (data, not charge-only) | power and flashing | required |
| 6 | **ST-Link V2** programmer (the common USB stick, or a clone) with 4 Dupont leads | write the modem firmware (section 4) | required once, unless your hat already reports v1.6 or newer |
| 7 | Single-cell 3.7 V lithium battery **with a protection circuit**, plug to fit the board's 2-pin battery connector. **[CONFIRM]** connector type | run without USB | optional |
| 8 | Small switch rated 1 A or more, in the battery's red lead | power switch | optional (needed if you use a battery) |
| 9 | INA219 current-sensor module (0.1 ohm shunt, address 0x40) | measured battery level | optional |
| 10 | 3D-printed case, one of the three files in `case/`: `case small` and `case70mm` hold a battery (section 7) plus **4 x 2 mm x 10 mm self-tapping screws** (any head type) for the back, and 2 more of the same for the slide switch if you fit one | holds board and hat | optional |
| 11 | Windows PC with internet and Python | build and flash | required (macOS/Linux with PlatformIO should work; not tried) |

Free things you also need: a DMR ID (radioid.net, needs your licence) and, for DMR, a login to a network that accepts hotspots.
For D-STAR over DPlus (REF) your callsign must be registered for D-STAR gateway use.

Check your hat: it must be ADF7021, single radio, **14.7456 MHz**. A hat with a different crystal needs a different modem
firmware file: do not use the one in this package on it. Other revisions of the hat may work; only rev1.7 has been used.

**[CONFIRM] photos to add:** the Waveshare board (front and back, header labelled), the finished wiring, the INA219 wiring.

## 2. Before you start: what is where

```
README.md                   start here
SuperCube Build Package.md  this guide
SuperCube User Guide.pdf    how to use it
WIRING.md                   the connections, short form
source/                     firmware (PlatformIO project)
modem_firmware/             MMDVM_HS v1.6.0 .bin for the hat, plus notes
settings_templates/         copies of the blank secrets files
case/                       3D-print files (.3MF)
photos/                     the hat and finished units
```

## 3. Wiring the hat to the board

Switch everything off and unplug USB first. Logic is **3.3 V only**.

| Waveshare board pin | Signal | Hat 40-pin header (Raspberry Pi numbering) |
|---|---|---|
| TX (GPIO 43) | ESP32 transmits | pin 8 (the hat's receive input) |
| RX (GPIO 44) | ESP32 receives | pin 10 (the hat's transmit output) |
| 3V3 | 3.3 V supply | pin 1 (measure it first: it must read 3.3 V) |
| GND | ground | pin 6 |

- The hat has no regulator of its own: it is powered from the board's 3.3 V.
- Leave the hat's **BOOT0 unconnected**.
- If the screen says NO MODEM, swap the two data wires and check the ground.
- **Battery cases only:** desolder the two 10-pin connectors from the underside of the hat (the ones that plug onto an Arduino) to make room for the battery and INA219 (section 7, Case). The shallow no-battery box does not need this.
- **[CONFIRM] photo:** the 40-pin header with pins 1, 6, 8 and 10 marked. On the rev1.7 hat in `photos/` the blue 5-pin
  header at the top edge carries the same signals under the labels printed on the board (5V, 5V, GND, D0, 3V). Check against your
  own board's markings and a meter before powering up.

Optional INA219 and battery wiring: see `WIRING.md`. Read its warning first: on the board header, G sits next to VBAT, which is live.

## 4. Put firmware v1.6 on the hat (ST-Link)

Hats usually ship with older firmware (the author's came with v1.5.2). **M17 needs v1.6 or newer.** The SuperCube cannot write the
modem itself (no BOOT0 wire), so this is done once, with the hat on the bench and **disconnected from the SuperCube board**.

| Item | Value |
|---|---|
| File | `modem_firmware/MMDVM_HS_Hat_v1.6.0_14.7456MHz_183a03f.bin` (54,668 bytes, loads at `0x08000000`) |
| SHA-256 | `8abe0bea0d6f86b80571306b27e9d55189eb44868f9db89820ecfc7749d1c8a9` |
| Version text after writing | `MMDVM_HS_Hat-v1.6.0 20210919 14.7456MHz ADF7021 FW by CA6JAU GitID #183a03f` (the date text is old in the source) |
| Fits | single-radio MMDVM_HS_Hat, 14.7456 MHz only |

Check the file first:

```powershell
Get-FileHash modem_firmware\MMDVM_HS_Hat_v1.6.0_14.7456MHz_183a03f.bin -Algorithm SHA256
```

### 4.1 The programming pads

The hat has a small row of four holes printed **STLink** next to the STM32 (in the photo: right of the TCXO). Left to right
as printed:

| Pad | ST-Link V2 lead |
|---|---|
| GND | GND |
| CLK | SWCLK |
| DIO | SWDIO |
| 3v3 (square pad) | 3.3V |

- Solder a 4-pin header into the pads, or hold pogo pins or header pins in them for the few seconds a write takes.
- The reset line is **not** on these pads, so you cannot connect "under reset". This normally does not matter.
- Check the labels on **your** hat against the photo before connecting. Other revisions may order the pads differently.
- **Power:** the 3.3 V lead powers the hat from the ST-Link. Do **not** also connect the SuperCube board or any other supply
  while the ST-Link is attached.
- Do not connect an antenna to a powered hat for this: it does not transmit unless commanded, but there is no reason to.

### 4.1a The easy way: in the browser

With the wiring above, open <https://lrizio.github.io/SuperCube/modem.html> in Chrome or Edge. It connects to the ST-Link, checks the chip
is an STM32F10x, saves a backup of the hat's firmware, then erases, writes and verifies v1.6.0. On Windows the ST-Link first needs the
WinUSB driver (Zadig; the page explains). **Not yet tried on a hat by the author** **[CONFIRM when done]**. Skip to 4.5 if you use it.
The tools below do the same job.

### 4.2 Install a tool (pick one)

- **STM32CubeProgrammer** (ST, free, Windows/Linux/macOS): graphical and the easiest. Install the ST-Link driver it offers.
- **st-flash** from the `stlink-tools` project (command line). Instructions below use this.
- OpenOCD also works; not described here.

Clone ST-Link V2 sticks usually work. If the tool reports a wrong chip ID or "unknown device", try another cable or ST-Link
before suspecting the hat.

### 4.3 Back up what is there

Do this first so you can go back.

- CubeProgrammer: connect (mode *Normal*, port *SWD*), tab *Read*, address `0x08000000`, size `0x10000`, *Save as* a `.bin`.
- st-flash: `st-flash read backup.bin 0x08000000 0x10000`

`0x10000` (64 KB) covers the 54 KB image. If your chip has more flash, the same command with a larger size backs up the
rest. **[CONFIRM]** the exact commands and chip ID on the author's hat when the first ST-Link pass is done.

If the tool says the chip is **read-protected**, stop: reading and writing are blocked. Removing protection erases the chip.
That is fine for this purpose, but you lose the original firmware, so it is your call.

### 4.4 Write v1.6

CubeProgrammer: tab *Erase & Programming*, file path = the `.bin`, start address `0x08000000`, tick *Verify programming*,
*Start Programming*.

st-flash:

```powershell
st-flash --reset write modem_firmware\MMDVM_HS_Hat_v1.6.0_14.7456MHz_183a03f.bin 0x08000000
```

It verifies after writing. If it fails, repeat: the ST-Link route cannot brick the chip's own ROM bootloader.

### 4.5 Put it back and look

Unplug the ST-Link, wire the hat to the SuperCube (section 3), power on, and open **MENU, MORE, MODEM**. The modem line
should show the v1.6.0 version text above. If it says NO MODEM, see section 8.

### 4.6 If you cannot use an ST-Link

Any tool that loads a `.bin` into an STM32F1 through its serial ROM bootloader works too (BOOT0 held high, for example
`stm32flash` with a USB-serial adapter). That is standard STM32 practice and not tested for this project. The author's own
ESP32 "MMDVM Programmer" is not published.

### 4.7 Rebuilding the modem firmware yourself (optional)

See `modem_firmware/README.md`. Source: <https://github.com/juribeparada/MMDVM_HS> commit
`183a03ff036fff4e4bd7db88d4fa1a62833e5ddb`, GPL v2.

## 5. Build and flash the SuperCube firmware

### 5.0 Quick route: flash the ready-made file (no build tools)

Each GitHub Release has `SuperCube-ws2-v<version>-full.bin`, one file for the Waveshare board (`ws2`) that includes the boot loader,
partition table and firmware. Check it against `SHA256SUMS.txt` from the same release, then:

```powershell
python -m pip install esptool
python -m esptool --chip esp32s3 --port COM5 write_flash 0x0 SuperCube-ws2-v0.1.44-full.bin
```

This one file also overwrites the settings area, so Wi-Fi and your callsign must be entered again. (The web installer, section 5.0a, leaves them alone.) Replace `COM5` with the board's port. If it cannot connect, use the BOOT-hold download mode in 5.2. Afterwards go to section 6 and
**set your callsign first**: the ready-made file knows no callsign (it says N0CALL until you save yours on the web page).
Building it yourself (5.1 and 5.2) gives the same result. **Not yet tested on the author's hardware** **[CONFIRM when done]**.


### 5.0a Quick route in the browser

Open <https://lrizio.github.io/SuperCube/> in Chrome or Edge, plug the board in, click INSTALL. Same firmware, nothing to install.

### 5.1 Prepare

1. Install Python (python.org, tick *Add to PATH*), then in PowerShell: `python -m pip install platformio`
2. Copy the `source` folder to a **short path**, for example `C:\SuperCube` (long paths break the build on Windows).
3. In `C:\SuperCube\include`:
   - **You do not need to edit `config.h`.** Your callsign, DMR ID, locator and position are set on the web page after the first start
     (section 6) and saved in flash, so they survive updates.
   - Copy `secrets.example.h` to `secrets.h` (**needed to build**). Put your Wi-Fi name and password in it. This is only the
     first-boot seed: later networks are managed on the touch screen. 2.4 GHz only.
   - `dmr_secrets.h` is optional: the DMR network can be set on the web page instead (section 6). If you prefer to build it in, copy
     `dmr_secrets.example.h` to `dmr_secrets.h` and fill in your network's host, port and password.
   - Optional: copy `web_secrets.example.h` to `web_secrets.h` to protect the web page with a password.
4. **Never publish `secrets.h`, `dmr_secrets.h` or `web_secrets.h`.**

### 5.2 Build and upload

Connect the board's USB-C and find its port in Device Manager (Ports, COMn). Then, in `C:\SuperCube`:

```powershell
pio run -e ws2 -t upload --upload-port COM5
```

Replace `COM5` with your port. **Always give `-e ws2`**: without it PlatformIO builds the M5Stack CoreS3 version, which is not
the SuperCube.

The first build downloads the toolchain and libraries and takes several minutes.

If the port does not appear or the upload cannot connect, put the board in download mode: hold **BOOT**, tap **RST**, release
**BOOT**, then try again. Press **RST** afterwards to start it.

### 5.3 First start

After a few seconds the screen shows HOME. If it shows NO MODEM, go to section 8.

## 6. First-time set-up

| Setting | Where | Notes |
|---|---|---|
| **Callsign, locator, position** | web page, System tab, **Your station** | **do this first.** Until it is saved the unit identifies as N0CALL and the page shows a red warning. Saving restarts the unit |
| **DMR ID**, DMR ESSID | web page, System tab | your 7-digit DMR ID (radioid.net); needed for DMR only |
| **DMR network** (server, port, password) | web page, System tab, **DMR network** | from your DMR network; needed for DMR only. Saving restarts the unit |
| Wi-Fi | touch screen WIFI page, or `config`/`secrets.h` seed | up to six networks remembered; strongest used |
| No known Wi-Fi | automatic | the unit opens its own network; join it from a phone and open `http://192.168.50.1/` (see User Guide, "Away from home") |
| Web login | web page, System tab | default **admin / admin**: change it at once |
| Device name | web page, System tab | `supercube` becomes `supercube.local`; the WIFI page also shows the IP address |
| Label | web page, System tab | shown by ShackDash and Hotspot Control |
| Frequency, power | RADIO page or web Radio tab | default 434.900 MHz simplex: choose one you may use |
| Receive offset | RADIO, CALIBRATE | hold your radio's PTT while it measures (User Guide) |
| Mode, reflector, talkgroup | MODE, LINK | one mode at a time; changing mode unlinks |

Do not transmit until your callsign is saved. Then: set your radio to the one universal channel (User Guide), link a reflector, and key up with an antenna fitted.

## 7. Optional extras

- **Battery and INA219:** `WIRING.md` and User Guide pages 3 to 5. Check battery polarity with a meter; many are wired the other
  way round. The board has no power button: a switch in the red lead turns it off.
- **DMR callsign lookup:** the firmware shows callsigns for DMR IDs only if a table is flashed to the `dmrdb` partition.
  Without it DMR still works. **[CONFIRM]** either publish a ready `dmrdb.bin` in a release, or document: download
  `DMRIds.dat` from radioid.net, run `python tools/build_dmrdb.py`, then
  `python -m esptool --port COMn write_flash 0x610000 tools/data/dmrdb.bin`.
- **Case (3D print):** three files in `case/`, each a vented box (78 mm wide, 52 mm tall) with a screen opening on the front and a slot
  in the side:

  | File | Outer size (W x H x D) | Use |
  |---|---|---|
  | `case small.3MF` | box plus loose back plate in one file (the 70 mm bounding size includes the plate, so it is not the box depth) | **with internal battery**, the smaller battery. **[CONFIRM]** box depth and battery size |
  | `case70mm.3MF` | 78 x 52 x 65 mm (box, back not included) | **with internal battery**: the **largest** case, for the **largest** battery. The red unit in the photos. Back closed with the four screws below |
  | `case battery.3MF` | 78 x 52 x 51 mm | the shallow box, so presumably **without** a battery. **[CONFIRM]**: the file name says "battery", so rename it or correct this line |

  **Battery versions (`case small` and `case70mm`): desolder the two 10-pin connectors from the underside of the modem hat** (the
  rows that plug it onto an Arduino). This makes room inside the box for the battery and the INA219 current-sensor module. The
  hat is then wired by its pads, as in section 3. The shallow USB-powered box (`case battery.3MF`, no battery) does **not** need this: there is enough room with the connectors fitted. Do it before the hat goes in the box; you
  may prefer to flash the modem (section 4) first. **[CONFIRM]** add a
  photo of the underside of the hat, with the two connectors marked and then removed.

  `case small` and `case70mm` hold the battery (and switch, and INA219 if fitted) inside; use the shallow one for a USB-powered unit.
  **[CONFIRM]** the cell dimensions or capacity each of the two battery cases takes (the 70mm case takes the largest).
  **What the finished units look like** (`photos/finished_*.jpg`, yellow and red prints): the screen sits in a recessed front
  opening; a small slide switch (the battery switch) is let into the top between two black screws; the USB-C cable leaves through the
  slot in the side. The top bar of HOME shows the battery level, or USB while the cable is in. All screws are 2 mm x 10 mm **self-tapping** (any head type); they cut their own thread in the plastic, so do not over-tighten. The back is held on by **four** of them, and the back is the same on all three cases. The slide switch is held by the **two screws beside it**. **[CONFIRM]** which case file
  each photographed unit is, and the slide switch part number and its wiring in the red battery lead.

  Sizes are measured from the files; the back plate of `case small` is laid beside the box in its file. **[CONFIRM]** from the printed parts: which file fits board, hat and battery, which is the
  one you use, material and print settings, orientation, supports, and a photo of the finished case. Print a
  test piece before committing to the long print. Leave room for the antenna connector and USB-C.

## 8. Troubleshooting

| Symptom | Check |
|---|---|
| Upload cannot connect | different USB cable (data), BOOT-hold download mode (5.2), close any serial monitor |
| Build fails on the first run | short path (5.1), internet access, run the command again |
| Built for the wrong board | you left out `-e ws2` |
| NO MODEM on screen | swap TX and RX wires; ground; hat powered from board 3V3 reading 3.3 V; BOOT0 not connected; hat's firmware written for 14.7456 MHz |
| Modem version text wrong or old | redo section 4 |
| ST-Link cannot see the chip | pad labels and order, solid contact, 3.3 V present at the 3v3 pad, try another ST-Link or cable, hat disconnected from the SuperCube |
| ST-Link says read-protected | see 4.3 |
| No Wi-Fi | 2.4 GHz network only; `secrets.h` correct; use the setup network (User Guide) |
| Forgot web login | send the letter `W` on the USB serial port: it returns to admin / admin **[CONFIRM] same on SuperCube firmware** |
| Unit switches off or restarts on battery | battery without protection or too small, poor lead or switch, see User Guide |

## 9. Licence and disclaimer

GNU GPL version 2 (see `LICENSE`). Parts derive from G4KLX MMDVM and MMDVM_HS. Reflector lists come from the Pi-Star host files and
this project is not affiliated with them. A personal project shared as it is, with **no warranty**. You use it at your own risk:
that includes damage to boards, modems, batteries or radios. Lithium batteries can catch fire if wired wrongly or short-circuited.
