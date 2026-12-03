#pragma once

#include <algorithm>
#include <cstring>

#include "WeReadOnDemand.h"

namespace WeReadOnDemand {
struct SourcePosition {
  uint32_t index = 0;
  uint32_t count = 0;
  bool resolved = false;
  float start = 0.0f;
  float end = 1.0f;
};

// Immutable packages retain their original index. Resolve the UID against the
// current TOC before interpreting next/previous or whole-book progress.
// The caller streams one fixed-size record; no whole-TOC allocation is needed.
template <typename ReadRecord>
SourcePosition sourcePosition(const State& window, uint32_t count, ReadRecord readRecord) {
  SourcePosition result;
  result.count = count > 0 && count <= INT32_MAX ? count : window.totalChapters;
  if (result.count == 0) return result;
  result.index = std::min(window.chapterIndex, result.count - 1);
  uint64_t words = 0, before = 0;
  uint32_t chapterWords = 0;
  if (count > 0 && count <= INT32_MAX) {
    for (uint32_t i = 0; i < count; ++i) {
      WeReadStore::TocRecord record;
      if (!readRecord(i, record)) {
        result.resolved = false;
        break;
      }
      if (!result.resolved && !strncmp(record.chapterUid, window.chapterUid, sizeof(record.chapterUid))) {
        result.index = i;
        before = words;
        chapterWords = record.wordCount;
        result.resolved = true;
      }
      words += record.wordCount;
    }
  }
  result.start = static_cast<float>(result.index) / result.count;
  result.end = static_cast<float>(result.index + 1) / result.count;
  if (result.resolved && words && chapterWords) {
    result.start = static_cast<float>(static_cast<double>(before) / words);
    result.end = static_cast<float>(static_cast<double>(before + chapterWords) / words);
  }
  return result;
}
}  // namespace WeReadOnDemand
