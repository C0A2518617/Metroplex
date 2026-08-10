#include "engine/memory/allocations.h"

namespace metroplex::memory {
namespace {
AllocationStats g_stats;
}

AllocationStats& allocation_stats() noexcept { return g_stats; }
} // namespace metroplex::memory
