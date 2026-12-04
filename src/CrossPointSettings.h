#pragma once

#include <ArduinoJson.h>
#include <BlePageTurner.h>
#include <BoardConfig.h>
#include <Epub/ReaderRenderSpec.h>
#include <PersistableStore.h>

#include <cstdint>

#include "AppVisibility.h"
#include "BleKeyMapping.h"
#include "InxItemLayout.h"
#include "InxRecentLayout.h"
#include "components/UiHighDpiProfile.h"
#include "util/ReadingGuideLine.h"

// I18nKeys.h is intentionally NOT included here. It is auto-generated and
// changes on every translation edit; pulling it into this widely-included
// settings header would force the entire project to recompile on i18n
// changes. The default Language index is resolved by defaultLanguageIndex()
// (declared below, defined in the .cpp where the include is local).
#include "util/HomeButtonInput.h"

class CrossPointSettings : public PersistableStore<CrossPointSettings> {
 private:
  // Private constructor for singleton
  CrossPointSettings() = default;

  friend class PersistableStore<CrossPointSettings>;

 public:
  // Returns the first-boot/fallback Language enum index. Defined out of line so
  // I18nKeys.h stays out of this widely included header.
  static uint8_t defaultLanguageIndex();

  static constexpr uint8_t CURRENT_ONBOARDING_VERSION = 1;
  static constexpr bool requiresOnboarding(const uint8_t completedVersion) {
    return completedVersion != CURRENT_ONBOARDING_VERSION;
  }

  // Access the settings mutex for protecting multi-field reads/writes from other cores.
  // Callers must not re-enter SETTINGS methods that lock storeMutex while holding it.
  std::mutex& getMutex() const { return storeMutex; }

  enum SLEEP_SCREEN_MODE {
    DARK = 0,
    LIGHT = 1,
    CUSTOM = 2,
    COVER = 3,
    BLANK = 4,
    COVER_CUSTOM = 5,
    QUICK_RESUME = 6,
    TRANSPARENT = 7,
    TRANSPARENT_CUSTOM = TRANSPARENT,
    COVER_TRANSPARENT = 8,
    SLEEP_SCREEN_MODE_COUNT
  };
  enum SLEEP_SCREEN_COVER_MODE { FIT = 0, CROP = 1, SLEEP_SCREEN_COVER_MODE_COUNT };
  enum SLEEP_SCREEN_COVER_FILTER {
    NO_FILTER = 0,
    BLACK_AND_WHITE = 1,
    INVERTED_BLACK_AND_WHITE = 2,
    SLEEP_SCREEN_COVER_FILTER_COUNT
  };

  // Legacy aggregate status-bar modes, retained only for settings.bin migration.
  enum STATUS_BAR_MODE {
    NONE = 0,
    NO_PROGRESS = 1,
    FULL = 2,
    BOOK_PROGRESS_BAR = 3,
    ONLY_BOOK_PROGRESS_BAR = 4,
    CHAPTER_PROGRESS_BAR = 5,
    STATUS_BAR_MODE_COUNT
  };

  enum STATUS_BAR_PROGRESS_BAR {
    BOOK_PROGRESS = 0,
    CHAPTER_PROGRESS = 1,
    HIDE_PROGRESS = 2,
    STATUS_BAR_PROGRESS_BAR_COUNT
  };
  enum STATUS_BAR_PROGRESS_BAR_THICKNESS {
    PROGRESS_BAR_THIN = 0,
    PROGRESS_BAR_NORMAL = 1,
    PROGRESS_BAR_THICK = 2,
    STATUS_BAR_PROGRESS_BAR_THICKNESS_COUNT
  };
  enum STATUS_BAR_TITLE { BOOK_TITLE = 0, CHAPTER_TITLE = 1, HIDE_TITLE = 2, STATUS_BAR_TITLE_COUNT };
  enum XTC_STATUS_BAR_MODE {
    XTC_STATUS_BAR_HIDE = 0,
    XTC_STATUS_BAR_BOTTOM = 1,
    XTC_STATUS_BAR_TOP = 2,
    XTC_STATUS_BAR_MODE_COUNT
  };

  enum STATUS_BAR_CLOCK_MODE {
    STATUS_BAR_CLOCK_HIDE = 0,
    STATUS_BAR_CLOCK_RIGHT = 1,
    STATUS_BAR_CLOCK_LEFT = 2,
    STATUS_BAR_CLOCK_MODE_COUNT
  };

  // Auto follows the timezone's baked DST rule; On/Off override it — the
  // escape hatch for a zone whose law changed before the firmware caught up.
  enum CLOCK_DST_MODE { CLOCK_DST_AUTO = 0, CLOCK_DST_ON = 1, CLOCK_DST_OFF = 2, CLOCK_DST_MODE_COUNT };

  enum ORIENTATION {
    PORTRAIT = 0,       // 480x800 logical coordinates (current default)
    LANDSCAPE_CW = 1,   // 800x480 logical coordinates, rotated 180° (swap top/bottom)
    INVERTED = 2,       // 480x800 logical coordinates, inverted
    LANDSCAPE_CCW = 3,  // 800x480 logical coordinates, native panel orientation
    ORIENTATION_COUNT
  };

  // Front button layout options (legacy)
  // Default: Back, Confirm, Left, Right
  // Swapped: Left, Right, Back, Confirm
  enum FRONT_BUTTON_LAYOUT {
    BACK_CONFIRM_LEFT_RIGHT = 0,
    LEFT_RIGHT_BACK_CONFIRM = 1,
    LEFT_BACK_CONFIRM_RIGHT = 2,
    BACK_CONFIRM_RIGHT_LEFT = 3,
    FRONT_BUTTON_LAYOUT_COUNT
  };

  enum class ContentProfile : uint8_t { Global = 0, China = 1 };

  enum HAPTIC_FEEDBACK_LEVEL {
    HAPTIC_FEEDBACK_OFF = 0,
    HAPTIC_FEEDBACK_LOW,
    HAPTIC_FEEDBACK_MEDIUM,
    HAPTIC_FEEDBACK_HIGH,
    HAPTIC_FEEDBACK_LEVEL_COUNT
  };

  enum SOUND_FEEDBACK_LEVEL {
    SOUND_FEEDBACK_OFF = 0,
    SOUND_FEEDBACK_LOW = 1,
    SOUND_FEEDBACK_MEDIUM = 2,
    SOUND_FEEDBACK_HIGH = 3,
    SOUND_FEEDBACK_LEVEL_COUNT
  };

  // Front button hardware identifiers (for remapping)
  enum FRONT_BUTTON_HARDWARE {
    FRONT_HW_BACK = 0,
    FRONT_HW_CONFIRM = 1,
    FRONT_HW_LEFT = 2,
    FRONT_HW_RIGHT = 3,
    FRONT_BUTTON_HARDWARE_COUNT
  };

  // Side button layout options
  // Default: Up = Previous, Down = Next. NEXT_NEXT / PREV_PREV assign both
  // buttons to the same direction for one-handed reading.
  enum SIDE_BUTTON_LAYOUT {
    PREV_NEXT = 0,
    NEXT_PREV = 1,
    SIDE_BUTTONS_DISABLED = 2,
    NEXT_NEXT = 3,
    PREV_PREV = 4,
    SIDE_BUTTON_LAYOUT_COUNT
  };

  // Font family options (built-in fonts only; SD card fonts use sdFontFamilyName)
  enum FONT_FAMILY { NOTOSERIF = 0, NOTOSANS = 1, FONT_FAMILY_COUNT };
  static constexpr uint8_t LEGACY_OPENDYSLEXIC = 2;
  static constexpr uint8_t BUILTIN_FONT_COUNT = FONT_FAMILY_COUNT;
  // Reader font size is a point size, not an enum slot — see fontPointSize.
  // Legacy 1.4-and-earlier files stored a 0..3 SMALL/MEDIUM/LARGE/EXTRA_LARGE
  // slot; fromJson() folds that range up (see LEGACY_FONT_SIZE_MAX).
  static constexpr uint8_t LEGACY_FONT_SIZE_MAX = 3;
  static constexpr uint8_t DEFAULT_FONT_POINT_SIZE = UiHighDpiProfile::enabled ? 14 : 12;
  // Line height as a percent of font size.
  enum LINE_COMPRESSION {
    LINE_SPACING_100 = 0,
    LINE_SPACING_110 = 1,
    LINE_SPACING_120 = 2,
    LINE_SPACING_130 = 3,
    LINE_SPACING_145 = 4,
    LINE_SPACING_160 = 5,
    LINE_SPACING_175 = 6,
    LINE_COMPRESSION_COUNT
  };
  enum SYNTHETIC_BOLD {
    SYNTHETIC_BOLD_OFF = 0,
    SYNTHETIC_BOLD_LIGHT = 1,
    SYNTHETIC_BOLD_STANDARD = 2,
    SYNTHETIC_BOLD_HEAVY = 3,
    SYNTHETIC_BOLD_COUNT
  };
  enum PARAGRAPH_ALIGNMENT {
    JUSTIFIED = 0,
    LEFT_ALIGN = 1,
    CENTER_ALIGN = 2,
    RIGHT_ALIGN = 3,
    BOOK_STYLE = 4,
    PARAGRAPH_ALIGNMENT_COUNT
  };

  static constexpr int8_t READING_GUIDE_LINE_OFFSET_MIN = -30;
  static constexpr int8_t READING_GUIDE_LINE_OFFSET_MAX = 30;
  static constexpr int8_t READING_GUIDE_LINE_OFFSET_DEFAULT = -2;

  // Auto-sleep timeout options (in minutes)
  enum SLEEP_TIMEOUT {
    SLEEP_1_MIN = 0,
    SLEEP_5_MIN = 1,
    SLEEP_10_MIN = 2,
    SLEEP_15_MIN = 3,
    SLEEP_30_MIN = 4,
    SLEEP_TIMEOUT_COUNT
  };

  // E-ink refresh frequency (pages between full refreshes).
  enum REFRESH_FREQUENCY {
    REFRESH_1 = 0,
    REFRESH_5 = 1,
    REFRESH_10 = 2,
    REFRESH_15 = 3,
    REFRESH_30 = 4,
    REFRESH_NEVER = 5,
    REFRESH_FREQUENCY_COUNT
  };

  // Short power button press actions. Touch boards get PWR_CONFIRM in place of
  // CREATE_CLIPPING; touch boards without a home key also get the reader
  // shortcuts (see SettingsList.h). Persisted by index: append only.
  enum SHORT_PWRBTN {
    IGNORE = 0,
    SLEEP = 1,
    PAGE_TURN = 2,
    FORCE_REFRESH = 3,
    FOOTNOTES = 4,
    PWR_CONFIRM = 5,
    CREATE_CLIPPING = 6,
    PWR_BOOKMARK = 7,
    PWR_SYNC = 8,
    PWR_READER_MENU = 9,
    PWR_FRONTLIGHT = 10,
    SHORT_PWRBTN_COUNT
  };

  // Long-press Confirm action while reading an EPUB. Persisted values are stable;
  // SettingsList maps them to the device-specific option list shown to the user.
  enum LONG_PRESS_MENU_FUNCTION {
    LP_MENU_KOSYNC = 0,
    LP_MENU_DISABLED = 1,
    LP_MENU_BOOKMARK = 2,
    LP_MENU_DICTIONARY = 3,
    LP_MENU_READER_MENU = 4,
    LP_MENU_CREATE_CLIPPING = 5,
    LP_MENU_FOOTNOTES = 6,
    LONG_PRESS_MENU_FUNCTION_COUNT
  };

  // Hide battery percentage
  enum HIDE_BATTERY_PERCENTAGE { HIDE_NEVER = 0, HIDE_READER = 1, HIDE_ALWAYS = 2, HIDE_BATTERY_PERCENTAGE_COUNT };

  // Page turn button long press behavior
  enum LONG_PRESS_BUTTON_BEHAVIOR {
    OFF = 0,
    CHAPTER_SKIP = 1,
    ORIENTATION_CHANGE = 2,
    LONG_PRESS_BUTTON_BEHAVIOR_COUNT
  };

  // UI Theme
  enum UI_THEME {
    CLASSIC = 0,
    LYRA = 1,
    LYRA_3_COVERS = 2,
    ROUNDEDRAFF = 3,
    LYRA_CAROUSEL = 4,
    INX = 5,
    COVER_GRID = 6
  };
  enum INX_TAB_POSITION { INX_TAB_TOP = 0, INX_TAB_BOTTOM = 1, INX_TAB_POSITION_COUNT };

  // Image rendering in EPUB reader. IMAGES_DISPLAY_BW lays images out like
  // IMAGES_DISPLAY but draws them as a B/W dither, so image pages skip the
  // extra grayscale refresh.
  enum IMAGE_RENDERING {
    IMAGES_DISPLAY = 0,
    IMAGES_PLACEHOLDER = 1,
    IMAGES_SUPPRESS = 2,
    IMAGES_DISPLAY_BW = 3,
    IMAGE_RENDERING_COUNT
  };

  // How Select opens the reader menu: the classic full-screen list, or a toolbar
  // overlay (top/bottom bars with Contents / Text / More bottom-sheet panels)
  // painted over the page.
  enum READER_MENU_STYLE { READER_MENU_LIST = 0, READER_MENU_TOOLBAR = 1, READER_MENU_STYLE_COUNT };

  enum TILT_PAGE_TURN { TILT_OFF = 0, TILT_NORMAL = 1, TILT_NVERTED = 2, TILT_PAGE_TURN_COUNT };
  enum VIBRATION { VIBRATION_TOUCH = 0, VIBRATION_TOUCH_PAGE = 1, VIBRATION_OFF = 2 };
  uint8_t vibration = VIBRATION_OFF;
  enum HAPTIC_INTENSITY { HAPTIC_LOW = 0, HAPTIC_MEDIUM = 1, HAPTIC_HIGH = 2 };
  uint8_t hapticIntensity = HAPTIC_HIGH;

  enum TOUCH_READER_CONTROLS { TOUCH_READER_OFF = 0, TOUCH_READER_ON = 1, TOUCH_READER_CONTROLS_COUNT };

  // Per-direction reader page-turn gestures. INVERTED_TAP is tap-only; either
  // direction set to it swaps both directions' shared tap zones (see
  // ReaderUtils::detectTouchPageTurn).
  enum PAGE_TURN_GESTURE {
    TAP_AND_SWIPE = 0,
    TAP_ONLY = 1,
    SWIPE_ONLY = 2,
    INVERTED_TAP = 3,
    PAGE_TURN_GESTURE_DISABLED = 4,
    PAGE_TURN_GESTURE_COUNT
  };

  // Action of a single reader tap zone. The screen is split into a 3x3 grid
  // (tapZones below, row-major). PREV/NEXT act on a tap (gated by the matching
  // direction's gesture: a SWIPE_ONLY direction contributes no tap zones).
  // MENU opens the reader menu on a tap in center-tap mode. BOOKMARK,
  // DICTIONARY and CHAPTER also fire on a tap; the long-press list keeps its
  // own variants so a zone can pair tap bookmarking with hold dictionary
  // lookup without losing either action.
  enum TAP_ZONE_ACTION {
    TAP_ZONE_NONE = 0,
    TAP_ZONE_PREV = 1,
    TAP_ZONE_NEXT = 2,
    TAP_ZONE_MENU = 3,
    TAP_ZONE_BOOKMARK = 4,
    TAP_ZONE_DICTIONARY = 5,
    TAP_ZONE_ROTATE_CW = 6,      // rotate to the next orientation (right-side zones)
    TAP_ZONE_ROTATE_CCW = 7,     // rotate to the previous orientation (left-side zones)
    TAP_ZONE_FRONTLIGHT = 8,     // toggle the frontlight on/off
    TAP_ZONE_KOREADER = 9,       // push progress to KOReader (EPUB readers)
    TAP_ZONE_AUTO_TURN = 10,     // toggle automatic page turning (EPUB readers)
    TAP_ZONE_JUMP_PERCENT = 11,  // jump-to-percent picker (EPUB readers)
    TAP_ZONE_GO_HOME = 12,       // leave the reader for the home screen
    TAP_ZONE_CHAPTER = 13,       // jump to a chapter (EPUB / TXT / XTC readers)
    TAP_ZONE_FOOTNOTE = 14,      // open the footnote list (EPUB readers)
    TAP_ZONE_REFRESH = 15,       // force a ghost-cleaning full refresh
    TAP_ZONE_ACTION_COUNT
  };

  // Long-press actions for tap zones (fires on release after BOOKMARK_HOLD_MS).
  // A dedicated enum keeps the per-zone option list short: the reader menu
  // exists only as a long-press action, and PREV/NEXT keep their plain tap
  // behavior regardless of hold duration.
  enum TAP_ZONE_LONG_ACTION {
    TAP_ZONE_LONG_NONE = 0,
    TAP_ZONE_LONG_BOOKMARK = 1,    // add a bookmark (EPUB readers)
    TAP_ZONE_LONG_DICTIONARY = 2,  // open the dictionary word picker (EPUB readers)
    TAP_ZONE_LONG_CHAPTER = 3,     // jump to a chapter (EPUB / TXT / XTC readers)
    TAP_ZONE_LONG_MENU = 4,        // open the reader menu / chapter list (tap menu mode)
    TAP_ZONE_LONG_ROTATE_CW = 5,
    TAP_ZONE_LONG_ROTATE_CCW = 6,
    TAP_ZONE_LONG_FRONTLIGHT = 7,
    TAP_ZONE_LONG_KOREADER = 8,
    TAP_ZONE_LONG_AUTO_TURN = 9,
    TAP_ZONE_LONG_JUMP_PERCENT = 10,
    TAP_ZONE_LONG_GO_HOME = 11,
    TAP_ZONE_LONG_FOOTNOTE = 12,  // open the footnote list (EPUB readers)
    TAP_ZONE_LONG_REFRESH = 13,   // force a ghost-cleaning full refresh
    TAP_ZONE_LONG_ACTION_COUNT
  };

  // How the reader menu opens on touch boards. Persisted under the legacy
  // "tapForReaderMenu" key: 0/1 keep their old Off/Tap meaning.
  enum SHOW_READER_MENU { READER_MENU_OFF = 0, READER_MENU_TAP = 1, READER_MENU_SWIPE_UP = 2, SHOW_READER_MENU_COUNT };

  // Resampling filter for images drawn inside the reader. Nearest is the
  // historical behaviour (one source pixel per output pixel); bilinear blends
  // neighbours, which costs a little more per pixel but removes the stair-step
  // edges and moire that nearest-neighbour produces on scaled artwork.
  // Reader-scoped on purpose: covers, sleep screens and other chrome keep the
  // cheaper path.
  enum IMAGE_SCALING { IMAGE_SCALING_NEAREST = 0, IMAGE_SCALING_BILINEAR = 1, IMAGE_SCALING_COUNT };

  enum QUICK_RESUME_SLEEP_SCREEN {
    QUICK_RESUME_NEVER = 0,
    QUICK_RESUME_AFTER_TIMEOUT = 1,
    QUICK_RESUME_SLEEP_SCREEN_COUNT
  };

  // Daily reading goal target (used by the Reading Analytics suite to mark
  // goal-met days, streaks and the reading profile).
  enum DAILY_GOAL_TARGET {
    DAILY_GOAL_15_MIN = 0,
    DAILY_GOAL_30_MIN = 1,
    DAILY_GOAL_45_MIN = 2,
    DAILY_GOAL_60_MIN = 3,
    DAILY_GOAL_TARGET_COUNT
  };

  // Sleep screen settings
  uint8_t sleepScreen = LIGHT;
  // Night mode: inverted output polarity, applied to every activity per
  // render by ActivityManager. The sleep screen opts out itself.
  uint8_t screenInverted = 0;
  // Sleep screen cover mode settings
  uint8_t sleepScreenCoverMode = FIT;
  // Sleep screen cover filter
  uint8_t sleepScreenCoverFilter = NO_FILTER;
  // Status bar settings (statusBar is retained only for settings.bin migration).
  uint8_t statusBar = FULL;
  uint8_t statusBarChapterPageCount = 1;
  uint8_t statusBarBookProgressPercentage = 1;
  uint8_t statusBarProgressBar = HIDE_PROGRESS;
  uint8_t statusBarProgressBarThickness = PROGRESS_BAR_NORMAL;
  uint8_t statusBarTitle = CHAPTER_TITLE;
  uint8_t statusBarBattery = 1;
  uint8_t xtcStatusBarMode = XTC_STATUS_BAR_HIDE;
  // Clock display in the reader status bar.
  uint8_t statusBarClock = STATUS_BAR_CLOCK_HIDE;
  // LEGACY, kept for migration only: quarter-hour UTC offset biased by 48
  // (48 = UTC+0). Superseded by clockTimezone; read once by
  // timezones::activeIndex() when clockTimezone is unset.
  uint8_t clockUtcOffsetQ = 48;
  // Clock display format: 0 = 24-hour, 1 = 12-hour
  uint8_t clockFormat = 0;
  // Opportunistically synchronize the system UTC clock while Wi-Fi is already connected.
  uint8_t clockAutoSync = 1;
  // Text rendering settings
  uint8_t extraParagraphSpacing = 0;
  // Reader-level first-line indent control, one of FirstLineIndent::Auto /
  // Indent / NoIndent (see lib/Epub/Epub/FirstLineIndent.h). The default
  // Auto keeps the book's own CSS text-indent untouched; Indent replaces it
  // with two CJK characters / three Latin spaces; NoIndent forces flush.
  // Independent of extraParagraphSpacing.
  uint8_t firstLineIndent = 0;
  // Index into the timezone table (src/util/Timezones.cpp, append-only).
  // 255 = never chosen; falls back to the legacy UTC offset, then UTC.
  uint8_t clockTimezone = 255;
  // CLOCK_DST_MODE: follow the zone's DST rule, or force it on/off.
  uint8_t clockDst = CLOCK_DST_AUTO;
  // Show the clock opposite the battery in every header band that draws one.
  uint8_t clockShowInHeader = 0;
  // Set once an NTP sync succeeds. Used to skip re-syncing on every WiFi connect.
  // Resetting to 0 (e.g. via the web UI) forces a re-sync on next WiFi connect.
  uint8_t clockHasBeenSynced = 0;
  // Text rendering settings
  uint8_t paragraphIndentSpaces = 3;
  static constexpr uint8_t WORD_SPACING_MIN = 50;
  static constexpr uint8_t WORD_SPACING_MAX = 200;
  static constexpr uint8_t WORD_SPACING_STEP = 25;
  uint8_t wordSpacing = 100;                              // percent of the font's space advance
  static constexpr uint8_t CHARACTER_SPACING_OFFSET = 2;  // stored 0..4 maps to -2..+2 px
  uint8_t characterSpacing = CHARACTER_SPACING_OFFSET;
  int8_t getCharacterSpacing() const { return static_cast<int8_t>(characterSpacing - CHARACTER_SPACING_OFFSET); }
  uint8_t textAntiAliasing = 1;
  uint8_t fakeBold = SYNTHETIC_BOLD_STANDARD;
  uint8_t readingBackgroundEnabled = 0;
  uint8_t readingGuideLineEnabled = 0;
  uint8_t readingGuideLineStyle = static_cast<uint8_t>(readingGuideLine::Style::ShortDash);
  int8_t readingGuideLineOffset = READING_GUIDE_LINE_OFFSET_DEFAULT;
  // Short power button click behaviour. Read Pico ships with a quick tap
  // locking the device (deep sleep); the persisted sleep-wake path reopens the
  // last reader page, so wake returns to where the user left off.
#if FREEINK_DEVICE_READPICO
  uint8_t shortPwrBtn = SLEEP;
#else
  uint8_t shortPwrBtn = IGNORE;
#endif
  // X4 Pro double click; Ignore disables the single-click delay.
  uint8_t doublePwrBtn = PWR_FRONTLIGHT;
  uint8_t homeButtonTapAction = static_cast<uint8_t>(HomeButtonAction::Home);
  uint8_t homeButtonDoubleTapAction = static_cast<uint8_t>(HomeButtonAction::ToggleFrontlight);
  uint8_t homeButtonLongPressAction = static_cast<uint8_t>(HomeButtonAction::ReaderMenu);
  // EPUB reading orientation settings
  // 0 = portrait (default), 1 = landscape clockwise, 2 = inverted, 3 = landscape counter-clockwise
  uint8_t orientation = PORTRAIT;
  // Button layouts (front layout retained for migration only)
  uint8_t frontButtonLayout = BACK_CONFIRM_LEFT_RIGHT;
  uint8_t sideButtonLayout = PREV_NEXT;
  uint8_t frontButtonFollowOrientation = 0;
  uint8_t sideButtonFollowOrientation = 0;
  // Front button remap (logical -> hardware)
  // Used by MappedInputManager to translate logical buttons into physical front buttons.
  uint8_t frontButtonBack = FRONT_HW_BACK;
  uint8_t frontButtonConfirm = FRONT_HW_CONFIRM;
  uint8_t frontButtonLeft = FRONT_HW_LEFT;
  uint8_t frontButtonRight = FRONT_HW_RIGHT;
  // BLE HID page-turner settings. The fixed map is 30 bytes and never allocates.
  uint8_t bluetoothEnabled = 0;
  bleinput::KeyMap bleKeyMap{};
  // Reader font settings
  uint8_t fontFamily = NOTOSANS;
  // Point size of the reader font. Only sizes the active family actually ships
  // are selectable; SdCardFontSystem::ensureLoaded() snaps this to the nearest
  // available size (and persists the snap) whenever the family changes.
  uint8_t fontPointSize = DEFAULT_FONT_POINT_SIZE;
  uint8_t lineSpacing = LINE_SPACING_120;
  uint8_t paragraphAlignment = JUSTIFIED;
  // Vertical bottom-alignment (文字底部对齐). When on, every non-final page's
  // text lines are redistributed so the first line stays at the top and the
  // last line reaches the content bottom, with the leftover vertical space
  // spread evenly between lines. The chapter's final page is left top-aligned
  // so the book still reads naturally.
  uint8_t verticalBottomAlign = 0;
  // Auto-sleep timeout setting (default 10 minutes). Legacy sleepTimeout enum values are migration-only.
  uint8_t sleepTimeoutMinutes = 10;
  // E-ink refresh frequency (default 15 pages)
  uint8_t refreshFrequency = REFRESH_15;
  uint8_t hyphenationEnabled = 0;

  // Reader screen margin settings
  static constexpr uint8_t SCREEN_MARGIN_MIN = 5;
  static constexpr uint8_t SCREEN_MARGIN_MAX = 40;
  static constexpr uint8_t SCREEN_MARGIN_STEP = 5;
  uint8_t screenMargin = UiHighDpiProfile::enabled ? 25 : SCREEN_MARGIN_MIN;
  // OPDS download destination folder ("" = SD root). Global; edited from the
  // OPDS server list. Persisted via a category-less SettingInfo::String in
  // SettingsList.h, so it stays out of the on-device Settings screen.
  char opdsDownloadFolder[64] = "";
  // On-disk filename format for OPDS downloads (0=Author-Title default, 1=Title-Author,
  // 2=Title). See OpdsFilenameFormat. Persisted via a category-less SettingInfo::Enum,
  // edited from the OPDS server list; hidden from the on-device Settings screen.
  uint8_t opdsFilenameFormat = 0;
  // Hide battery percentage
  uint8_t hideBatteryPercentage = HIDE_NEVER;
  // Long-press page turn button behavior
  uint8_t longPressButtonBehavior = OFF;
  // Long-press Confirm function in EPUB reader (cycles through LONG_PRESS_MENU_FUNCTION values).
  // Defaults to Disabled so shortcut-based bookmark toggling remains opt-in.
  uint8_t longPressMenuFunction = LP_MENU_DISABLED;
  // UI Theme
  uint8_t uiTheme = INX;
  // Show front-button hints along the bottom edge on non-touch devices.
  uint8_t showButtonHints = 1;
  uint8_t inxRecentLayout = static_cast<uint8_t>(InxRecentLayout::Flow);
  uint8_t inxLibraryLayout = static_cast<uint8_t>(InxItemLayout::Icons);
  uint8_t inxAppsLayout = static_cast<uint8_t>(InxItemLayout::Icons);
  uint8_t inxTabPosition = BoardConfig::hasTouch() ? INX_TAB_BOTTOM : INX_TAB_TOP;
  // Show and enable the Standby shortcut on the home screen.
  uint8_t standbyShortcutEnabled = 0;
  // Sunlight fading compensation
  uint8_t fadingFix = 0;
  // Power button return from footnotes (1 = enabled, 0 = disabled)
  uint8_t pwrBtnFootnoteBack = 1;
  // Use book's embedded CSS styles for EPUB rendering (1 = enabled, 0 = disabled)
  uint8_t embeddedStyle = 1;
  // Focus Reading - emphasizes the first part of words with bold
  uint8_t focusReadingEnabled = 0;
  uint8_t readerMenuStyle = READER_MENU_LIST;
  // Image resampling inside the reader (see IMAGE_SCALING). Applies to inline
  // book images only; reader chrome and other activities are untouched.
  uint8_t imageScaling = IMAGE_SCALING_NEAREST;
  // SD card font family name (empty = use built-in fontFamily)
  char sdFontFamilyName[32] = "";
  // Prefer the internal Flash cache for the selected SD reader font.
  uint8_t sdFontFlashPreload = 0;
  // Dictionary folder name under /dictionaries (empty = no dictionary)
  char dictionaryName[32] = "";
  // Save successful dictionary lookups to vocabulary history (default off).
  uint8_t vocabularyHistoryEnabled = 0;
  // Master switch for all SD-card plugin discovery/execution. New installs keep
  // this disabled; settings migration enables it when pre-existing plugin files
  // are found so a firmware update never silently disables an existing setup.
  uint8_t pluginsEnabled = 0;
  // User hid the Plugin Hub install row; cleared when plugins are turned back on.
  uint8_t pluginHubPromptHidden = 0;
  // Show hidden files/directories (starting with '.') in the file browser (0 = hidden, 1 = show)
  uint8_t showHiddenFiles = 0;
  // Physical-button audio feedback level. Surfaced only by capable builds.
#if CROSSPOINT_CAP_SOUND_FEEDBACK
  uint8_t soundFeedbackLevel = SOUND_FEEDBACK_MEDIUM;
#else
  uint8_t soundFeedbackLevel = SOUND_FEEDBACK_OFF;
#endif
  // Show each file's extension at the end of its row in the file browser (0 = hide, 1 = show)
  uint8_t showFileExtensions = 1;
  // Show the title and author read from inside each book rather than its
  // filename. Users can disable this to make index rebuilds skip EPUB parsing.
  uint8_t libraryUseMetadata = 1;
  // Remove a book from the Recent Books list when its End-of-Book screen is reached (0 = off, 1 = on)
  uint8_t removeReadBooksFromRecents = 0;
  // Move epub to /Read/ folder on SD card when finished (0 = disabled, 1 = enabled)
  uint8_t moveFinishedToReadFolder = 0;
  // Short press Back goes to file browser instead of home (0 = disabled, 1 = enabled)
  uint8_t backShortToFileBrowser = 0;
  // Apps menu visibility. Set bits hide stable app IDs.
  static constexpr uint8_t APPS_CATALOG_VERSION = 1;
  uint32_t hiddenAppsMask = appVisibility::DEFAULT_HIDDEN_APPS_MASK;
  uint8_t appsCatalogVersion = APPS_CATALOG_VERSION;
  uint8_t buddyClaimed = 0;
  // Image rendering mode in EPUB reader
  uint8_t imageRendering = IMAGES_DISPLAY;
  // Tilt-based page turning (X3 only — requires QMI8658 IMU)
  uint8_t tiltPageTurn = TILT_OFF;
  // Master reader-touch toggle on boards with a touch controller.
  uint8_t touchReaderControls = TOUCH_READER_ON;
  // Which gestures turn the page in each direction (PAGE_TURN_GESTURE).
  uint8_t pageTurnGesture = SWIPE_ONLY;
  uint8_t previousPageGesture = SWIPE_ONLY;
  // 翻页方向：左右对调阅读器的点击区与滑动方向，给左手握持的用户。0 = 正常，
  // 1 = 对调（点左边翻下一页、往右滑翻下一页）。
  //
  // 只作用于阅读器：这是拿着书看时才有的握持问题，设置页和其它 App 不受影响。
  // 与 rtlBook（日漫竖排那种由右往左读的书）做 XOR，所以两者叠加时互相抵消，
  // 而不是各转一次变成没转。
  // / Page-turn direction: mirror the reader's tap zones and swipe directions for
  // users who hold the device in the other hand. 0 = normal, 1 = mirrored (tapping
  // the left side advances, swiping right advances).
  //
  // Reader-only on purpose: this is a holding-the-book problem, so settings pages
  // and other apps are untouched. XORed with rtlBook (right-to-left books such as
  // vertical Japanese), so the two cancel rather than each flipping the result.
  uint8_t pageTurnDirection = 0;
  // Reader tap zones: the screen splits into a 3x3 grid (row-major, top-left
  // first). Each zone holds a TAP_ZONE_ACTION; MENU is only meaningful while
  // showReaderMenu is READER_MENU_TAP, where the reader menu opens on a tap in
  // any MENU-marked zone. A direction whose gesture is SWIPE_ONLY (or
  // disabled) contributes no tap zone: its zones fall through. The default
  // mirrors the stock outer-thirds behavior: the left/right columns turn pages
  // over the full height and only the middle cell of the center column opens
  // the menu, while the center column above/below it does nothing.
  uint8_t tapZones[9] = {
      TAP_ZONE_PREV, TAP_ZONE_NONE, TAP_ZONE_NEXT,  // top row
      TAP_ZONE_PREV, TAP_ZONE_MENU, TAP_ZONE_NEXT,  // middle row
      TAP_ZONE_PREV, TAP_ZONE_NONE, TAP_ZONE_NEXT,  // bottom row
  };
  // Long-press action of each of the 9 main zones (TAP_ZONE_LONG_ACTION,
  // row-major, same layout as tapZones). Defaults to NONE; a settings file from
  // an older firmware is migrated so BOOKMARK/DICTIONARY zones keep their
  // long-press behaviour.
  uint8_t tapZonesLong[9] = {
      TAP_ZONE_LONG_NONE, TAP_ZONE_LONG_NONE, TAP_ZONE_LONG_NONE,  // top row
      TAP_ZONE_LONG_NONE, TAP_ZONE_LONG_NONE, TAP_ZONE_LONG_NONE,  // middle row
      TAP_ZONE_LONG_NONE, TAP_ZONE_LONG_NONE, TAP_ZONE_LONG_NONE,  // bottom row
  };
  // Extra small tap zones in the four corners plus the top/bottom edge middle.
  // Each holds a TAP_ZONE_ACTION; mini zones are tap-only (no long press).
  // Layout: 0=top-left, 1=top-right, 2=bottom-left, 3=bottom-right,
  // 4=top-middle, 5=bottom-middle. All default to NONE.
  uint8_t miniZones[6] = {
      TAP_ZONE_NONE, TAP_ZONE_NONE, TAP_ZONE_NONE, TAP_ZONE_NONE, TAP_ZONE_NONE, TAP_ZONE_NONE,
  };
  // Reader menu open gesture (SHOW_READER_MENU: off / center tap / bottom-edge
  // up-swipe). Only surfaced on home-key boards, where Home is the capacitive
  // key and the bottom edge is free; elsewhere it stays at the Tap default.
  uint8_t showReaderMenu = READER_MENU_TAP;
  // Frontlight quick-panel state. Brightness and warmth remain persisted even
  // when restore-on-wake is disabled.
  uint8_t frontlightBrightness = 60;
  uint8_t frontlightWarmth = 50;
  uint8_t frontlightOn = 0;
  uint8_t frontlightRestoreOnWake = 1;
  // Language setting (Language enum index). Fresh devices start in English and
  // choose their UI language and matching content profile in the startup guide.
  // Resolved out-of-line in CrossPointSettings.cpp so the generated
  // I18nKeys.h header doesn't leak into every consumer of this header.
  // Factory reset reconstructs the settings and the startup guide asks again.
  uint8_t language = defaultLanguageIndex();
  ContentProfile contentProfile = ContentProfile::Global;
  // Exact version of the startup guide last completed. Zero/missing means never completed.
  uint8_t onboardingVersion = 0;
  // Keyboard layouts the user can reach, using keyboard_layouts::ALL table bits.
  // 0 means "not configured", resolved to the UI language's layout plus English.
  // Any other value is an explicit choice and is used as-is: the language of the
  // books someone reads is not necessarily the language of their UI.
  // See keyboard_layouts:: for the bit assignment and the defaulting rules.
  enum SLIDE_SWITCH_ACTION : uint8_t {
    SLIDE_SWITCH_FRONTLIGHT = 0,
    SLIDE_SWITCH_NIGHT_MODE = 1,
    SLIDE_SWITCH_TOUCH_CONTROLS = 2,
  };
  uint8_t slideSwitchAction = SLIDE_SWITCH_FRONTLIGHT;
  uint16_t keyboardLayouts = 0;
  // Bluetooth page turner, saved under the keys lib/BlePageTurner reads and writes (BlePageTurnerJson.h).
  bleturner::Config ble;
  // Quick Resume: keep current content visible with moon icon instead of showing a static sleep screen.
  uint8_t quickResumeSleepScreen = QUICK_RESUME_NEVER;
  // OTA update channel preference (0 = stable, 1 = nightly).
  uint8_t otaNightlyEnabled = 0;
  // Reading Analytics suite settings.
  // Daily reading goal target (DAILY_GOAL_TARGET enum index).
  uint8_t dailyGoalTarget = DAILY_GOAL_30_MIN;
  // Achievement tracking + unlock popups (1 = enabled, 0 = disabled).
  uint8_t achievementsEnabled = 1;
  uint8_t achievementPopups = 0;

  static constexpr uint8_t MIN_SLEEP_TIMEOUT_MINUTES = 1;
  static constexpr uint8_t SLEEP_TIMEOUT_NEVER_MINUTES = 31;
  static constexpr uint8_t MAX_SLEEP_TIMEOUT_MINUTES = SLEEP_TIMEOUT_NEVER_MINUTES;

  // Callback to resolve SD card font IDs. Set by SdCardFontSystem::begin().
  // Returns font ID or 0 if not found.
  using SdFontIdResolver = int (*)(void* ctx, const char* familyName, uint8_t pointSize);
  SdFontIdResolver sdFontIdResolver = nullptr;
  void* sdFontResolverCtx = nullptr;

  uint16_t getPowerButtonDuration() const {
    return (shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::SLEEP) ? 10 : 400;
  }
  int getReaderFontId() const;

  // Drop the SD font selection and fall back to the built-in family. Legacy
  // profiles persist a built-in size; the high-density profile keeps the saved size
  // and resolves the available 12pt fallback without a settings migration.
  void clearSdFontFamily();

  // Resolved status-bar composition. Consumers read the spec; only settings
  // editors read the raw fields.
  //
  // Deliberately NOT built under storeMutex: every field it reads is a single
  // byte, so a concurrent settings write can never produce a corrupt value —
  // only a snapshot mixing pre- and post-change fields. That costs at most one
  // e-ink frame drawn with a mixed status bar, which self-corrects on the next
  // refresh. Locking here would instead put a mutex on the render path and
  // stall it behind the SD write inside saveToFile(). Don't add one back.
  struct StatusBarSpec {
    bool showChapterPageCount = false;
    bool showBookProgressPercent = false;
    uint8_t titleMode = HIDE_TITLE;  // STATUS_BAR_TITLE
    bool showBattery = false;
    bool showBatteryPercent = false;
    uint8_t clockMode = STATUS_BAR_CLOCK_HIDE;  // STATUS_BAR_CLOCK_MODE
    bool clock12h = false;
    uint8_t progressBarMode = HIDE_PROGRESS;  // STATUS_BAR_PROGRESS_BAR
    uint8_t progressBarHeightPx = 0;          // (thickness+1)*2; 0 when the bar is hidden
    uint8_t xtcMode = XTC_STATUS_BAR_HIDE;    // XTC_STATUS_BAR_MODE

    bool showsProgressBar() const { return progressBarMode != HIDE_PROGRESS; }
    bool showsTitle() const { return titleMode != HIDE_TITLE; }
    bool showsClock() const { return clockMode != STATUS_BAR_CLOCK_HIDE; }
    bool textLaneVisible() const {
      return showChapterPageCount || showBookProgressPercent || showsTitle() || showBattery || showsClock();
    }
  };
  StatusBarSpec statusBarSpec() const;

  // Resolved text-rendering configuration for the Epub layout engine. The
  // viewport is renderer/orientation-derived, so the caller supplies it —
  // passing it in keeps a spec from ever existing in a half-filled state.
  // Unlocked for the same reason as statusBarSpec(); see the note above.
  ReaderRenderSpec readerRenderSpec(uint16_t viewportWidth, uint16_t viewportHeight) const;

  static const char* getFilePath() { return "/.crosspoint/settings.json"; }
  // Keep the UI language and service region in sync; preserve app visibility.
  // The caller persists the resulting settings.
  void applyLanguageSelection(uint8_t languageIndex);
  bool loadFromFile();
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);
  // Touch page-turn gestures: folds the legacy combined touch mode and the
  // removed Inverted Tap value into the per-direction gesture pair. Split out
  // of fromJson() so the migration can be exercised on its own.
  bool loadTouchGestureSettings(JsonVariantConst doc);

  static void validateFrontButtonMapping(CrossPointSettings& settings);
  static uint8_t sleepTimeoutEnumToMinutes(uint8_t legacyValue);

 private:
  bool loadFromBinaryFile();
  bool migrateLanguageBinaryFile();

 public:
  float getReaderLineCompression() const;
  unsigned long getSleepTimeoutMs() const;
  int getRefreshFrequency() const;
  // Daily reading goal in milliseconds, derived from dailyGoalTarget.
  uint64_t getDailyGoalMs() const;
};

static_assert(CrossPointSettings::CURRENT_ONBOARDING_VERSION > 0);
static_assert(CrossPointSettings::CURRENT_ONBOARDING_VERSION < UINT8_MAX);
static_assert(!CrossPointSettings::requiresOnboarding(CrossPointSettings::CURRENT_ONBOARDING_VERSION));
static_assert(CrossPointSettings::requiresOnboarding(0));
static_assert(CrossPointSettings::requiresOnboarding(CrossPointSettings::CURRENT_ONBOARDING_VERSION + 1));

// Helper macro to access settings
#define SETTINGS CrossPointSettings::getInstance()
