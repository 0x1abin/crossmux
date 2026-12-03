#pragma once

#include "WeReadStore.h"

namespace WeReadOnDemand {
constexpr uint8_t kMaxGenerations = 16;
constexpr const char* kRoot = "/.crosspoint/weread-online";

struct State {
  char account[64] = {};
  WeReadStore::BookRecord book;
  char chapterUid[64] = {};
  uint32_t chapterIndex = 0;
  uint32_t totalChapters = 0;
  uint32_t offset = 0;
  uint8_t generation = 0;
  uint8_t offsetBasis = 0;  // 0: none, 1: visible codepoints, 2: raw UTF-16 units.
  WeReadStore::ImagePolicy imagePolicy = WeReadStore::ImagePolicy::Embed;
};
using Window = State;

// Invalid/oversized tokens produce an empty path. Paths never use book titles.
std::string identityPath(const char* account, const char* bookId);
std::string windowPath(const State& state, uint32_t index);
bool isIdentityPath(const std::string& path);
bool isWindowPath(const std::string& path);
bool loadState(const std::string& path, State& state);
bool saveState(const State& state);
bool loadWindow(const std::string& epubPath, State& state);
bool saveWindow(const std::string& epubPath, const State& state);
// EPUB is immutable; a failed sidecar publication leaves an unreferenced new generation.
bool publishWindow(const std::string& partPath, const std::string& epubPath, const State& state);
}  // namespace WeReadOnDemand
