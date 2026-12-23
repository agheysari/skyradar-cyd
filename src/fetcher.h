// Background task that polls the flight data provider and adsbdb.com.
#pragma once
#include "common.h"

void fetcherBegin();
void fetcherPause(bool on);           // stop fetching during a firmware upload; waits for a running request
void fetcherForceRefresh();
uint32_t fetcherIntervalSec();  // effective refresh interval (providers may enforce a minimum)
// While the radar sweep is on screen, refreshes are timed by it: a due refresh
// waits for the beam to pass north. fetcherSweepAlive() is called every frame.
void fetcherSweepNorth();
void fetcherSweepAlive();

// Enrichment (route / airline / aircraft model) - call these with lockData() held.
void enrichSetWants(const EnrichReq* reqs, uint8_t n);
const EnrichInfo* enrichFind(const char* hex);

const char* weatherCondName(uint8_t c);
