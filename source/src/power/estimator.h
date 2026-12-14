#pragma once
// Battery level for a board with no fuel gauge and no USB sense (Waveshare 2in): the voltage picks the starting level, then the
// level is counted down with time (the load is nearly constant: 230 mA measured in the battery lead) and nudged towards what the
// voltage says. A calibration run (full battery to switch-off) replaces the built-in curve and runtime with this unit's own.
// With a current sensor (INA219) the source is known from the current and the level is counted in mAh instead of time.
// No hardware calls here, so it can be tested on the PC (tools/test_power.cpp).
#include <stdint.h>
#include <string.h>
#include <math.h>

namespace power {

static const float    CAPACITY_MAH  = 1500.0f;
static const float    LOAD_MA       = 230.0f;
static const float    USABLE        = 0.92f;          // share of the rated capacity that is used before the board drops out
static const int      CURVE_N       = 21;             // voltage at 0, 5, 10 ... 100 %
static const int      CAL_MAX       = 240;            // calibration samples ...
static const uint32_t CAL_STEP_S    = 180;            // ... one every 3 minutes (12 hours)
static const int      CAL_MIN       = 60;             // at least 3 hours for a usable run
static const int      CAL_FULL_MV   = 4000;           // a run must start above this (under load)
static const int      CAL_END_MV    = 3600;           // and end below this
static const int      USB_MV        = 4170;           // only the charger holds the pin this high while the unit is running
static const int      STEP_MV       = 100;            // plug / unplug jump
static const uint32_t SETTLE_MS     = 180000;         // surface charge after unplugging
static const uint32_t SWITCH_ON_MS = 10000;           // switched on: the level shows at the second reading, 5 s after the first
static const uint32_t EARLY_MS     = 10000;           // after unplugging: a rough ("about") figure from then until it has settled
static const float    DISCHARGE_MA  = 40.0f;          // more than this out of the battery = running on it (the unit takes well over 100)
// With USB in and nothing to charge (battery full or switched off) the INA219 reports 0.5 to 2 A leaving a battery that is supplying
// nothing. The unit takes about 230 mA, so anything above FALSE_MA means exactly that: on USB, charger idle.
static const float    FALSE_MA      = 500.0f;
static const int      FALSE_HOLD    = 3;              // good readings needed before the sensor is believed again

enum class Src : uint8_t { UNKNOWN, USB, BATTERY };
enum class Force : uint8_t { AUTO, USB, BATTERY };

inline const int16_t* defaultCurve() {                // typical Li-ion cell under a 0.15C load
  static const int16_t C[CURVE_N] = { 3300, 3480, 3580, 3630, 3670, 3700, 3720, 3740, 3760, 3780, 3800,
                                      3820, 3845, 3870, 3900, 3930, 3960, 3990, 4025, 4065, 4120 };
  return C;
}
inline float defaultRuntimeMin() { return CAPACITY_MAH * USABLE / LOAD_MA * 60.0f; }

inline float pctFromCurve(const int16_t* c, float mv) {
  if (mv <= c[0]) return 0;
  for (int i = 1; i < CURVE_N; i++)
    if (mv < c[i]) return 5.0f * (i - 1) + 5.0f * (mv - c[i - 1]) / (float)(c[i] - c[i - 1]);
  return 100;
}

inline uint8_t packMv(int mv) { int v = (mv - 2800 + 3) / 6; return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
inline int unpackMv(uint8_t v) { return 2800 + v * 6; }

// Turns a full run-down into a curve and a runtime. False if the run was too short or did not go from full to nearly empty.
inline bool buildCurve(const uint8_t* s, int n, int16_t* curve, float* runtimeMin) {
  if (n < CAL_MIN || unpackMv(s[0]) < CAL_FULL_MV || unpackMv(s[n - 1]) > CAL_END_MV) return false;
  for (int k = 0; k < CURVE_N; k++) {                        // k * 5 % remaining = that share of the run before the end
    const float at = (float)(n - 1) * (1.0f - k / (float)(CURVE_N - 1));
    const int i = (int)at, j = i + 1 < n ? i + 1 : i;
    float sum = 0; int cnt = 0;                              // average a few neighbours to take out the noise
    for (int d = -2; d <= 2; d++) {
      const int a = i + d, b = j + d;
      if (a < 0 || b >= n) continue;
      sum += unpackMv(s[a]) + (unpackMv(s[b]) - unpackMv(s[a])) * (at - i); cnt++;
    }
    curve[k] = (int16_t)(cnt ? sum / cnt : unpackMv(s[i]));
  }
  for (int k = 1; k < CURVE_N; k++) if (curve[k] <= curve[k - 1]) curve[k] = curve[k - 1] + 1;
  *runtimeMin = (n - 1) * CAL_STEP_S / 60.0f;
  return true;
}

class Estimator {
 public:
  int16_t curve[CURVE_N];
  float   runtimeMin;
  bool    calibrated = false;

  Estimator() { useDefault(); }
  void useDefault() { memcpy(curve, defaultCurve(), sizeof curve); runtimeMin = defaultRuntimeMin(); calibrated = false; capacity_ = 0; }
  void useLearned(const int16_t* c, float rt, float capMah = 0) { memcpy(curve, c, sizeof curve); runtimeMin = rt; calibrated = true; capacity_ = capMah; }
  float    capacityMah() const { return capacity_ > 0 ? capacity_ : runtimeMin / 60.0f * LOAD_MA; }   // usable, full to switch-off
  bool     hasMeter() const { return meter_; }
  float    ma()      const { return ma_; }                                        // last believable reading
  bool     currentOk() const { return meter_ && !bad_; }                           // false: no sensor, or it is reporting nonsense
  bool     chargerIdle() const { return meter_ && bad_; }

  Src      source()  const { return src_; }
  Force    force()   const { return force_; }
  int      mv()      const { return (int)(fast_ + 0.5f); }
  uint32_t onBatteryS() const { return (uint32_t)(onBatMs_ / 1000); }
  bool     ready()   const { return src_ == Src::BATTERY && pct_ >= 0; }          // false on USB and while the battery settles
  int      settleS() const { return src_ == Src::BATTERY && pct_ < 0 && settleMs_ > 0 ? (int)(settleMs_ / 1000) : 0; }
  int      pct()     const { return ready() ? (int)(pct_ + 0.5f) : -1; }
  int      minutesLeft() const {
    return ready() ? minutesFor(pct_) : -1;
  }
  // While the battery settles: what the voltage says now. It may read high just after charging, so it is shown as "about"
  // and is not saved or used for calibration.
  int      early()   const { return src_ == Src::BATTERY && pct_ < 0 && onBatMs_ >= EARLY_MS ? (int)(pctFromCurve(curve, fast_) + 0.5f) : -1; }
  int      earlyMinutes() const { return early() < 0 ? -1 : minutesFor((float)early()); }

  void setForce(Force f) { force_ = f; }
  void resume(float savedPct) { saved_ = savedPct; }                               // level at the last switch-off, -1 = none

  // Call every dtMs (about 5 s) with a fresh voltage. host = a computer is talking to the USB port (certain proof of USB).
  // ma = battery current from the sensor (+ discharging), NAN without one.
  void step(int rawMv, uint32_t dtMs, bool host, float ma = NAN) {
    meter_ = !isnan(ma);
    if (!meter_) bad_ = 0; else if (ma > FALSE_MA) bad_ = FALSE_HOLD; else if (bad_) bad_--;
    if (bad_) ma = 0;                                                             // nonsense: no current is known, none is counted
    if (meter_ && !bad_) { ma_ = ma; if (ma > DISCHARGE_MA) avg_ = avg_ > 0 ? avg_ + (ma - avg_) * 0.1f : ma; }
    if (fast_ <= 0) { fast_ = rawMv; for (int i = 0; i < HN; i++) hist_[i] = (int16_t)rawMv; }
    fast_ += (rawMv - fast_) * 0.4f;                                               // takes out Wi-Fi transmit dips
    const float before = hist_[head_];                                             // about 30 s ago
    hist_[head_] = (int16_t)fast_; head_ = (head_ + 1) % HN;

    Src s = src_;
    if (force_ == Force::USB) s = Src::USB;
    else if (force_ == Force::BATTERY) s = Src::BATTERY;
    else if (bad_) { s = Src::USB; odd_ = 0; }                                    // only happens with USB in
    else if (meter_) {                                   // the current says it: two readings in a row before changing
      const Src want = ma > DISCHARGE_MA ? Src::BATTERY : Src::USB;
      if (want == s) odd_ = 0;
      else if (s == Src::UNKNOWN || ++odd_ >= 2) { s = want; odd_ = 0; }
    }
    else if (host || fast_ >= USB_MV) s = Src::USB;
    else if (fast_ - before >= STEP_MV) s = Src::USB;
    else if (before - fast_ >= STEP_MV) s = Src::BATTERY;
    else if (s == Src::UNKNOWN) s = Src::BATTERY;
    else if (s == Src::BATTERY && drifts(dtMs, 1)) s = Src::USB;                   // a charger that was already on at switch-on
    else if (s == Src::USB && drifts(dtMs, -1)) s = Src::BATTERY;                  // an unplug too small to see as a jump

    if (s != src_) {
      const bool unplugged = src_ == Src::USB && s == Src::BATTERY;
      src_ = s; pct_ = -1; onBatMs_ = 0; slowMs_ = 0; slowRef_ = fast_;
      settleMs_ = unplugged ? SETTLE_MS : SWITCH_ON_MS;
      if (s == Src::USB) saved_ = -1;                                              // charged since: the old level means nothing
    }
    if (src_ != Src::BATTERY) return;
    onBatMs_ += dtMs;
    if (pct_ < 0) {
      settleMs_ = settleMs_ > dtMs ? settleMs_ - dtMs : 0;
      if (settleMs_ == 0) {
        const float v = pctFromCurve(curve, fast_);
        pct_ = (saved_ >= 0 && v - saved_ < 15 && saved_ - v < 15) ? saved_ : v;    // switched off and on again: carry on counting
        saved_ = -1;
      }
      return;
    }
    if (meter_) pct_ -= (ma > 0 ? ma : 0) * (dtMs / 3600000.0f) / capacityMah() * 100.0f;   // count the charge used ...
    else pct_ -= dtMs / 60000.0f / runtimeMin * 100.0f;                            // ... or count down with time ...
    const float tau = 30.0f * 60000.0f;                                            // ... and lean on the voltage, slowly
    pct_ += (pctFromCurve(curve, fast_) - pct_) * (dtMs / tau);
    pct_ = pct_ < 0 ? 0 : pct_ > 100 ? 100 : pct_;
  }

 private:
  static const int HN = 6;
  int minutesFor(float level) const {
    const float full = meter_ && avg_ > DISCHARGE_MA ? capacityMah() / avg_ * 60.0f : runtimeMin;
    return (int)(level / 100.0f * full + 0.5f);
  }
  int16_t  hist_[HN] = {0};
  int      head_ = 0;
  float    fast_ = 0, pct_ = -1, saved_ = -1, slowRef_ = 0;
  uint32_t settleMs_ = 0, slowMs_ = 0;
  uint64_t onBatMs_ = 0;
  Src      src_ = Src::UNKNOWN;
  Force    force_ = Force::AUTO;
  float    capacity_ = 0, ma_ = 0, avg_ = 0;
  bool     meter_ = false;
  int      odd_ = 0, bad_ = 0;

  // A battery under load never gains 50 mV in 10 minutes, and a charger never loses that much.
  bool drifts(uint32_t dtMs, int dir) {
    slowMs_ += dtMs;
    if ((fast_ - slowRef_) * dir < 0) slowRef_ = fast_;
    const bool moved = (fast_ - slowRef_) * dir >= 50;
    if (slowMs_ >= 600000) { slowMs_ = 0; slowRef_ = fast_; }
    return moved;
  }
};

}  // namespace power
