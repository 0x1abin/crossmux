#include "BaseTheme.h"

#include <BoardConfig.h>
#include <FreeInkUIGfxRenderer.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "BleInput.h"
#include "I18n.h"
#include "RecentBooksStore.h"
#include "SdCardFontSystem.h"
#include "clippings/SelectionGeometry.h"
#include "components/HeaderBackTapTarget.h"
#include "components/UIScale.h"
#include "components/UITheme.h"
#include "components/UIThemeTokens.h"
#include "components/UiAppHelpers.h"
#include "components/icons/bluetooth.h"
#include "components/icons/bookmark.h"
#include "components/icons/cover.h"
#include "components/icons/customListIcons.h"
#include "components/icons/headerIcons.h"
#include "components/icons/listIcons.h"
#ifdef CROSSMUX_UI_PROFILE_HIGH_DPI
#include "components/BatteryIcon.h"
#include "components/icons/uiChromeIcons.h"
#endif
#include "fontIds.h"
#include "images/Logo120.h"
#include "util/TimeUtils.h"

#if !defined(SIMULATOR)
#include <WiFi.h>
#endif

namespace {

constexpr int kWifiBarsWidth = 13;
constexpr int kWifiGap = 8;

int wifiSignalBars() {
#if defined(SIMULATOR)
  return 0;
#else
  if (WiFi.status() != WL_CONNECTED) return 0;
  const int rssi = WiFi.RSSI();
  if (rssi >= -60) return 3;
  if (rssi >= -72) return 2;
  return 1;
#endif
}

int wifiIndicatorRightEdge(const GfxRenderer& renderer, const freeink::ui::Rect& band,
                           const freeink::ui::HeaderStatusProps& status) {
  int batteryReserve = status.battery.glyphWidth + 2;
  if (status.battery.label) {
    batteryReserve += status.battery.gap + renderer.getTextWidth(SMALL_FONT_ID, status.battery.label);
  }
  if (status.batteryLeft) {
    return band.x + status.edgeInset + batteryReserve + kWifiGap + kWifiBarsWidth;
  }
  return band.right() - status.edgeInset - batteryReserve - kWifiGap;
}

// Three ascending bars next to the battery; one bar means "connected, weak"
// and three means good signal. Bars are the only Wi-Fi chrome: they disappear
// when the radio is not associated, so the strip stays quiet offline.
void drawWifiIndicator(const GfxRenderer& renderer, const freeink::ui::Rect& band,
                       const freeink::ui::HeaderStatusProps& status) {
  const int bars = wifiSignalBars();
  if (bars <= 0) return;
  constexpr int barWidth = 3;
  constexpr int barGap = 2;
  const int startX = wifiIndicatorRightEdge(renderer, band, status) - kWifiBarsWidth;
  // The battery glyph centers on the thin status strip, not the full header
  // band. Center the tallest bar on that same line so the two read as one
  // status cluster instead of the icon hanging under the title row.
  const int stripH = status.stripHeight > 0 ? std::min<int>(band.height, status.stripHeight) : band.height;
  const int centerY = band.y + stripH / 2;
  const int baseline = centerY + 5;
  const int maxHeight = std::max(1, 2 * (stripH / 2) - 2);
  for (int i = 0; i < bars; ++i) {
    const int height = std::min(4 + i * 3, maxHeight);
    renderer.fillRect(startX + i * (barWidth + barGap), baseline - height + 1, barWidth, height, true);
  }
}

}  // namespace

freeink::ui::BitmapRef BaseTheme::checkboxIcon(const bool checked) {
  return freeink::ui::bitmapFromIcon(checked ? icon_checkbox_on_32 : icon_checkbox_off_32);
}

void BaseTheme::drawSplash(const GfxRenderer& renderer, const char* status, const char* version) {
  const GfxRenderer::PixelScope physical(renderer);
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  renderer.clearScreen();
  if (UiHighDpiProfile::enabled) {
    const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer);
    const int titleHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int statusHeight = renderer.getLineHeight(UI_10_FONT_ID);
    const int logoGap = UiHighDpiProfile::controlGap * 2;
    const int textGap = UiHighDpiProfile::controlGap;
    const int blockHeight = 120 + logoGap + titleHeight + textGap + statusHeight;
    const int logoY = safe.y + (safe.height - blockHeight) / 2;
    const int titleY = logoY + 120 + logoGap;
    renderer.drawImage(Logo120, safe.x + (safe.width - 120) / 2, logoY, 120, 120);
    UITheme::drawCenteredText(renderer, safe, UI_12_FONT_ID, titleY, tr(STR_CROSSPOINT), true, EpdFontFamily::BOLD);
    UITheme::drawCenteredText(renderer, safe, UI_10_FONT_ID, titleY + titleHeight + textGap, status);
    if (version) {
      const int versionY =
          safe.y + safe.height - UiHighDpiProfile::contentPadding - renderer.getLineHeight(SMALL_FONT_ID);
      UITheme::drawCenteredText(renderer, safe, SMALL_FONT_ID, versionY, version);
    }
    return;
  }

  renderer.drawImage(Logo120, (pageWidth - 120) / 2, (pageHeight - 120) / 2, 120, 120);
  renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 70, tr(STR_CROSSPOINT), true, EpdFontFamily::BOLD);
  renderer.drawCenteredText(SMALL_FONT_ID, pageHeight / 2 + 95, status);
  if (version) renderer.drawCenteredText(SMALL_FONT_ID, pageHeight - 30, version);
}

void BaseTheme::setCheckboxRow(freeink::ui::ListItem& item, const bool checked) {
  item.toggle = true;
  item.value = nullptr;
  item.toggleChecked = checked;
}

// Internal constants
namespace {
constexpr int homeMenuMargin = 20;
constexpr int homeMarginTop = 30;
constexpr int subtitleY = 738;
constexpr int bookmarkStatusIconWidth = UiHighDpiProfile::enabled ? UiHighDpiProfile::readerStatusIconSize : 16;
constexpr int bookmarkStatusIconHeight = UiHighDpiProfile::enabled ? UiHighDpiProfile::readerStatusIconSize : 14;
constexpr int bookmarkStatusIconGap = UiHighDpiProfile::enabled ? UiHighDpiProfile::controlGap : 4;
constexpr int bookmarkStatusIconTopCrop = 2;
constexpr int bluetoothStatusIconWidth = UiHighDpiProfile::enabled ? UiHighDpiProfile::readerStatusIconSize : 16;
constexpr int bluetoothStatusIconHeight = UiHighDpiProfile::enabled ? UiHighDpiProfile::readerStatusIconSize : 16;

#ifdef CROSSMUX_UI_PROFILE_HIGH_DPI
bool drawHeaderBattery(freeink::ui::DrawTarget& target, freeink::ui::Rect rect,
                       const freeink::ui::BatteryIndicatorProps& props, void*) {
  GUI.drawBatteryGlyph(target, rect, props.percent, props.charging);
  return true;
}

// Plot only ink pixels; the white bits are transparent. No render-time buffers.
void drawTransparentBitmap(const GfxRenderer& renderer, const freeink::Icon& icon, int x, int y, const bool black) {
  if (renderer.isScalingUi()) {
    x = GfxRenderer::scaledUiEdge(x);
    y = GfxRenderer::scaledUiEdge(y);
  }
  const GfxRenderer::PixelScope native(renderer);
  for (int row = 0; row < icon.h; ++row) {
    for (int column = 0; column < icon.w; ++column) {
      if ((icon.bits[row * ((icon.w + 7) / 8) + column / 8] & (0x80U >> (column % 8))) == 0) {
        renderer.drawPixel(x + column, y + row, black);
      }
    }
  }
}
#endif

void drawBookmarkStatusIcon(const GfxRenderer& renderer, const int x, const int y) {
#ifdef CROSSMUX_UI_PROFILE_HIGH_DPI
  drawTransparentBitmap(renderer, icon_reader_bookmark_24, x, y, true);
#else
  constexpr int bytesPerRow = bookmarkStatusIconWidth / 8;
  for (int row = 0; row < bookmarkStatusIconHeight; ++row) {
    for (int col = 0; col < bookmarkStatusIconWidth; ++col) {
      const uint8_t byte = BookmarkStatusIcon[(row + bookmarkStatusIconTopCrop) * bytesPerRow + col / 8];
      const uint8_t mask = 1U << (7 - (col % 8));
      renderer.drawPixel(x + col, y + row, (byte & mask) != 0);
    }
  }
#endif
}

void drawBluetoothStatusIcon(const GfxRenderer& renderer, const int x, const int y) {
#ifdef CROSSMUX_UI_PROFILE_HIGH_DPI
  drawTransparentBitmap(renderer, icon_reader_bluetooth_24, x, y, true);
#else
  constexpr int bytesPerRow = bluetoothStatusIconWidth / 8;
  for (int row = 0; row < bluetoothStatusIconHeight; ++row) {
    for (int col = 0; col < bluetoothStatusIconWidth; ++col) {
      const uint8_t byte = BluetoothStatusIcon[row * bytesPerRow + col / 8];
      renderer.drawPixel(x + col, y + row, (byte & (1U << (7 - col % 8))) == 0);
    }
  }
#endif
}

}  // namespace

void BaseTheme::drawBatteryOutline(const GfxRenderer& renderer, int x, int y, int battWidth, int rectHeight) {
  // Top line
  renderer.drawLine(x + 1, y, x + battWidth - 3, y);
  // Bottom line
  renderer.drawLine(x + 1, y + rectHeight - 1, x + battWidth - 3, y + rectHeight - 1);
  // Left line
  renderer.drawLine(x, y + 1, x, y + rectHeight - 2);
  // Battery end
  renderer.drawLine(x + battWidth - 2, y + 1, x + battWidth - 2, y + rectHeight - 2);
  renderer.drawPixel(x + battWidth - 1, y + 3);
  renderer.drawPixel(x + battWidth - 1, y + rectHeight - 4);
  renderer.drawLine(x + battWidth - 0, y + 4, x + battWidth - 0, y + rectHeight - 5);
}

void BaseTheme::drawDitherMask(const GfxRenderer& renderer, const int x, const int y, const int width,
                               const int height) {
  for (int py = y; py < y + height; py++) {
    for (int px = x; px < x + width; px++) {
      if ((px + py) % 2 == 0) renderer.drawPixel(px, py, false);
    }
  }
}

void BaseTheme::drawBatteryLightningBolt(const GfxRenderer& renderer, int boltX, int boltY) {
  // Draw lightning bolt (white/inverted on black fill for visibility)
  renderer.drawLine(boltX + 4, boltY + 0, boltX + 5, boltY + 0, false);
  renderer.drawLine(boltX + 3, boltY + 1, boltX + 4, boltY + 1, false);
  renderer.drawLine(boltX + 2, boltY + 2, boltX + 5, boltY + 2, false);
  renderer.drawLine(boltX + 3, boltY + 3, boltX + 4, boltY + 3, false);
  renderer.drawLine(boltX + 2, boltY + 4, boltX + 3, boltY + 4, false);
  renderer.drawLine(boltX + 1, boltY + 5, boltX + 4, boltY + 5, false);
  renderer.drawLine(boltX + 2, boltY + 6, boltX + 3, boltY + 6, false);
  renderer.drawLine(boltX + 1, boltY + 7, boltX + 2, boltY + 7, false);
}

void BaseTheme::fillBatteryIcon(const GfxRenderer& renderer, Rect rect, uint16_t percentage) const {
  const bool charging = gpio.isUsbConnected();

  const int maxFillWidth = rect.width - 5;
  const int fillHeight = rect.height - 4;
  if (maxFillWidth <= 0 || fillHeight <= 0) {
    return;
  }
  // +1 to round up so we always fill at least one pixel
  int filledWidth = percentage * maxFillWidth / 100 + 1;
  if (filledWidth > maxFillWidth) {
    filledWidth = maxFillWidth;
  }

  // When charging, ensure minimum fill so lightning bolt is fully visible
  constexpr int minFillForBolt = 8;
  if (charging && filledWidth < minFillForBolt) {
    filledWidth = std::min(minFillForBolt, maxFillWidth);
  }

  renderer.fillRect(rect.x + 2, rect.y + 2, filledWidth, fillHeight);

  if (charging) {
    drawBatteryLightningBolt(renderer, rect.x + 4, rect.y + 2);
  }
}

#ifdef CROSSMUX_UI_PROFILE_HIGH_DPI
void BaseTheme::drawBatteryGlyph(freeink::ui::DrawTarget& target, freeink::ui::Rect rect, const uint16_t percentage,
                                 const bool charging) const {
  BatteryIcon::draw(target, rect, percentage, charging, false);
}
#endif

void BaseTheme::drawBatteryLeft(const GfxRenderer& renderer, Rect rect, const bool showPercentage) const {
  // Left aligned: icon on left, percentage on right (reader mode)
  const uint16_t percentage = powerManager.getBatteryPercentage();
  const bool preserveInx = UITheme::getInstance().hasMainTabs();
  char percentageText[8];
  snprintf(percentageText, sizeof(percentageText), "%u%%", static_cast<unsigned>(percentage));
  int y =
      rect.y + (preserveInx && UiHighDpiProfile::active() && rect.height != UiHighDpiProfile::batteryHeight ? 8 : 6);
  if (renderer.isScalingUi()) {
    const auto [top, height] = renderer.getAsciiTextInkY(STATUS_NUMERIC_FONT_ID, percentageText);
    if (height > 0) y = rect.y + top + (height - rect.height) / 2;
  } else if (!preserveInx) {
    // Shared themes center the icon on the digits' ink; INX keeps its existing offset.
    const auto fontIt = renderer.getFontMap().find(SMALL_FONT_ID);
    if (fontIt != renderer.getFontMap().end()) {
      if (const auto glyph = fontIt->second.getGlyph('0', EpdFontFamily::REGULAR)) {
        const int inkTop = renderer.getFontAscenderSize(SMALL_FONT_ID) - static_cast<int>(glyph->top);
        y = rect.y + inkTop + (static_cast<int>(glyph->height) - rect.height) / 2;
      }
    }
  }

  if (showPercentage) {
    renderer.drawText(STATUS_NUMERIC_FONT_ID, rect.x + batteryPercentSpacing + rect.width, rect.y, percentageText);
  }

#ifdef CROSSMUX_UI_PROFILE_HIGH_DPI
  if (rect.height == UiHighDpiProfile::batteryHeight) {
    freeink::ui::GfxRendererTarget target(renderer);
    drawBatteryGlyph(target,
                     {static_cast<int16_t>(rect.x), static_cast<int16_t>(y), static_cast<int16_t>(rect.width),
                      static_cast<int16_t>(rect.height)},
                     percentage, gpio.isUsbConnected());
    return;
  }
#endif
  const Rect iconRect{rect.x, y, rect.width, rect.height};
  drawBatteryOutline(renderer, rect.x, y, rect.width, rect.height);
  fillBatteryIcon(renderer, iconRect, percentage);
}

void BaseTheme::drawCoverPlaceholder(const GfxRenderer& renderer, Rect rect) {
  if (rect.width <= 0 || rect.height <= 0) return;
  const int topHeight = rect.height / 3;
  renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);
  renderer.fillRect(rect.x, rect.y + topHeight, rect.width, rect.height - topHeight, true);
  renderer.drawRect(rect.x, rect.y, rect.width, rect.height, true);
  constexpr int ICON_SIZE = 32;
  if (rect.width >= ICON_SIZE + 4 && topHeight >= ICON_SIZE + 4) {
    const int insetX = std::min(24, (rect.width - ICON_SIZE) / 2);
    const int insetY = std::min(24, (topHeight - ICON_SIZE) / 2);
    renderer.drawIcon(CoverIcon, rect.x + insetX, rect.y + insetY, ICON_SIZE);
  }
}

bool BaseTheme::drawCoverThumbFill(const GfxRenderer& renderer, const Bitmap& bitmap, Rect slot, const int xOffset) {
  if (slot.width <= 0 || slot.height <= 0) return false;
  // xOffset nudges the centered art sideways; the clip stays on the slot.
  const int x = slot.x + (slot.width - renderer.bitmapUiWidth(bitmap)) / 2 + xOffset;
  const int y = slot.y + (slot.height - renderer.bitmapUiHeight(bitmap)) / 2;
  const auto clip = renderer.getClipRect();
  const int left = std::max(slot.x, clip[0]);
  const int top = std::max(slot.y, clip[1]);
  const GfxRenderer::ClipScope coverClip(renderer, left, top,
                                         std::max(0, std::min(slot.x + slot.width, clip[0] + clip[2]) - left),
                                         std::max(0, std::min(slot.y + slot.height, clip[1] + clip[3]) - top));
  return renderer.drawBitmap(bitmap, x, y, renderer.bitmapUiWidth(bitmap), renderer.bitmapUiHeight(bitmap));
}

void BaseTheme::drawBatteryRight(const GfxRenderer& renderer, Rect rect, const bool showPercentage,
                                 const int numericFontId) const {
  const uint16_t percentage = powerManager.getBatteryPercentage();
  int y = rect.y + (UiHighDpiProfile::active() && rect.height != UiHighDpiProfile::batteryHeight ? 8 : 6);
  const int gap = UiHighDpiProfile::active() ? UiHighDpiProfile::controlGap : batteryPercentSpacing;
  char percentageText[8];
  snprintf(percentageText, sizeof(percentageText), "%u%%", static_cast<unsigned>(percentage));
  if (renderer.isScalingUi()) {
    const auto [top, height] = renderer.getAsciiTextInkY(numericFontId, percentageText);
    if (height > 0) y = rect.y + top + (height - rect.height) / 2;
  }

  if (showPercentage) {
    const int textWidth = renderer.getTextWidth(numericFontId, percentageText);
    renderer.drawText(numericFontId, rect.x - textWidth - gap, rect.y, percentageText);
  }

#ifdef CROSSMUX_UI_PROFILE_HIGH_DPI
  if (rect.height == UiHighDpiProfile::batteryHeight) {
    freeink::ui::GfxRendererTarget target(renderer);
    drawBatteryGlyph(target,
                     {static_cast<int16_t>(rect.x), static_cast<int16_t>(y), static_cast<int16_t>(rect.width),
                      static_cast<int16_t>(rect.height)},
                     percentage, gpio.isUsbConnected());
    return;
  }
#endif
  const Rect iconRect{rect.x, y, rect.width, rect.height};
  drawBatteryOutline(renderer, rect.x, y, rect.width, rect.height);
  fillBatteryIcon(renderer, iconRect, percentage);
}

// Retain the established theme component interface.
// cppcheck-suppress functionStatic
int BaseTheme::measureProgressBarHeight(const GfxRenderer& renderer, const int barHeight,
                                        const bool showPercentage) const {
  constexpr int percentageGap = 15;
  return barHeight <= 0 ? 0 : barHeight + (showPercentage ? percentageGap + renderer.getLineHeight(UI_10_FONT_ID) : 0);
}

int BaseTheme::drawProgressBar(const GfxRenderer& renderer, Rect rect, const size_t current, const size_t total,
                               const bool showPercentage) const {
  if (total == 0) return rect.y;
  const int percent = static_cast<int>((static_cast<uint64_t>(current) * 100) / total);
  renderer.drawRect(rect.x, rect.y, rect.width, rect.height);
  const int fillWidth = (rect.width - 4) * percent / 100;
  if (fillWidth > 0) renderer.fillRect(rect.x + 2, rect.y + 2, fillWidth, rect.height - 4);
  if (showPercentage) {
    char percentText[16];
    snprintf(percentText, sizeof(percentText), "%d%%", percent);
    renderer.drawCenteredText(UI_10_FONT_ID, rect.y + rect.height + 15, percentText);
  }
  return rect.y + measureProgressBarHeight(renderer, rect.height, showPercentage);
}

// Centre hint labels by text height, wrapping to at most two lines.
void BaseTheme::drawHintLabel(const GfxRenderer& renderer, const int fontId, const char* label, const int x,
                              const int boxWidth, const int boxTop, const int boxHeight) {
  constexpr int textPadding = 4;  // keeps a wrapped label off the button's border
  const int maxTextWidth = boxWidth - (textPadding * 2);

  const int textHeight = renderer.getTextHeight(fontId);
  const int textWidth = renderer.getTextWidth(fontId, label);
  if (textWidth <= maxTextWidth) {
    const int textY = boxTop + std::max(1, (boxHeight - textHeight) / 2);
    renderer.drawText(fontId, x + (boxWidth - 1 - textWidth) / 2, textY, label);
    return;
  }

  // Spaced by the glyph height, not getLineHeight() — that returns the font's
  // full advanceY (leading included), which stacks two lines taller than the
  // button and clips the second one.
  constexpr int lineGap = 2;
  const int step = textHeight + lineGap;
  const auto lines = renderer.wrappedText(fontId, label, maxTextWidth, 2);
  const int block = static_cast<int>(lines.size()) * step - lineGap;
  int lineY = boxTop + std::max(1, (boxHeight - block) / 2);
  for (const auto& line : lines) {
    const int lineWidth = renderer.getTextWidth(fontId, line.c_str());
    renderer.drawText(fontId, x + (boxWidth - 1 - lineWidth) / 2, lineY, line.c_str());
    lineY += step;
  }
}

void BaseTheme::drawButtonHintsWithStyle(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                         const char* btn4, const bool upstreamStyle) const {
  if (upstreamStyle && SETTINGS.uiTheme == CrossPointSettings::INX) {
    static const LyraTheme theme;
    theme.drawButtonHints(renderer, btn1, btn2, btn3, btn4);
    return;
  }
  drawButtonHints(renderer, btn1, btn2, btn3, btn4);
}

void BaseTheme::drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                const char* btn4) const {
  if (!buttonHintsVisible()) return;

  const GfxRenderer::Orientation orig_orientation = renderer.getOrientation();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);

  const int pageHeight = renderer.getScreenHeight();
  constexpr int buttonWidth = 106;
  constexpr int buttonHeight = BaseMetrics::values.buttonHintsHeight;
  constexpr int buttonY = BaseMetrics::values.buttonHintsHeight;  // Distance from bottom
  // Keyed to the portrait panel width: the 528-wide X3 gets more spacing than
  // the 480-wide boards (X4, X4 Pro, and the other 800x480 panels).
  constexpr int narrowButtonPositions[] = {25, 130, 245, 350};
  constexpr int wideButtonPositions[] = {38, 154, 268, 384};
  const int* buttonPositions = renderer.getScreenWidth() >= 528 ? wideButtonPositions : narrowButtonPositions;
  const char* labels[] = {btn1, btn2, btn3, btn4};
  const bool grayscale = renderer.getRenderMode() != GfxRenderer::BW && !renderer.grayPlanesAreAbsolute();

  for (int i = 0; i < 4; i++) {
    // Only draw if the label is non-empty
    if (labels[i] != nullptr && labels[i][0] != '\0') {
      const int x = buttonPositions[i];
      // Zero gray-plane bits leave the monochrome hint from the base pass intact.
      renderer.fillRect(x, pageHeight - buttonY, buttonWidth, buttonHeight, grayscale);
      if (grayscale) continue;
      renderer.drawRect(x, pageHeight - buttonY, buttonWidth, buttonHeight);
      drawHintLabel(renderer, UI_10_FONT_ID, labels[i], x, buttonWidth, pageHeight - buttonY, buttonHeight);
    }
  }

  renderer.setOrientation(orig_orientation);
}

// Retain the established theme component interface.
// cppcheck-suppress functionStatic
bool BaseTheme::buttonHintsVisible() const { return !gpio.hasTouch() && SETTINGS.showButtonHints; }

void BaseTheme::drawSideButtonHints(const GfxRenderer& renderer, const char* topBtn, const char* bottomBtn) const {
  if (gpio.hasTouch()) {
    return;
  }

  const int screenWidth = renderer.getScreenWidth();
  constexpr int buttonWidth = BaseMetrics::values.sideButtonHintsWidth;  // Width on screen (height when rotated)
  constexpr int buttonHeight = 80;                                       // Height on screen (width when rotated)
  constexpr int buttonMargin = 4;

  if (gpio.hasEdgeSideButtons()) {
    // Edge-button layout (X3, X4 Pro): Up on left side, Down on right side, positioned higher
    constexpr int x3ButtonY = 155;

    if (topBtn != nullptr && topBtn[0] != '\0') {
      const int leftX = buttonMargin;
      renderer.drawRect(leftX, x3ButtonY, buttonWidth, buttonHeight);
      const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, topBtn);
      const int textHeight = renderer.getTextHeight(SMALL_FONT_ID);
      const int textX = leftX + (buttonWidth - textHeight) / 2;
      const int textY = x3ButtonY + (buttonHeight + textWidth) / 2;
      renderer.drawTextRotated90CW(SMALL_FONT_ID, textX, textY, topBtn);
    }

    if (bottomBtn != nullptr && bottomBtn[0] != '\0') {
      const int rightX = screenWidth - buttonMargin - buttonWidth;
      renderer.drawRect(rightX, x3ButtonY, buttonWidth, buttonHeight);
      const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, bottomBtn);
      const int textHeight = renderer.getTextHeight(SMALL_FONT_ID);
      const int textX = rightX + (buttonWidth - textHeight) / 2;
      const int textY = x3ButtonY + (buttonHeight + textWidth) / 2;
      renderer.drawTextRotated90CW(SMALL_FONT_ID, textX, textY, bottomBtn);
    }
  } else {
    // X4 layout: Both buttons stacked on right side
    constexpr int topButtonY = 345;
    const char* labels[] = {topBtn, bottomBtn};
    const int x = screenWidth - buttonMargin - buttonWidth;

    if (topBtn != nullptr && topBtn[0] != '\0') {
      renderer.drawLine(x, topButtonY, x + buttonWidth - 1, topButtonY);
      renderer.drawLine(x, topButtonY, x, topButtonY + buttonHeight - 1);
      renderer.drawLine(x + buttonWidth - 1, topButtonY, x + buttonWidth - 1, topButtonY + buttonHeight - 1);
    }

    if ((topBtn != nullptr && topBtn[0] != '\0') || (bottomBtn != nullptr && bottomBtn[0] != '\0')) {
      renderer.drawLine(x, topButtonY + buttonHeight, x + buttonWidth - 1, topButtonY + buttonHeight);
    }

    if (bottomBtn != nullptr && bottomBtn[0] != '\0') {
      renderer.drawLine(x, topButtonY + buttonHeight, x, topButtonY + 2 * buttonHeight - 1);
      renderer.drawLine(x + buttonWidth - 1, topButtonY + buttonHeight, x + buttonWidth - 1,
                        topButtonY + 2 * buttonHeight - 1);
      renderer.drawLine(x, topButtonY + 2 * buttonHeight - 1, x + buttonWidth - 1, topButtonY + 2 * buttonHeight - 1);
    }

    for (int i = 0; i < 2; i++) {
      if (labels[i] != nullptr && labels[i][0] != '\0') {
        const int y = topButtonY + i * buttonHeight;
        const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, labels[i]);
        const int textHeight = renderer.getTextHeight(SMALL_FONT_ID);
        const int textX = x + (buttonWidth - textHeight) / 2;
        const int textY = y + (buttonHeight + textWidth) / 2;
        renderer.drawTextRotated90CW(SMALL_FONT_ID, textX, textY, labels[i]);
      }
    }
  }
}

int BaseTheme::getListRowStep(bool hasSubtitle) const {
  const int rowStep = listRowStep_[hasSubtitle].load(std::memory_order_relaxed);
  if (rowStep > 0) return rowStep;
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int height = hasSubtitle ? metrics.listWithSubtitleRowHeight : metrics.listRowHeight;
  return height + metrics.listRowGap;
}

int BaseTheme::getListPageItems(int contentHeight, bool hasSubtitle) const {
  const int rowStep = getListRowStep(hasSubtitle);
  if (rowStep <= 0) return 1;
  const int gap = std::max(BoardConfig::hasTouch() ? 6 : 0, UITheme::getInstance().getMetrics().listRowGap);
  return std::max(1, (contentHeight + gap) / rowStep);
}

// Retain the established theme component interface.
// cppcheck-suppress functionStatic
void BaseTheme::drawSideScrollBar(const GfxRenderer& renderer, Rect rect, const int itemCount, const int pageStartIndex,
                                  const int pageItems) const {
  if (itemCount <= pageItems || pageItems <= 0 || rect.height <= 0) return;
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int totalPages = 1 + (itemCount - 1) / pageItems;
  const int currentPage = std::clamp(pageStartIndex / pageItems, 0, totalPages - 1);
  const int barHeight = std::max(1, static_cast<int>((static_cast<int64_t>(rect.height) * pageItems) / itemCount));
  const int barY =
      rect.y + static_cast<int>((static_cast<int64_t>(rect.height - barHeight) * currentPage) / (totalPages - 1));
  const int barX = rect.x + rect.width - metrics.scrollBarRightOffset;
  renderer.drawLine(barX, rect.y, barX, rect.y + rect.height, true);
  renderer.fillRect(barX - metrics.scrollBarWidth, barY, metrics.scrollBarWidth, barHeight, true);
}

void BaseTheme::drawSelectionFrame(const GfxRenderer& renderer, const Rect rect, const int thickness) {
  for (int inset = 0; inset < thickness; ++inset) {
    renderer.drawRect(rect.x - inset, rect.y - inset, rect.width + inset * 2, rect.height + inset * 2, true);
  }
}

void BaseTheme::drawList(const GfxRenderer& renderer, Rect rect, int itemCount, int selectedIndex,
                         const std::function<std::string(int index)>& rowTitle,
                         const std::function<std::string(int index)>& rowSubtitle,
                         const std::function<UIIcon(int index)>& rowIcon,
                         const std::function<std::string(int index)>& rowValue, bool highlightValue,
                         const std::function<bool(int index)>& rowDimmed, const bool showSelection,
                         const std::function<bool(int index)>&) const {
  if (itemCount <= 0) return;
  namespace fui = freeink::ui;
  const auto spec = uiScaleSpec();
  fui::GfxRendererFrame<1> ui(renderer, spec.smallFontId, spec.bodyFontId, spec.titleFontId);
  applyUiTextAlignment(ui.target);
  const auto& tokens = refreshSharedUiThemeTokens(ui.target);
  fui::Screen<1> screen(ui.frame, tokens);
  screen.setContentMarginFromScreen(
      fui::Insets{fui::clampI16(rect.y), fui::clampI16(renderer.getScreenWidth() - rect.x - rect.width),
                  fui::clampI16(renderer.getScreenHeight() - rect.y - rect.height), fui::clampI16(rect.x)});

  // Reuse the legacy callbacks and three per-row strings; never materialize
  // a list. Their storage is released when this synchronous render returns.
  struct Rows {
    const std::function<std::string(int)>& title;
    const std::function<std::string(int)>& subtitle;
    const std::function<std::string(int)>& value;
    const std::function<bool(int)>& dimmed;
    const std::function<UIIcon(int)>& icon;
    std::string titleText, subtitleText, valueText;
  } rows{rowTitle, rowSubtitle, rowValue, rowDimmed, rowIcon, {}, {}, {}};
  // ListProps embeds styles (~784 bytes on host); keep render-only scratch
  // outside the C3 render-task stack. Reset all fields for every invocation.
  static fui::ListProps props;
  props = {};
  props.rowProviderCtx = &rows;
  props.rowProvider = [](void* ctx, uint16_t index, fui::ListItem& item) {
    auto& row = *static_cast<Rows*>(ctx);
    row.titleText = row.title(index);
    row.subtitleText = row.subtitle ? row.subtitle(index) : std::string{};
    row.valueText = row.value ? row.value(index) : std::string{};
    item.label = row.titleText.c_str();
    item.subtitle = row.subtitleText.empty() ? nullptr : row.subtitleText.c_str();
    item.value = row.valueText.empty() ? nullptr : row.valueText.c_str();
    item.enabled = !row.dimmed || !row.dimmed(index);
    if (row.icon) item.icon = listIconFor(row.icon(index));
  };
  props.count = itemCount;
  props.selectedIndex = showSelection ? selectedIndex : -1;
  props.labelText = tokens.smallText;
  props.labelText.maxLines = 1;
  props.subtitleText = tokens.smallText;
  props.subtitleText.maxLines = 1;
  props.valueInset = 8;
  props.iconSize = rowIcon ? 24 : 0;
  props = screen.resolveListProps(props);
  if (rowSubtitle) props.rowHeight += ui.target.lineHeight(props.subtitleText.font);
  listRowStep_[rowSubtitle != nullptr].store(props.rowHeight + props.rowGap, std::memory_order_relaxed);
  const int pageItems = getListPageItems(rect.height, rowSubtitle != nullptr);
  props.topIndex = std::max(0, selectedIndex) / pageItems * pageItems;
  // Existing callers own input and paginate by fixed rows; do not draw an
  // untappable partial trailing row or wrap beyond those same hit bands.
  props.partialTrailingRow = false;
  fui::ListNav nav;
  nav.top = props.topIndex;
  nav.selected = selectedIndex;
  props.nav = &nav;
  screen.list(props);
}

// Slightly inside the side padding: the battery's boxed glyph and the clock
// digits read wider than text/cover ink on the same line, so flush placement
// looks like it overhangs the content columns.
int BaseTheme::headerStatusInset(bool upstreamStyle) { return uiThemeMetrics(upstreamStyle).headerSidePadding + 4; }

int BaseTheme::headerStatusHeight() {
  return HeaderStatusMetrics::themeStripHeight() + BoardConfig::ACTIVE.headerOffsetY;
}

void BaseTheme::drawHeaderStatus(const GfxRenderer& renderer, const Rect rect, const char* date) {
  if (rect.width <= 0 || rect.height <= 0) return;
  namespace fui = freeink::ui;
  fui::GfxRendererFrame<1> ui(renderer, SMALL_FONT_ID, SMALL_FONT_ID, SMALL_FONT_ID);
  applyUiTextAlignment(ui.target, true);
  fui::HeaderProps props;
  applyHeaderStatus(renderer, props, true);
  props.styles.explicitlySet = true;  // Transparent overlay; keep INX's existing fill and separator.
  // headerBand owns board insets. Start at full width, then intersect the caller's safe area.
  fui::Rect band =
      headerBand(renderer,
                 fui::Rect{0, static_cast<int16_t>(rect.y), static_cast<int16_t>(renderer.getScreenWidth()),
                           static_cast<int16_t>(rect.height)},
                 props);
  const int right = std::min<int>(band.right(), rect.x + rect.width);
  band.x = static_cast<int16_t>(std::max<int>(band.x, rect.x));
  band.width = static_cast<int16_t>(std::max(0, right - band.x));
  band.height = static_cast<int16_t>(std::min<int>(props.status.stripHeight, rect.y + rect.height - band.y));
  if (band.empty()) return;
  props.status.stripHeight = band.height;
  const GfxRenderer::ClipScope clip(renderer, band.x, band.y, band.width, band.height);
  fui::header(ui.frame, band, props);
  drawWifiIndicator(renderer, band, props.status);
  if (!date || !*date) return;

  const auto& status = props.status;
  auto text = status.battery.text;
  text.align = fui::TextAlign::Right;
  int left = band.x + status.edgeInset;
  if (status.clockText) left += ui.target.measureText(text.font, status.clockText, text).width + 8;
  int dateRight = band.right() - status.edgeInset - status.battery.glyphWidth - 2 - 8;
  if (status.battery.label) {
    dateRight -= status.battery.gap + ui.target.measureText(text.font, status.battery.label, text).width;
  }
  if (wifiSignalBars() > 0) dateRight -= kWifiBarsWidth + kWifiGap;
  if (dateRight <= left) return;
  const auto ink = ui.target.inkBounds(text.font, date, text);
  const int y = band.y + (band.height - ink.height) / 2 - ink.y;
  ui.target.text(fui::Rect{static_cast<int16_t>(left), static_cast<int16_t>(y), static_cast<int16_t>(dateRight - left),
                           ui.target.lineHeight(text.font)},
                 date, text);
}

void BaseTheme::applyHeaderStatus(const GfxRenderer& renderer, freeink::ui::HeaderProps& props, bool upstreamStyle) {
  const ThemeMetrics& metrics = uiThemeMetrics(upstreamStyle);
  auto& status = props.status;

  // Status text stays at the fixed small font on every screen: FONT_LABEL is
  // bound to SMALL_FONT_ID by makeUiTarget() (FUI screens) and drawHeader()
  // (passive frames), while the uiScale FONT_SMALL is for list subtitles.
  status.battery.text.font = freeink::ui::GfxRendererTarget::FONT_LABEL;

  status.showBattery = true;
  const uint16_t percentage = powerManager.getBatteryPercentage();
  status.battery.percent = static_cast<uint8_t>(percentage > 100 ? 100 : percentage);
  status.battery.charging = gpio.isUsbConnected();
  // Static label buffers: headers draw on the single render task, and the
  // strings only need to outlive the fui::header() call that consumes them.
  static char percentText[8];
  if (SETTINGS.hideBatteryPercentage != CrossPointSettings::HIDE_BATTERY_PERCENTAGE::HIDE_ALWAYS) {
    snprintf(percentText, sizeof(percentText), "%u%%", static_cast<unsigned>(percentage));
    status.battery.label = percentText;
  }
  status.battery.glyphWidth = static_cast<int16_t>(metrics.batteryWidth);
  status.battery.glyphHeight = static_cast<int16_t>(metrics.batteryHeight);
#ifdef CROSSMUX_UI_PROFILE_HIGH_DPI
  // FreeInkUI reserves the terminal separately; theme metrics include every pixel.
  if (UiHighDpiProfile::active()) {
    status.battery.glyphWidth -= 2;
    status.battery.glyphPainter = drawHeaderBattery;
  }
#endif
  status.battery.gap = batteryPercentSpacing;
  status.batteryLeft = metrics.headerBatterySide == 1;
  status.edgeInset = static_cast<int16_t>(headerStatusInset(upstreamStyle));

  // Header chrome geometry. Status lives on the theme's thin top strip in
  // fixed corners — battery top-right, a corner clock (headerClockCentered =
  // false) top-left, a centered clock top-center — and never repositions.
  // The content row (title, back arrow, trailing action buttons) centers on
  // the region between the strip and the band bottom, so its padding reads
  // as balanced under the status line rather than against the full band.
  // Text hangs low in its line cell by the font's internal leading; the icon
  // buttons drop by that amount to align with the glyphs the user sees.
  // Buttons keep a standard square (a band-8 button dwarfs its 24px icon);
  // the boxes are invisible and minTouchSize pads the tap target.
  constexpr int16_t headerButtonSize = 48;
  const int16_t bandHeight = static_cast<int16_t>(metrics.headerHeight);
  const int16_t strip = static_cast<int16_t>(metrics.batteryBarHeight);
  const int titleFontId = uiScaleSpec(upstreamStyle).titleFontId;
  const int16_t opticalDrop =
      static_cast<int16_t>((renderer.getLineHeight(titleFontId) - renderer.getTextHeight(titleFontId)) / 2);
  props.leadingSize = headerButtonSize;
  props.trailingSize = headerButtonSize;
  props.leadingStyles = freeink::ui::plainStyles(freeink::ui::Paint::solid(freeink::ui::Color::Black));
  props.actionOffsetY = static_cast<int16_t>(strip + (bandHeight - strip - headerButtonSize) / 2 - 4 + opticalDrop);
  // Shift the title's band-centered box down by half the strip: its center
  // lands on the below-strip region's midline with the buttons.
  // headerBand lowers only the band's top edge, which moves a centered title
  // half as far as the buttons; the second half keeps the title on their line.
  props.titleOffsetY = static_cast<int16_t>(strip / 2 + BoardConfig::ACTIVE.headerOffsetY / 2);
  status.stripHeight = strip;
  status.clockCentered = metrics.headerClockCentered;

  // Header clock, opposite the battery, on every screen that draws this band
  // (SETTINGS.clockShowInHeader). Themes whose title layout has no room for
  // the clock's left reserve opt out via headerShowsClock.
  static char clockText[10];
  if (metrics.headerShowsClock && SETTINGS.clockShowInHeader &&
      TimeUtils::formatCurrentTime(clockText, sizeof(clockText), SETTINGS.clockFormat == 1)) {
    status.clockText = clockText;
  }
}

freeink::ui::Rect BaseTheme::headerBand(const GfxRenderer& renderer, const freeink::ui::Rect rect,
                                        freeink::ui::HeaderProps& props) {
  int top, right, bottom, left;
  renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
  const auto l = static_cast<int16_t>(left);
  const auto r = static_cast<int16_t>(right);
  const int16_t offset = BoardConfig::ACTIVE.headerOffsetY;
  props.bleed = freeink::ui::Insets{0, r, 0, l};
  // Only the status line sits up in the rounded corners; it alone gets their clearance.
  const int corner = BoardConfig::ACTIVE.cornerRadius;
  props.status.edgeInset = static_cast<int16_t>(props.status.edgeInset + std::max(0, corner - std::min(left, right)));
  return freeink::ui::Rect{static_cast<int16_t>(rect.x + l), static_cast<int16_t>(rect.y + offset),
                           static_cast<int16_t>(rect.width - l - r), static_cast<int16_t>(rect.height - offset)};
}

void BaseTheme::drawHeader(const GfxRenderer& renderer, Rect rect, const char* title, const char* subtitle,
                           const bool backButton) const {
  drawHeaderWithStyle(renderer, rect, title, subtitle, backButton, false);
}

void BaseTheme::drawHeaderWithStyle(const GfxRenderer& renderer, Rect rect, const char* title, const char* subtitle,
                                    const bool backButton, const bool upstreamStyle) {
  // Every activity header renders through the FreeInkUI header + battery
  // indicator components, styled by the active theme's tokens (padding,
  // centering, underline). Non-interactive frame: no hit rects registered.
  namespace fui = freeink::ui;
  const auto spec = uiScaleSpec(upstreamStyle);
  fui::GfxRendererFrame<1> ui(renderer, spec.smallFontId, spec.bodyFontId, spec.titleFontId);
  applyUiTextAlignment(ui.target, upstreamStyle);
  // Refresh the app-wide shared tokens instead of copying ~1.5KB of
  // ThemeTokens onto this render-path stack frame; the values derived here
  // are identical to what every FreeInkApp screen derives. Goes through the
  // same publish-a-fresh-slot path applySharedUiTheme() uses (see
  // UiAppHelpers.h) rather than overwriting the previously-published
  // instance in place, since some other FreeInkApp could be mid-read of it.
  const fui::ThemeTokens& tokens = refreshSharedUiThemeTokens(ui.target, upstreamStyle);
  // Header status text (battery percent, right label) stays at the fixed
  // small font like the legacy headers; the uiScale small font is for list
  // subtitles.
  ui.target.setFont(fui::GfxRendererTarget::FONT_SMALL, SMALL_FONT_ID);
  ui.target.setFont(fui::GfxRendererTarget::FONT_LABEL, SMALL_FONT_ID);

  fui::HeaderProps props;
  props.title = title;
  props.rightLabel = subtitle;  // firmware headers right-align the secondary text
  // Battery + clock chrome and their title reserves live in the FreeInkUI
  // header component; this only fills the values from settings and metrics.
  applyHeaderStatus(renderer, props, upstreamStyle);
  if (wifiSignalBars() > 0) {
    const int reserve = kWifiBarsWidth + kWifiGap;
    if (props.status.batteryLeft) {
      props.leftReserve = static_cast<int16_t>(props.leftReserve + reserve);
    } else {
      props.rightReserve = static_cast<int16_t>(props.rightReserve + reserve);
    }
  }
  const fui::Rect band = headerBand(renderer,
                                    fui::Rect{static_cast<int16_t>(rect.x), static_cast<int16_t>(rect.y),
                                              static_cast<int16_t>(rect.width), static_cast<int16_t>(rect.height)},
                                    props);
  if (rect.height < uiThemeMetrics(upstreamStyle).headerHeight) {
    // Short bands (home) are not split into strip + content row: the title
    // centers on the band, clear of the band's bottom edge.
    props.titleOffsetY = 0;
  }
  // Tappable back button leading the band on touch boards, so every pushed
  // screen offers a visible way out beside the edge-swipe gesture. This frame
  // registers no hit rects, so the rect is recorded in HeaderBackTapTarget and
  // MappedInputManager folds taps on it into Button::Back. Same geometry as
  // the FUI header's leading slot (applyHeaderStatus set the size/offset) so
  // the recorded rect matches the drawn button.
  const int16_t backBtnSize = props.leadingSize;
  const bool showBackButton = backButton && title != nullptr && gpio.hasTouch();
  if (showBackButton) {
    props.leadingIcon = fui::bitmapFromIcon(icon_header_back_32);
    props.leadingAction = 1;  // any non-NO_ACTION id: paints the button, routing is via HeaderBackTapTarget
    HeaderBackTapTarget::set(band.x + 4, band.y + 4 + props.actionOffsetY, backBtnSize, backBtnSize);
  } else {
    HeaderBackTapTarget::clear();
  }
  props.borderEdges = fui::EdgeBottom;
  props.titleText = tokens.titleText;
  props.titleText.align = tokens.headerTitleAlign;
  props.subtitleText = tokens.smallText;
  props.styles = tokens.popup;
  props.sidePadding = tokens.headerSidePadding;
  // Underline only under a titled header: an untitled band (Lyra home screen)
  // historically drew no rule, and the old themes keyed the line on the title.
  if (title != nullptr && props.styles.normal.border.kind == fui::PaintKind::None && tokens.headerUnderline > 0) {
    props.styles.normal.border = fui::Paint::solid(fui::Color::Black);
    props.styles.normal.borderWidth = tokens.headerUnderline;
  }
  fui::header(ui.frame, band, props);
  drawWifiIndicator(renderer, band, props.status);
}

void BaseTheme::drawMainTabBar(const GfxRenderer&, Rect, MainTab) const {}
void BaseTheme::drawMainTabStatusBar(const GfxRenderer&, Rect) const {}

void BaseTheme::drawSubHeader(const GfxRenderer& renderer, Rect rect, const char* label, const char* rightLabel) const {
  constexpr int labelGap = 10;
  const int contentWidth = std::max(0, rect.width - BaseMetrics::values.contentSidePadding * 2);

  int labelWidth = contentWidth;
  if (rightLabel) {
    auto truncatedRightLabel = renderer.truncatedText(SMALL_FONT_ID, rightLabel, contentWidth, EpdFontFamily::REGULAR);
    const int rightLabelWidth = renderer.getTextWidth(SMALL_FONT_ID, truncatedRightLabel.c_str());
    renderer.drawText(SMALL_FONT_ID, rect.x + rect.width - BaseMetrics::values.contentSidePadding - rightLabelWidth,
                      rect.y + 7, truncatedRightLabel.c_str());
    labelWidth = std::max(0, contentWidth - rightLabelWidth - labelGap);
  }

  if (labelWidth > 0) {
    auto truncatedLabel = renderer.truncatedText(UI_12_FONT_ID, label, labelWidth, EpdFontFamily::REGULAR);
    renderer.drawText(UI_12_FONT_ID, rect.x + BaseMetrics::values.contentSidePadding, rect.y, truncatedLabel.c_str(),
                      true, EpdFontFamily::REGULAR);
  }
}

void BaseTheme::drawTabBar(const GfxRenderer& renderer, const Rect rect, const std::vector<TabInfo>& tabs,
                           const bool selected) const {
  constexpr int underlineHeight = 2;
  constexpr int underlineGap = 4;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  int currentX = rect.x + BaseMetrics::values.contentSidePadding;
  for (const auto& tab : tabs) {
    const auto style = tab.selected ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, tab.label, style);
    if (tab.selected) {
      if (selected) {
        renderer.fillRect(currentX - 3, rect.y, textWidth + 6, lineHeight + underlineGap);
      } else {
        renderer.fillRect(currentX, rect.y + lineHeight + underlineGap, textWidth, underlineHeight);
      }
    }
    renderer.drawText(UI_12_FONT_ID, currentX, rect.y, tab.label, !(tab.selected && selected), style);
    currentX += textWidth + BaseMetrics::values.tabSpacing;
  }
}

bool BaseTheme::tabIndexFromPoint(const GfxRenderer& renderer, const Rect rect, const std::vector<TabInfo>& tabs,
                                  const int x, const int y, int& index) const {
  if (tabs.empty() || y < rect.y || y >= rect.y + rect.height) return false;
  int currentX = rect.x + BaseMetrics::values.contentSidePadding;
  for (size_t i = 0; i < tabs.size(); i++) {
    const auto& tab = tabs[i];
    const auto style = tab.selected ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, tab.label, style);
    const int left = i == 0 ? rect.x : currentX - BaseMetrics::values.tabSpacing / 2;
    const int right = currentX + textWidth + BaseMetrics::values.tabSpacing / 2;
    if (x >= left && x < right) {
      index = static_cast<int>(i);
      return true;
    }
    currentX += textWidth + BaseMetrics::values.tabSpacing;
  }
  return false;
}

// Draw the "Recent Book" cover card on the home screen
// TODO: Refactor method to make it cleaner, split into smaller methods
int BaseTheme::recentBookIndexAt(int, int) const {
  // Single-cover themes show only the first recent book; a tap anywhere in
  // the cover strip therefore selects book 0.
  return 0;
}

void BaseTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                                    const int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                                    bool& bufferRestored, std::function<bool()> storeCoverBuffer) const {
  const bool hasContinueReading = !recentBooks.empty();
  const bool bookSelected = hasContinueReading && selectorIndex == 0;

  // --- Top "book" card for the current title (selectorIndex == 0) ---
  // When there's no cover image, use fixed size (half screen)
  // When there's cover image, adapt width to image aspect ratio, keep height fixed at 400px
  const int baseHeight = rect.height;  // Fixed height (400px)

  int bookWidth, bookX;
  bool hasCoverImage = false;

  if (hasContinueReading && !recentBooks[0].coverBmpPath.empty()) {
    // Try to get actual image dimensions from BMP header
    const std::string coverBmpPath = UITheme::getCoverThumbPath(
        recentBooks[0].coverBmpPath, renderer.toNativeUiLength(BaseMetrics::values.homeCoverHeight));

    HalFile file;
    if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
      Bitmap bitmap(file);
      if (bitmap.parseHeaders() == BmpReaderError::Ok) {
        hasCoverImage = true;
        const int imgWidth = renderer.bitmapUiWidth(bitmap);
        const int imgHeight = renderer.bitmapUiHeight(bitmap);

        // Calculate width based on aspect ratio, maintaining baseHeight
        if (imgWidth > 0 && imgHeight > 0) {
          const float aspectRatio = static_cast<float>(imgWidth) / static_cast<float>(imgHeight);
          bookWidth = static_cast<int>(baseHeight * aspectRatio);

          // Ensure width doesn't exceed reasonable limits (max 90% of screen width)
          const int maxWidth = static_cast<int>(rect.width * 0.9f);
          if (bookWidth > maxWidth) {
            bookWidth = maxWidth;
          }
        } else {
          bookWidth = rect.width / 2;  // Fallback
        }
      }
    }
  }

  if (!hasCoverImage) {
    // No cover: use half screen size
    bookWidth = rect.width / 2;
  }

  bookX = rect.x + (rect.width - bookWidth) / 2;
  const int bookY = rect.y;
  const int bookHeight = baseHeight;

  // Bookmark dimensions (used in multiple places)
  const int bookmarkWidth = bookWidth / 8;
  const int bookmarkHeight = bookHeight / 5;
  const int bookmarkX = bookX + bookWidth - bookmarkWidth - 10;
  const int bookmarkY = bookY + 5;

  // Draw book card regardless, fill with message based on `hasContinueReading`
  {
    // Draw cover image as background if available (inside the box)
    // Only load from SD on first render, then use stored buffer

    if (hasContinueReading && !recentBooks[0].coverBmpPath.empty() && !coverRendered) {
      const std::string coverBmpPath = UITheme::getCoverThumbPath(
          recentBooks[0].coverBmpPath, renderer.toNativeUiLength(BaseMetrics::values.homeCoverHeight));

      // First time: load cover from SD and render
      HalFile file;
      if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
        Bitmap bitmap(file);
        if (bitmap.parseHeaders() == BmpReaderError::Ok) {
          LOG_DBG("THEME", "Rendering bmp");

          // The card matches the cover aspect except when width-capped; fill
          // the card 1:1 and crop the overflow rather than rescale the dither.
          drawCoverThumbFill(renderer, bitmap, Rect{bookX, bookY, bookWidth, bookHeight});

          // Draw border around the card
          renderer.drawRect(bookX, bookY, bookWidth, bookHeight);

          // No bookmark ribbon when cover is shown - it would just cover the art

          // Store the buffer with cover image for fast navigation
          coverBufferStored = storeCoverBuffer();
          coverRendered = coverBufferStored;  // Only consider it rendered if we successfully stored the buffer

          // First render: if selected, draw selection indicators now
          if (bookSelected) {
            LOG_DBG("THEME", "Drawing selection");
            renderer.drawRect(bookX + 1, bookY + 1, bookWidth - 2, bookHeight - 2);
            renderer.drawRect(bookX + 2, bookY + 2, bookWidth - 4, bookHeight - 4);
          }
        }
      }
    }

    if (!bufferRestored && !coverRendered) {
      // No cover image: draw border or fill, plus bookmark as visual flair
      if (bookSelected) {
        renderer.fillRect(bookX, bookY, bookWidth, bookHeight);
      } else {
        renderer.drawRect(bookX, bookY, bookWidth, bookHeight);
      }

      // Draw bookmark ribbon when no cover image (visual decoration)
      if (hasContinueReading) {
        const int notchDepth = bookmarkHeight / 3;
        const int centerX = bookmarkX + bookmarkWidth / 2;

        const int xPoints[5] = {
            bookmarkX,                  // top-left
            bookmarkX + bookmarkWidth,  // top-right
            bookmarkX + bookmarkWidth,  // bottom-right
            centerX,                    // center notch point
            bookmarkX                   // bottom-left
        };
        const int yPoints[5] = {
            bookmarkY,                                // top-left
            bookmarkY,                                // top-right
            bookmarkY + bookmarkHeight,               // bottom-right
            bookmarkY + bookmarkHeight - notchDepth,  // center notch point
            bookmarkY + bookmarkHeight                // bottom-left
        };

        // Draw bookmark ribbon (inverted if selected)
        renderer.fillPolygon(xPoints, yPoints, 5, !bookSelected);
      }
    }

    // If buffer was restored, draw selection indicators if needed
    if (bufferRestored && bookSelected && coverRendered) {
      // Draw selection border (no bookmark inversion needed since cover has no bookmark)
      renderer.drawRect(bookX + 1, bookY + 1, bookWidth - 2, bookHeight - 2);
      renderer.drawRect(bookX + 2, bookY + 2, bookWidth - 4, bookHeight - 4);
    } else if (!coverRendered && !bufferRestored) {
      // Selection border already handled above in the no-cover case
    }
  }

  if (hasContinueReading) {
    const std::string& lastBookTitle = recentBooks[0].title;
    const std::string& lastBookAuthor = recentBooks[0].author;

    // Invert text colors based on selection state:
    // - With cover: selected = white text on black box, unselected = black text on white box
    // - Without cover: selected = white text on black card, unselected = black text on white card

    auto lines = renderer.wrappedText(UI_12_FONT_ID, lastBookTitle.c_str(), bookWidth - 40, 3);

    // Book title text
    int totalTextHeight = renderer.getLineHeight(UI_12_FONT_ID) * static_cast<int>(lines.size());
    if (!lastBookAuthor.empty()) {
      totalTextHeight += renderer.getLineHeight(UI_10_FONT_ID) * 3 / 2;
    }

    // Vertically center the title block within the card
    int titleYStart = bookY + (bookHeight - totalTextHeight) / 2;

    const auto truncatedAuthor = lastBookAuthor.empty()
                                     ? std::string{}
                                     : renderer.truncatedText(UI_10_FONT_ID, lastBookAuthor.c_str(), bookWidth - 40);

    // If cover image was rendered, draw box behind title and author
    if (coverRendered) {
      constexpr int boxPadding = 8;
      // Calculate the max text width for the box
      int maxTextWidth = 0;
      for (const auto& line : lines) {
        const int lineWidth = renderer.getTextWidth(UI_12_FONT_ID, line.c_str());
        if (lineWidth > maxTextWidth) {
          maxTextWidth = lineWidth;
        }
      }
      if (!truncatedAuthor.empty()) {
        const int authorWidth = renderer.getTextWidth(UI_10_FONT_ID, truncatedAuthor.c_str());
        if (authorWidth > maxTextWidth) {
          maxTextWidth = authorWidth;
        }
      }

      const int boxWidth = maxTextWidth + boxPadding * 2;
      const int boxHeight = totalTextHeight + boxPadding * 2;
      const int boxX = rect.x + (rect.width - boxWidth) / 2;
      const int boxY = titleYStart - boxPadding;

      // Draw box (inverted when selected: black box instead of white)
      renderer.fillRect(boxX, boxY, boxWidth, boxHeight, bookSelected);
      // Draw border around the box (inverted when selected: white border instead of black)
      renderer.drawRect(boxX, boxY, boxWidth, boxHeight, !bookSelected);
    }

    for (const auto& line : lines) {
      renderer.drawCenteredText(UI_12_FONT_ID, titleYStart, line.c_str(), !bookSelected);
      titleYStart += renderer.getLineHeight(UI_12_FONT_ID);
    }

    if (!truncatedAuthor.empty()) {
      titleYStart += renderer.getLineHeight(UI_10_FONT_ID) / 2;
      renderer.drawCenteredText(UI_10_FONT_ID, titleYStart, truncatedAuthor.c_str(), !bookSelected);
    }

    // "Continue Reading" label at the bottom
    const int continueY = bookY + bookHeight - renderer.getLineHeight(UI_10_FONT_ID) * 3 / 2;
    if (coverRendered) {
      // Draw box behind "Continue Reading" text (inverted when selected: black box instead of white)
      const char* continueText = tr(STR_CONTINUE_READING);
      const int continueTextWidth = renderer.getTextWidth(UI_10_FONT_ID, continueText);
      constexpr int continuePadding = 6;
      const int continueBoxWidth = continueTextWidth + continuePadding * 2;
      const int continueBoxHeight = renderer.getLineHeight(UI_10_FONT_ID) + continuePadding;
      const int continueBoxX = rect.x + (rect.width - continueBoxWidth) / 2;
      const int continueBoxY = continueY - continuePadding / 2;
      renderer.fillRect(continueBoxX, continueBoxY, continueBoxWidth, continueBoxHeight, bookSelected);
      renderer.drawRect(continueBoxX, continueBoxY, continueBoxWidth, continueBoxHeight, !bookSelected);
      renderer.drawCenteredText(UI_10_FONT_ID, continueY, continueText, !bookSelected);
    } else {
      renderer.drawCenteredText(UI_10_FONT_ID, continueY, tr(STR_CONTINUE_READING), !bookSelected);
    }
  } else {
    // No book to continue reading. Keep each line inside the empty cover frame: a longer translation
    // (e.g. Russian "Нет открытой книги") steps down one font size; wrapping is only the last resort.
    const int textWidth = std::max(1, bookWidth - 16);
    const auto fitFont = [&](const char* text, const int preferred, const int smaller) {
      return renderer.getTextWidth(preferred, text) <= textWidth ? preferred : smaller;
    };
    const int titleFont = fitFont(tr(STR_NO_OPEN_BOOK), UI_12_FONT_ID, UI_10_FONT_ID);
    const int hintFont = fitFont(tr(STR_START_READING), UI_10_FONT_ID, SMALL_FONT_ID);
    const auto title = renderer.wrappedText(titleFont, tr(STR_NO_OPEN_BOOK), textWidth, 3);
    const auto hint = renderer.wrappedText(hintFont, tr(STR_START_READING), textWidth, 3);
    const int titleLine = renderer.getLineHeight(titleFont);
    const int hintLine = renderer.getLineHeight(hintFont);
    int y = bookY +
            (bookHeight - static_cast<int>(title.size()) * titleLine - static_cast<int>(hint.size()) * hintLine) / 2;
    for (const auto& line : title) {
      renderer.drawCenteredText(titleFont, y, line.c_str());
      y += titleLine;
    }
    for (const auto& line : hint) {
      renderer.drawCenteredText(hintFont, y, line.c_str());
      y += hintLine;
    }
  }
}

int BaseTheme::getMenuRowHeight(const GfxRenderer&) const { return UITheme::getInstance().getMetrics().menuRowHeight; }

BaseTheme::MenuRowGeometry BaseTheme::getMenuRowGeometry(const GfxRenderer&, const Rect& rect, const int,
                                                         const int rowCount) const {
  // Mirror of drawButtonMenu: rows start below the rect at the vertical
  // spacing offset and step by row height + spacing, spanning the content
  // width between the side paddings.
  const auto& m = BaseMetrics::values;
  return {rect.y + m.verticalSpacing,    m.menuRowHeight + m.menuSpacing,           m.menuRowHeight, 0, rowCount,
          rect.x + m.contentSidePadding, rect.x + rect.width - m.contentSidePadding};
}

void BaseTheme::drawButtonMenu(GfxRenderer& renderer, Rect rect, const int buttonCount, const int selectedIndex,
                               const std::function<std::string(int)>& buttonLabel,
                               const std::function<UIIcon(int)>& rowIcon, const int rowSpacing) const {
  const int spacing = rowSpacing < 0 ? BaseMetrics::values.menuSpacing : rowSpacing;
  for (int i = 0; i < buttonCount; ++i) {
    const int tileY = BaseMetrics::values.verticalSpacing + rect.y +
                      static_cast<int>(i) * (BaseMetrics::values.menuRowHeight + spacing);
    const bool selected = selectedIndex == i;
    const Rect tile{rect.x + BaseMetrics::values.contentSidePadding, tileY,
                    rect.width - BaseMetrics::values.contentSidePadding * 2, BaseMetrics::values.menuRowHeight};
    if (selected)
      renderer.fillRect(tile.x, tile.y, tile.width, tile.height);
    else
      renderer.drawRect(tile.x, tile.y, tile.width, tile.height);
    const std::string label = buttonLabel(i);
    const int textX = rect.x + (rect.width - renderer.getTextWidth(UI_10_FONT_ID, label.c_str())) / 2;
    const int textY = tileY + (tile.height - renderer.getLineHeight(UI_10_FONT_ID)) / 2;
    renderer.drawText(UI_10_FONT_ID, textX, textY, label.c_str(), !selected);
  }
}

void BaseTheme::drawHomeMenu(GfxRenderer& renderer, Rect rect, const int buttonCount, const int selectedIndex,
                             const std::function<std::string(int)>& buttonLabel,
                             const std::function<UIIcon(int)>& rowIcon) const {
  drawButtonMenu(renderer, rect, buttonCount, selectedIndex, buttonLabel, rowIcon);
}

Rect BaseTheme::drawPopup(const GfxRenderer& renderer, const char* message) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int marginX = metrics.popupMarginX;
  const int marginY = metrics.popupMarginY;
  const int frameThickness = metrics.popupFrameThickness;
  const EpdFontFamily::Style popupFontFamily = metrics.popupTextBold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  // Scale y position proportionally to screen height
  const int y = static_cast<int>(renderer.getScreenHeight() * metrics.popupTopOffsetRatio);
  const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, message, popupFontFamily);
  const int textHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int w = textWidth + marginX * 2;
  const int h = textHeight + marginY * 2;
  const int x = (renderer.getScreenWidth() - w) / 2;

  const bool useRoundedPopup = metrics.popupCornerRadius > 0;
  if (useRoundedPopup) {
    renderer.fillRoundedRect(x - frameThickness, y - frameThickness, w + frameThickness * 2, h + frameThickness * 2,
                             metrics.popupCornerRadius + frameThickness, Color::White);
    renderer.fillRoundedRect(x, y, w, h, metrics.popupCornerRadius, Color::Black);
  } else {
    renderer.fillRect(x - frameThickness, y - frameThickness, w + frameThickness * 2, h + frameThickness * 2, true);
    renderer.fillRect(x, y, w, h, false);
  }

  const int textX = x + (w - textWidth) / 2;
  const int textY = y + marginY + metrics.popupTextBaselineOffsetY;
  renderer.drawText(UI_12_FONT_ID, textX, textY, message, metrics.popupTextInverted, popupFontFamily);
  renderer.displayBuffer();
  return Rect{x, y, w, h};
}

void BaseTheme::fillPopupProgress(const GfxRenderer& renderer, const Rect& layout, const int progress) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int barHeight = metrics.popupProgressBarHeight;
  const int barWidth =
      std::max(0, layout.width - metrics.popupMarginX * 2);  // twice the margin in drawPopup to match text width
  const int barX = layout.x + (layout.width - barWidth) / 2;
  const int barY = layout.y + layout.height - metrics.popupMarginY / 2 - barHeight / 2 - 1;
  if (barWidth <= 0 || barHeight <= 0) {
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return;
  }

  const int scaledProgress = metrics.popupProgressClampPercent ? std::clamp(progress, 0, 100) : progress;
  const int fillWidth = barWidth * scaledProgress / 100;

  if (metrics.popupProgressDrawOutline) {
    renderer.drawRect(barX, barY, barWidth, barHeight, 1, metrics.popupProgressOutlineInverted);
  }
  if (fillWidth > 0) {
    renderer.fillRect(barX, barY, fillWidth, barHeight, metrics.popupProgressFillInverted);
  }

  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void BaseTheme::drawStatusBar(GfxRenderer& renderer, const float bookProgress, const int currentPage,
                              const int pageCount, std::string title, const int paddingBottom, const int textYOffset,
                              const bool fillMargin, const bool isPageBookmarked, const bool pageCountEstimated) {
#if FREEINK_DEVICE_READPICO || FREEINK_DEVICE_METALIO_EINK4_PLUS
  constexpr int textFontId = READER_STATUS_FONT_ID;
  constexpr int estimateFontId = READER_ESTIMATE_FONT_ID;
#else
  constexpr int textFontId = SMALL_FONT_ID;
  constexpr int estimateFontId = UI_10_FONT_ID;
#endif
  auto metrics = UITheme::getInstance().getMetrics();
  int orientedMarginTop, orientedMarginRight, orientedMarginBottom, orientedMarginLeft;
  renderer.getOrientedViewableTRBL(&orientedMarginTop, &orientedMarginRight, &orientedMarginBottom,
                                   &orientedMarginLeft);
  const auto sb = SETTINGS.statusBarSpec();
  const bool showStatusBarTextLane = sb.textLaneVisible();

  // Draw Progress Text
  const auto screenHeight = renderer.getScreenHeight();
  auto textY = screenHeight - UITheme::getInstance().getStatusBarHeight() - orientedMarginBottom - paddingBottom;
  textY += UITheme::getStatusBarTextTopPadding(renderer);
#if !(FREEINK_DEVICE_READPICO || FREEINK_DEVICE_METALIO_EINK4_PLUS)
  textY -= 4;
#endif
  const bool preserveInx = UITheme::getInstance().hasMainTabs();
  if (!preserveInx) textY += BoardConfig::ACTIVE.statusBarOffsetY;

  // The side clusters sit in the bottom corners: clear the panel's rounded corners too.
  const int corner = !preserveInx && BoardConfig::ACTIVE.bottomCornerRadius != 0
                         ? BoardConfig::ACTIVE.bottomCornerRadius
                         : BoardConfig::ACTIVE.cornerRadius;
  const int leftClusterX = metrics.statusBarHorizontalMargin + std::max(orientedMarginLeft, corner) + 1;
  const int rightClusterX =
      renderer.getScreenWidth() - metrics.statusBarHorizontalMargin - std::max(orientedMarginRight, corner);
  int leftClusterWidth = 0;
  int rightClusterWidth = 0;

  if (sb.showBookProgressPercent || sb.showChapterPageCount) {
    // Right aligned text for progress counter
    char progressStr[32];

    // Draw the estimate marker separately so it can use the next UI font size.
    const bool showEstimate = pageCountEstimated && sb.showChapterPageCount;

    if (sb.showBookProgressPercent && sb.showChapterPageCount) {
      snprintf(progressStr, sizeof(progressStr), "%d/%d  %.0f%%", currentPage, pageCount, bookProgress);
    } else if (sb.showBookProgressPercent) {
      snprintf(progressStr, sizeof(progressStr), "%.0f%%", bookProgress);
    } else {
      snprintf(progressStr, sizeof(progressStr), "%d/%d", currentPage, pageCount);
    }

    int progressTextWidth = renderer.getTextWidth(textFontId, progressStr);
    const int estimateWidth = showEstimate ? renderer.getTextWidth(estimateFontId, "~") : 0;
    constexpr int estimateGap = 2;
    const int estimateSpacing = showEstimate ? estimateGap : 0;
    const int progressX = rightClusterX - estimateWidth - estimateSpacing - progressTextWidth;
    if (showEstimate) {
      const int estimateY = textY + (renderer.getLineHeight(textFontId) - renderer.getLineHeight(estimateFontId)) / 2;
      renderer.drawText(estimateFontId, progressX, estimateY, "~");
    }
    renderer.drawText(textFontId, progressX + estimateWidth + estimateSpacing, textY, progressStr);

    rightClusterWidth += estimateWidth + estimateSpacing + progressTextWidth;
  }

  // Draw Progress Bar
  if (sb.showsProgressBar()) {
    size_t progress;
    if (sb.progressBarMode == CrossPointSettings::STATUS_BAR_PROGRESS_BAR::BOOK_PROGRESS) {
      progress = static_cast<size_t>(bookProgress);
    } else {
      // Chapter progress
      progress = (pageCount > 0) ? (static_cast<float>(currentPage) / pageCount) * 100 : 0;
    }
    if (!UITheme::getInstance().hasMainTabs() && BoardConfig::isEegoA4() && fillMargin &&
        renderer.getOrientation() == GfxRenderer::Portrait) {
      // EEGO A4: a slim line hugging the bottom bezel instead of a slab filling
      // the 16 px inset. Its top row sits edgeGap px above the panel edge and
      // it fills down to the edge, so no gap shows under it at any viewing
      // angle. Both ends stop where the rounded corners start to cut in.
      constexpr int edgeGap = 7;
      const int barY = screenHeight - edgeGap - sb.progressBarHeightPx - paddingBottom;
      const int radius = corner;
      const int d = std::max(0, radius - edgeGap);
      const int intrusion =
          radius > 0 ? static_cast<int>(std::ceil(radius - std::sqrt(static_cast<float>(radius * radius - d * d)))) : 0;
      const int barLeft = std::max(orientedMarginLeft, intrusion + 1);
      const int barRight = renderer.getScreenWidth() - std::max(orientedMarginRight, intrusion + 1);
      const int barWidth = std::max(0, barRight - barLeft) * static_cast<int>(std::min<size_t>(progress, 100)) / 100;
      renderer.fillRect(barLeft, barY, barWidth, sb.progressBarHeightPx + edgeGap, true);
    } else {
      const int barMarginLeft = fillMargin ? 0 : orientedMarginLeft;
      const int barMarginRight = fillMargin ? 0 : orientedMarginRight;
      const int progressBarMaxWidth = renderer.getScreenWidth() - barMarginLeft - barMarginRight;
      const int progressBarY = renderer.getScreenHeight() - orientedMarginBottom - sb.progressBarHeightPx -
                               paddingBottom + (fillMargin ? 1 : 0);
      const int barWidth = progressBarMaxWidth * progress / 100;
      const int barHeight = sb.progressBarHeightPx + (fillMargin ? orientedMarginBottom - 1 : 0);
      renderer.fillRect(barMarginLeft, progressBarY, barWidth, barHeight, true);
    }
  }

  // Draw Battery
  const bool showBatteryPercentage = sb.showBatteryPercent;

  if (sb.showBattery) {
    GUI.drawBatteryLeft(renderer,
                        Rect{leftClusterX + leftClusterWidth, textY, metrics.batteryWidth, metrics.batteryHeight},
                        showBatteryPercentage);
    int batteryWidth = metrics.batteryWidth;

    if (showBatteryPercentage) {
      const uint16_t percentage = powerManager.getBatteryPercentage();
      // width of icon + spacing + text for layout purposes
      batteryWidth += batteryPercentSpacing +
                      renderer.getTextWidth(STATUS_NUMERIC_FONT_ID, (std::to_string(percentage) + "%").c_str());
    }

    leftClusterWidth += batteryWidth;
  }

  // Draw the system clock on every board; an external RTC is optional.
  if (sb.showsClock()) {
    char timeBuf[9];
    if (!TimeUtils::formatCurrentTime(timeBuf, sizeof(timeBuf), sb.clock12h)) {
      snprintf(timeBuf, sizeof(timeBuf), "--:--");
    }
    int clockTextWidth = renderer.getTextWidth(STATUS_NUMERIC_FONT_ID, timeBuf);
    int clockX = 0;
    if (sb.clockMode == CrossPointSettings::STATUS_BAR_CLOCK_LEFT) {
      clockX = leftClusterX + leftClusterWidth + (leftClusterWidth > 0 ? 10 : 0);
      leftClusterWidth += clockTextWidth + 10;
    } else if (sb.clockMode == CrossPointSettings::STATUS_BAR_CLOCK_RIGHT) {
      clockX = rightClusterX - rightClusterWidth - (rightClusterWidth > 0 ? 10 : 0) - clockTextWidth;
      rightClusterWidth += clockTextWidth + 10;
    }
    renderer.drawText(STATUS_NUMERIC_FONT_ID, clockX, textY, timeBuf);
  }

  if (showStatusBarTextLane && bleinput::isConnected()) {
    const int bluetoothGap = leftClusterWidth > 0 ? (UiHighDpiProfile::active() ? bookmarkStatusIconGap : 4) : 0;
    drawBluetoothStatusIcon(renderer, leftClusterX + leftClusterWidth + bluetoothGap, textY + 3);
    leftClusterWidth += (UiHighDpiProfile::active() ? bluetoothStatusIconWidth : 16) + bluetoothGap;
  }

  // Draw Bookmark
  if (showStatusBarTextLane && isPageBookmarked) {
    const int bookmarkGap = leftClusterWidth > 0 ? (UiHighDpiProfile::active() ? bookmarkStatusIconGap : 4) : 0;
    const int bookmarkX = leftClusterX + leftClusterWidth + bookmarkGap;
    const int bookmarkY = textY + 5;
    drawBookmarkStatusIcon(renderer, bookmarkX, bookmarkY);
    leftClusterWidth += (UiHighDpiProfile::active() ? bookmarkStatusIconWidth : 16) + bookmarkGap;
  }

  // Draw Title
  if (!title.empty()) {
    textY -= textYOffset;
    // Centered chapter title text
    // Page width minus existing content with 30px padding on each side
    const int rendererableScreenWidth =
        renderer.getScreenWidth() - (metrics.statusBarHorizontalMargin * 2) - orientedMarginLeft - orientedMarginRight;

    const int titleMarginLeft = leftClusterWidth + 30;
    const int titleMarginRight = rightClusterWidth + 30;

    // Attempt to center title on the screen, but if title is too wide then later we will center it within the
    // available space.
    int titleMarginLeftAdjusted = std::max(titleMarginLeft, titleMarginRight);
    int availableTitleSpace = rendererableScreenWidth - 2 * titleMarginLeftAdjusted;

    int titleWidth;
    titleWidth = renderer.getTextWidth(textFontId, title.c_str());
    if (titleWidth > availableTitleSpace) {
      // Not enough space to center on the screen, center it within the remaining space instead
      availableTitleSpace = rendererableScreenWidth - titleMarginLeft - titleMarginRight;
      titleMarginLeftAdjusted = titleMarginLeft;
    }
    if (UiHighDpiProfile::active() && availableTitleSpace <= 0) return;
    if (titleWidth > availableTitleSpace) {
      title = renderer.truncatedText(textFontId, title.c_str(), availableTitleSpace);
      titleWidth = renderer.getTextWidth(textFontId, title.c_str());
    }

    renderer.drawText(textFontId,
                      titleMarginLeftAdjusted + metrics.statusBarHorizontalMargin + orientedMarginLeft +
                          (availableTitleSpace - titleWidth) / 2,
                      textY, title.c_str());
  }
}

void BaseTheme::drawHelpText(const GfxRenderer& renderer, Rect rect, const char* label) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  auto truncatedLabel =
      renderer.truncatedText(SMALL_FONT_ID, label, rect.width - metrics.contentSidePadding * 2, EpdFontFamily::REGULAR);
  renderer.drawCenteredText(SMALL_FONT_ID, rect.y, truncatedLabel.c_str());
}

void BaseTheme::drawTextField(const GfxRenderer& renderer, Rect rect, const int textWidth, bool cursorMode,
                              int contentStartX, int contentWidth) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int lineY = rect.y + rect.height + lineHeight + metrics.verticalSpacing;
  const int thickness = cursorMode ? metrics.textFieldCursorThickness : metrics.textFieldNormalThickness;
  if (contentWidth > 0) {
    renderer.drawLine(rect.x + contentStartX, lineY,
                      rect.x + contentStartX + contentWidth + metrics.textFieldLineEndOffset, lineY, thickness, true);
  } else {
    const int lineW = textWidth + metrics.textFieldHorizontalPadding * 2;
    const int lineStart = rect.x + (rect.width - lineW) / 2;
    renderer.drawLine(lineStart, lineY, lineStart + lineW + metrics.textFieldLineEndOffset, lineY, thickness, true);
  }
}

// Retain the established theme component interface.
// cppcheck-suppress functionStatic
bool BaseTheme::drawSelectionBackground(const GfxRenderer& renderer, const Rect rect) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  renderer.fillRoundedRect(rect.x, rect.y, rect.width, rect.height, metrics.optionPopupSelectionRadius,
                           metrics.optionPopupSelectionLight ? Color::LightGray : Color::Black);
  return metrics.optionPopupSelectionLight;
}

void BaseTheme::drawActionButton(const GfxRenderer& renderer, const Rect rect, const char* label,
                                 const bool active) const {
  if (rect.width <= 0 || rect.height <= 0 || !label || !*label) return;
  const auto& metrics = UITheme::getInstance().getMetrics();
  bool foregroundBlack = true;
  if (active) {
    foregroundBlack = drawSelectionBackground(renderer, rect);
  } else {
    renderer.fillRoundedRect(rect.x, rect.y, rect.width, rect.height, metrics.optionPopupSelectionRadius, Color::White);
    renderer.drawRoundedRect(rect.x, rect.y, rect.width, rect.height, 1, metrics.optionPopupSelectionRadius, true);
  }
  const int textWidth = renderer.getTextWidth(UI_10_FONT_ID, label, EpdFontFamily::BOLD);
  const int textX = rect.x + (rect.width - textWidth) / 2;
  const int textY = rect.y + (rect.height - renderer.getLineHeight(UI_10_FONT_ID)) / 2;
  renderer.drawText(UI_10_FONT_ID, textX, textY, label, foregroundBlack, EpdFontFamily::BOLD);
}

void BaseTheme::drawOptionPopup(const GfxRenderer& renderer, const char* title, const std::vector<std::string>& options,
                                int selectedIndex, int) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  const int optionFontId = metrics.optionPopupUseSmallFont ? UI_10_FONT_ID : UI_12_FONT_ID;
  const EpdFontFamily::Style optionStyle =
      metrics.optionPopupOptionFontBold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;

  const int itemSpacing = metrics.optionPopupItemSpacing;
  const int innerPadding = metrics.optionPopupInnerPadding;
  const int selectionHPadding = metrics.optionPopupSelectionHPadding;
  const int selectionVPadding = metrics.optionPopupSelectionVPadding;

  const int optionLineHeight = renderer.getLineHeight(optionFontId);
  const int titleLineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int rowHeight = optionLineHeight + selectionVPadding * 2;

  int maxTextWidth = renderer.getTextWidth(UI_12_FONT_ID, title, EpdFontFamily::BOLD);
  for (const auto& opt : options) {
    int w = renderer.getTextWidth(optionFontId, opt.c_str(), optionStyle);
    if (w > maxTextWidth) maxTextWidth = w;
  }

  const int optionCount = static_cast<int>(options.size());
  const int listHeight = rowHeight * optionCount + itemSpacing * (optionCount - 1);
  const int dialogW = std::min((maxTextWidth + innerPadding * 2 + selectionHPadding * 2) * 12 / 10,
                               pageWidth - metrics.optionPopupDialogSideMargin * 2);
  const int contentHeight = titleLineHeight + metrics.optionPopupTitleGap + listHeight;
  const int dialogH = contentHeight + innerPadding * 2;
  const int dialogX = (pageWidth - dialogW) / 2;
  const int dialogY = (pageHeight - dialogH) / 2;

  const int frameThickness = metrics.popupFrameThickness;
  const int frameRadius = metrics.popupCornerRadius;

  if (frameRadius > 0) {
    renderer.fillRoundedRect(dialogX - frameThickness, dialogY - frameThickness, dialogW + frameThickness * 2,
                             dialogH + frameThickness * 2, frameRadius + frameThickness, Color::White);
    renderer.fillRoundedRect(dialogX, dialogY, dialogW, dialogH, frameRadius, Color::Black);
    renderer.fillRoundedRect(dialogX + frameThickness, dialogY + frameThickness, dialogW - frameThickness * 2,
                             dialogH - frameThickness * 2,
                             frameRadius - frameThickness > 0 ? frameRadius - frameThickness : 0, Color::White);
  } else {
    renderer.fillRect(dialogX - frameThickness, dialogY - frameThickness, dialogW + frameThickness * 2,
                      dialogH + frameThickness * 2, true);
    renderer.fillRect(dialogX, dialogY, dialogW, dialogH, false);
  }

  int y = dialogY + innerPadding;

  renderer.drawCenteredText(UI_12_FONT_ID, y, title, true, EpdFontFamily::BOLD);
  y += titleLineHeight;

  if (metrics.optionPopupTitleSeparator) {
    const int sepY = y + metrics.optionPopupTitleGap / 2;
    renderer.drawLine(dialogX + innerPadding, sepY, dialogX + dialogW - innerPadding, sepY, true);
  }

  y += metrics.optionPopupTitleGap;

  const int itemRectX = dialogX + innerPadding;
  const int itemRectW = dialogW - innerPadding * 2;
  const int selectionRadius = metrics.optionPopupSelectionRadius;

  for (int i = 0; i < optionCount; i++) {
    const int itemY = y + i * (rowHeight + itemSpacing);
    const bool selected = (i == selectedIndex);
    const char* labelText = options[i].c_str();

    if (metrics.optionPopupDrawAllRows || selected) {
      Color rowColor;
      if (selected) {
        rowColor = metrics.optionPopupSelectionLight ? Color::LightGray : Color::Black;
      } else {
        rowColor = Color::White;
      }
      if (selectionRadius > 0) {
        renderer.fillRoundedRect(itemRectX, itemY, itemRectW, rowHeight, selectionRadius, rowColor);
      } else {
        renderer.fillRect(itemRectX, itemY, itemRectW, rowHeight, rowColor == Color::Black);
      }
    }

    const int textW = renderer.getTextWidth(optionFontId, labelText, optionStyle);
    const int textY = itemY + (rowHeight - optionLineHeight) / 2;
    const int textX = itemRectX + (itemRectW - textW) / 2;
    // Unselected items: text is dark (invert=true means draw on white bg).
    // Selected on dark bg: text must be white (invert=false).
    // Selected on light bg: text stays dark (invert=true).
    const bool invertText = selected ? metrics.optionPopupSelectionLight : true;
    renderer.drawText(optionFontId, textX, textY, labelText, invertText, optionStyle);
  }
}

void BaseTheme::drawSelectionHandle(const GfxRenderer& renderer, const Rect rect, const bool left) {
  const int radius = rect.width / 2;
  renderer.fillRoundedRect(rect.x, rect.y, rect.width, rect.height, radius, Color::Black);
  renderer.fillRect(left ? rect.x + radius : rect.x, rect.y, radius, radius);
}

void BaseTheme::drawSelectionActions(const GfxRenderer& renderer, const Rect rect, const int count,
                                     const int firstAction) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const char* labels[] = {tr(STR_LOOKUP), tr(STR_CLIP), tr(STR_BOOKMARK_OPTION)};
  for (int i = 0; i < count; ++i) {
    const Rect button = selectionGeometry::button(rect, i, metrics.menuSpacing, count);
    renderer.fillRoundedRect(button.x, button.y, button.width, button.height, metrics.controlRadius, Color::White);
    renderer.drawRoundedRect(button.x, button.y, button.width, button.height, 1, metrics.controlRadius, true);
    UITheme::drawCenteredWrappedText(renderer, button, uiScaleSpec().smallFontId, labels[firstAction + i], 2, true,
                                     EpdFontFamily::REGULAR, UITheme::TextVerticalAlignment::CENTER);
  }
}
