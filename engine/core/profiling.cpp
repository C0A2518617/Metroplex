#include "engine/core/profiling.h"

#include "engine/core/log.h"

namespace metroplex::core {

ScopedZone::~ScopedZone() noexcept {
    (void)name_;
    (void)start_;
    // The no-op backend deliberately avoids logging every zone. Tracy can be enabled
    // at configure time when a Tracy client is available.
}

} // namespace metroplex::core
