#pragma once

#include <cstddef>
#include <cstdint>

namespace readerwork {
constexpr int ForegroundPages = 1;
constexpr int BackgroundPages = 1;
constexpr uint32_t BackgroundBudgetMs = 8;

constexpr bool yieldBackground(uint32_t started, uint32_t now, bool button, bool touch) {
  return button || touch || static_cast<uint32_t>(now - started) >= BackgroundBudgetMs;
}
}  // namespace readerwork
