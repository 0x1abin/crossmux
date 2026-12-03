#include <HardwareSerial.h>
#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "WeReadOnDemand.h"

HardwareSerial Serial;

namespace {
class OnDemandTest : public ::testing::Test {
 protected:
  std::filesystem::path root;
  WeReadOnDemand::State state;
  void SetUp() override {
    static std::atomic<unsigned> serial{0};
    root = std::filesystem::temp_directory_path() / ("crossmux-ondemand-" + std::to_string(serial++));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    ASSERT_EQ(setenv("CROSSPOINT_SIM_SD", root.c_str(), 1), 0);
    ASSERT_TRUE(Storage.begin());
    strcpy(state.account, "12345");
    strcpy(state.book.bookId, "book-1");
    strcpy(state.book.title, "Example title");
    strcpy(state.chapterUid, "chapter_3");
    state.chapterIndex = 2;
    state.totalChapters = 10;
    state.offset = 55;
    state.offsetBasis = 2;
  }
  void TearDown() override {
    unsetenv("CROSSPOINT_SIM_SD");
    std::filesystem::remove_all(root);
  }
  std::string identity() { return WeReadOnDemand::identityPath(state.account, state.book.bookId); }
  std::filesystem::path host(const std::string& path) { return root / path.substr(1); }
};

TEST_F(OnDemandTest, RoundTripsStableIdentityAndWindowMetadata) {
  ASSERT_TRUE(WeReadOnDemand::saveState(state));
  WeReadOnDemand::State loaded;
  ASSERT_TRUE(WeReadOnDemand::loadState(identity(), loaded));
  EXPECT_STREQ(loaded.chapterUid, "chapter_3");
  EXPECT_EQ(loaded.offset, 55U);
  EXPECT_EQ(loaded.offsetBasis, 2);
  const auto path = WeReadOnDemand::windowPath(state, 2);
  ASSERT_TRUE(WeReadOnDemand::saveWindow(path, state));
  ASSERT_TRUE(WeReadOnDemand::loadWindow(path, loaded));
  EXPECT_EQ(loaded.chapterIndex, 2U);
  EXPECT_EQ(loaded.offset, 0U);
  EXPECT_EQ(loaded.offsetBasis, 0);
  EXPECT_TRUE(WeReadOnDemand::isWindowPath(path));
  EXPECT_TRUE(WeReadOnDemand::isIdentityPath(identity()));
  state.chapterIndex = 8;
  EXPECT_EQ(identity(), WeReadOnDemand::identityPath(loaded.account, loaded.book.bookId));
  EXPECT_FALSE(WeReadOnDemand::saveWindow(path, state));
}

TEST_F(OnDemandTest, RejectsUnsafeAndNoncanonicalPathsAndInvalidFields) {
  for (const char* token : {"../evil", "a/b", "a.b", "", "a\\b", "a%2fb"}) {
    EXPECT_TRUE(WeReadOnDemand::identityPath(token, "book").empty());
    EXPECT_TRUE(WeReadOnDemand::identityPath("account", token).empty());
  }
  for (const char* suffix : {"ch01-embed.epub", "ch4294967296-embed.epub", "ch1-embed.epub/x", "ch-embed.epub"})
    EXPECT_FALSE(WeReadOnDemand::isWindowPath(std::string(WeReadOnDemand::kRoot) + "/a/b/" + suffix));
  EXPECT_FALSE(WeReadOnDemand::isIdentityPath("/WeRead/book.epub"));
  EXPECT_FALSE(WeReadOnDemand::isWindowPath("/WeRead/book.epub"));
  EXPECT_FALSE(WeReadOnDemand::saveWindow("/WeRead/book.epub", state));
  state.totalChapters = 0;
  EXPECT_FALSE(WeReadOnDemand::saveState(state));
  state.totalChapters = 10;
  state.offsetBasis = 3;
  EXPECT_FALSE(WeReadOnDemand::saveState(state));
  memset(state.account, 'a', sizeof(state.account));
  EXPECT_FALSE(WeReadOnDemand::saveState(state));
}

TEST_F(OnDemandTest, RejectsTruncationCorruptionAndCrossAccountMetadata) {
  ASSERT_TRUE(WeReadOnDemand::saveState(state));
  const auto original = identity();
  strcpy(state.account, "67890");
  ASSERT_TRUE(WeReadOnDemand::saveState(state));
  const auto other = identity();
  std::filesystem::copy_file(host(original), host(other), std::filesystem::copy_options::overwrite_existing);
  WeReadOnDemand::State loaded;
  EXPECT_FALSE(WeReadOnDemand::loadState(other, loaded));
  EXPECT_EQ(loaded.account[0], 0);
  std::filesystem::resize_file(host(original), 12);
  EXPECT_FALSE(WeReadOnDemand::loadState(original, loaded));
  ASSERT_TRUE(WeReadOnDemand::saveState(state));
  {
    std::fstream file(host(other), std::ios::binary | std::ios::in | std::ios::out);
    file.seekp(20);
    file.put('!');
  }
  EXPECT_FALSE(WeReadOnDemand::loadState(other, loaded));
}

TEST_F(OnDemandTest, FailedSavePreservesPriorStateAndBackupRecoversInterruptedCommit) {
  ASSERT_TRUE(WeReadOnDemand::saveState(state));
  const auto path = identity();
  // A directory blocks staging-file creation/removal even when tests run as root.
  std::filesystem::create_directories(host(path + ".part") / "block");
  state.offset = 99;
  EXPECT_FALSE(WeReadOnDemand::saveState(state));
  WeReadOnDemand::State loaded;
  ASSERT_TRUE(WeReadOnDemand::loadState(path, loaded));
  EXPECT_EQ(loaded.offset, 55U);
  std::filesystem::remove_all(host(path + ".part"));
  std::filesystem::rename(host(path), host(path + ".bak"));
  ASSERT_TRUE(WeReadOnDemand::loadState(path, loaded));
  EXPECT_EQ(loaded.offset, 55U);
  ASSERT_TRUE(WeReadOnDemand::saveState(state));
  ASSERT_TRUE(WeReadOnDemand::loadState(path, loaded));
  EXPECT_EQ(loaded.offset, 99U);
}
}  // namespace
