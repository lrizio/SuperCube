// PC test of the battery estimator:  g++ -std=gnu++17 -Wall tools/test_power.cpp -o test_power && ./test_power
#include <cstdio>
#include <cmath>
#include "../src/power/estimator.h"
using namespace power;
static int fails = 0;
static void check(bool ok, const char* what) { printf("%s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) fails++; }
static void run(Estimator& e, int mv, int seconds, bool host = false) { for (int t = 0; t < seconds; t += 5) e.step(mv, 5000, host); }

int main() {
  { Estimator e; run(e, 3900, 5);
    check(e.source() == Src::BATTERY && e.pct() < 0 && e.early() < 0, "switch-on: nothing from the very first reading");
    run(e, 3900, 5); check(abs(e.pct() - 70) <= 2 && e.early() < 0, "switch-on at 3.90 V reads about 70 % after 5 s"); }
  { Estimator e; run(e, 4200, 60); check(e.source() == Src::USB && e.pct() < 0, "charger voltage reads as USB"); }
  { Estimator e; run(e, 3900, 60, true); check(e.source() == Src::USB, "a PC on the port reads as USB"); }
  { Estimator e; run(e, 4190, 60); run(e, 4040, 30);
    check(e.source() == Src::BATTERY && e.pct() < 0, "unplug is seen, level held back while it settles");
    check(e.early() >= 80 && e.earlyMinutes() > 0 && e.minutesLeft() < 0, "an early 'about' figure is offered meanwhile");
    run(e, 4040, 200); check(e.pct() >= 88 && e.early() < 0, "full battery after unplug reads high");
    run(e, 4190, 40); check(e.source() == Src::USB, "plugging in again is seen"); }
  { Estimator e; run(e, 3800, 60); run(e, 3950, 40); check(e.source() == Src::USB, "plug-in jump mid charge is seen"); }
  { Estimator e; run(e, 3800, 60); for (int i = 0; i < 40; i++) run(e, 3800 + i * 4, 30);
    check(e.source() == Src::USB, "slowly rising voltage = charging"); }
  { Estimator e; run(e, 4200, 60); run(e, 4130, 700); check(e.source() == Src::BATTERY, "small unplug step still found"); }
  { Estimator e; run(e, 3900, 60); const int p0 = e.pct(); run(e, 3780, 20); check(e.source() == Src::BATTERY && abs(e.pct() - p0) <= 2, "a short dip does not move the level much"); }
  { Estimator e; e.resume(64); run(e, 3900, 60); check(abs(e.pct() - 64) <= 2, "carries on from the saved level after a restart"); }
  { Estimator e; e.setForce(Force::USB); run(e, 3700, 60); check(e.source() == Src::USB, "manual USB"); }
  { // a whole discharge of a cell that lasts 6 h 20 along the built-in curve: the level must follow it and never jump
    Estimator e; const float total = 380 * 60.0f; int worst = 0, last = -1, jump = 0;
    for (int t = 0; t < (int)total; t += 5) {
      const float rem = 100.0f * (1 - t / total);
      const int i = (int)(rem / 5); const int16_t* c = defaultCurve();
      const int mv = i >= 20 ? c[20] : (int)(c[i] + (c[i + 1] - c[i]) * (rem / 5 - i));
      e.step(mv + ((t / 5) % 7 == 0 ? -40 : 0), 5000, false);
      if (e.pct() >= 0) { const int d = abs(e.pct() - (int)rem); if (d > worst) worst = d; if (last >= 0 && abs(e.pct() - last) > jump) jump = abs(e.pct() - last); last = e.pct(); }
    }
    printf("      worst error %d %%, largest jump %d %%\n", worst, jump);
    check(e.source() == Src::BATTERY && worst <= 10 && jump <= 1, "a full run-down tracks the true level"); }
  { // calibration: a recorded run becomes a curve and a runtime
    uint8_t s[CAL_MAX]; const int n = 121;
    for (int i = 0; i < n; i++) s[i] = packMv(4100 - i * 650 / (n - 1));
    int16_t c[CURVE_N]; float rt = 0;
    check(buildCurve(s, n, c, &rt) && fabs(rt - 360) < 1 && abs(c[10] - 3775) < 15 && c[0] < c[20], "calibration run gives curve and 6 h");
    check(!buildCurve(s, 40, c, &rt), "a short run is refused");
    { uint8_t l[CAL_MAX]; for (int i = 0; i < n; i++) l[i] = packMv(3930 - i * 480 / (n - 1));
      check(buildCurve(l, n, c, &rt), "a full cell that reads 3.93 V under load is accepted"); }
    check(!buildCurve(s, 70, c, &rt), "a run stopped half way is refused"); }
  { // with a current sensor
    auto feed = [](Estimator& e, int mv, float ma, int seconds, bool host = false) { for (int t = 0; t < seconds; t += 5) e.step(mv, 5000, host, ma); };
    { Estimator e; feed(e, 3900, 230, 40, true); check(e.source() == Src::BATTERY && abs(e.pct() - 70) <= 2, "sensor: discharging is battery, even with a PC on the port"); }
    { Estimator e; feed(e, 3900, -600, 20); check(e.source() == Src::USB, "sensor: charging is USB"); }
    { Estimator e; feed(e, 4150, 2, 20); check(e.source() == Src::USB, "sensor: no current is USB"); }
    { Estimator e; feed(e, 3900, 230, 60); feed(e, 3900, -300, 5); check(e.source() == Src::BATTERY, "sensor: one odd reading is ignored");
      feed(e, 3900, -300, 10); check(e.source() == Src::USB, "sensor: plugging in is seen at once"); }
    { Estimator e; feed(e, 3900, 230, 60); const int m1 = e.minutesLeft();
      Estimator f; feed(f, 3900, 460, 60); check(abs(f.minutesLeft() * 2 - m1) <= 8, "sensor: twice the current, half the time left"); }
    { Estimator e; int16_t c[CURVE_N]; memcpy(c, defaultCurve(), sizeof c); e.useLearned(c, 360, 3000);
      check(e.capacityMah() == 3000, "sensor: a measured capacity is used"); }
    { Estimator e, f; check(f.setRated(3000) && fabs(f.capacityMah() - 2 * e.capacityMah()) < 5, "twice the battery size, twice the capacity");
      check(!f.setRated(0) && f.ratedMah() == 3000, "a silly battery size is refused"); }
  }
  { // the sensor reports 0.5 - 2 A when USB is in and there is nothing to charge
    auto feed = [](Estimator& e, float ma, int seconds) { for (int t = 0; t < seconds; t += 5) e.step(4100, 5000, false, ma); };
    { Estimator e; feed(e, -130, 30); feed(e, 819, 5); check(e.source() == Src::USB && !e.currentOk() && e.chargerIdle(), "false reading: stays USB, current not shown"); }
    { Estimator e; feed(e, 1280, 60); check(e.source() == Src::USB && !e.currentOk(), "false reading at switch-on is USB"); }
    { Estimator e; feed(e, 230, 60); feed(e, 1500, 5); check(e.source() == Src::USB && e.pct() < 0, "false reading after battery is USB at once"); }
    { Estimator e; feed(e, 1280, 60); feed(e, 230, 10); check(e.source() == Src::USB && !e.currentOk(), "two good readings are not yet believed");
      feed(e, 230, 15); check(e.source() == Src::BATTERY && e.currentOk() && e.ma() == 230, "then unplugging is seen"); }
    { Estimator e; feed(e, 1280, 30); feed(e, -300, 20); check(e.source() == Src::USB && e.currentOk() && e.ma() == -300, "charging again is shown"); }
    { Estimator e; feed(e, 230, 60); e.setForce(Force::BATTERY); feed(e, 230, 60); const int p0 = e.pct(); feed(e, 1900, 600);
      check(e.pct() >= p0 - 2, "false readings are not counted against the battery"); }
  }
  { // charge counter
    auto feed = [](Estimator& e, int mv, float ma, int seconds) { for (int t = 0; t < seconds; t += 5) e.step(mv, 5000, false, ma); };
    Estimator e; e.setRated(3000); const float cap = e.capacityMah();
    feed(e, 3900, -370, 60); check(!e.counted(), "counter: unknown until charged or read on battery");
    e.setCharge(cap / 2, true); feed(e, 3900, -370, 7200);
    check(fabs(e.chargeMah() - (cap / 2 + 2 * 370 * CHARGE_EFF)) < 10 && !e.full(), "counter: 2 h of charging is added");
    const float a = e.chargeMah(); feed(e, 3900, 230, 3600); check(fabs(a - e.chargeMah() - 230) < 10, "counter: 1 h on battery is taken off");
    feed(e, 4150, -370, 60); feed(e, 4180, -120, 600); feed(e, 4180, 1200, 310);
    check(e.full() && e.synced() && e.chargePct() == 100, "counter: taper then charger idle = full");
    Estimator f; f.setRated(3000); f.setCharge(1000, false); feed(f, 3900, -370, 60); feed(f, 4200, 1200, 600);
    check(!f.full() && f.chargeMah() < 1100, "counter: battery switched off in mid charge is not full");
    Estimator g; g.setRated(3000); feed(g, 3900, 230, 40); check(g.counted() && !g.synced() && abs(g.chargePct() - 70) <= 2, "counter: starts from the voltage");
    Estimator h; h.setRated(3000); h.setCharge(100, true); feed(h, 4040, 230, 40);
    check(h.chargePct() > 80 && !h.synced(), "counter: a saved count far from the voltage is replaced"); }
  printf("%s\n", fails ? "FAILURES" : "all passed");
  return fails;
}
