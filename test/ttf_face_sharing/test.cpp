#ifdef NDEBUG
#undef NDEBUG
#endif
#include <EpdFont.h>
#include <EpdFontData.h>
#include <EpdFontFamily.h>
#include <FontPsram.h>
#include <FtFont.h>
#define private public
#include <TtfEpdFont.h>
#undef private

#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

int main(int argc, char** argv) {
  assert(argc == 2);
  std::ifstream file(argv[1], std::ios::binary);
  assert(file);
  const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
  assert(!bytes.empty());
  TtfEpdFont unloaded, rejected;
  assert(!rejected.loadVariantOf(unloaded, 10));
  TtfEpdFont master;
  master.addResidentSource(TtfEpdFont::Regular, bytes.data(), bytes.size());
  assert(master.load(12, true, 4096, 64, true));
  // Adapter output must retain the old two-load metrics and packed pixels.
  for (uint8_t style = 0; style < 4; ++style) {
    assert(master.build("Aj ", style));
    auto& face = master.faces_[style];
    for (uint32_t cp : {65u, 106u, 32u}) {
      const EpdGlyph* glyph = master.family().getGlyph(cp, static_cast<EpdFontFamily::Style>(style));
      assert(glyph);
      freeink::font::FtFont::GlyphMetrics metrics;
      const auto gid = face.ft->glyphId(cp);
      assert(face.ft->metricsGlyph26_6(gid, master.size26_6_, metrics));
      const auto* bitmap = face.ft->rasterizeGlyph26_6(gid, master.size26_6_);
      assert(bitmap);
      assert(glyph->advanceX == static_cast<uint16_t>(metrics.advance26_6 / 4));
      if (bitmap->width && bitmap->height) {
        assert(glyph->width == bitmap->width && glyph->height == bitmap->height);
        assert(glyph->left == bitmap->xoff && glyph->top == -bitmap->yoff);
        for (size_t i = 0; i < size_t(bitmap->width) * bitmap->height; ++i) {
          const auto packed = face.bmp[glyph->dataOffset + i / 2];
          assert(((packed >> ((1 - (i & 1)) * 4)) & 15) == (bitmap->pixels[i] >> 4));
        }
      } else
        assert(glyph->dataLength == 0);
    }
  }
  {
    TtfEpdFont small, large, nested;
    assert(small.loadVariantOf(master, 10, true, 4096, 64));
    assert(large.loadVariantOf(master, 20, true, 4096, 64));
    assert(nested.loadVariantOf(small, 14, true, 4096, 64));
    assert(nested.master_ == &master);
    const auto smallAdvance = small.family().getGlyph('A')->advanceX;
    const auto largeAdvance = large.family().getGlyph('A')->advanceX;
    assert(smallAdvance > 0 && largeAdvance > smallAdvance);
    assert(master.family().getData()->is4Bit && !small.family().getData()->is4Bit);
    for (uint8_t style = 0; style < 4; ++style) {
      assert(small.build("AV fi", style) && large.build("AV fi", style));
      assert(small.faces_[style].ft == master.faces_[style].ft);
      assert(large.faces_[style].ft == master.faces_[style].ft);
      if (style != TtfEpdFont::Regular) {
        TtfEpdFont::FaceLock inUse(&small, style);
        master.releaseResidentCaches();
        assert(master.faces_[style].ready);
      }
    }
    master.releaseResidentCaches();
    for (uint8_t style = 1; style < 4; ++style) assert(!master.faces_[style].ready);
    small.releaseResidentCaches();
    large.releaseResidentCaches();
    nested.releaseResidentCaches();
    for (uint8_t style = 0; style < 4; ++style) {
      assert(small.build("WAVE", style) && large.build("WAVE", style));
      assert(nested.build("WAVE", style));
    }
    assert(small.family().getGlyph('A')->advanceX == smallAdvance);
    assert(large.family().getGlyph('A')->advanceX == largeAdvance);
    small.clearCache();
    assert(small.build("A") && small.family().getGlyph('A')->advanceX == smallAdvance);
  }
  // Destroying borrowers must leave the master usable; ASan checks teardown.
  assert(master.build("AV", TtfEpdFont::Bold));
  std::cout << "Real font sharing, sizes, eviction locks, rebuild and teardown passed\n";
}
