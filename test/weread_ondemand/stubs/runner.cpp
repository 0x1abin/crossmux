#include <cassert>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <vector>

#include "WeReadOnDemand.h"
#include "WeReadOnDemandNavigation.h"

namespace fs = std::filesystem;
using namespace WeReadOnDemand;
namespace WeReadClient {
enum class Error { Ok, SessionExpired, SdCard, Protocol };
}
namespace WeReadStore {
std::vector<TocRecord> sourceToc;
uint32_t missingRecord = UINT32_MAX;
bool hasAcceptedDisclaimer() { return true; }
bool loadSession(Session& session) {
  strcpy(session.vid, "account");
  strcpy(session.skey, "key");
  return true;
}
bool openToc(const std::string&, HalFile&, uint32_t& count) {
  count = sourceToc.size();
  return count > 0;
}
bool readTocRecord(HalFile&, uint32_t index, TocRecord& record) {
  if (index >= sourceToc.size() || index == missingRecord) return false;
  record = sourceToc[index];
  return true;
}
}  // namespace WeReadStore
struct InitProbe {
  State book_;
  std::string identity_;
  uint32_t target_ = UINT32_MAX;
  char targetUid_[64] = {};
  bool initialized_ = false;
  WeReadClient::Error error = WeReadClient::Error::Ok;
  void fail(WeReadClient::Error value) { error = value; }
  bool initialize();
};
#include "initialize.inc"

State example() {
  State s;
  strcpy(s.account, "account");
  strcpy(s.book.bookId, "book-1");
  strcpy(s.book.title, "Title / is not a path");
  strcpy(s.book.author, "Author");
  strcpy(s.chapterUid, "chapter_3");
  s.chapterIndex = 2;
  s.totalChapters = 10;
  s.offset = 55;
  s.offsetBasis = 2;
  return s;
}
void expectOffset(const std::string& path, uint32_t offset) {
  State loaded;
  assert(loadState(path, loaded));
  assert(loaded.offset == offset);
}
int main(int argc, char** argv) {
  assert(argc == 2);
  State s = example(), loaded;
  const auto path = identityPath(s.account, s.book.bookId);
  const std::string scenario = argv[1];
  assert(saveState(s));
  if (scenario == "roundtrip") {
    for (uint8_t basis : {1, 2}) {
      s.offsetBasis = basis;
      s.offset = std::numeric_limits<uint32_t>::max();
      assert(saveState(s));
      assert(loadState(path, loaded));
      assert(loaded.offset == s.offset && loaded.offsetBasis == basis);
      assert(!strcmp(loaded.book.title, s.book.title));
    }
    const auto window = windowPath(s, s.chapterIndex);
    assert(saveWindow(window, s));
    assert(loadWindow(window, loaded));
    assert(loaded.offset == 0 && loaded.offsetBasis == 0 && loaded.chapterIndex == 2);
    s.chapterIndex++;
    assert(!saveWindow(window, s));
    s.imagePolicy = WeReadStore::ImagePolicy::Exclude;
    assert(windowPath(s, 2) != window);
    assert(!loadWindow(windowPath(s, 2), loaded));
  } else if (scenario == "publication") {
    s.offsetBasis = 1;
    const auto old = windowPath(s, s.chapterIndex);
    {
      std::ofstream f(HostStorage::path(old + ".part"));
      f << "old readable EPUB";
    }
    assert(publishWindow(old + ".part", old, s));
    s.generation = 1;
    const auto fresh = windowPath(s, s.chapterIndex);
    {
      std::ofstream f(HostStorage::path(fresh + ".part"));
      f << "new EPUB";
    }
    HostStorage::failRename = fresh + ".wrd.part";
    assert(!publishWindow(fresh + ".part", fresh, s));
    assert(!loadWindow(fresh, loaded));
    expectOffset(path, 55);
    assert(loadState(path, loaded) && loaded.generation == 0);
    assert(loadWindow(old, loaded) && loaded.generation == 0);
    std::ifstream input(HostStorage::path(old));
    std::string contents;
    std::getline(input, contents);
    assert(contents == "old readable EPUB");
    HostStorage::failRename.clear();
    {
      std::ofstream f(HostStorage::path(old + ".part"));
      f << "replacement forbidden";
    }
    s.generation = 0;
    assert(!publishWindow(old + ".part", old, s));
    s.generation = 2;
    const auto next = windowPath(s, s.chapterIndex);
    {
      std::ofstream f(HostStorage::path(next + ".part"));
      f << "committed EPUB";
    }
    assert(publishWindow(next + ".part", next, s));
    // A sidecar alone cannot move the canonical resume pointer.
    assert(loadState(path, loaded) && loaded.generation == 0);
    assert(saveState(s));
    assert(loadState(path, loaded) && loaded.generation == 2);
  } else if (scenario == "navigation") {
    // The package's index is old; the refreshed source inserted a chapter before it.
    s.chapterIndex = 0;
    s.totalChapters = 2;
    std::vector<WeReadStore::TocRecord> toc(3);
    strcpy(toc[0].chapterUid, "inserted");
    toc[0].wordCount = 10;
    strcpy(toc[1].chapterUid, s.chapterUid);
    toc[1].wordCount = 20;
    strcpy(toc[2].chapterUid, "next");
    toc[2].wordCount = 30;
    auto read = [&](uint32_t i, WeReadStore::TocRecord& r) {
      r = toc.at(i);
      return true;
    };
    auto position = sourcePosition(s, 3, read);
    assert(position.resolved && position.index == 1 && position.count == 3);
    assert(std::fabs(position.start - 1.0f / 6) < 0.0001f && std::fabs(position.end - 0.5f) < 0.0001f);
    strcpy(toc[1].chapterUid, "removed");
    position = sourcePosition(s, 3, read);
    assert(!position.resolved);  // Must select from TOC, never infer a next chapter from the old index.
    strcpy(toc[1].chapterUid, s.chapterUid);
    position = sourcePosition(s, 3, [&](uint32_t i, WeReadStore::TocRecord& r) {
      if (i == 2) return false;
      return read(i, r);
    });
    assert(!position.resolved);  // A truncated TOC cannot publish a partial weighted range.
    for (auto& chapter : toc) chapter.wordCount = 0;
    position = sourcePosition(s, 3, read);
    assert(position.resolved && position.index == 1 && std::fabs(position.start - 1.0f / 3) < 0.0001f);
    position = sourcePosition(s, 0, read);
    assert(!position.resolved && position.count == s.totalChapters);
  } else if (scenario == "initialize") {
    using WeReadStore::sourceToc;
    sourceToc.resize(4);
    for (uint32_t i = 0; i < sourceToc.size(); ++i)
      snprintf(sourceToc[i].chapterUid, sizeof(sourceToc[i].chapterUid), "source-%u", i);
    strcpy(s.chapterUid, "source-2");
    s.chapterIndex = 1;  // Failed transition refreshed source TOC but kept old canonical package.
    s.totalChapters = 3;
    assert(saveState(s));
    InitProbe resume;
    resume.identity_ = path;
    assert(resume.initialize() && resume.target_ == 1 && !strcmp(resume.targetUid_, "source-2"));
    InitProbe previous;
    previous.identity_ = path;
    previous.target_ = 1;
    assert(previous.initialize() && !strcmp(previous.targetUid_, "source-1"));
    // Reorder in the other direction: next now equals the old canonical index.
    s.chapterIndex = 3;
    s.totalChapters = 4;
    assert(saveState(s));
    InitProbe next;
    next.identity_ = path;
    next.target_ = 3;
    assert(next.initialize() && !strcmp(next.targetUid_, "source-3"));
    InitProbe toc;
    toc.identity_ = path;
    toc.target_ = 2;
    assert(toc.initialize() && !strcmp(toc.targetUid_, "source-2"));
    InitProbe entry;
    entry.book_.book = s.book;
    entry.book_.imagePolicy = WeReadStore::ImagePolicy::Exclude;
    assert(entry.initialize() && entry.book_.imagePolicy == WeReadStore::ImagePolicy::Exclude);
    WeReadStore::missingRecord = 1;
    InitProbe truncated;
    truncated.identity_ = path;
    truncated.target_ = 1;
    assert(!truncated.initialize() && truncated.error == WeReadClient::Error::SdCard && !truncated.initialized_);
    WeReadStore::missingRecord = UINT32_MAX;
    sourceToc.clear();
    InitProbe absent;
    absent.identity_ = path;
    absent.target_ = 1;
    assert(!absent.initialize() && absent.error == WeReadClient::Error::SdCard);
    InitProbe cachedResume;
    cachedResume.identity_ = path;
    assert(cachedResume.initialize());  // Cached canonical UID remains readable offline without source TOC.

  } else if (scenario == "paths") {
    for (const char* token : {"../evil", "a/b", "a.b", "", "a\\b", "a%2fb"}) {
      assert(identityPath(token, "book").empty());
      assert(identityPath("account", token).empty());
    }
    for (const char* suffix : {"ch01-embed.epub", "ch4294967296-embed.epub", "ch1-embed.epub/x", "ch-embed.epub"})
      assert(!isWindowPath(std::string(kRoot) + "/a/b/" + suffix));
    for (const std::string& bad :
         {std::string(), std::string(kRoot), path + "/../book.wrd", std::string("/WeRead/book.epub")}) {
      assert(!isIdentityPath(bad));
      assert(!loadState(bad, loaded));
    }
    s.offsetBasis = 0;
    assert(!saveState(s));
    s = example();
    s.totalChapters = 0;
    assert(!saveState(s));
    s = example();
    memset(s.account, 'x', sizeof(s.account));
    assert(!saveState(s));
  } else if (scenario == "corruption") {
    strcpy(s.account, "other");
    const auto other = identityPath(s.account, s.book.bookId);
    assert(saveState(s));
    fs::copy_file(HostStorage::path(path), HostStorage::path(other), fs::copy_options::overwrite_existing);
    assert(!loadState(other, loaded) && loaded.account[0] == 0);
    fs::resize_file(HostStorage::path(path), 12);
    assert(!loadState(path, loaded));
    assert(saveState(s));
    {
      std::fstream f(HostStorage::path(other), std::ios::binary | std::ios::in | std::ios::out);
      f.seekp(20);
      f.put('!');
    }
    assert(!loadState(other, loaded));
    assert(saveState(s));
    {
      std::ofstream f(HostStorage::path(other), std::ios::binary | std::ios::app);
      f.put('!');
    }
    assert(!loadState(other, loaded));
  } else if (scenario == "recovery") {
    fs::rename(HostStorage::path(path), HostStorage::path(path + ".bak"));
    expectOffset(path, 55);
    {
      std::ofstream f(HostStorage::path(path));
      f << "interrupted";
    }
    expectOffset(path, 55);
    fs::remove(HostStorage::path(path));
    s.offset = 99;
    assert(saveState(s));
    expectOffset(path, 99);
    assert(!fs::exists(HostStorage::path(path + ".bak")));
  } else if (scenario == "failures") {
    s.offset = 99;
    HostStorage::shortWrite = true;
    assert(!saveState(s));
    expectOffset(path, 55);
    assert(!fs::exists(HostStorage::path(path + ".part")));
    HostStorage::failRename = path;
    assert(!saveState(s));
    expectOffset(path, 55);
    HostStorage::failRename = path + ".part";
    assert(!saveState(s));
    expectOffset(path, 55);
    HostStorage::failRename.clear();
    {
      std::ofstream f(HostStorage::path(path + ".part"));
      f << "stale";
    }
    HostStorage::failRemove = path + ".part";
    assert(!saveState(s));
    expectOffset(path, 55);
    HostStorage::failRemove.clear();
    fs::copy_file(HostStorage::path(path), HostStorage::path(path + ".bak"));
    HostStorage::failRemove = path + ".bak";
    assert(!saveState(s));
    expectOffset(path, 55);
    HostStorage::failRemove.clear();
    assert(saveState(s));
    expectOffset(path, 99);
  } else {
    assert(false);
  }
}
