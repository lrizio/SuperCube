#include "runlog.h"

#ifndef BOARD_WS2
#include <M5Unified.h>
#endif
#include <Preferences.h>
#include <time.h>
#include "logtee.h"            // LAST include: from here on Serial is the logging tee (browser log viewer)

namespace runlog {
namespace {
struct Run {
  uint32_t boot;               // boot number; 0 = empty slot
  uint32_t upSec;              // how long it had been running at the last save
  uint32_t utc;                // clock time of the last save, 0 = the clock was never set in that run
  uint16_t vbusMv;             // USB input voltage at the last save
  uint8_t onSrc, offSrc;       // AXP2101 registers 0x20 / 0x21 read at the start of the run
  char why[28];                // ESP32 reset reason at the start of the run
};
Run runs[KEEP];                // [0] = this run, newest first
Preferences prefs;
uint32_t lastSave = 0;

void save() {
  Run& r = runs[0];
  r.upSec = millis() / 1000;
  const time_t t = time(nullptr);
  r.utc = t > 1700000000 ? (uint32_t)t : 0;
#ifndef BOARD_WS2
  r.vbusMv = (uint16_t)constrain((int)M5.Power.getVBUSVoltage(), 0, 65535);
#endif
  prefs.putBytes("runs", runs, sizeof runs);
}
}  // namespace

bool describe(int back, char* label, size_t nl, char* text, size_t nt) {
  if (back < 0 || back >= KEEP || !runs[back].boot) return false;
  const Run& r = runs[back];
  snprintf(label, nl, back ? "Run #%lu" : "This run #%lu", (unsigned long)r.boot);
  char when[32] = "time unknown";
  if (r.utc) { const time_t t = r.utc; struct tm tmv; gmtime_r(&t, &tmv); strftime(when, sizeof when, "%d %b %H:%M UTC", &tmv); }
#ifdef BOARD_WS2
  snprintf(text, nt, "ran %luh %02lum, last alive %s; started: %s",
           (unsigned long)(r.upSec / 3600), (unsigned long)(r.upSec / 60 % 60), when, r.why);
#else
  snprintf(text, nt, "ran %luh %02lum, last alive %s, USB %u mV; started: %s, power chip on 0x%02X off 0x%02X",
           (unsigned long)(r.upSec / 3600), (unsigned long)(r.upSec / 60 % 60), when, r.vbusMv, r.why, r.onSrc, r.offSrc);
#endif
  return true;
}

void begin(uint32_t bootCount, const char* why) {
  prefs.begin("runlog", false);
  if (prefs.getBytesLength("runs") == sizeof runs) prefs.getBytes("runs", runs, sizeof runs);
  memmove(&runs[1], &runs[0], sizeof(Run) * (KEEP - 1));
  Run& r = runs[0];
  memset(&r, 0, sizeof r);
  r.boot = bootCount;
#ifndef BOARD_WS2
  r.onSrc = M5.In_I2C.readRegister8(0x34, 0x20, 400000);     // why the power chip last switched on / off. The "off" value stays
  r.offSrc = M5.In_I2C.readRegister8(0x34, 0x21, 400000);    // until the next power-off, so it can be older than this start
#endif
  strlcpy(r.why, why, sizeof r.why);
  save();
  lastSave = millis();
  char label[24], text[160];
  for (int i = KEEP - 1; i >= 0; i--) if (describe(i, label, sizeof label, text, sizeof text)) Serial.printf("[runlog] %s: %s\n", label, text);
}

void tick(uint32_t now) {
  static bool clockSaved = false;
  const bool clockNew = !clockSaved && time(nullptr) > 1700000000;     // save as soon as the clock is first set
  if (!clockNew && now - lastSave < 60000) return;
  clockSaved = clockSaved || clockNew;
  lastSave = now;
  save();
}
}  // namespace runlog
