#pragma once

#include <cassert>

#if defined(METROPLEX_DEBUG_BUILD)
#define METROPLEX_ASSERT(condition) assert(condition)
#else
#define METROPLEX_ASSERT(condition) ((void)0)
#endif
