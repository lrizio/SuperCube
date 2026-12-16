#ifdef BOARD_WS2
#include "power.h"
#include <Arduino.h>
#include <Preferences.h>
#include "driver/usb_serial_jtag.h"
#include "../hw/display.h"
#include <time.h>
#include "../logtee.h"         // LAST include: from here on Serial is the logging tee (browser log viewer)

namespace power {

static Estimator e;
static Cal cal = Cal::OFF;
static uint8_t samples[CAL_MAX];
static int nSamples = 0;
static const char* note = "";
static uint32_t lastStep = 0, lastSample = 0, lastSave = 0;
static volatile bool wantForce = false, wantCal = false;
static bool resumeCheck = false;                        // a run was under way at the last switch-off
static float calMah = 0;                                // charge used during the run, -1 = not measured throughout

// Sharp changes of the battery current, newest first, kept in flash so that they can be read long after the log has scrolled away.
constexpr int   JUMPS = 8;
constexpr float JUMP_MA = 100;
struct Jump { uint32_t utc, upSec; int16_t ma0, ma1, mv0, mv1; };   // mv1 = 0: empty slot
static Jump  jumps[JUMPS];
static bool  jumpsNew = false;                          // to be written with the next once-a-minute save
static float prevMa = NAN;
static int   prevMv = 0;

bool jumpText(int back, char* text, size_t n) {
  if (back < 0 || back >= JUMPS || !jumps[back].mv1) return false;
  const Jump& j = jumps[back];
  char when[32];
  if (j.utc) { const time_t t = j.utc; struct tm tmv; gmtime_r(&t, &tmv); strftime(when, sizeof when, "%d %b %H:%M:%S UTC", &tmv); }
  else snprintf(when, sizeof when, "%lu s after start", (unsigned long)j.upSec);
  snprintf(text, n, "%s: %d -> %d mA, %d -> %d mV (+ = from the battery, - = charging)", when, j.ma0, j.ma1, j.mv0, j.mv1);
  return true;
}

static void watchJump(int mv, float ma, uint32_t now) {
  if (!isnan(ma) && !isnan(prevMa) && fabsf(ma - prevMa) >= JUMP_MA) {
    memmove(&jumps[1], &jumps[0], sizeof(Jump) * (JUMPS - 1));
    const time_t t = time(nullptr);
    jumps[0] = { t > 1700000000 ? (uint32_t)t : 0, now / 1000, (int16_t)lroundf(prevMa), (int16_t)lroundf(ma), (int16_t)prevMv, (int16_t)mv };
    jumpsNew = true;
    char text[140];
    if (jumpText(0, text, sizeof text)) Serial.printf("[power] current jump %s\n", text);
  }
  prevMa = ma; prevMv = mv;
}

static void saveCal() {
  Preferences p; p.begin("power", false);
  p.putUChar("cal", (uint8_t)cal); p.putInt("n", nSamples); p.putFloat("mah", calMah);
  if (nSamples) p.putBytes("s", samples, nSamples);
  p.end();
}

static void stopCal(const char* why) {
  cal = Cal::OFF; nSamples = 0; note = why;
  Serial.printf("[power] calibration: %s\n", why);
  saveCal();
}

static void finishCal() {
  int16_t c[CURVE_N]; float rt;
  if (!buildCurve(samples, nSamples, c, &rt)) { stopCal("stopped early, not saved"); return; }
  const float cap = calMah > 200 ? calMah : 0;
  e.useLearned(c, rt, cap);
  e.setCharge(0, true);                                 // the run ends with the battery empty
  Preferences p; p.begin("power", false); p.putBytes("curve", c, sizeof c); p.putFloat("rt", rt); p.putFloat("cap", cap); p.end();
  stopCal("done and saved");
}

void begin() {
  Preferences p; p.begin("power", false);
  e.setRated(p.getUInt("rated", (uint32_t)CAPACITY_MAH));
  int16_t c[CURVE_N]; const float rt = p.getFloat("rt", 0);
  if (rt > 0 && p.getBytes("curve", c, sizeof c) == sizeof c) e.useLearned(c, rt, p.getFloat("cap", 0));
  e.resume(p.getFloat("pct", -1));
  e.setCharge(p.getFloat("chg", -1), p.getBool("syn", false));
  e.setForce(Force::AUTO);
  cal = (Cal)p.getUChar("cal", 0);
  calMah = p.getFloat("mah", -1);
  nSamples = constrain(p.getInt("n", 0), 0, CAL_MAX);
  if (nSamples && p.getBytes("s", samples, nSamples) != (size_t)nSamples) nSamples = 0;
  if (p.getBytesLength("jumps") == sizeof jumps) p.getBytes("jumps", jumps, sizeof jumps);
  p.end();
  resumeCheck = cal == Cal::RUNNING;
  char text[140];
  for (int i = JUMPS - 1; i >= 0; i--) if (jumpText(i, text, sizeof text)) Serial.printf("[power] earlier current jump %s\n", text);
}

void tick(uint32_t now) {
  if (wantForce) {
    wantForce = false;
    e.setForce(e.force() == Force::AUTO ? Force::USB : e.force() == Force::USB ? Force::BATTERY : Force::AUTO);
    lastStep = 0;
  }
  if (wantCal) {
    wantCal = false;
    if (cal == Cal::OFF) { cal = Cal::ARMED; nSamples = 0; note = ""; saveCal(); }
    else stopCal("cancelled");
  }
  if (lastStep && now - lastStep < 5000) return;
  const uint32_t dt = lastStep ? now - lastStep : 5000;
  lastStep = now ? now : 1;
  int raw = 0; float ma = NAN;
  if (!displayPowerMeter(raw, ma) || raw < 2500) { raw = displayBatteryRawMv(); ma = NAN; }   // no sensor: the ADC pin
  if (raw < 2500) return;
  const bool wasIdle = e.chargerIdle();
  e.step(raw, dt, usb_serial_jtag_is_connected(), ma);
  if (e.chargerIdle() != wasIdle)
    Serial.printf(wasIdle ? "[power] current sensor believable again\n" : "[power] current sensor reads %.0f mA, too much to be real: on USB, charger idle\n", ma);
  if (e.chargerIdle()) ma = 0;                          // nonsense is neither recorded nor counted
  watchJump(raw, e.currentOk() ? ma : NAN, now);
  if (cal == Cal::RUNNING && calMah >= 0) { if (isnan(ma)) calMah = -1; else if (ma > 0) calMah += ma * dt / 3600000.0f; }

  if (resumeCheck && now > 30000) {                     // the unit restarted during a run
    resumeCheck = false;
    const int last = nSamples ? unpackMv(samples[nSamples - 1]) : 0;
    if (last && last <= CAL_END_MV) finishCal();        // the battery ran out: that is the end of the run
    else if (e.source() != Src::BATTERY || abs(e.mv() - last) > 100) stopCal("stopped early, not saved");
    else lastSample = now;
  }
  if (!resumeCheck && cal == Cal::ARMED && e.ready()) {
    static char low[40];
    if (e.mv() < CAL_FULL_MV) { snprintf(low, sizeof low, "only %.2f V: charge first", e.mv() / 1000.0); stopCal(low); }
    else { cal = Cal::RUNNING; nSamples = 0; calMah = e.hasMeter() ? 0 : -1; samples[nSamples++] = packMv(e.mv()); lastSample = now; saveCal(); }
  } else if (!resumeCheck && cal == Cal::RUNNING) {
    if (e.source() == Src::USB) finishCal();            // plugged in: saved if the battery was nearly empty
    else if (now - lastSample >= CAL_STEP_S * 1000) {
      lastSample += CAL_STEP_S * 1000;
      if (nSamples < CAL_MAX) { samples[nSamples++] = packMv(e.mv()); saveCal(); }
    }
  }

  if (now - lastSave >= 60000) {
    lastSave = now;
    Preferences p; p.begin("power", false); p.putFloat("pct", e.ready() && e.force() == Force::AUTO ? (float)e.pct() : -1.0f);
    p.putFloat("chg", e.chargeMah()); p.putBool("syn", e.synced());
    if (jumpsNew) { p.putBytes("jumps", jumps, sizeof jumps); jumpsNew = false; }
    p.end();
    Serial.printf("[power] %s %d mV %d%% left %d min cal=%d/%d", e.source() == Src::USB ? "usb" : "battery", e.mv(), e.pct(),
                  e.minutesLeft(), (int)cal, nSamples);
    if (e.currentOk()) Serial.printf(" %.0f mA", e.ma());
    if (e.counted()) Serial.printf(" charge %.0f/%.0f mAh%s%s", e.chargeMah(), e.capacityMah(), e.synced() ? "" : " (from voltage)", e.full() ? " FULL" : "");
    Serial.println();
  }
}

const Estimator& est() { return e; }
void setRatedMah(int mah) {
  if (!e.setRated(mah)) { Serial.printf("[power] battery size is %.0f mAh; set it with: A <200..20000>\n", e.ratedMah()); return; }
  Preferences p; p.begin("power", false); p.putUInt("rated", (uint32_t)mah); p.end();
  Serial.printf("[power] battery size set to %d mAh%s\n", mah, e.calibrated ? " (the calibrated figure stays in use)" : "");
}
Cal calState() { return cal; }
int calMinutes() { return nSamples > 1 ? (int)((nSamples - 1) * CAL_STEP_S / 60) : 0; }
const char* calNote() { return note; }
void requestNextForce() { wantForce = true; }
void requestCal() { wantCal = true; }

}  // namespace power
#endif
