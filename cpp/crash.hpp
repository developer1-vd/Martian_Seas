#pragma once
// Crash reports. When the game crashes it writes what it knows to crash.txt
// in the data folder and starts again; the new game opens a report window.
#include <string>

// Catches crashes from now on. Call once, early.
void installCrashHandler();

// The report a crash left behind, if any (and removes it): true if there was one.
bool takeCrashReport(std::string& text);

// Reports written but not sent yet (sent when someone is signed in online).
void queueCrashReport(const std::string& json);
std::string takeQueuedCrashReports();  // one JSON object per line
void requeueCrashReports(const std::string& lines);
