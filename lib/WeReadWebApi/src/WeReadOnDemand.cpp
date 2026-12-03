#include "WeReadOnDemand.h"

#include <cstdio>
#include <cstring>

namespace WeReadOnDemand {
namespace {
constexpr size_t kSize = 516;
constexpr uint8_t kVersion = 2;

bool token(const char* text) {
  if (!text || !text[0]) return false;
  for (size_t i = 0; i < 64; ++i) {
    const char c = text[i];
    if (!c) return true;
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
      return false;
  }
  return false;
}

bool valid(const State& s) {
  return token(s.account) && token(s.book.bookId) && token(s.chapterUid) &&
         memchr(s.book.title, 0, sizeof(s.book.title)) && memchr(s.book.author, 0, sizeof(s.book.author)) &&
         s.totalChapters > 0 && s.totalChapters <= INT32_MAX && s.chapterIndex < s.totalChapters &&
         s.offsetBasis <= 2 && s.generation < kMaxGenerations && (s.offsetBasis != 0 || s.offset == 0) &&
         (s.imagePolicy == WeReadStore::ImagePolicy::Embed || s.imagePolicy == WeReadStore::ImagePolicy::Exclude);
}

void put32(uint8_t* p, uint32_t v) {
  for (unsigned i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (i * 8));
}
uint32_t get32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint32_t checksum(const uint8_t* p) {
  uint32_t value = 2166136261U;
  for (size_t i = 0; i < kSize - 4; ++i) value = (value ^ p[i]) * 16777619U;
  return value;
}
void text(uint8_t* out, const char* in) { memcpy(out, in, strlen(in)); }

void encode(const State& s, bool window, uint8_t* b) {
  memset(b, 0, kSize);
  memcpy(b, "WOD2", 4);
  b[4] = kVersion;
  b[6] = static_cast<uint8_t>(kSize);
  b[7] = static_cast<uint8_t>(kSize >> 8);
  b[8] = window ? 1 : 0;
  text(b + 12, s.account);
  text(b + 76, s.book.bookId);
  text(b + 140, s.book.title);
  text(b + 332, s.book.author);
  put32(b + 428, s.book.readUpdateTime);
  text(b + 432, s.chapterUid);
  put32(b + 496, s.chapterIndex);
  put32(b + 500, s.totalChapters);
  put32(b + 504, window ? 0 : s.offset);
  b[508] = window ? 0 : s.offsetBasis;
  b[509] = static_cast<uint8_t>(s.imagePolicy);
  b[510] = s.generation;
  put32(b + 512, checksum(b));
}

bool read(const std::string& path, bool window, State& s) {
  uint8_t b[kSize];
  HalFile file;
  if (!Storage.openFileForRead("WR", path, file) || file.fileSize64() != kSize ||
      file.read(b, kSize) != static_cast<int>(kSize) || memcmp(b, "WOD2", 4) || b[4] != kVersion || b[5] ||
      (uint16_t(b[6]) | (uint16_t(b[7]) << 8)) != kSize || b[8] != (window ? 1 : 0) || b[9] || b[10] || b[11] ||
      b[511] || get32(b + 512) != checksum(b))
    return false;
  State candidate;
  memcpy(candidate.account, b + 12, 64);
  memcpy(candidate.book.bookId, b + 76, 64);
  memcpy(candidate.book.title, b + 140, 192);
  memcpy(candidate.book.author, b + 332, 96);
  candidate.book.readUpdateTime = get32(b + 428);
  memcpy(candidate.chapterUid, b + 432, 64);
  candidate.chapterIndex = get32(b + 496);
  candidate.totalChapters = get32(b + 500);
  candidate.offset = get32(b + 504);
  candidate.generation = b[510];
  candidate.offsetBasis = b[508];
  candidate.imagePolicy = static_cast<WeReadStore::ImagePolicy>(b[509]);
  if (!valid(candidate) || (window && (candidate.offset || candidate.offsetBasis))) return false;
  s = candidate;
  return true;
}

bool matches(const std::string& path, const State& s, bool window) {
  return path == (window ? windowPath(s, s.chapterIndex) : identityPath(s.account, s.book.bookId));
}
bool load(const std::string& path, State& s, bool window) {
  s = {};
  if (!(window ? isWindowPath(path) : isIdentityPath(path))) return false;
  const std::string metadata = window ? path + ".wrd" : path;
  State candidate;
  if ((read(metadata, window, candidate) && matches(path, candidate, window)) ||
      (read(metadata + ".bak", window, candidate) && matches(path, candidate, window))) {
    s = candidate;
    return true;
  }
  return false;
}

// Stage is checked before publication; failed renames retain/restore the previous record.
bool publish(const std::string& part, const std::string& final) {
  const std::string backup = final + ".bak";
  if (Storage.exists(backup.c_str())) {
    if (Storage.exists(final.c_str())) {
      if (!Storage.remove(backup.c_str())) return false;
    } else if (!Storage.rename(backup.c_str(), final.c_str())) {
      return false;
    }
  }
  const bool hadFinal = Storage.exists(final.c_str());
  if (hadFinal && !Storage.rename(final.c_str(), backup.c_str())) return false;
  if (!Storage.rename(part.c_str(), final.c_str())) {
    if (hadFinal) Storage.rename(backup.c_str(), final.c_str());
    return false;
  }
  if (hadFinal) Storage.remove(backup.c_str());
  return true;
}

bool save(const std::string& path, const State& s, bool window) {
  if (!valid(s) || !matches(path, s, window)) return false;
  const std::string directory = identityPath(s.account, s.book.bookId);
  if (!Storage.ensureDirectoryExists("/.crosspoint") || !Storage.ensureDirectoryExists(kRoot) ||
      !Storage.ensureDirectoryExists((std::string(kRoot) + "/" + s.account).c_str()) ||
      !Storage.ensureDirectoryExists(directory.substr(0, directory.rfind('/')).c_str()))
    return false;
  const std::string metadata = window ? path + ".wrd" : path;
  const std::string part = metadata + ".part";
  if (Storage.exists(part.c_str()) && !Storage.remove(part.c_str())) return false;
  uint8_t bytes[kSize];
  encode(s, window, bytes);
  bool written;
  {
    HalFile file;
    written = Storage.openFileForWrite("WR", part, file) && file.write(bytes, kSize) == kSize;
    if (written) file.flush();
  }
  State checked;
  if (!written || !read(part, window, checked)) {
    Storage.remove(part.c_str());
    return false;
  }
  return publish(part, metadata);
}

bool parse(const std::string& path, bool window) {
  const size_t rootLength = strlen(kRoot);
  if (path.size() > rootLength + 240 || path.compare(0, rootLength, kRoot) || path[rootLength] != '/') return false;
  const size_t accountEnd = path.find('/', rootLength + 1);
  if (accountEnd == std::string::npos) return false;
  const size_t bookEnd = path.find('/', accountEnd + 1);
  if (bookEnd == std::string::npos) return false;
  const std::string account = path.substr(rootLength + 1, accountEnd - rootLength - 1);
  const std::string book = path.substr(accountEnd + 1, bookEnd - accountEnd - 1);
  if (!token(account.c_str()) || !token(book.c_str())) return false;
  if (!window) return path.compare(bookEnd + 1, std::string::npos, "book.wrd") == 0;
  const std::string name = path.substr(bookEnd + 1);
  if (name.compare(0, 2, "ch")) return false;
  size_t i = 2;
  auto number = [&](uint32_t& value) {
    const size_t start = i;
    value = 0;
    while (i < name.size() && name[i] >= '0' && name[i] <= '9') {
      const uint32_t digit = name[i++] - '0';
      if (value > (UINT32_MAX - digit) / 10) return false;
      value = value * 10 + digit;
    }
    return i != start && (i == start + 1 || name[start] != '0');
  };
  uint32_t index = 0, generation = 0;
  if (!number(index) || name.compare(i, 2, "-g")) return false;
  i += 2;
  if (!number(generation) || generation >= kMaxGenerations || i >= name.size() || name[i++] != '-') return false;
  const std::string embed = "-embed.epub", exclude = "-exclude.epub";
  const size_t suffix =
      name.size() >= embed.size() && name.compare(name.size() - embed.size(), embed.size(), embed) == 0
          ? embed.size()
          : exclude.size();
  if (name.size() < i + suffix || (suffix == exclude.size() && name.compare(name.size() - suffix, suffix, exclude)))
    return false;
  const auto uid = name.substr(i, name.size() - i - suffix);
  return token(uid.c_str());
}
}  // namespace

std::string identityPath(const char* account, const char* bookId) {
  if (!token(account) || !token(bookId)) return {};
  return std::string(kRoot) + "/" + account + "/" + bookId + "/book.wrd";
}
std::string windowPath(const State& s, uint32_t index) {
  const std::string identity = identityPath(s.account, s.book.bookId);
  if (identity.empty() ||
      (s.imagePolicy != WeReadStore::ImagePolicy::Embed && s.imagePolicy != WeReadStore::ImagePolicy::Exclude))
    return {};
  if (!token(s.chapterUid) || s.generation >= kMaxGenerations) return {};
  char name[112];
  snprintf(name, sizeof(name), "/ch%lu-g%u-%s-%s.epub", static_cast<unsigned long>(index),
           static_cast<unsigned>(s.generation), s.chapterUid,
           s.imagePolicy == WeReadStore::ImagePolicy::Embed ? "embed" : "exclude");
  return identity.substr(0, identity.rfind('/')) + name;
}
bool isIdentityPath(const std::string& path) { return parse(path, false); }
bool isWindowPath(const std::string& path) { return parse(path, true); }
bool loadState(const std::string& path, State& s) { return load(path, s, false); }
bool saveState(const State& s) { return save(identityPath(s.account, s.book.bookId), s, false); }
bool loadWindow(const std::string& path, State& s) { return load(path, s, true); }
bool saveWindow(const std::string& path, const State& s) { return save(path, s, true); }
bool publishWindow(const std::string& partPath, const std::string& epubPath, const State& state) {
  if (!valid(state) || !matches(epubPath, state, true) || partPath != epubPath + ".part" ||
      Storage.exists(epubPath.c_str()) || !Storage.rename(partPath.c_str(), epubPath.c_str()))
    return false;
  return saveWindow(epubPath, state);
}
}  // namespace WeReadOnDemand
