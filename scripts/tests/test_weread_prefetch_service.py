"""Compile the production prefetch owner and exercise task/radio ownership on the host."""
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


class PrefetchLifecycleTest(unittest.TestCase):
    def test_lifecycle(self):
        compiler = shutil.which("clang++") or shutil.which("g++")
        if not compiler:
            self.skipTest("C++ compiler unavailable")
        with tempfile.TemporaryDirectory() as directory:
            main = pathlib.Path(directory) / "main.cpp"
            main.write_text(r'''
#include "WeReadPrefetch.h"
int main(){
 WeReadOnDemand::State book;
 WeReadPrefetch owner;
 cacheHit=true; assert(owner.start(book,1)); assert(owner.state()==WeReadPrefetch::State::Ready); assert(begins==0&&wifiMode==0);
 cacheHit=false; sessionValid=false; assert(!owner.start(book,1)); assert(begins==0); sessionValid=true;
 admission=false; assert(!owner.start(book,1)); assert(owner.state()==WeReadPrefetch::State::Deferred); admission=true;
 allocateFail=true; assert(!owner.start(book,1)); assert(owner.state()==WeReadPrefetch::State::Deferred); allocateFail=false;
 lowHeap=true;assert(owner.start(book,1));owner.poll();assert(!owner.busy()&&wifiMode==0);lowHeap=false;
 assert(owner.start(book,1));owner.poll();while(owner.busy()){owner.poll();std::this_thread::yield();}
 assert(owner.state()==WeReadPrefetch::State::Ready&&wifiMode==0&&resets==1);
 wifiMode=1;allowComplete=false;entered=false;assert(owner.start(book,1));owner.poll();while(!entered)std::this_thread::yield();owner.stop();
 assert(owner.state()==WeReadPrefetch::State::Cancelled&&wifiMode==1&&resets==2);
 owner.stop();assert(resets==2);assert(owner.targetIndex()==1);
}
''')
            executable = pathlib.Path(directory) / "prefetch"
            subprocess.run([
                compiler, "-std=c++20", "-pthread", "-DENABLE_CHINESE_VERSION",
                "-DFREEINK_DEVICE_METALIO_EINK4_PLUS=1",
                "-I" + str(ROOT / "scripts/tests/stubs/weread_prefetch"),
                "-I" + str(ROOT / "src/activities/apps/weread"),
                str(ROOT / "src/activities/apps/weread/WeReadPrefetch.cpp"),
                str(main), "-o", str(executable),
            ], check=True, text=True)
            subprocess.run([str(executable)], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
