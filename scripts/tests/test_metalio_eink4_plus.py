"""S31 software contracts; these checks do not replace physical acceptance."""
import configparser
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SDK = ROOT / 'freeink-sdk'


class MetalioPlusTest(unittest.TestCase):
    def test_driver_and_input(self):
        subprocess.run(['python3', str(SDK / 'libs/display/FreeInkDisplay/test/host/run_metalio_plus_native_gray.py')], check=True)
        subprocess.run(['python3', str(SDK / 'libs/display/FreeInkDisplay/test/host/run_epdiy_policy.py')], check=True)
        subprocess.run(['python3', str(SDK / 'libs/display/FreeInkDisplay/test/host/run_epdiy_sleep.py')], check=True)
        subprocess.run(['sh', str(SDK / 'libs/hardware/InputManager/test/host/run_metalioplus_touch.sh')], check=True)
        subprocess.run(['sh', str(SDK / 'libs/hardware/InputManager/test/host/run_buffered_touch.sh')], check=True)

    def test_usb_msc(self):
        subprocess.run(['python3', str(SDK / 'libs/hardware/UsbMassStorage/test/host/run_usb_msc.py')], check=True)

    def test_idle_inx_tabs_can_enter_retained_standby(self):
        manager = (ROOT / 'src/activities/ActivityManager.cpp').read_text()
        start = manager.index('bool ActivityManager::canRetainForStandby()')
        eligibility = manager[start:manager.index('#endif', start)]
        fixture = r'''
#include <cassert>
#include <vector>
#include "activities/MainTab.h"
struct Activity {
  MainTab tab = MainTab::None;
  bool busy = false;
  bool preventAutoSleep() const { return busy; }
  bool deferBluetoothStart() const { return false; }
  bool isHomeActivity() const { return false; }
  MainTab mainTab() const { return tab; }
  bool isReaderActivity() const { return false; }
  bool acceptsRemoteInput() const { return false; }
};
struct ActivityManager {
  enum class PendingAction { None, Replace };
  PendingAction pendingAction = PendingAction::None;
  std::vector<Activity*> stackActivities;
  Activity* currentActivity;
  bool canRetainForStandby() const;
};
'''
        cases = r'''
int main() {
  Activity activity;
  ActivityManager manager{ActivityManager::PendingAction::None, {}, &activity};
  assert(!manager.canRetainForStandby());
  for (const auto tab : MainTabs::values) {
    activity.tab = tab;
    assert(manager.canRetainForStandby());
  }
  activity.busy = true;
  assert(!manager.canRetainForStandby());
  activity.busy = false;
  manager.pendingAction = ActivityManager::PendingAction::Replace;
  assert(!manager.canRetainForStandby());
}
'''
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'standby_tabs.cpp'
            binary = Path(directory) / 'standby_tabs'
            source.write_text(fixture + eligibility + cases)
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT / 'src'),
                            str(source), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_standby_returns_on_power_key_and_disarms_wake(self):
        hal = (ROOT / 'lib/hal/HalPowerManager.cpp').read_text()
        start = hal.index('bool HalPowerManager::waitForMetalioStandbyWake(')
        standby = hal[start:hal.index('#endif', start)]
        fixture = r'''
#include <cassert>
#include <cstdint>
constexpr int ESP_OK=0, ESP_ERR_SLEEP_REJECT=1, ESP_EXT1_WAKEUP_ANY_LOW=0, LOW=0;
constexpr int ESP_PD_DOMAIN_VDDSDIO=1, ESP_PD_OPTION_ON=1, ESP_PD_OPTION_AUTO=2;
#define LOG_DBG(...)
#define LOG_ERR(...)
int calls, keyAt, sleepResult, disarms;
bool prepareOk=true, stuck=false, retained=false, armOk=true, expectRetained=true;
namespace freeink::metalioplus {
constexpr int EXPANDER_INT_GPIO=2, PIN_POWER_KEY=15;
bool prepareKeyWake() { return prepareOk; }
bool readInputs(uint16_t& pins) { pins = calls==keyAt ? 0x7fff : 0xffff; return true; }
}
int esp_sleep_enable_ext1_wakeup_io(uint64_t mask,int level) {
  assert(mask==4 && level==ESP_EXT1_WAKEUP_ANY_LOW);
  return armOk ? ESP_OK : -1;
}
void esp_sleep_disable_ext1_wakeup_io(uint64_t mask) { assert(mask==4); ++disarms; }
int esp_sleep_pd_config(int domain,int option) {
  assert(domain==ESP_PD_DOMAIN_VDDSDIO);
  retained=option==ESP_PD_OPTION_ON;
  return ESP_OK;
}
int esp_light_sleep_start() { assert(retained==expectRetained); ++calls; return sleepResult; }
int digitalRead(int pin) { assert(pin==2); return stuck ? LOW : 1; }
void delay(int) {}
class HalPowerManager { public: bool waitForMetalioStandbyWake(bool retainMemory) const; };
'''
        cases = r'''
int main() {
  HalPowerManager manager;
  keyAt=2;
  assert(manager.waitForMetalioStandbyWake(true) && calls==2 && disarms==1 && !retained);
  calls=0; keyAt=0; sleepResult=ESP_ERR_SLEEP_REJECT;
  assert(!manager.waitForMetalioStandbyWake(true) && calls==3 && disarms==2 && !retained);
  calls=0; sleepResult=ESP_OK; stuck=true;
  assert(!manager.waitForMetalioStandbyWake(true) && calls==1 && disarms==3 && !retained);
  calls=0; prepareOk=false;
  assert(!manager.waitForMetalioStandbyWake(true) && calls==0 && disarms==3);
  prepareOk=true; stuck=false; armOk=false;
  assert(!manager.waitForMetalioStandbyWake(true) && calls==0 && disarms==3 && !retained);
  armOk=true; keyAt=1; calls=0; expectRetained=false;
  assert(manager.waitForMetalioStandbyWake(false) && calls==1 && disarms==4 && !retained);
}
'''
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'standby.cpp'
            binary = Path(directory) / 'standby'
            source.write_text(fixture + standby + cases)
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', str(source), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_toolchain_and_layout_are_separate_from_s3(self):
        config = configparser.ConfigParser()
        config.read(ROOT / 'platformio.ini')
        board = config['metalio_eink4_plus_hardware']
        self.assertEqual(board['extends'], 'base')
        self.assertEqual(board['board'], 'esp32-s31-coreboard-1')
        self.assertIn('/61.04.00-RC1/', board['platform'])
        self.assertIn('-DCROSSMUX_UI_PROFILE_HIGH_DPI', board['build_flags'])
        self.assertNotIn('s3_ble', str(dict(board)))
        self.assertIn('-std=gnu23', board['build_unflags'])
        self.assertIn('pre:scripts/configure_s31_c.py', board['extra_scripts'])
        self.assertNotIn('metalio_eink4_plus-gh_release', config)
        self.assertEqual(config['env:metalio_eink4_plus']['extends'], 'metalio_eink4_plus_hardware, mode_dev')

    def test_board_tag_rejects_other_boards_at_every_split(self):
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            (tmp / 'BoardConfig.h').write_text('#define FREEINK_DEVICE_METALIO_EINK4_PLUS 1\n')
            (tmp / 'test.cpp').write_text(r'''
#include <FirmwareBoardTag.h>
#include <cassert>
#include <cstring>
int main() {
 const char* tags[]={"CROSSPOINT-BOARD-V1:metalio_eink4_plus;", "CROSSPOINT-BOARD-V1:metalio_eink4;",
                     "CROSSPOINT-BOARD-V1:readpico;", "CROSSPOINT-BOARD-V1:x4;"};
 assert(board_tag::boardNameLen()==std::strlen("metalio_eink4_plus"));
 for(int i=0;i<4;++i)for(size_t split=0;split<=std::strlen(tags[i]);++split){
  board_tag::Scanner s;s.feed((const uint8_t*)tags[i],split);
  s.feed((const uint8_t*)tags[i]+split,std::strlen(tags[i])-split);
  assert(s.mismatch()==(i!=0));
 }
}
''')
            binary = tmp / 'test'
            subprocess.run(['c++', '-std=c++17', '-I' + str(tmp), '-I' + str(ROOT / 'src/network'),
                            str(tmp / 'test.cpp'), str(ROOT / 'src/network/FirmwareBoardTag.cpp'),
                            '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    unittest.main()
