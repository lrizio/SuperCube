# SuperCube wiring

Board: Waveshare ESP32-S3-Touch-LCD-2. Modem: single-radio MMDVM_HS_Hat (14.7456 MHz, ADF7021).

## Modem

| Board pin | Signal | Hat pin (Raspberry Pi 40-pin numbering) |
|---|---|---|
| TX (GPIO 43) | the ESP32 transmits | pin 8 (the hat's receive input) |
| RX (GPIO 44) | the ESP32 receives | pin 10 (the hat's transmit output) |
| 3V3 | 3.3 V supply | pin 1 (measure it first: it must read 3.3 V) |
| GND | ground | pin 6 |

Logic is 3.3 V only. Leave the hat's BOOT0 unconnected. If the screen says NO MODEM, swap the two data wires and check the ground.
Connect an antenna to the hat before anything can transmit.

## INA219 current sensor (optional, address 0x40)

Switch off, unplug USB and unplug the battery first. On the header, G sits next to VBAT, which is live from the battery.

| INA219 | Connect to |
|---|---|
| VCC | header 3V3 (not 5 V) |
| GND | header G |
| SCL | header 47 |
| SDA | header 48 |
| VIN+ | battery side of the cut red battery lead |
| VIN- | board connector side of the cut red battery lead |

## Battery (optional)

One protected 3.7 V lithium cell. **Check the polarity with a meter**: pin 1 of the board's connector is +. Many batteries are sold wired the
other way round. A switch in the red lead turns the unit off; it must be on for the battery to charge.
