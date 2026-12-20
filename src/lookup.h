// Offline lookup tables: airline ICAO codes and aircraft type designators.
#pragma once
#include <Arduino.h>

// Name for a 3-letter ICAO airline designator taken from a callsign, or nullptr.
const char* airlineByCallsign(const char* callsign);
// Friendly name for an ICAO aircraft type designator (e.g. "B738"), or nullptr.
const char* typeName(const char* icaoType);
// True for callsigns like "BAW123" / "EZY45AB" (airline prefix + flight number).
bool isAirlineCallsign(const char* callsign);
// Copy UTF-8 text as plain ASCII (accents stripped) for the built-in fonts.
void asciiCopy(char* dst, const char* src, size_t n);
