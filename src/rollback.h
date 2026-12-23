// New firmware runs on trial until it has proved itself (ADR-0011).
#pragma once

void rollbackBegin();        // first thing in setup(): starts the trial if this version was just installed
void rollbackReady();        // end of setup()
void rollbackAccept();       // keep this version now, e.g. before a restart the user asked for
bool rollbackOnTrial();      // still being checked
const char* rollbackState(); // "ok", "checking" or "failed" (the last update went back to this version)
