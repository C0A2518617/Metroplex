#pragma once
// Diagnostic main-thread sampling profiler; see sampling_profiler.cpp.
// Active only with METROPLEX_SAMPLE_PROFILE=<report path>.
namespace metroplex::app {
void sampling_profiler_start();
void sampling_profiler_stop_and_report();
// Stall watchdog: call start() once from the main thread and beat() every
// frame. If the main thread makes no progress for 15 s the watchdog logs its
// call stack (module + offset, symbol names when a PDB is present) every 30 s
// until it moves again, so a hang in a shipped build can be diagnosed.
void stall_watchdog_start();
void stall_watchdog_beat();
void stall_watchdog_stop();
}
