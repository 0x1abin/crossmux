"""Compile the real on-demand store without firmware or downloaded dependencies."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class OnDemandStoreTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = shutil.which("clang++") or shutil.which("g++")
        if not compiler:
            raise unittest.SkipTest("a C++17 host compiler is required")
        cls.build = tempfile.TemporaryDirectory(prefix="weread-ondemand-build-")
        cls.addClassCleanup(cls.build.cleanup)
        cls.runner = Path(cls.build.name) / "runner"
        stubs = ROOT / "test/weread_ondemand/stubs"
        from test_reading_ui_regressions import method
        activity = (ROOT / "src/activities/apps/weread/webapi/WeReadOnDemandActivity.cpp").read_text()
        initialize = method(activity, "bool WeReadOnDemandActivity::initialize()")
        (Path(cls.build.name) / "initialize.inc").write_text(initialize.replace("WeReadOnDemandActivity::", "InitProbe::"))
        subprocess.run([
            compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror",
            "-I", str(stubs), "-I", cls.build.name, "-I", str(ROOT / "lib/WeReadWebApi/src"),
            str(stubs / "runner.cpp"),
            str(ROOT / "lib/WeReadWebApi/src/WeReadOnDemand.cpp"),
            "-o", str(cls.runner),
        ], check=True, text=True)

    def run_scenario(self, name):
        with tempfile.TemporaryDirectory(prefix="weread-ondemand-sd-") as sd:
            subprocess.run([str(self.runner), name], check=True,
                           env={**os.environ, "CROSSPOINT_SIM_SD": sd})

    def test_first_page_blocks_sleep_and_resets_once(self):
        # Compile the real guard/reset methods: a long first pagination must not
        # let the main loop commit to sleep before the first-page timer reset.
        from test_reading_ui_regressions import method
        header = (ROOT / "src/activities/reader/EpubReaderActivity.h").read_text()
        reader = (ROOT / "src/activities/reader/EpubReaderActivity.cpp").read_text()
        manager = (ROOT / "src/activities/ActivityManager.h").read_text()
        main_source = (ROOT / "src/main.cpp").read_text()
        timeout_decision = method(main_source, "if (sleepTimeoutMs > 0 && !activityManager.preventAutoSleep()")
        program = """
#include <atomic>
#include <cassert>
#include <memory>
#include <optional>
#define LOG_DBG(...) ((void)0)
unsigned long now = 1000;
unsigned long millis() { return now; }
struct Manager {
  bool blocked = false;
  bool preventAutoSleep() { return blocked; }
  std::atomic<bool> readerIdleReset{false};
""" + method(manager, "void requestReaderIdleReset()") + "\n" + method(manager, "bool consumeReaderIdleReset()") + """
};
Manager activityManager;
struct EpubReaderActivity {
  std::optional<int> onDemand_;
  std::shared_ptr<int> epub;
  std::atomic<bool> onDemandIdleResetPending_{true};
  bool automaticPageTurnActive = false;
  void finishOnDemandInitialization();
""" + method(header, "bool preventAutoSleep()").replace(" override", "") + """
};
""" + method(reader, "void EpubReaderActivity::finishOnDemandInitialization()") + """
struct SleepLoop {
  unsigned long sleepTimeoutMs = 100, lastActivityTime = 0;
  bool slept = false;
  void enterDeepSleep(bool) { slept = true; }
  void evaluate() {
""" + timeout_decision + """
  }
};
int main() {
  EpubReaderActivity reader;
  assert(!reader.preventAutoSleep());
  reader.onDemand_ = 1;
  assert(!reader.preventAutoSleep());  // Terminal load failure, no EPUB.
  reader.epub = std::make_shared<int>(1);
  assert(reader.preventAutoSleep());  // Even when the inactivity timeout has elapsed.
  reader.finishOnDemandInitialization(); // First committed page OR terminal build failure.
  assert(!reader.preventAutoSleep());
  assert(activityManager.consumeReaderIdleReset());
  assert(!activityManager.consumeReaderIdleReset());
  reader.finishOnDemandInitialization();
  assert(!activityManager.consumeReaderIdleReset()); // Repaints cannot keep the reader awake forever.
  reader.automaticPageTurnActive = true;
  assert(reader.preventAutoSleep());
  // Adversarial interleaving: the early-loop consume misses the request,
  // then the render task completes before the main timeout decision.
  EpubReaderActivity second;
  second.onDemand_ = 1;
  second.epub = std::make_shared<int>(1);
  SleepLoop loop;
  activityManager.blocked = second.preventAutoSleep();
  loop.evaluate();
  assert(!loop.slept); // First-page work protects even an expired timer.
  assert(!activityManager.consumeReaderIdleReset());
  second.finishOnDemandInitialization();
  activityManager.blocked = second.preventAutoSleep();
  loop.evaluate();
  assert(!loop.slept && loop.lastActivityTime == now); // Late request is rechecked.
  now += 100;
  loop.evaluate();
  assert(loop.slept); // Normal auto-sleep resumes after the full interval.
}
"""
        source = Path(self.build.name) / "idle.cpp"
        binary = Path(self.build.name) / "idle"
        source.write_text(program)
        compiler = shutil.which("clang++") or shutil.which("g++")
        subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        "-DENABLE_CHINESE_VERSION", "-DFREEINK_DEVICE_METALIO_EINK4_PLUS=1",
                        str(source), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)

    def test_offset_and_window_roundtrip(self):
        self.run_scenario("roundtrip")

    def test_failed_epub_metadata_publication_preserves_committed_generation(self):
        self.run_scenario("publication")

    def test_source_uid_survives_toc_reorder_and_rejects_partial_mapping(self):
        self.run_scenario("navigation")

    def test_explicit_selection_never_uses_canonical_stale_index_as_uid(self):
        self.run_scenario("initialize")

    def test_traversal_and_invalid_fields(self):
        self.run_scenario("paths")

    def test_corruption_truncation_and_account_isolation(self):
        self.run_scenario("corruption")

    def test_interrupted_publication_recovery(self):
        self.run_scenario("recovery")

    def test_write_remove_and_rename_failures_preserve_state(self):
        self.run_scenario("failures")


if __name__ == "__main__":
    unittest.main()
