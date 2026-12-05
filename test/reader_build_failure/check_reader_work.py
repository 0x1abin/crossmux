"""Execute production idle-build policy with lightweight Section/HAL collaborators."""
from pathlib import Path
import subprocess
import sys
import tempfile

repo = Path(__file__).resolve().parents[2]
source = (repo / 'src/activities/reader/EpubReaderActivity.cpp').read_text()

def method(name, returns='bool'):
    start = source.index(returns + ' EpubReaderActivity::' + name + '(')
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

prelude = r'''
#include <cassert>
#include <cstdint>
#include <memory>
#include <optional>
#include "activities/reader/ReaderWorkPolicy.h"
#define LOG_DBG(...) ((void)0)
[[maybe_unused]] struct { struct { bool enabled=true; } ble; } SETTINGS;
uint32_t now=0, backgroundBuildStartedMs=0;
uint32_t millis(){return now;}
bool yieldBackgroundBuild(){return readerwork::yieldBackground(backgroundBuildStartedMs, now, false, false);}
bool inputActive=false, lockAvailable=true;
bool buildInputActive(){return inputActive;}
struct RenderLock {
  enum class Mode { Try };
  explicit RenderLock(Mode){}
  bool ownsLock(){return lockAvailable;}
};
uint32_t loans=0;
struct Renderer { uint32_t frameBufferLoanCount(){return loans;} };
struct ReaderRenderSpec {};
struct Section {
  enum class BuildError { None, Io };
  int currentPage=3, pageCount=4, calls=0, suspends=0, starts=0, pages=0;
  bool building=true, partial=false, complete=false, succeeds=true, startOk=true, usedCallback=false;
  bool isBuilding(){return building;}
  bool isPartial(){return partial;}
  bool isBuildComplete(){return complete;}
  bool startBuild(ReaderRenderSpec){++starts; building=startOk; return startOk;}
  BuildError buildError(){return succeeds ? BuildError::None : BuildError::Io;}
  bool buildSomeMore(int n, bool(*yield)()){
    ++calls; pages=n; usedCallback=yield!=nullptr; ++pageCount; ++loans;
    now+=readerwork::BackgroundBudgetMs; assert(yield()); return succeeds;
  }
  void suspendBuild(){++suspends;building=false;partial=true;}
};
struct EpubReaderActivity {
  std::unique_ptr<Section> section=std::make_unique<Section>();
  int buildViewportWidth=600, buildViewportHeight=800;
  int cachedChapterTotalPageCount=0, failures=0, updates=0;
  std::optional<int> cachedVisibleTextOffset;
  static constexpr int BUILD_WINDOW_AHEAD=5, PARTIAL_REBUILD_START_MARGIN=2;
  bool heapOk=true, partialNeeded=false, buttonPressed=false, wanted=true, pageBufferStale=false;
  int pendingManualTurn=0;
  enum class Overlay { None, Toolbar };
  Overlay overlay=Overlay::None;
  Renderer renderer;
  bool anyButtonPressed(){return buttonPressed;}
  bool backgroundBuildWanted(){return wanted;}
  void backgroundBuildTick();
  bool needsPartialRebuild(){return partialNeeded;}
  ReaderRenderSpec effectiveRenderSpec(int,int){return {};}
  void prepareChapterBuild(){}
  bool handleBuildFailure(const char*,Section::BuildError){++failures;section.reset();return false;}
  void requestUpdate(){++updates;}
  bool applyDeferredReposition(){return false;}
  bool buildTickHeapGate(){return heapOk;}
  bool updateChapterBuild();
};
'''
checks = r'''
int main(){
  using namespace readerwork;
  static_assert(ForegroundPages==1 && BackgroundPages==1);
  assert(!yieldBackground(1,8,false,false));
  assert(yieldBackground(1,9,false,false));
  assert(yieldBackground(UINT32_MAX-3,4,false,false));
  assert(yieldBackground(1,1,true,false));
  assert(yieldBackground(1,1,false,true));
  EpubReaderActivity idle;
  inputActive=true; idle.backgroundBuildTick(); assert(idle.section->calls==0);
  inputActive=false; idle.pendingManualTurn=1; idle.backgroundBuildTick(); assert(idle.section->calls==0);
  idle.pendingManualTurn=0; idle.buttonPressed=true; idle.backgroundBuildTick(); assert(idle.section->calls==0);
  idle.buttonPressed=false; lockAvailable=false; idle.backgroundBuildTick(); assert(idle.section->calls==0);
  lockAvailable=true; idle.overlay=EpubReaderActivity::Overlay::Toolbar;
  idle.backgroundBuildTick(); assert(idle.section->calls==0);
  idle.overlay=EpubReaderActivity::Overlay::None; idle.backgroundBuildTick();
  assert(idle.section->calls==1 && idle.pageBufferStale && idle.updates==1);
  EpubReaderActivity idleFailure; idleFailure.section->succeeds=false; idleFailure.backgroundBuildTick();
  assert(!idleFailure.section && idleFailure.failures==1 && idleFailure.updates>=1);
  EpubReaderActivity r;
  assert(r.updateChapterBuild());
  assert(r.section->calls==1 && r.section->pages==1 && r.section->usedCallback);
  r.heapOk=false; assert(r.updateChapterBuild()); assert(r.section->calls==1);
  r.heapOk=true; r.section->pageCount=10;
  assert(r.updateChapterBuild());
#if CONFIG_IDF_TARGET_ESP32C3
  assert(r.section->calls==1 && r.section->suspends==1);
  r.partialNeeded=true; assert(r.updateChapterBuild()); assert(r.section->starts==1);
#else
  assert(r.section->calls==2 && r.section->suspends==0);
#endif
  EpubReaderActivity reposition; reposition.section->pageCount=100;
  reposition.cachedVisibleTextOffset=50; assert(reposition.updateChapterBuild());
  assert(reposition.section->calls==1 && reposition.section->suspends==0);
  EpubReaderActivity failure; failure.section->succeeds=false;
  assert(!failure.updateChapterBuild()); assert(failure.failures==1 && failure.updates==1);
  EpubReaderActivity partial; partial.partialNeeded=true; partial.section->building=false;
  assert(partial.updateChapterBuild()); assert(partial.section->starts==1 && partial.section->calls==1);
  EpubReaderActivity startFailure; startFailure.partialNeeded=true; startFailure.section->startOk=false;
  assert(!startFailure.updateChapterBuild()); assert(startFailure.failures==1);
}
'''
# Integration guard: idle work remains after touch/page-turn dispatch. Full
# percentage builds still use create, while every incremental foreground call
# uses the one-page policy. Runtime tests above exercise the production method.
loop = source[source.index('void EpubReaderActivity::loop()'):source.index('bool EpubReaderActivity::isAtEndOfBook()')]
assert 'updateChapterBuild()' not in loop
assert loop.index('ReaderUtils::detectTouchPageTurn') < loop.index('idleFontPrewarmTick()') < loop.index('backgroundBuildTick()')
assert source.count('section->buildSomeMore(readerwork::ForegroundPages)') == 3
assert source.count('updateChapterBuild();') == 1
assert 'fcm->releaseSdFontCaches();' in source
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'reader-work.cpp'
    cpp.write_text(prelude + method('updateChapterBuild') + method('backgroundBuildTick', 'void') + checks)
    for c3 in (0, 1):
        binary = Path(tmp) / f'reader-work-{c3}'
        subprocess.run([sys.argv[1], '-std=c++17', '-Wall', '-Wextra', '-Werror',
                        '-DFREEINK_CAP_BLE_HID_HOST=1', f'-DCONFIG_IDF_TARGET_ESP32C3={c3}',
                        '-I' + str(repo / 'src'), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
print('Reader work policy: PSRAM/non-PSRAM idle build, resume, pressure, failure, input/budget passed')
