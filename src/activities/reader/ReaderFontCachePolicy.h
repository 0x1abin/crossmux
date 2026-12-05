#pragma once

#include <cstddef>

namespace readerfontcache {
// Admission heuristics, not reservations: preserve optional PSRAM font arenas
// only with ample space in BOTH heaps. Other targets keep their existing policy.
constexpr bool retainFontCaches(bool plus, size_t internalFree, size_t internalLargest, size_t psramFree,
                                size_t psramLargest) {
  return plus && internalFree >= 64 * 1024 && internalLargest >= 32 * 1024 && psramFree >= 2 * 1024 * 1024 &&
         psramLargest >= 1024 * 1024;
}

}  // namespace readerfontcache
