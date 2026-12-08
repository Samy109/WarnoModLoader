// The API handed to mods, and mod loading. Shared by the loader and the tests,
// so tests exercise the same code the game runs.
#pragma once
#include <cstdio>
#include <string>
#include <vector>

#include "../include/wml/wml_api.h"

namespace wml { namespace runtime {

// `dir` holds wml.ini and mods\. Log lines at `min_level` or above go to `log`.
void Configure(const std::wstring& dir, FILE* log, int min_level);
void Log(int level, const char* fmt, ...);
int ConfigInt(const char* section, const char* key, int fallback);

// Enabled mod DLLs: those named in [loader] order= first, then alphabetically.
std::vector<std::wstring> ModsInLoadOrder();
// Load one DLL and run its WmlModInit. False if it could not or returned 0.
bool LoadMod(const std::wstring& path);
// After every mod: install the shared hooks and report overlaps.
void FinishInstall();

// Hooks installed and refused since the last call (for tests and the log).
void TakeCounts(int& installed, int& failed);

}}  // namespace wml::runtime
