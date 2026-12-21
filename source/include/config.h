// SuperCube pin map and constants: Waveshare ESP32-S3-Touch-LCD-2 + MMDVM hat. See WIRING.md.
#pragma once

#define FW_VERSION      "0.1.43"           // SuperSpotCoreS3 (from SuperSpotX 0.1.18): shown on screen; bump on every change

#if defined(BOARD_WS2)
// Waveshare ESP32-S3-Touch-LCD-2 (the SuperCube): modem on the UART header pins, verified 2026-12-08 (v0.1.12).
// The hat has no regulator of its own: ESP 3V3 -> hat pin 1, GND -> pin 6.
#define PIN_MODEM_TX    43               // ESP32 TX (board "TX") -> hat pin 8
#define PIN_MODEM_RX    44               // ESP32 RX (board "RX") <- hat pin 10
#elif defined(BOARD_CORES3)
// M5Stack CoreS3: the modem hat connects to one of the Grove ports. Pick it with MODEM_PORT ('A', 'B' or 'C'); the CoreS3's own internal I2C
// is on GPIO 11/12, so all three are free. 3.3 V logic. Swap TX and RX if the hat is silent. Port C is M5's UART port.
#ifndef MODEM_PORT
#define MODEM_PORT 'C'     // default: Port C (verified); A also verified
#endif
#if MODEM_PORT == 'A'
#define PIN_MODEM_TX    2                // Port A (red): ESP32 TX -> hat pin 8 (the hat's RX input)
#define PIN_MODEM_RX    1                //               ESP32 RX (board "RX") <- hat pin 10 (the hat's TX output)
#elif MODEM_PORT == 'B'
#define PIN_MODEM_TX    9                // Port B (black)
#define PIN_MODEM_RX    8
#else
#define PIN_MODEM_TX    17               // Port C (blue)
#define PIN_MODEM_RX    18
#endif
#ifdef MODEM_SWAP                        // -DMODEM_SWAP: exchange TX and RX (use when the hat is wired the other way round)
#undef PIN_MODEM_TX
#undef PIN_MODEM_RX
#if MODEM_PORT == 'A'
#define PIN_MODEM_TX 1
#define PIN_MODEM_RX 2
#elif MODEM_PORT == 'B'
#define PIN_MODEM_TX 8
#define PIN_MODEM_RX 9
#else
#define PIN_MODEM_TX 18
#define PIN_MODEM_RX 17
#endif
#endif
#elif defined(BOARD_VIEWE50)
// VIEWE UEDX80480050E-WB-B: modem on free GPIOs 17 (TX) and 18 (RX).
#define PIN_MODEM_TX    17
#define PIN_MODEM_RX    18
#else
// Modem UART on the TF card slot (no SD card is used). 3.3 V logic, no level shifter.
#define PIN_MODEM_TX    11               // ESP32 TX  (TF CMD) -> hat pin 8 (the hat's RX input)
#define PIN_MODEM_RX    13               // ESP32 RX  (TF D0)  <- hat pin 10 (the hat's TX output)
#endif
#define PIN_MODEM_RST   -1               // not wired
#define MODEM_BAUD      115200
// Modem firmware update needs BOOT0 and reset wires, which this board does not have: every TF card line has a 10K pull-UP, so BOOT0
// on one of them could start the hat in its bootloader at power-on. Leave the hat's BOOT0 unconnected.
#define MODEM_BOOT_WIRES 0
#define PIN_MODEM_BOOT0 -1
#define PIN_MODEM_NRST  -1

// RF defaults (changeable later on the touch screen or web page): simplex, RX/TX level 50, TXInvert=1, TXDelay 100 ms.
// Choose a frequency you are licensed and allowed to use.
#define RF_RX_HZ        434900000UL
#define RF_TX_HZ        434900000UL
#define RF_POWER_PCT    50               // default transmit power, percent
#define DSTAR_MODULE    'D'

// ===== DEFAULTS for YOUR details. You can leave these as they are: set your callsign, locator and position on the web page (System tab, "Your station"), and your DMR ID next to it. They are saved in flash and survive updates. =====
// Your DMR ID (from radioid.net) and callsign. The callsign is used on every mode; only calls from this DMR ID go to the DMR network.
#define DMR_OWN_ID      1234567UL        // <-- your 7-digit DMR ID
#define DMR_OWN_CALL    "N0CALL"         // <-- your callsign (up to 7 characters is used on D-STAR)

// Station details sent to a DMR network in the login configuration.
#define DMR_LATITUDE    (0.0)            // <-- decimal degrees, south and west negative
#define DMR_LONGITUDE   (0.0)
#define DMR_LOCATION    "Your town, grid"
#define DMR_DESCRIPTION "Your country"
#define DMR_URL         "https://www.qrz.com/db/N0CALL"
#define FCS_LOCATOR     "AA00AA"         // <-- your 6-character Maidenhead locator, sent to FCS reflectors
