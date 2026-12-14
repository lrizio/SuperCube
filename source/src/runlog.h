// A short history of the last runs, kept in flash, to find out when and why the unit stopped. The current run's record is saved
// once a minute, so after a power-off it shows how long the unit had been running and the last time it was known to be alive.
#pragma once
#include <Arduino.h>

namespace runlog {
constexpr int KEEP = 8;
void begin(uint32_t bootCount, const char* why);     // after displayInit(): starts this run's record and prints the history
void tick(uint32_t now);                             // from loop()
bool describe(int back, char* label, size_t nl, char* text, size_t nt);   // back 0 = this run, 1 = the one before ...; false = none
}
