#include <Arduino.h>
#include <Epub/Page.h>
#include <GfxRenderer.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <string>

#define class struct
#define private public
#include "Epub/Section.h"
#include "Epub/parsers/ChapterHtmlSlimParser.h"
#undef private
#undef class

extern bool failPageSerialization;
extern std::vector<std::string> collectedFootnotes;
extern std::vector<std::string> laidOutWords;
extern bool invalidateNextTextBlock;

namespace {
size_t failObjectSize = 0;
bool failNextArray = false;
}  // namespace

void* operator new[](const size_t size, const std::nothrow_t&) noexcept {
  if (std::exchange(failNextArray, false)) return nullptr;
  try {
    return ::operator new[](size);
  } catch (...) {
    return nullptr;
  }
}

void* operator new(const size_t size, const std::nothrow_t&) noexcept {
  if (size == failObjectSize) {
    failObjectSize = 0;
    failNextArray = false;
    invalidateNextTextBlock = false;
    return nullptr;
  }
  try {
    return ::operator new(size);
  } catch (...) {
    return nullptr;
  }
}

namespace {

class ChapterHtmlSlimParserTest : public ::testing::TestWithParam<const char*> {
 protected:
  std::string filepath = "unused.xhtml";
  GfxRenderer renderer;
  CssParser cssParser{"/tmp"};
  ChapterHtmlSlimParser parser{nullptr,
                               filepath,
                               renderer,
                               0,
                               1.0f,
                               false,
                               false,
                               0,
                               false,  // verticalBottomAlign
                               static_cast<uint16_t>(renderer.getScreenWidth()),
                               static_cast<uint16_t>(renderer.getScreenHeight()),
                               false,
                               false,
                               {},
                               true,
                               "",
                               "",
                               0,
                               {},
                               nullptr,
                               &cssParser,
                               true};

  void SetUp() override {
    ESP = {};
    collectedFootnotes.clear();
    laidOutWords.clear();
    parser.currentTextBlock = std::make_unique<ParsedText>(false, false, false, false, BlockStyle{}, true);
  }
  void TearDown() override {
    ESP = {};
    failObjectSize = 0;
    failPageSerialization = false;
    parser.abortParse();
    if (filepath != "unused.xhtml") std::filesystem::remove(filepath);
  }
  void writeHtml(const std::string& html) {
    filepath = (std::filesystem::temp_directory_path() / ("crossmux-parser-oom-" + std::to_string(getpid()) + ".xhtml"))
                   .string();
    std::ofstream(filepath) << html;
  }
};

TEST_F(ChapterHtmlSlimParserTest, NoTouchKeepsFootnotesWithoutLinkStorage) {
  parser.collectTouchLinks = false;
  parser.currentTextBlock = std::make_unique<ParsedText>(false, false, false, false, BlockStyle{}, false);
  const XML_Char* attributes[] = {"href", "#note-target", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "a", attributes);
  ChapterHtmlSlimParser::characterData(&parser, "1", 1);
  ChapterHtmlSlimParser::endElement(&parser, "a");
  ASSERT_EQ(parser.pendingFootnotes.size(), 1U);
  EXPECT_STREQ(parser.pendingFootnotes[0].second.href, "#note-target");
  EXPECT_EQ(parser.currentTextBlock->wordLinkIds.capacity(), 0U);
  EXPECT_EQ(parser.currentTextBlock->linkTargets.capacity(), 0U);
  size_t lines = 0;
  EXPECT_TRUE(
      parser.currentTextBlock->layoutAndExtractLines(renderer, 0, 400, [&](std::unique_ptr<TextBlock> line, uint32_t) {
        EXPECT_EQ(line->takeLinkSpans().capacity(), 0U);
        ++lines;
        return true;
      }));
  EXPECT_EQ(lines, 1U);
}

TEST_F(ChapterHtmlSlimParserTest, StyledHeadroomFailureStopsCallbacksAndFinish) {
  writeHtml("<html><body><p>first</p><p>second</p></body></html>");
  size_t pages = 0;
  parser.completePageFn = [&](auto, auto, auto, auto) { ++pages; };
  ASSERT_TRUE(parser.beginParse());
  ESP.maxAlloc = 16 * 1024 - 1;
  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::OutOfMemory);
  ChapterHtmlSlimParser::characterData(&parser, "ignored", 7);
  EXPECT_TRUE(parser.currentTextBlock->isEmpty());
  EXPECT_FALSE(parser.finishParse());
  EXPECT_EQ(pages, 0U);
}

TEST_F(ChapterHtmlSlimParserTest, BasicLayoutDoesNotUseStyledHeadroomGate) {
  parser.embeddedStyle = false;
  ESP.freeHeap = 48 * 1024 - 1;
  ESP.maxAlloc = 16 * 1024 - 1;
  EXPECT_TRUE(parser.checkMemory());
  EXPECT_FALSE(parser.allocationFailed());
}

TEST_F(ChapterHtmlSlimParserTest, HeadroomCrossedInsideCallbackAbortsExpat) {
  writeHtml("<html><body><p>ignored</p></body></html>");
  parser.completePageFn = [](auto, auto, auto, auto) { FAIL() << "Page emitted after OOM"; };
  ASSERT_TRUE(parser.beginParse());
  ESP.callsUntilLow = 2;
  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::OutOfMemory);
  EXPECT_EQ(XML_GetErrorCode(parser.xmlParser_), XML_ERROR_ABORTED);
  EXPECT_EQ(parser.visibleTextOffset, 0U);
  EXPECT_FALSE(parser.finishParse());
}

TEST_F(ChapterHtmlSlimParserTest, InvalidTextArenaFailsLayoutInsteadOfDroppingLine) {
  parser.currentTextBlock->addWord("first", EpdFontFamily::REGULAR);
  size_t lines = 0;
  invalidateNextTextBlock = true;
  EXPECT_FALSE(parser.currentTextBlock->layoutAndExtractLines(renderer, 0, 400, [&](auto, auto) {
    ++lines;
    return true;
  }));
  EXPECT_FALSE(invalidateNextTextBlock);
  EXPECT_EQ(lines, 0U);
}

TEST_F(ChapterHtmlSlimParserTest, TextBlockFailureInsideExpatStopsBeforeNextParagraph) {
  writeHtml("<html><body><p>first</p><p>second</p></body></html>");
  size_t pages = 0;
  parser.completePageFn = [&](auto, auto, auto, auto) { ++pages; };
  ASSERT_TRUE(parser.beginParse());
  failObjectSize = sizeof(TextBlock);
  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::OutOfMemory);
  EXPECT_EQ(XML_GetErrorCode(parser.xmlParser_), XML_ERROR_ABORTED);
  EXPECT_LT(parser.visibleTextOffset, 11U);
  EXPECT_FALSE(parser.finishParse());
  EXPECT_EQ(pages, 0U);
}

TEST_F(ChapterHtmlSlimParserTest, PageFailureStopsTableAndTrailingText) {
  writeHtml("<html><body><table><tr><td>first</td><td>second</td></tr></table><p>tail</p></body></html>");
  size_t pages = 0;
  parser.completePageFn = [&](auto, auto, auto, auto) { ++pages; };
  ASSERT_TRUE(parser.beginParse());
  failObjectSize = sizeof(Page);
  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::OutOfMemory);
  EXPECT_FALSE(parser.finishParse());
  EXPECT_EQ(pages, 0U);
}

TEST_F(ChapterHtmlSlimParserTest, LineWorkspaceFailureEmitsNothing) {
  parser.currentTextBlock->addWord("first", EpdFontFamily::REGULAR);
  parser.currentTextBlock->addWord("second", EpdFontFamily::REGULAR);
  size_t lines = 0;
  failNextArray = true;
  EXPECT_FALSE(parser.currentTextBlock->layoutAndExtractLines(renderer, 0, 400, [&](auto, auto) {
    ++lines;
    return true;
  }));
  EXPECT_FALSE(failNextArray);
  EXPECT_EQ(lines, 0U);
}

TEST_F(ChapterHtmlSlimParserTest, TableLayoutFailureStopsBeforeTrailingText) {
  writeHtml("<html><body><table><tr><td>first</td><td>second</td></tr></table><p>tail</p></body></html>");
  size_t pages = 0;
  parser.completePageFn = [&](auto, auto, auto, auto) { ++pages; };
  ASSERT_TRUE(parser.beginParse());
  failObjectSize = sizeof(TextBlock);
  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::OutOfMemory);
  EXPECT_EQ(XML_GetErrorCode(parser.xmlParser_), XML_ERROR_ABORTED);
  EXPECT_LT(parser.visibleTextOffset, 15U);
  EXPECT_FALSE(parser.finishParse());
  EXPECT_EQ(pages, 0U);
}

TEST_F(ChapterHtmlSlimParserTest, SoftFlushFailureStopsLaterCallbacks) {
  size_t pages = 0;
  parser.completePageFn = [&](auto, auto, auto, auto) { ++pages; };
  std::string text;
  for (int i = 0; i < 330; ++i) text += "word ";
  failObjectSize = sizeof(PageLine);
  ChapterHtmlSlimParser::characterData(&parser, text.data(), text.size());
  EXPECT_TRUE(parser.allocationFailed());
  const auto offset = parser.visibleTextOffset;
  ChapterHtmlSlimParser::characterData(&parser, "tail", 4);
  EXPECT_EQ(parser.visibleTextOffset, offset);
  EXPECT_FALSE(parser.finishParse());
  EXPECT_EQ(pages, 0U);
}

TEST_F(ChapterHtmlSlimParserTest, BasicLongCallbackFlushesEarlyWithoutLosingTextOrRuby) {
  parser.embeddedStyle = false;
  parser.insideBody = true;
  parser.completePageFn = [](auto, auto, auto, auto) {};
  parser.inRuby = true;
  std::string text;
  for (int i = 0; i < 1200; ++i) text += "阅读";
  ChapterHtmlSlimParser::characterData(&parser, text.data(), text.size());
  EXPECT_TRUE(laidOutWords.empty());  // A ruby group cannot be split by soft flushing.
  parser.inRuby = false;
  ChapterHtmlSlimParser::characterData(&parser, " ", 1);
  ASSERT_FALSE(parser.hasFailed());
  EXPECT_LE(parser.currentTextBlock->size(), 320U);
  EXPECT_FALSE(parser.currentTextBlock->firstLinePending);
  ASSERT_TRUE(parser.finishParse());
  std::string actual;
  for (const auto& word : laidOutWords) actual += word;
  EXPECT_EQ(actual, text);
}

TEST_F(ChapterHtmlSlimParserTest, BasicLongCallbackKeepsWindowAndFootnoteOffsets) {
  parser.embeddedStyle = false;
  parser.insideBody = true;
  size_t pages = 0;
  uint32_t lastOffset = 0;
  parser.completePageFn = [&](auto, auto, auto, uint32_t offset) {
    EXPECT_GE(offset, lastOffset);
    lastOffset = offset;
    ++pages;
  };
  std::string text;
  for (int i = 0; i < 1800; ++i) text += "word ";
  ChapterHtmlSlimParser::characterData(&parser, text.data(), text.size());
  ASSERT_FALSE(parser.hasFailed());
  EXPECT_LE(parser.currentTextBlock->size(), 320U);
  EXPECT_GT(pages, 0U);  // output happens inside this single callback
  const XML_Char* attrs[] = {"href", "#note", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "a", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "1", 1);
  ChapterHtmlSlimParser::endElement(&parser, "a");
  ASSERT_TRUE(parser.finishParse());
  ASSERT_EQ(laidOutWords.size(), 1801U);
  EXPECT_EQ(laidOutWords.back(), "1");
  for (size_t i = 0; i < 1800; ++i) EXPECT_EQ(laidOutWords[i], "word");
  ASSERT_EQ(collectedFootnotes.size(), 1U);
  EXPECT_EQ(collectedFootnotes[0], "#note");
}

TEST_F(ChapterHtmlSlimParserTest, FinishFailureDoesNotEmitTrailingPage) {
  writeHtml("<html><body>tail</body></html>");
  size_t pages = 0;
  parser.completePageFn = [&](auto, auto, auto, auto) { ++pages; };
  ASSERT_TRUE(parser.beginParse());
  ASSERT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::Done);
  failObjectSize = sizeof(TextBlock);
  EXPECT_FALSE(parser.finishParse());
  EXPECT_TRUE(parser.allocationFailed());
  EXPECT_EQ(pages, 0U);
}

TEST_F(ChapterHtmlSlimParserTest, MalformedXmlAndMissingFileAreNotOutOfMemory) {
  EXPECT_FALSE(parser.beginParse());
  EXPECT_TRUE(parser.ioFailed());
  EXPECT_FALSE(parser.allocationFailed());
  writeHtml("<html><body><p>first</body></html>");
  parser.completePageFn = [](auto, auto, auto, auto) {};
  ASSERT_TRUE(parser.beginParse());
  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::Error);
  EXPECT_FALSE(parser.ioFailed());
  EXPECT_FALSE(parser.allocationFailed());
}

TEST_F(ChapterHtmlSlimParserTest, CallbackSuspensionResumesFinalInputWithoutLosingText) {
  parser.completePageFn = [](auto, auto, auto, auto) {};
  writeHtml("<html><body><p id='start'>中文 &amp; text <b>bold</b><br/>尾声</p></body></html>");
  ASSERT_TRUE(parser.beginParse());
  size_t yields = 0;
  const auto yield = [](void* ctx) {
    ++*static_cast<size_t*>(ctx);
    return true;
  };
  bool sawSuspendedFinal = false;
  bool done = false;
  for (int step = 0; step < 1000; ++step) {
    const auto status = parser.parseStep(yield, &yields);
    ASSERT_NE(status, ChapterHtmlSlimParser::ParseStatus::Error);
    ASSERT_NE(status, ChapterHtmlSlimParser::ParseStatus::OutOfMemory);
    if (status == ChapterHtmlSlimParser::ParseStatus::Done) {
      done = true;
      break;
    }
    sawSuspendedFinal |= parser.parseFinalInput_ && parser.parseSuspended_;
    EXPECT_EQ(parser.yieldCheck_, nullptr);  // Never borrow the caller between ticks.
  }
  ASSERT_TRUE(done);
  EXPECT_TRUE(sawSuspendedFinal);
  EXPECT_GT(yields, 5U);
  ASSERT_TRUE(parser.finishParse());
  std::string visible;
  for (const auto& word : laidOutWords) visible += word;
  EXPECT_EQ(visible, "中文&textbold尾声");
}

TEST_F(ChapterHtmlSlimParserTest, SuspendedInputCannotFinalizeAndStillHonorsStop) {
  writeHtml("<html><body><p>not yet consumed</p></body></html>");
  ASSERT_TRUE(parser.beginParse());
  ASSERT_EQ(parser.parseStep([](void*) { return true; }), ChapterHtmlSlimParser::ParseStatus::More);
  ASSERT_TRUE(parser.parseSuspended_);
  EXPECT_FALSE(parser.finishParse());
  parser.requestStop();
  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::Error);
  parser.abortParse();
  EXPECT_FALSE(parser.parseSuspended_);
}

TEST_F(ChapterHtmlSlimParserTest, MalformedXmlStillFailsAfterRepeatedSuspension) {
  writeHtml("<html><body><p>text</wrong></body></html>");
  ASSERT_TRUE(parser.beginParse());
  auto status = ChapterHtmlSlimParser::ParseStatus::More;
  for (int step = 0; step < 1000 && status == ChapterHtmlSlimParser::ParseStatus::More; ++step)
    status = parser.parseStep([](void*) { return true; });
  EXPECT_EQ(status, ChapterHtmlSlimParser::ParseStatus::Error);
}

TEST_P(ChapterHtmlSlimParserTest, KeepsCssVerticalAlignAndInternalLinkMetadata) {
  const char* verticalAlign = GetParam();
  const char* expectedHref = "#note-target";
  const XML_Char* attributes[] = {"href", expectedHref, "style", verticalAlign, nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "a", attributes);
  const uint8_t linkId = parser.currentFootnoteLinkId;
  ASSERT_NE(linkId, 0u);
  ChapterHtmlSlimParser::characterData(&parser, "1", 1);
  ChapterHtmlSlimParser::endElement(&parser, "a");

  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  const auto style = parser.currentTextBlock->getWordStyleAt(0);
  const auto expectedStyle =
      std::string(verticalAlign).find("super") != std::string::npos ? EpdFontFamily::SUP : EpdFontFamily::SUB;
  EXPECT_NE(static_cast<uint8_t>(style) & static_cast<uint8_t>(expectedStyle), 0u);

  ASSERT_EQ(parser.pendingFootnotes.size(), 1u);
  const FootnoteEntry& footnote = parser.pendingFootnotes.front().second;
  EXPECT_STREQ(footnote.href, expectedHref);
  ASSERT_EQ(parser.currentTextBlock->wordLinkIds.size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->wordLinkIds.front(), linkId);
  EXPECT_TRUE(parser.currentTextBlock->linkTargetMatches(linkId, expectedHref));
}

INSTANTIATE_TEST_SUITE_P(CssVerticalAlign, ChapterHtmlSlimParserTest,
                         ::testing::Values("vertical-align: super", "vertical-align: sub"));

TEST_F(ChapterHtmlSlimParserTest, HeadingBlocksAreNotHyphenated) {
  const XML_Char* noAttributes[] = {nullptr};
  parser.hyphenationEnabled = true;

  writeHtml("<html><body></body></html>");
  ASSERT_TRUE(parser.beginParse());
  ChapterHtmlSlimParser::startElement(&parser, "h2", noAttributes);
  ChapterHtmlSlimParser::characterData(&parser, "Title ", 6);
  ASSERT_NE(parser.currentTextBlock, nullptr);
  EXPECT_FALSE(parser.currentTextBlock->isHyphenationEnabled());
  // A line break inside the heading starts another block of the same heading.
  ChapterHtmlSlimParser::startElement(&parser, "br", noAttributes);
  ChapterHtmlSlimParser::endElement(&parser, "br");
  ChapterHtmlSlimParser::characterData(&parser, "More ", 5);
  EXPECT_FALSE(parser.currentTextBlock->isHyphenationEnabled());
  ChapterHtmlSlimParser::endElement(&parser, "h2");

  ChapterHtmlSlimParser::startElement(&parser, "p", noAttributes);
  ChapterHtmlSlimParser::characterData(&parser, "Body ", 5);
  ASSERT_NE(parser.currentTextBlock, nullptr);
  EXPECT_TRUE(parser.currentTextBlock->isHyphenationEnabled());
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.abortParse();
}

class SectionMemoryTest : public ::testing::Test {
 protected:
  std::shared_ptr<Epub> epub = std::make_shared<Epub>();
  GfxRenderer renderer;
  ReaderRenderSpec spec{};

  void SetUp() override {
    ESP = {};
    // CTest launches each case in a separate process when running in parallel.
    epub->cachePath =
        (std::filesystem::temp_directory_path() / ("crossmux-section-memory-test-" + std::to_string(getpid())))
            .string();
    std::filesystem::remove_all(epub->cachePath);
    std::filesystem::create_directories(epub->cachePath + "/html");
    spec.viewportWidth = 160;
    spec.viewportHeight = 64;
    spec.lineCompression = 1;
    spec.embeddedStyle = true;
    spec.collectTouchLinks = false;
  }
  void TearDown() override {
    failObjectSize = 0;
    failNextArray = false;
    failPageSerialization = false;
    ESP = {};
    std::filesystem::remove_all(epub->cachePath);
  }
  void writeHtml(const std::string& html) { std::ofstream(epub->cachePath + "/html/0.html") << html; }
  void expectNoCache() {
    EXPECT_FALSE(std::filesystem::exists(epub->cachePath + "/sections/0.bin"));
    EXPECT_FALSE(std::filesystem::exists(epub->cachePath + "/sections/0.bin.part"));
  }
};

TEST_F(SectionMemoryTest, TallerViewportRebuildsCacheAndPreservesBodyAndOffsets) {
  std::string html = "<html><body><p>";
  for (int i = 0; i < 400; ++i) html += "word" + std::to_string(i) + " ";
  html += "</p></body></html>";
  writeHtml(html);
  spec.viewportHeight = 57;
  uint32_t offset = 0;
  uint16_t oldPageCount = 0;
  {
    Section original(epub, 0, renderer);
    ASSERT_TRUE(original.createSectionFile(spec));
    ASSERT_GT(original.pageCount, 1U);
    oldPageCount = original.pageCount;
    offset = *original.getVisibleTextOffsetForPage(1);
  }

  spec.viewportHeight += 7;
  Section rebuilt(epub, 0, renderer);
  EXPECT_FALSE(rebuilt.loadSectionFile(spec));
  laidOutWords.clear();
  ASSERT_TRUE(rebuilt.createSectionFile(spec));
  EXPECT_LT(rebuilt.pageCount, oldPageCount);
  ASSERT_EQ(laidOutWords.size(), 400U);
  for (int i = 0; i < 400; ++i) EXPECT_EQ(laidOutWords[i], "word" + std::to_string(i));
  const auto page = rebuilt.getPageForVisibleTextOffset(offset);
  ASSERT_TRUE(page.has_value());
  EXPECT_LE(*rebuilt.getVisibleTextOffsetForPage(*page), offset);
  if (*page + 1 < rebuilt.pageCount) EXPECT_GT(*rebuilt.getVisibleTextOffsetForPage(*page + 1), offset);
  Section restored(epub, 0, renderer);
  ASSERT_TRUE(restored.loadSectionFile(spec));
  EXPECT_EQ(restored.getPageForVisibleTextOffset(offset), page);
}

TEST_F(SectionMemoryTest, TallerViewportInvalidatesPartialCache) {
  std::string html = "<html><body>";
  for (int i = 0; i < 400; ++i) html += "<p>word</p>";
  html += "</body></html>";
  writeHtml(html);
  {
    Section original(epub, 0, renderer);
    ASSERT_TRUE(original.startBuild(spec));
    ASSERT_TRUE(original.buildSomeMore(1));
  }
  Section restored(epub, 0, renderer);
  ASSERT_TRUE(restored.loadSectionFile(spec));
  ASSERT_TRUE(restored.isPartial());
  spec.viewportHeight += 7;
  EXPECT_FALSE(restored.loadSectionFile(spec));
}

TEST_F(SectionMemoryTest, OomAbandonsBuildAndBasicRetryPreservesBodyAndOffsets) {
  std::string html = "<html><body><p id='start'>";
  for (int i = 0; i < 400; ++i) html += "word" + std::to_string(i) + " ";
  html += "</p></body></html>";
  writeHtml(html);
  uint32_t offset = 0;
  {
    Section section(epub, 0, renderer);
    ASSERT_TRUE(section.startBuild(spec));
    ASSERT_TRUE(section.buildSomeMore(1));
    ASSERT_TRUE(section.isBuilding());
    ASSERT_GT(section.pageCount, 1U);
    offset = *section.getVisibleTextOffsetForPage(1);
    ESP.freeHeap = 48 * 1024 - 1;
    EXPECT_FALSE(section.buildSomeMore(1));
    EXPECT_EQ(section.buildError(), Section::BuildError::OutOfMemory);
    EXPECT_FALSE(section.isBuilding());
  }
  expectNoCache();  // Destructor must not commit a partial after failure.
  laidOutWords.clear();
  spec.embeddedStyle = false;
  Section retry(epub, 0, renderer);
  ASSERT_TRUE(retry.createSectionFile(spec));
  ASSERT_EQ(laidOutWords.size(), 400U);
  for (int i = 0; i < 400; ++i) EXPECT_EQ(laidOutWords[i], "word" + std::to_string(i));
  const auto page = retry.getPageForVisibleTextOffset(offset);
  ASSERT_TRUE(page.has_value());
  EXPECT_LE(*retry.getVisibleTextOffsetForPage(*page), offset);
  EXPECT_EQ(retry.findAnchor("start"), 0);
  Section restored(epub, 0, renderer);
  ASSERT_TRUE(restored.loadSectionFile(spec));
  EXPECT_EQ(restored.getPageForVisibleTextOffset(offset), page);
  spec.embeddedStyle = true;
  EXPECT_FALSE(restored.loadSectionFile(spec));
}

// Recognising an image by its content instead of its href extension hands an
// imageCounter value to entries the old extension gate skipped, so a rebuilt
// chapter numbers its images differently. The extracted-image namespace is
// versioned for that reason: a pre-upgrade "img_*" file (and the .pxc beside it)
// must never be picked up again, because ImageBlock::ensureExtracted() accepts
// whatever file already sits at the path without checking where it came from.
// Bump this prefix in lockstep with SECTION_FILE_VERSION.
TEST_F(SectionMemoryTest, ImageCacheNamespaceIsVersionedSoPreUpgradeFilesAreNotReused) {
  writeHtml("<html><body><p>plain text</p></body></html>");
  Section section(epub, 0, renderer);
  ASSERT_TRUE(section.startBuild(spec));
  ASSERT_TRUE(section.build_ != nullptr);
  EXPECT_NE(section.build_->imageBasePath.find("/img2_"), std::string::npos)
      << "image cache base path was " << section.build_->imageBasePath;
}

TEST_F(SectionMemoryTest, ReclaimsCachesBeforeStartAndContinuation) {
  std::string html = "<html><body>";
  for (int i = 0; i < 500; ++i) html += "<p>word</p>";
  html += "</body></html>";
  writeHtml(html);
  ESP.freeHeap = 40 * 1024;
  renderer.fontCache.reclaimedBytes = 16 * 1024;
  Section section(epub, 0, renderer);
  ASSERT_TRUE(section.startBuild(spec));
  EXPECT_EQ(renderer.fontCache.releases, 1);
  ESP.freeHeap = 32 * 1024;
  renderer.fontCache.reclaimedBytes = 24 * 1024;
  ASSERT_TRUE(section.buildSomeMore(0));
  EXPECT_EQ(renderer.fontCache.releases, 2);
  EXPECT_TRUE(section.isBuildComplete());
  EXPECT_EQ(section.buildError(), Section::BuildError::None);
}

TEST_F(SectionMemoryTest, TouchCapabilityInvalidatesCompleteAndPartialCaches) {
  std::string html = "<html><body>";
  for (int i = 0; i < 400; ++i) html += "<p>word</p>";
  html += "</body></html>";
  writeHtml(html);
  for (bool partial : {false, true}) {
    spec.collectTouchLinks = true;
    {
      Section section(epub, 0, renderer);
      ASSERT_TRUE(section.startBuild(spec));
      ASSERT_TRUE(section.buildSomeMore(partial ? 1 : 0));
    }
    Section restored(epub, 0, renderer);
    ASSERT_TRUE(restored.loadSectionFile(spec));
    EXPECT_EQ(restored.isPartial(), partial);
    spec.collectTouchLinks = false;
    EXPECT_FALSE(restored.loadSectionFile(spec));
  }
}

TEST_F(SectionMemoryTest, LayoutOomAndWriteErrorNeverCommitCache) {
  writeHtml("<html><body><p>first</p><p>second</p></body></html>");
  for (bool oom : {false, true}) {
    {
      Section section(epub, 0, renderer);
      ASSERT_TRUE(section.startBuild(spec));
      if (oom)
        failObjectSize = sizeof(TextBlock);
      else
        failPageSerialization = true;
      EXPECT_FALSE(section.buildSomeMore(0));
      EXPECT_EQ(section.buildError(), oom ? Section::BuildError::OutOfMemory : Section::BuildError::Io);
      EXPECT_FALSE(section.isBuilding());
      failPageSerialization = false;
    }
    expectNoCache();
  }
  writeHtml("<html><body><p>broken</body></html>");
  Section section(epub, 0, renderer);
  EXPECT_FALSE(section.createSectionFile(spec));
  EXPECT_EQ(section.buildError(), Section::BuildError::InvalidData);
  expectNoCache();
}

TEST_F(SectionMemoryTest, InitializationFailureReleasesResourcesAndPreservesPriorCache) {
  std::string html = "<html><body>";
  for (int i = 0; i < 400; ++i) html += "<p>word</p>";
  html += "</body></html>";
  writeHtml(html);
  for (const bool partial : {false, true}) {
    {
      Section original(epub, 0, renderer);
      ASSERT_TRUE(original.startBuild(spec));
      ASSERT_TRUE(original.buildSomeMore(partial ? 1 : 0));
    }
    for (const size_t size : {sizeof(Section::BuildContext), sizeof(ChapterHtmlSlimParser), sizeof(ParsedText)}) {
      SCOPED_TRACE(size);
      const auto cachePath = epub->cachePath + "/sections/0.bin";
      std::ifstream beforeFile(cachePath, std::ios::binary);
      const std::string before{std::istreambuf_iterator<char>(beforeFile), {}};
      {
        Section section(epub, 0, renderer);
        ASSERT_TRUE(section.loadSectionFile(spec));
        failObjectSize = size;
        EXPECT_FALSE(section.startBuild(spec));
        EXPECT_EQ(failObjectSize, 0U);
        EXPECT_EQ(section.buildError(), Section::BuildError::OutOfMemory);
        EXPECT_FALSE(section.isBuilding());
        EXPECT_FALSE(section.file.isOpen());
        EXPECT_FALSE(std::filesystem::exists(section.binTmpPath()));
      }
      std::ifstream afterFile(cachePath, std::ios::binary);
      EXPECT_EQ((std::string{std::istreambuf_iterator<char>(afterFile), {}}), before);
      Section restored(epub, 0, renderer);
      ASSERT_TRUE(restored.loadSectionFile(spec));
      EXPECT_EQ(restored.isPartial(), partial);
    }
  }
}

TEST_F(SectionMemoryTest, RejectsPreviousCompleteAndPartialPaginationVersions) {
  writeHtml("<html><body><p>Book content</p></body></html>");
  spec.embeddedStyle = false;
  for (uint8_t oldVersion : {88, 89, 194, 193}) {
    {
      Section build(epub, 0, renderer);
      ASSERT_TRUE(build.createSectionFile(spec));
    }
    const auto path = epub->cachePath + "/sections/0.bin";
    {
      std::fstream output(path, std::ios::in | std::ios::out | std::ios::binary);
      ASSERT_TRUE(output.good());
      output.put(static_cast<char>(oldVersion));
    }
    Section old(epub, 0, renderer);
    EXPECT_FALSE(old.loadSectionFile(spec));
  }
}

TEST_F(SectionMemoryTest, CallbackYieldingPreservesCompleteCacheAndVisibleText) {
  std::string html = "<html><body>";
  for (int i = 0; i < 90; ++i) html += "<p id='p" + std::to_string(i) + "'>中文 &amp; words <b>bold</b><br/>尾声</p>";
  html += "<p><ruby>汉字<rt>han zi</rt></ruby><a href='#p0'>note</a></p></body></html>";
  writeHtml(html);
  spec.embeddedStyle = false;
  {
    Section full(epub, 0, renderer);
    ASSERT_TRUE(full.createSectionFile(spec));
  }
  const auto path = epub->cachePath + "/sections/0.bin";
  const auto read = [&] {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
  };
  const auto expected = read();
  const auto words = laidOutWords;
  const auto notes = collectedFootnotes;
  laidOutWords.clear();
  collectedFootnotes.clear();
  Section incremental(epub, 0, renderer);
  ASSERT_TRUE(incremental.startBuild(spec));
  int steps = 0;
  while (!incremental.isBuildComplete() && steps++ < 10000)
    ASSERT_TRUE(incremental.buildSomeMore(1, [] { return true; }));
  ASSERT_TRUE(incremental.isBuildComplete());
  EXPECT_GT(steps, 90);
  EXPECT_EQ(read(), expected);
  EXPECT_EQ(laidOutWords, words);
  EXPECT_EQ(collectedFootnotes, notes);
}

TEST_F(SectionMemoryTest, MixedChapterCacheMatchesVerifiedLayout) {
  std::string html = "<html><body><p id='start'>";
  for (int i = 0; i < 900; ++i) html += "中文正文";
  html += "<ruby>汉字<rt>han zi</rt></ruby><a href='#note'>[1]</a></p>";
  for (int i = 0; i < 80; ++i) html += "<p>English paragraph words.</p>";
  html += "<p id='note'>Footnote text.</p></body></html>";
  writeHtml(html);
  laidOutWords.clear();
  collectedFootnotes.clear();
  spec.embeddedStyle = false;
  Section section(epub, 0, renderer);
  ASSERT_TRUE(section.createSectionFile(spec));
  const auto path = epub->cachePath + "/sections/0.bin";
  std::ifstream file(path, std::ios::binary);
  std::string bytes{std::istreambuf_iterator<char>(file), {}};
  uint64_t digest = 14695981039346656037ULL;
  const auto append = [&digest](const std::string& value) {
    for (const unsigned char byte : value) digest = (digest ^ byte) * 1099511628211ULL;
  };
  ASSERT_FALSE(bytes.empty());
  EXPECT_EQ(static_cast<uint8_t>(bytes.front()), 90);
  ASSERT_EQ(static_cast<uint8_t>(bytes[11]), 3);
  bytes.erase(11, 1);  // Western indent width appended to the preserved tri-state schema.
  bytes.erase(12, 1);  // vertical bottom-align toggle appended after alignment.
  // Normalize the two new spacing bytes and their absolute file offsets back
  // to the historical v70 layout; keep its verified digest unchanged.
  constexpr size_t spacingOffset = 21;
  ASSERT_EQ(static_cast<uint8_t>(bytes[spacingOffset]), 0);
  ASSERT_EQ(static_cast<uint8_t>(bytes[spacingOffset + 1]), 100);
  bytes.erase(spacingOffset, 2);
  const auto readOffset = [&bytes](size_t position) {
    uint32_t value;
    std::memcpy(&value, bytes.data() + position, sizeof(value));
    return value;
  };
  const auto adjustOffset = [&bytes, &readOffset](size_t position) {
    const uint32_t value = readOffset(position) - 4;
    std::memcpy(bytes.data() + position, &value, sizeof(value));
  };
  // pageCount follows spacing; the next five fields address tables in the file.
  for (size_t position = spacingOffset + 2; position < spacingOffset + 22; position += 4) adjustOffset(position);
  const uint32_t pageLut = readOffset(spacingOffset + 2);
  const uint32_t anchorMap = readOffset(spacingOffset + 6);
  for (size_t position = pageLut; position < anchorMap; position += 4) adjustOffset(position);
  bytes.front() = 70;
  append(bytes);
  std::string actualVisible;
  for (const auto& word : laidOutWords) actualVisible += word;
  std::string expectedVisible;
  for (int i = 0; i < 900; ++i) expectedVisible += "中文正文";
  expectedVisible += "汉字[1]";
  for (int i = 0; i < 80; ++i) expectedVisible += "Englishparagraphwords.";
  expectedVisible += "Footnotetext.";
  EXPECT_EQ(actualVisible, expectedVisible);  // No dropped or duplicated words across soft flush/page moves.
  for (const auto& word : laidOutWords) append(word);
  for (const auto& href : collectedFootnotes) append(href);
  // Pre-refactor cache, text and footnotes. The expected value tracks the
  // section cache header: the digest moved each time the header gained a field
  // (image-prefix 64->66, first-line indent 66->68, paragraph spacing 68->70,
  // character/word spacing 70->76 and the vertical bottom-align toggle, which
  // is normalized away together with the indent/spacing bytes). The leading
  // version byte is normalized to 70 so a version bump alone never moves the
  // digest.
  // CSS19 widow/orphan flow changes page boundaries even without embedded CSS.
  // The complete visible text is checked independently above; this snapshot
  // fixes the new LUT/anchor layout while keeping the old header normalization.
  EXPECT_EQ(digest, 13619351531823302489ULL);
}

TEST_F(SectionMemoryTest, CssCacheOomIsReportedAndBasicBuildDoesNotHydrateCss) {
  writeHtml("<html><body><p>text</p></body></html>");
  CssParser css(epub->cachePath);
  const auto cssPath = epub->cachePath + "/style.css";
  std::ofstream(cssPath) << "p { margin-top: 20px; }";
  HalFile source;
  ASSERT_TRUE(Storage.openFileForRead("TEST", cssPath, source));
  ASSERT_EQ(css.loadFromStream(source), CssParser::ParseResult::Complete);
  ASSERT_TRUE(css.saveToCache(true));
  css.clear();
  epub->css = &css;
  Section section(epub, 0, renderer);
  failNextArray = true;
  EXPECT_FALSE(section.startBuild(spec));
  EXPECT_EQ(section.buildError(), Section::BuildError::OutOfMemory);
  EXPECT_FALSE(failNextArray);
  expectNoCache();
  spec.embeddedStyle = false;
  ASSERT_TRUE(section.createSectionFile(spec));
  EXPECT_EQ(css.ruleCount(), 0U);
  spec.embeddedStyle = true;
  failNextArray = true;
  EXPECT_FALSE(section.startBuild(spec));
  EXPECT_EQ(section.buildError(), Section::BuildError::OutOfMemory);
  EXPECT_FALSE(section.isBuilding());
  EXPECT_FALSE(section.file.isOpen());
  EXPECT_FALSE(std::filesystem::exists(section.binTmpPath()));
  EXPECT_EQ(css.ruleCount(), 0U);
  spec.embeddedStyle = false;
  Section restored(epub, 0, renderer);
  EXPECT_TRUE(restored.loadSectionFile(spec));
}

TEST_F(ChapterHtmlSlimParserTest, FirstLineIndentPreservesCssAndExplicitOverrides) {
  for (const bool spacing : {false, true}) {
    for (const int cssIndent : {-16, 0, 24}) {
      BlockStyle style;
      style.textIndentDefined = true;
      style.textIndent = cssIndent;
      ParsedText text(spacing, FirstLineIndent::Auto, false, false, style);
      text.isNaturalAlign = true;
      text.addWord("word", EpdFontFamily::REGULAR);
      EXPECT_EQ(text.resolveFirstLineIndent(true, renderer, 0), cssIndent);
      text.firstLineIndent = FirstLineIndent::NoIndent;
      EXPECT_EQ(text.resolveFirstLineIndent(true, renderer, 0), 0);
      text.firstLineIndent = FirstLineIndent::Indent;
      EXPECT_EQ(text.resolveFirstLineIndent(true, renderer, 0), 12);
      text.addWord("中文", EpdFontFamily::REGULAR);
      EXPECT_EQ(text.resolveFirstLineIndent(true, renderer, 0),
                2 * renderer.getTextAdvanceX(0, "我", EpdFontFamily::REGULAR));
      EXPECT_EQ(text.resolveFirstLineIndent(false, renderer, 0), 0);
      text.firstLinePending = false;
      EXPECT_EQ(text.resolveFirstLineIndent(true, renderer, 0), 0);
    }
  }
  ParsedText automatic(false, FirstLineIndent::Auto);
  automatic.isNaturalAlign = true;
  EXPECT_EQ(automatic.resolveFirstLineIndent(true, renderer, 0), 0);
}

TEST_F(SectionMemoryTest, FirstLineIndentRoundTripsAndInvalidatesChangedAndLegacyCaches) {
  std::string html = "<html><body>";
  for (int i = 0; i < 400; ++i) html += "<p>word</p>";
  html += "</body></html>";
  writeHtml(html);
  for (const bool partial : {false, true}) {
    for (const uint8_t mode : {FirstLineIndent::Auto, FirstLineIndent::Indent, FirstLineIndent::NoIndent}) {
      spec.firstLineIndent = mode;
      {
        Section section(epub, 0, renderer);
        ASSERT_TRUE(section.startBuild(spec));
        ASSERT_TRUE(section.buildSomeMore(partial ? 1 : 0));
      }
      {
        Section restored(epub, 0, renderer);
        ASSERT_TRUE(restored.loadSectionFile(spec));
        EXPECT_EQ(restored.isPartial(), partial);
      }
      auto changed = spec;
      changed.firstLineIndent = (mode + 1) % 3;
      Section mismatch(epub, 0, renderer);
      EXPECT_FALSE(mismatch.loadSectionFile(changed));
    }
  }
  for (const uint8_t oldVersion : {66, 68, 70, 71, 212, 211}) {
    Section section(epub, 0, renderer);
    ASSERT_TRUE(section.createSectionFile(spec));
    section.file.close();
    const auto cachePath = epub->cachePath + "/sections/0.bin";
    {
      std::fstream file(cachePath, std::ios::binary | std::ios::in | std::ios::out);
      ASSERT_TRUE(file.good());
      file.write(reinterpret_cast<const char*>(&oldVersion), 1);
    }
    Section legacy(epub, 0, renderer);
    EXPECT_FALSE(legacy.loadSectionFile(spec));
    EXPECT_TRUE(legacy.createSectionFile(spec));
    Section rebuilt(epub, 0, renderer);
    EXPECT_TRUE(rebuilt.loadSectionFile(spec));
  }
}

TEST_F(ChapterHtmlSlimParserTest, ParagraphSpacingLevelsAddToCssMargins) {
  constexpr int gaps[] = {0, 8, 12, 16, 20, 24};
  for (uint8_t level = 0; level < std::size(gaps); ++level) {
    parser.extraParagraphSpacing = level;
    parser.wordsExtractedInBlock = 0;
    parser.currentPage.reset();
    parser.currentPageNextY = 0;
    BlockStyle style;
    style.marginTop = 7;
    style.marginBottom = 3;
    parser.currentTextBlock = std::make_unique<ParsedText>(level, FirstLineIndent::Auto, false, false, style);
    parser.currentTextBlock->addWord("word", EpdFontFamily::REGULAR);
    parser.makePages();
    ASSERT_FALSE(parser.hasFailed());
    EXPECT_EQ(parser.currentPageNextY, 16 + 10 + gaps[level]);
  }
}

TEST_F(SectionMemoryTest, ParagraphSpacingLevelsRoundTripWithoutCollapsingToBool) {
  std::string html = "<html><body>";
  for (int i = 0; i < 400; ++i) html += "<p>word</p>";
  html += "</body></html>";
  writeHtml(html);
  spec.firstLineIndent = FirstLineIndent::NoIndent;
  for (const bool partial : {false, true}) {
    for (uint8_t level = 0; level <= 5; ++level) {
      spec.extraParagraphSpacing = level;
      {
        Section section(epub, 0, renderer);
        ASSERT_TRUE(section.startBuild(spec));
        ASSERT_TRUE(section.buildSomeMore(partial ? 1 : 0));
      }
      {
        Section restored(epub, 0, renderer);
        ASSERT_TRUE(restored.loadSectionFile(spec));
        EXPECT_EQ(restored.isPartial(), partial);
      }
      auto changed = spec;
      changed.extraParagraphSpacing = (level + 1) % 6;
      Section mismatch(epub, 0, renderer);
      EXPECT_FALSE(mismatch.loadSectionFile(changed));
    }
  }
}

TEST_F(ChapterHtmlSlimParserTest, VerticalBottomAlignDistributesEvenlyToContentBottom) {
  parser.verticalBottomAlign = true;
  parser.viewportHeight = 100;
  parser.currentLineHeight = 20;
  parser.currentPageContentBottom = 80;  // four lines at 0/20/40/60; last bottom = 80

  Page page;
  for (int16_t i = 0; i < 4; ++i) {
    page.elements.push_back(std::make_unique<PageLine>(nullptr, 0, i * 20));
  }
  parser.applyVerticalBottomAlign(&page);

  // leftover = 100 - 80 = 20 over 3 gaps -> +6/gap plus remainder 2 spread on the
  // first two gaps. First line stays at the top; the last line shifts by the full
  // leftover so its bottom lands exactly on viewportHeight.
  ASSERT_EQ(page.elements.size(), 4U);
  EXPECT_EQ(page.elements[0]->yPos, 0);
  EXPECT_EQ(page.elements[1]->yPos, 20 + 7);
  EXPECT_EQ(page.elements[2]->yPos, 40 + 14);
  EXPECT_EQ(page.elements[3]->yPos, 60 + 20);
}

TEST_F(ChapterHtmlSlimParserTest, VerticalBottomAlignCapsSparsePageGapGrowth) {
  parser.verticalBottomAlign = true;
  parser.viewportHeight = 100;
  parser.currentLineHeight = 20;
  parser.currentPageContentBottom = 20;  // two lines at 0 and 20; last bottom = 20

  Page page;
  page.elements.push_back(std::make_unique<PageLine>(nullptr, 0, 0));
  page.elements.push_back(std::make_unique<PageLine>(nullptr, 0, 20));
  parser.applyVerticalBottomAlign(&page);

  // leftover = 80 over one gap, but the safety cap is lineHeight/2 = 10: the gap
  // grows by only 10 (second line -> y 30) and the excess stays at the bottom,
  // instead of one enormous gap in the middle of a two-line page.
  ASSERT_EQ(page.elements.size(), 2U);
  EXPECT_EQ(page.elements[0]->yPos, 0);
  EXPECT_EQ(page.elements[1]->yPos, 30);
}

TEST_F(ChapterHtmlSlimParserTest, BottomAlignMovesRaisedLinksWithTheirLines) {
  parser.verticalBottomAlign = true;
  parser.viewportHeight = 100;
  parser.currentLineHeight = 20;
  parser.currentPageContentBottom = 80;
  Page page;
  page.elements.reserve(4);
  for (int16_t i = 0; i < 4; ++i) page.elements.push_back(std::make_unique<PageLine>(nullptr, 0, i * 20));
  ASSERT_TRUE(page.links.resize(3));
  page.links[0].y = -3;
  page.links[1].y = 17;
  page.links[2].y = 64;
  parser.currentPageLinkLines[0] = 0;
  parser.currentPageLinkLines[1] = 1;
  parser.currentPageLinkLines[2] = 3;
  parser.applyVerticalBottomAlign(&page);
  EXPECT_EQ(page.links[0].y, -3);
  EXPECT_EQ(page.links[1].y, 24);
  EXPECT_EQ(page.links[2].y, 84);
}

TEST_F(ChapterHtmlSlimParserTest, BottomAlignSkipsTablesRulesAndDisabledPages) {
  parser.viewportHeight = 100;
  parser.currentLineHeight = 20;
  parser.currentPageContentBottom = 40;
  enum class ExcludedPage { Disabled, GridTable, HorizontalRule };
  for (const auto kind : {ExcludedPage::Disabled, ExcludedPage::GridTable, ExcludedPage::HorizontalRule}) {
    Page page;
    page.elements.reserve(3);
    page.elements.push_back(std::make_unique<PageLine>(nullptr, 0, 0));
    page.elements.push_back(std::make_unique<PageLine>(nullptr, 0, 20));
    parser.verticalBottomAlign = kind != ExcludedPage::Disabled;
    parser.currentPageHasGridTable = kind == ExcludedPage::GridTable;
    if (kind == ExcludedPage::HorizontalRule)
      page.elements.push_back(std::make_unique<PageHorizontalRule>(100, 2, 0, 40));
    parser.applyVerticalBottomAlign(&page);
    EXPECT_EQ(page.elements[1]->yPos, 20);
  }
  ASSERT_TRUE(parser.allocatePage());
  EXPECT_FALSE(parser.currentPageHasGridTable);
}

TEST_F(ChapterHtmlSlimParserTest, BottomAlignKeepsTocAndTxtChapterEndPagesTopAligned) {
  parser.verticalBottomAlign = true;
  parser.viewportHeight = 100;
  for (const bool txt : {false, true}) {
    parser.txtChapterBoundaries = txt;
    parser.tocAnchors = txt ? std::vector<std::string>{} : std::vector<std::string>{"next"};
    parser.pendingAnchorId = "next";
    ASSERT_TRUE(parser.allocatePage());
    parser.currentPage->elements.reserve(3);
    for (int16_t y : {0, 16, 32}) parser.currentPage->elements.push_back(std::make_unique<PageLine>(nullptr, 0, y));
    parser.currentPageNextY = parser.currentPageContentBottom = 48;
    parser.currentLineHeight = 16;
    bool completed = false;
    parser.completePageFn = [&](std::unique_ptr<Page> page, auto, auto, auto) {
      completed = true;
      ASSERT_EQ(page->elements.size(), 3u);
      EXPECT_EQ(page->elements[1]->yPos, 16);
      EXPECT_EQ(page->elements[2]->yPos, 32);
    };
    parser.flushPendingAnchor();
    EXPECT_TRUE(completed);
    EXPECT_TRUE(parser.currentPage->elements.empty());
  }
}

}  // namespace

TEST_F(SectionMemoryTest, BottomAlignRejectsOppositeToggleAndMalformedByteInCompleteAndPartialCaches) {
  std::string html = "<html><body>";
  html.reserve(6000);
  for (int i = 0; i < 400; ++i) html += "<p>word</p>";
  html += "</body></html>";
  writeHtml(html);
  for (const bool partial : {false, true}) {
    for (const bool enabled : {false, true}) {
      spec.verticalBottomAlign = enabled;
      {
        Section build(epub, 0, renderer);
        ASSERT_TRUE(build.startBuild(spec));
        ASSERT_TRUE(build.buildSomeMore(partial ? 1 : 0));
      }
      const auto path = epub->cachePath + "/sections/0.bin";
      std::ifstream input(path, std::ios::binary);
      const std::string bytes{std::istreambuf_iterator<char>(input), {}};
      ASSERT_GT(bytes.size(), 47u);
      EXPECT_EQ(static_cast<uint8_t>(bytes.front()), partial ? 192 : 90);
      {
        Section same(epub, 0, renderer);
        ASSERT_TRUE(same.loadSectionFile(spec));
        EXPECT_EQ(same.isPartial(), partial);
      }
      auto changed = spec;
      changed.verticalBottomAlign = !enabled;
      Section mismatch(epub, 0, renderer);
      EXPECT_FALSE(mismatch.loadSectionFile(changed));
      auto malformed = bytes;
      malformed[13] = 2;
      {
        std::ofstream(path, std::ios::binary).write(malformed.data(), malformed.size());
      }
      Section invalid(epub, 0, renderer);
      EXPECT_FALSE(invalid.loadSectionFile(spec));
    }
  }
}

TEST_F(SectionMemoryTest, TocAnchorsTrackSubchaptersDuringBuildAndAfterReload) {
  epub->tocItems = {{"chapter.xhtml", "", 0}, {"chapter.xhtml", "first", 0}, {"chapter.xhtml", "second", 0}};
  std::string html = "<html><body><h2 id='first'>First</h2><p>";
  for (int i = 0; i < 240; ++i) html += "first ";
  html += "</p><h2 id='second'>Second</h2><p>";
  for (int i = 0; i < 240; ++i) html += "second ";
  html += "</p></body></html>";
  writeHtml(html);
  Section section(epub, 0, renderer);
  ASSERT_TRUE(section.startBuild(spec));
  ASSERT_TRUE(section.buildSomeMore(1));
  EXPECT_EQ(section.getTocIndexForPage(0), 1);
  ASSERT_TRUE(section.buildSomeMore(0));
  const auto first = section.getPageForAnchor("first");
  const auto second = section.getPageForAnchor("second");
  ASSERT_TRUE(first.has_value());
  ASSERT_TRUE(second.has_value());
  ASSERT_GT(*second, *first);
  EXPECT_EQ(section.getTocIndexForPage(*first), 1);
  EXPECT_EQ(section.getTocIndexForPage(*second), 2);
  Section restored(epub, 0, renderer);
  ASSERT_TRUE(restored.loadSectionFile(spec));
  EXPECT_EQ(restored.getTocIndexForPage(*first), 1);
  EXPECT_EQ(restored.getTocIndexForPage(*second), 2);
  uint32_t mapStart = 0;
  {
    HalFile file;
    uint16_t count = 0;
    ASSERT_TRUE(restored.openAnchorMap(file, count));
    ASSERT_EQ(count, 2);
    mapStart = file.position();
  }
  // A truncated anchor must not be mistaken for the second chapter.
  std::filesystem::resize_file(epub->cachePath + "/sections/0.bin", mapStart + 1);
  EXPECT_EQ(restored.getTocIndexForPage(*second), 0);
}

TEST_F(SectionMemoryTest, RejectsOldCompleteAndPartialVersionsBeforeReadingNewBlocks) {
  writeHtml("<html><body><p>one</p><p>two</p></body></html>");
  for (const uint8_t legacy :
       {uint8_t{76}, uint8_t{77}, uint8_t{206}, uint8_t{205}, uint8_t{84}, uint8_t{85}, uint8_t{198}, uint8_t{197}}) {
    Section section(epub, 0, renderer);
    ASSERT_TRUE(section.createSectionFile(spec));
    {
      HalFile file;
      ASSERT_TRUE(file.open((epub->cachePath + "/sections/0.bin").c_str(), "rb+"));
      ASSERT_EQ(file.write(&legacy, sizeof(legacy)), sizeof(legacy));
    }
    Section restored(epub, 0, renderer);
    EXPECT_FALSE(restored.loadSectionFile(spec));
  }
}
