#include "display.h"

#ifdef BOARD_WS2
#include <M5GFX.h>
#include <Wire.h>
#include <lgfx/v1/panel/Panel_ST7789.hpp>
#include <lgfx/v1/platforms/esp32/Light_PWM.hpp>
#else
#include <M5Unified.h>
#endif
#include <esp_heap_caps.h>
#include <src/draw/snapshot/lv_snapshot.h>
#include "logtee.h"            // LAST include: from here on Serial is the logging tee (browser log viewer)

int LCD_W = 320, LCD_H = 240;

namespace {
SemaphoreHandle_t lvMux;
volatile uint32_t injectUntil = 0;
volatile int16_t injX = 0, injY = 0, injDy = 0;
volatile uint32_t injStart = 0, injMs = 1;
bool touchSeen = false;
int brightPct = 100;

#ifdef BOARD_WS2
// Waveshare ESP32-S3-Touch-LCD-2: ST7789 240x320 on SPI, CST816D touch on I2C. LCD_RST (GPIO0) also resets the touch chip.
class Ws2Lcd : public lgfx::LGFX_Device {
    lgfx::Panel_ST7789 panel;
    lgfx::Bus_SPI bus;
    lgfx::Light_PWM light;
public:
    Ws2Lcd() {
        auto b = bus.config();
        b.spi_host = SPI2_HOST; b.spi_mode = 0; b.freq_write = 40000000; b.freq_read = 16000000;
        b.pin_sclk = 39; b.pin_mosi = 38; b.pin_miso = 40; b.pin_dc = 42; b.dma_channel = SPI_DMA_CH_AUTO;
        bus.config(b); panel.setBus(&bus);
        auto p = panel.config();
        p.pin_cs = 45; p.pin_rst = 0; p.pin_busy = -1;
        p.panel_width = 240; p.panel_height = 320; p.invert = true; p.rgb_order = false; p.readable = false;
        panel.config(p);
        auto l = light.config();
        l.pin_bl = 1; l.freq = 12000; l.pwm_channel = 7;
        light.config(l); panel.setLight(&light);
        setPanel(&panel);
    }
} lcd;
#define LCD lcd
constexpr int TP_SDA = 48, TP_SCL = 47, TP_ADDR = 0x15;
constexpr int BAT_ADC_PIN = 5;
constexpr int INA_ADDR = 0x40;
bool tpOk = false;

// This panel gives GHOST touches (single reports about twice a second with nothing on the glass), so a press only counts once
// two polls in a row agree. Raw coordinates are in the portrait frame; the screen is rotation 1.
int readTouch(lgfx::touch_point_t &tp) {                    // 1 = finger, 0 = none, -1 = read failed
    static int run = 0, px = 0, py = 0;
    Wire1.beginTransmission(TP_ADDR); Wire1.write(0x01);
    if (Wire1.endTransmission(false) != 0) { run = 0; return 0; }          // NACK = controller asleep, no touch
    if (Wire1.requestFrom((uint8_t)TP_ADDR, (uint8_t)6) < 6) return -1;
    uint8_t r[6];
    for (uint8_t &v : r) v = Wire1.read();                  // gesture, fingers, XH XL YH YL
    const int rx = ((r[2] & 0x0F) << 8) | r[3], ry = ((r[4] & 0x0F) << 8) | r[5];
    if (!r[1] || rx >= 260 || ry >= 340) { run = 0; return 0; }
    const int sx = ry, sy = 239 - rx;
    run = (run && abs(sx - px) < 40 && abs(sy - py) < 40) ? run + 1 : 1;
    px = sx; py = sy;
    if (run < 2) return 0;
    tp.x = sx; tp.y = sy;
    return 1;
}
#else
#define LCD M5.Display
// Touch: read the FT6336U ourselves on every poll. M5GFX's CoreS3 driver only reads it while the INT line (relayed by the AW9523
// expander) is low, and clears that line after an empty read, so a tap could be ignored until the next one.
int readTouch(lgfx::touch_point_t &tp) {                    // 1 = finger, 0 = none, -1 = read failed
    uint8_t r[5];                                           // 0x02 points, then XH XL YH YL of the first point
    if (!M5.In_I2C.readRegister(0x38, 0x02, r, sizeof r, 400000)) return -1;
    const int n = r[0] & 0x0F;
    if (n < 1 || n > 2) return 0;
    tp.x = ((r[1] & 0x0F) << 8) | r[2];
    tp.y = ((r[3] & 0x0F) << 8) | r[4];
    M5.Display.convertRawXY(&tp, 1);                        // raw panel coordinates to the rotated screen
    return 1;
}
#endif
void touchRead(lv_indev_t *, lv_indev_data_t *d) {
    static bool down = false;
    static int16_t lx = 0, ly = 0;
    if ((int32_t)(injectUntil - millis()) > 0) {            // injected test tap (serial 'T x y')
        lx = injX; ly = injY + (int)injDy * (int)(millis() - injStart) / (int)injMs; down = true;
        d->state = LV_INDEV_STATE_PRESSED; d->point.x = lx; d->point.y = ly;
        return;
    }
    if (down && injectUntil) {                              // the injected tap just ended: release it where it was pressed
        down = false; injectUntil = 0;
        d->state = LV_INDEV_STATE_RELEASED; d->point.x = lx; d->point.y = ly;
        return;
    }
    lgfx::touch_point_t tp;
    const int got = readTouch(tp);
    if (got > 0) {
        touchSeen = true;
        lx = constrain((int)tp.x, 0, LCD_W - 1); ly = constrain((int)tp.y, 0, LCD_H - 6);
        if (!down) Serial.printf("[touch] %d,%d\n", lx, ly);
        down = true;
    } else if (got == 0) down = false;                      // no finger
    // A failed I2C read (-1) keeps the previous state, but only briefly: left longer, one touch followed by failed reads
    // looks like a held finger and locks the screen.
    static uint32_t readOkMs = 0;
    if (got >= 0) readOkMs = millis();
    else if (down && millis() - readOkMs > 250) { down = false; Serial.println("[touch] read failing, released"); }
    d->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    d->point.x = lx; d->point.y = ly;
}

void flushCb(lv_display_t *disp, const lv_area_t *a, uint8_t *px) {
    const int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
    LCD.startWrite();
    LCD.setAddrWindow(a->x1, a->y1, w, h);
    LCD.writePixels((lgfx::rgb565_t *)px, (uint32_t)w * h);       // LVGL's native RGB565; M5GFX swaps for the panel
    LCD.endWrite();
    lv_display_flush_ready(disp);
}

void lvTask(void *) {
    for (;;) {
        xSemaphoreTakeRecursive(lvMux, portMAX_DELAY);
        uint32_t wait = lv_timer_handler();
        xSemaphoreGiveRecursive(lvMux);
        if (wait > 20) wait = 20;
        if (wait < 3) wait = 3;
        vTaskDelay(pdMS_TO_TICKS(wait));
    }
}
}  // namespace

void displayLock() { xSemaphoreTakeRecursive(lvMux, portMAX_DELAY); }
void displayUnlock() { xSemaphoreGiveRecursive(lvMux); }
void displayBacklight(bool on) { LCD.setBrightness(on ? (uint8_t)(brightPct * 255 / 100) : 0); }
void displayBrightness(int pct) {
    if (pct < 1) pct = 1; if (pct > 100) pct = 100;
    brightPct = pct;
    LCD.setBrightness((uint8_t)(pct * 255 / 100));
}
uint32_t displayInactiveMs() { displayLock(); const uint32_t t = lv_display_get_inactive_time(nullptr); displayUnlock(); return t; }
#ifdef BOARD_WS2
bool displayTouchOk() { return tpOk; }
#else
bool displayTouchOk() { return M5.Display.touch() != nullptr; }
#endif
void displayInjectTap(int x, int y, int ms, int dy) { injX = x; injY = y; injDy = dy; injStart = millis(); injMs = ms; injectUntil = millis() + ms; }
#ifdef BOARD_WS2
// No fuel gauge on this board: the battery voltage is on GPIO5 through a 200k / 100k divider (a third of the real value).
// Nothing tells the ESP32 whether USB is plugged in, so on USB this reads the charger's voltage and shows high.
int displayBatteryRawMv() {
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(BAT_ADC_PIN);
    return (int)(sum * 3 / 16);
}
static bool inaRead16(uint8_t reg, uint16_t& v) {
    Wire1.beginTransmission(INA_ADDR); Wire1.write(reg);
    if (Wire1.endTransmission(false) != 0) return false;
    if (Wire1.requestFrom((uint8_t)INA_ADDR, (uint8_t)2) < 2) return false;
    v = (uint16_t)(Wire1.read() << 8); v |= (uint8_t)Wire1.read();
    return true;
}
bool displayPowerMeter(int& mv, float& ma) {
    static const uint16_t CFG = 0x1FFF;       // 16 V range, +-320 mV shunt, 128-sample averaging on both, continuous
    static bool ready = false, seen = false;
    bool ok = false;
    displayLock();                            // the touch controller shares this bus
    uint16_t c = 0, shunt = 0, bus = 0;
    if (!ready || !inaRead16(0x00, c) || c != CFG) {         // first time, or it lost power: set it up, read it next time
        Wire1.beginTransmission(INA_ADDR); Wire1.write(0x00); Wire1.write(CFG >> 8); Wire1.write(CFG & 0xFF);
        ready = Wire1.endTransmission(true) == 0 && inaRead16(0x00, c) && c == CFG;
        if (ready && !seen) { seen = true; Serial.println("[power] INA219 found at 0x40"); }
    } else if (inaRead16(0x01, shunt) && inaRead16(0x02, bus)) {
        mv = (bus >> 3) * 4;
        ma = (int16_t)shunt * 0.1f;                          // 10 uV per step across 0.1 ohm
        ok = true;
    }
    displayUnlock();
    return ok;
}
int displayBatteryMv() {
    static int mv = -1;
    static uint32_t at = 0;
    if (mv < 0 || millis() - at >= 5000) {
        uint32_t sum = 0;
        for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(BAT_ADC_PIN);
        const int now = (int)(sum * 3 / 16);
        mv = (mv < 0 || abs(now - mv) > 300) ? now : (mv * 3 + now) / 4;      // smooth out Wi-Fi transmit dips
        at = millis();
    }
    return mv;
}
int displayBatteryPct() {                                   // typical single LiPo cell under a light load
    static const int16_t V[] = {3300, 3600, 3700, 3750, 3800, 3900, 4000, 4150};
    static const int8_t  P[] = {   0,    8,   20,   35,   50,   70,   85,  100};
    const int mv = displayBatteryMv();
    if (mv < 2500) return -1;                               // nothing there
    if (mv <= V[0]) return 0;
    for (int i = 1; i < 8; i++)
        if (mv < V[i]) return P[i - 1] + (P[i] - P[i - 1]) * (mv - V[i - 1]) / (V[i] - V[i - 1]);
    return 100;
}
bool displayCharging() { return false; }                    // the charger's status pin only drives an LED
#else
int displayBatteryPct() { return (int)M5.Power.getBatteryLevel(); }
bool displayCharging() { return M5.Power.isCharging() == m5::Power_Class::is_charging; }
#endif

void displayInit() {
    lvMux = xSemaphoreCreateRecursiveMutex();
#ifdef BOARD_WS2
    lcd.init();
    Wire1.begin(TP_SDA, TP_SCL, 400000);
    delay(50);
    Wire1.beginTransmission(TP_ADDR); Wire1.write(0xFE); Wire1.write(0x01);   // keep the touch controller awake
    tpOk = Wire1.endTransmission(true) == 0;
#else
    auto cfg = M5.config();
    cfg.serial_baudrate = 0;                 // the sketch owns the USB serial port
    cfg.clear_display = true;
    cfg.output_power = true;                 // 5 V on the Grove Port A connector (powers a hat that is fed from 5 V)
    cfg.internal_imu = false;
    cfg.internal_rtc = false;
    cfg.internal_spk = false;
    cfg.internal_mic = false;
    cfg.external_imu = false;
    cfg.external_rtc = false;
    cfg.external_spk = false;
    cfg.led_brightness = 0;
    M5.begin(cfg);
    M5.Power.setExtOutput(true);             // 5 V on the Grove ports (the board powers this off by default)
    Serial.printf("[power] ext output %s, usb %s, VBUS %d mV, battery %d mV (%d%%)\n", M5.Power.getExtOutput() ? "ON" : "off", M5.Power.getUsbOutput() ? "ON" : "off",
                  (int)M5.Power.getVBUSVoltage(), (int)M5.Power.getBatteryVoltage(), (int)M5.Power.getBatteryLevel());
#endif
    LCD.setRotation(1);               // landscape, USB-C on the right as bought
    LCD.setBrightness(0);             // off until the first frame is drawn
    LCD_W = LCD.width();
    LCD_H = LCD.height();

    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return millis(); });
    lv_display_t *disp = lv_display_create(LCD_W, LCD_H);
    lv_display_set_flush_cb(disp, flushCb);
    const size_t bytes = (size_t)LCD_W * 40 * 2;                  // draw buffer in internal RAM; kept small, Wi-Fi needs the rest
    void *b1 = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!b1) b1 = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    lv_display_set_buffers(disp, b1, nullptr, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);

    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, touchRead);

#ifdef BOARD_WS2
    Serial.printf("[lcd] Waveshare 2in panel %dx%d, touch %s\n", LCD_W, LCD_H, tpOk ? "CST816D" : "no ACK (still polling)");
    Serial.printf("[power] battery pin %d mV (%d%%)\n", displayBatteryMv(), displayBatteryPct());
#else
    Serial.printf("[lcd] CoreS3 panel %dx%d, touch %s, battery %d%%\n", LCD_W, LCD_H, M5.Display.touch() ? "FT6336U" : "NOT FOUND", displayBatteryPct());
#endif
    xTaskCreatePinnedToCore(lvTask, "lvgl", 12288, nullptr, 2, nullptr, 1);
    delay(120);                                                     // let the first frame be drawn
    displayBacklight(true);
}

uint16_t *displayGrabFrame() {
    displayLock();
    lv_draw_buf_t *snap = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_RGB565);
    uint16_t *copy = nullptr;
    if (snap) {
        const size_t n = (size_t)LCD_W * LCD_H;
        copy = (uint16_t *)ps_malloc(n * 2);
        if (copy) {
            const uint8_t *src = (const uint8_t *)snap->data;
            const uint32_t stride = snap->header.stride, w = snap->header.w, h = snap->header.h;
            for (uint32_t y = 0; y < (uint32_t)LCD_H && y < h; y++) memcpy(copy + (size_t)y * LCD_W, src + (size_t)y * stride, (w < (uint32_t)LCD_W ? w : LCD_W) * 2);
        }
        lv_draw_buf_destroy(snap);
    }
    displayUnlock();
    return copy;
}
