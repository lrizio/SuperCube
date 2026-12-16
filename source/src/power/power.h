#pragma once
// Battery monitor for the Waveshare 2in board: runs estimator.h on the INA219 if fitted, else on GPIO5, keeps the level and the calibration run in flash.
// tick() is called from loop(); the request functions may be called from the screen's task.
#include "estimator.h"

namespace power {

enum class Cal : uint8_t { OFF, ARMED, RUNNING };       // ARMED = waiting to be on battery

void begin();
void tick(uint32_t now);
const Estimator& est();
Cal  calState();
int  calMinutes();                                      // length of the run so far
const char* calNote();                                  // last calibration message ("" = none)
void requestNextForce();                                // AUTO -> USB -> BATTERY -> AUTO
void requestCal();                                      // start a run, or cancel the one under way
void setRatedMah(int mah);                              // battery size, kept in flash (serial 'A mAh'); loop task only
bool jumpText(int back, char* text, size_t n);          // recorded sharp current changes, back 0 = latest; false = none

}  // namespace power
