// M5Stack CoreS3: 2.0in 320x240 capacitive touch screen (ILI9342C + FT6336U), driven through M5Unified / M5GFX (which also brings up the
// AXP2101 power chip and the AW9523 expander that switch the backlight, the LCD reset and the touch reset). LVGL 9 draws into a small
// partial buffer and M5GFX pushes it to the panel over SPI. The panel is fixed at 320x240 landscape.
#pragma once
#include <Arduino.h>
#include <lvgl.h>

extern int LCD_W, LCD_H;             // 320 x 240, valid after displayInit()
#define DISPLAY_GRAB_ROTATED 0

void displayInit();                  // M5 power/display/touch, LVGL display + indev + tick + LVGL task
void displayLock();                  // LVGL is not thread safe: bracket every lv_* call made outside lv_timer callbacks
void displayUnlock();
void displayBacklight(bool on);
void displayBrightness(int pct);     // 1..100: the real backlight level (the AXP2101 backlight supply), no software veil needed
uint32_t displayInactiveMs();        // time since the last touch
uint16_t* displayGrabFrame();        // a snapshot of the screen as it is drawn (RGB565, LCD_W*LCD_H); caller frees
void displayInjectTap(int x, int y, int ms = 150, int dy = 0); // test aid: a press at screen coordinates, held for ms (dy: swipe that far)
bool displayTouchOk();
#ifdef BOARD_WS2
int  displayBatteryRawMv();           // one fresh reading of the battery voltage (power.cpp)
// Optional INA219 in the battery's + lead (0.1 ohm, address 0x40, on the touch I2C bus). False if none answers.
// mv = voltage on the board side, ma = battery current: + discharging, - charging.
bool displayPowerMeter(int& mv, float& ma);
#endif
int  displayBatteryPct();            // 0..100, or -1 if unknown
bool displayCharging();
