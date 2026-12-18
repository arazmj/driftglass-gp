#pragma once

#include "Game.h"
#include <functional>

namespace gp
{
void require(bool condition, const char* reason);
void cpuChecks(const fs::path& profile, void (*checkSong)(int));

// Save named frames at presentation quality. Intervening frames can use a
// smaller target and a lower cadence for a CPU-based graphics device.
using Capture = std::function<void(const Game&, int, int, const char*)>;
void renderedLap(const char* edition, const Capture& render, int every = 1);
#ifdef DGP_WORLD
using HitTest = std::function<int(float,float)>;
void worldCpuChecks();
void renderedDrives(const fs::path& output, const Capture& render, const HitTest& hit,
                    bool live = false, const char* const* route = nullptr);
#endif
}
