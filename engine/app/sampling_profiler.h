#pragma once
// Diagnostic main-thread sampling profiler; see sampling_profiler.cpp.
// Active only with METROPLEX_SAMPLE_PROFILE=<report path>.
namespace metroplex::app {
void sampling_profiler_start();
void sampling_profiler_stop_and_report();
}
