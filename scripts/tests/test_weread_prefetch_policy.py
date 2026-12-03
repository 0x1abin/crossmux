"""Exercise real trigger and pending-navigation code with adversarial UI timing."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from test_reading_ui_regressions import method

ROOT = Path(__file__).resolve().parents[2]


class PrefetchPolicyTest(unittest.TestCase):
    def test_threshold_retry_and_ui_completion(self):
        source = (ROOT / 'src/activities/reader/EpubReaderActivity.cpp').read_text()
        poll = method(source, 'void EpubReaderActivity::pollOnDemandPrefetch(')
        program = r'''
#include <cassert>
#include <cstdint>
#include <memory>
#include "WeReadPrefetchPolicy.h"
inline std::uint32_t millis() { return 0; }
#define LOG_INF(...) ((void)0)
struct WeReadPrefetch {
 enum class State { Ready, Failed };
 State result=State::Ready; bool active=false;
 void poll() {} bool busy() const {return active;} State state() const {return result;}
};
struct Popup { bool active=false; bool isActive() const {return active;} };
struct EpubReaderActivity {
 enum class Overlay {None, Toolbar}; enum class FontPromptState {Idle, TooLarge};
 Overlay overlay=Overlay::None; Popup overlayPopup,loadFailurePopup;
 FontPromptState fontPromptState=FontPromptState::Idle;
 std::unique_ptr<WeReadPrefetch> onDemandPrefetch_=std::make_unique<WeReadPrefetch>();
 uint32_t pendingPrefetchChapter_=4; bool pendingPrefetchLast_=false,pendingPrefetchFromToc_=false;
 WeReadPrefetchPolicy prefetchPolicy_;
 int opens=0,launches=0;
 bool openOnDemandChapter(uint32_t chapter,bool,bool) {assert(chapter==4);++opens;return true;}
 bool launchOnDemandChapter(uint32_t chapter,bool) {assert(chapter==4);++launches;return true;}
 void stopOnDemandPrefetch() {onDemandPrefetch_.reset();}
 void pollOnDemandPrefetch();
};
''' + poll + r'''
int main() {
 WeReadPrefetchPolicy p;
 assert(p.due(0,true)); assert(!p.due(0,false));
 p.failed(0xfffffff0u); assert(!p.due(10,true)); assert(p.due(30000,true));
 p.failed(30000); assert(!p.due(99999,true)); p.interrupted(); assert(p.due(99999,true));
 p.failed(100); assert(!p.due(101,true)); p.succeeded(); assert(p.due(101,true));
 EpubReaderActivity back;back.pollOnDemandPrefetch();assert(back.opens==1&&back.pendingPrefetchChapter_==UINT32_MAX);
 EpubReaderActivity toolbar;toolbar.overlay=EpubReaderActivity::Overlay::Toolbar;toolbar.pollOnDemandPrefetch();assert(toolbar.opens==0&&toolbar.launches==0);
 EpubReaderActivity popup;popup.overlayPopup.active=true;popup.pollOnDemandPrefetch();assert(popup.opens==0&&popup.launches==0);
 EpubReaderActivity ready;ready.pollOnDemandPrefetch();assert(ready.opens==1);ready.pollOnDemandPrefetch();assert(ready.opens==1);
 EpubReaderActivity busy;busy.onDemandPrefetch_->active=true;busy.pollOnDemandPrefetch();assert(busy.opens==0&&busy.pendingPrefetchChapter_==4);
 // A release frame after the request must not cancel the queued chapter jump.
 busy.onDemandPrefetch_->active=false;busy.onDemandPrefetch_->result=WeReadPrefetch::State::Ready;busy.pollOnDemandPrefetch();assert(busy.opens==1);
 EpubReaderActivity failed;failed.onDemandPrefetch_->result=WeReadPrefetch::State::Failed;failed.pollOnDemandPrefetch();assert(failed.opens==0&&failed.launches==1&&failed.pendingPrefetchChapter_==UINT32_MAX);
}
'''
        with tempfile.TemporaryDirectory() as directory:
            cpp = Path(directory) / 'check.cpp'
            executable = Path(directory) / 'check'
            cpp.write_text(program)
            subprocess.run([shutil.which('clang++') or 'c++', '-std=c++20', '-Wall', '-Wextra', '-Werror',
                            '-I'+str(ROOT / 'src/activities/apps/weread'), str(cpp), '-o', str(executable)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == '__main__':
    unittest.main()
