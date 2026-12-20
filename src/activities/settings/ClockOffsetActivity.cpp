#include "ClockOffsetActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

#include "ClockOffsetStep.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "fontIds.h"

namespace fui = freeink::ui;

namespace {
// Field select (value = Field) and -/+ step (value = delta) touch actions.
constexpr fui::ActionId ACTION_FIELD = 1;
constexpr fui::ActionId ACTION_STEP = 2;

constexpr uint8_t MINUTES_PER_QUARTER = 15;
constexpr int BIAS_QUARTER_HOURS = 48;  // 0 stored = UTC-12, 48 stored = UTC+0
constexpr int TOUCH_BUTTON_SIZE = 44;
constexpr int TOUCH_BUTTON_GAP = 18;
}  // namespace

ClockOffsetActivity::ClockOffsetActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool syncFollows)
    : Activity("ClockOffset", renderer, mappedInput), UiAppHost(renderer), syncFollows(syncFollows) {}

void ClockOffsetActivity::onEnter() {
  Activity::onEnter();
  loadFromSettings();
  activeField = FIELD_HOURS;
  resetUi();
  app.on(ACTION_FIELD, &ClockOffsetActivity::onFieldEvent, this);
  app.on(ACTION_STEP, &ClockOffsetActivity::onStepEvent, this);
  app.setScreen(&ClockOffsetActivity::offsetScreen, this);
  requestUpdate();
}

void ClockOffsetActivity::onExit() {
  saveToSettings();
  Activity::onExit();
}

void ClockOffsetActivity::loadFromSettings() {
  const uint8_t biased = SETTINGS.clockUtcOffsetQ > 104 ? BIAS_QUARTER_HOURS : SETTINGS.clockUtcOffsetQ;
  quarters = static_cast<int>(biased) - BIAS_QUARTER_HOURS;
  dstAuto = SETTINGS.clockDstAuto != 0;
}

void ClockOffsetActivity::saveToSettings() const {
  const auto encoded = static_cast<uint8_t>(quarters + BIAS_QUARTER_HOURS);
  const uint8_t dst = dstAuto ? 1 : 0;
  if (encoded == SETTINGS.clockUtcOffsetQ && dst == SETTINGS.clockDstAuto) return;
  SETTINGS.clockUtcOffsetQ = encoded;
  SETTINGS.clockDstAuto = dst;
  SETTINGS.saveToFile();
}

void ClockOffsetActivity::adjustActiveField(const int delta) {
  switch (activeField) {
    case FIELD_SIGN:
      if ((delta > 0 && quarters < 0) || (delta < 0 && quarters > 0)) {
        quarters = std::clamp(-quarters, clockoffset::MIN_QUARTERS, clockoffset::MAX_QUARTERS);
      }
      break;
    case FIELD_HOURS:
      quarters = clockoffset::step(quarters, delta * 4);
      break;
    case FIELD_MINUTES:
      quarters = clockoffset::step(quarters, delta);
      break;
    case FIELD_DST:
      dstAuto = !dstAuto;
      break;
    default:
      break;
  }
}

void ClockOffsetActivity::formatDstText(char* buf, const size_t bufSize) const {
  snprintf(buf, bufSize, "%s: %s", tr(STR_DAYLIGHT_SAVING), dstAuto ? tr(STR_DST_AUTO) : tr(STR_STATE_OFF));
}

Rect ClockOffsetActivity::getDstRect() const {
  char text[64];
  formatDstText(text, sizeof(text));
  const int width = renderer.getTextWidth(UI_12_FONT_ID, text, EpdFontFamily::BOLD) + 12;
  const int fieldHeight = renderer.getLineHeight(UI_12_FONT_ID) + 2;
  const int y = renderer.getScreenHeight() / 2 - 40 + fieldHeight + 16;
  return Rect{(renderer.getScreenWidth() - width) / 2, y, width, fieldHeight};
}

void ClockOffsetActivity::getFieldRects(Rect& signRect, Rect& hoursRect, Rect& minutesRect) const {
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const int centreY = pageHeight / 2 - 40;
  auto widthOf = [&](const char* s) { return renderer.getTextWidth(UI_12_FONT_ID, s, EpdFontFamily::BOLD); };
  constexpr int fieldPaddingX = 6;
  constexpr int labelGap = 16;
  constexpr int fieldGap = 12;
  constexpr int colonGap = 5;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int fieldHeight = lineHeight + 2;

  const int labelWidth = widthOf("UTC");
  const int signBoxW = std::max(widthOf("+"), widthOf("-")) + fieldPaddingX * 2;
  const int hoursBoxW = std::max(widthOf("14"), widthOf("12")) + fieldPaddingX * 2;
  const int colonWidth = widthOf(":");
  const int minutesBoxW = std::max({widthOf("00"), widthOf("15"), widthOf("30"), widthOf("45")}) + fieldPaddingX * 2;
  const int totalWidth =
      labelWidth + labelGap + signBoxW + fieldGap + hoursBoxW + colonGap + colonWidth + colonGap + minutesBoxW;

  int boxX = (pageWidth - totalWidth) / 2 + labelWidth + labelGap;
  signRect = Rect{boxX, centreY, signBoxW, fieldHeight};
  boxX += signBoxW + fieldGap;
  hoursRect = Rect{boxX, centreY, hoursBoxW, fieldHeight};
  boxX += hoursBoxW + colonGap + colonWidth + colonGap;
  minutesRect = Rect{boxX, centreY, minutesBoxW, fieldHeight};
}

void ClockOffsetActivity::getTouchControlRects(Rect& minusRect, Rect& plusRect) const {
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const int centreY = pageHeight / 2 - 40;
  auto widthOf = [&](const char* s) { return renderer.getTextWidth(UI_12_FONT_ID, s, EpdFontFamily::BOLD); };
  constexpr int fieldPaddingX = 6;
  constexpr int labelGap = 16;
  constexpr int fieldGap = 12;
  constexpr int colonGap = 5;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int fieldHeight = lineHeight + 2;
  const int labelWidth = widthOf("UTC");
  const int signBoxW = std::max(widthOf("+"), widthOf("-")) + fieldPaddingX * 2;
  const int hoursBoxW = std::max(widthOf("14"), widthOf("12")) + fieldPaddingX * 2;
  const int colonWidth = widthOf(":");
  const int minutesBoxW = std::max({widthOf("00"), widthOf("15"), widthOf("30"), widthOf("45")}) + fieldPaddingX * 2;
  const int totalWidth =
      labelWidth + labelGap + signBoxW + fieldGap + hoursBoxW + colonGap + colonWidth + colonGap + minutesBoxW;
  const int offsetX = (pageWidth - totalWidth) / 2;
  const int buttonY = centreY + (fieldHeight - TOUCH_BUTTON_SIZE) / 2;
  minusRect = Rect{offsetX - TOUCH_BUTTON_GAP - TOUCH_BUTTON_SIZE, buttonY, TOUCH_BUTTON_SIZE, TOUCH_BUTTON_SIZE};
  plusRect = Rect{offsetX + totalWidth + TOUCH_BUTTON_GAP, buttonY, TOUCH_BUTTON_SIZE, TOUCH_BUTTON_SIZE};
}

void ClockOffsetActivity::loop() {
  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    finish();
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    activeField = static_cast<Field>((activeField + 1) % FIELD_COUNT);
    requestUpdate();
    return;
  }

  // Touch goes through the FreeInkApp: render() registered the field and -/+
  // hit rects. Fields carry InputDrag so contact (held frames) selects them as
  // soon as the finger lands, matching the old touch-down behaviour, while
  // taps on -/+ and the sign toggle dispatch on release. Handlers
  // requestUpdate themselves, so the app's invalidation flag is deliberately
  // ignored: held frames dispatch every pass and must not repaint an
  // unchanged screen.
  if (routingReady() && mappedInput.hasTouch()) {
    const fui::InputSnapshot snap = touchSnapshotFrom(mappedInput);
    if (snap.touchPressed || snap.touchHeld || snap.touchReleased) {
      routedRelease = snap.touchReleased;
      if (route(snap)) {
        return;
      }
    }
  }

  buttonNavigator.onNextRelease([this] {
    adjustActiveField(-1);
    requestUpdate();
  });
  buttonNavigator.onPreviousRelease([this] {
    adjustActiveField(+1);
    requestUpdate();
  });
  buttonNavigator.onNextContinuous([this] {
    adjustActiveField(-1);
    requestUpdate();
  });
  buttonNavigator.onPreviousContinuous([this] {
    adjustActiveField(+1);
    requestUpdate();
  });
}

void ClockOffsetActivity::onFieldEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<ClockOffsetActivity*>(user);
  const Field touched = static_cast<Field>(event.value);
  if (self->routedRelease) {
    // Tap: the sign and daylight saving fields toggle, the others become active.
    self->activeField = touched;
    if (touched == FIELD_SIGN) {
      self->adjustActiveField(self->quarters < 0 ? +1 : -1);
    } else if (touched == FIELD_DST) {
      self->adjustActiveField(+1);
    }
    self->requestUpdate();
    return;
  }
  // Contact (touch-down / held): select the field under the finger.
  if (self->activeField != touched) {
    self->activeField = touched;
    self->requestUpdate();
  }
}

void ClockOffsetActivity::onStepEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<ClockOffsetActivity*>(user);
  self->adjustActiveField(event.value);
  self->requestUpdate();
}

void ClockOffsetActivity::offsetScreen(UiScreen& screen, void* user) {
  static_cast<ClockOffsetActivity*>(user)->buildOffsetScreen(screen);
}

void ClockOffsetActivity::buildOffsetScreen(UiScreen& screen) {
  // All visuals stay on the legacy renderer draws in render(); this screen
  // only registers the touch hit rects over them, so button-only boards (which
  // also skip the -/+ buttons) register nothing.
  if (!mappedInput.hasTouch()) return;

  auto toFui = [](const Rect& rect) { return fui::makeRect(rect.x, rect.y, rect.width, rect.height); };

  Rect signRect;
  Rect hoursRect;
  Rect minutesRect;
  getFieldRects(signRect, hoursRect, minutesRect);
  // InputDrag: contact binds and dispatches while the finger is down, so the
  // field selects on touch-down like the old hand-rolled hit test did.
  // (const, not constexpr: the SDK's InputMask operator| is a plain inline.)
  const uint16_t fieldMask = static_cast<uint16_t>(fui::InputTouch | fui::InputDrag);
  screen.frame().hit(toFui(signRect), ACTION_FIELD, FIELD_SIGN, fieldMask);
  screen.frame().hit(toFui(hoursRect), ACTION_FIELD, FIELD_HOURS, fieldMask);
  screen.frame().hit(toFui(minutesRect), ACTION_FIELD, FIELD_MINUTES, fieldMask);
  screen.frame().hit(toFui(getDstRect()), ACTION_FIELD, FIELD_DST, fieldMask);

  Rect minusRect;
  Rect plusRect;
  getTouchControlRects(minusRect, plusRect);
  screen.frame().hit(toFui(minusRect), ACTION_STEP, -1, fui::InputTouch);
  screen.frame().hit(toFui(plusRect), ACTION_STEP, +1, fui::InputTouch);
}

void ClockOffsetActivity::render(RenderLock&&) {
  renderer.clearScreen();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_CLOCK_UTC_OFFSET));

  const int centreY = pageHeight / 2 - 40;
  auto widthOf = [&](const char* s) { return renderer.getTextWidth(UI_12_FONT_ID, s, EpdFontFamily::BOLD); };
  constexpr int fieldPaddingX = 6;
  constexpr int labelGap = 16;
  constexpr int fieldGap = 12;
  constexpr int colonGap = 5;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int fieldHeight = lineHeight + 2;

  const int magnitude = quarters < 0 ? -quarters : quarters;
  char signStr[2] = {quarters < 0 ? '-' : '+', '\0'};
  char hoursStr[8];
  snprintf(hoursStr, sizeof(hoursStr), "%d", magnitude / 4);
  char minutesStr[8];
  snprintf(minutesStr, sizeof(minutesStr), "%02d", (magnitude % 4) * MINUTES_PER_QUARTER);

  const int labelWidth = widthOf("UTC");
  const int signBoxW = std::max(widthOf("+"), widthOf("-")) + fieldPaddingX * 2;
  const int hoursBoxW = std::max(widthOf("14"), widthOf("12")) + fieldPaddingX * 2;
  const int colonWidth = widthOf(":");
  const int minutesBoxW = std::max({widthOf("00"), widthOf("15"), widthOf("30"), widthOf("45")}) + fieldPaddingX * 2;
  const int totalWidth =
      labelWidth + labelGap + signBoxW + fieldGap + hoursBoxW + colonGap + colonWidth + colonGap + minutesBoxW;

  int x = (pageWidth - totalWidth) / 2;
  renderer.drawText(UI_12_FONT_ID, x, centreY, "UTC", true, EpdFontFamily::BOLD);
  x += labelWidth + labelGap;

  auto drawField = [&](const char* text, const int boxX, const int boxWidth, const Field field) {
    const bool selected = activeField == field;
    renderer.fillRectDither(boxX, centreY, boxWidth, fieldHeight, selected ? Color::LightGray : Color::White);
    renderer.drawRect(boxX, centreY, boxWidth, fieldHeight, true);
    if (selected) {
      renderer.drawRect(boxX + 1, centreY + 1, boxWidth - 2, fieldHeight - 2, true);
    }
    const int textX = boxX + (boxWidth - widthOf(text)) / 2;
    renderer.drawText(UI_12_FONT_ID, textX, centreY, text, true, EpdFontFamily::BOLD);
  };

  drawField(signStr, x, signBoxW, FIELD_SIGN);
  x += signBoxW + fieldGap;

  drawField(hoursStr, x, hoursBoxW, FIELD_HOURS);
  x += hoursBoxW + colonGap;

  renderer.drawText(UI_12_FONT_ID, x, centreY, ":", true, EpdFontFamily::BOLD);
  x += colonWidth + colonGap;

  drawField(minutesStr, x, minutesBoxW, FIELD_MINUTES);

  {
    const Rect rect = getDstRect();
    const bool selected = activeField == FIELD_DST;
    renderer.fillRectDither(rect.x, rect.y, rect.width, rect.height, selected ? Color::LightGray : Color::White);
    renderer.drawRect(rect.x, rect.y, rect.width, rect.height, true);
    char text[64];
    formatDstText(text, sizeof(text));
    renderer.drawText(UI_12_FONT_ID, rect.x + 6, rect.y, text, true, EpdFontFamily::BOLD);
  }

  if (mappedInput.hasTouch()) {
    Rect minusRect;
    Rect plusRect;
    getTouchControlRects(minusRect, plusRect);
    auto drawTouchButton = [&](const Rect& rect, const char* label) {
      renderer.fillRectDither(rect.x, rect.y, rect.width, rect.height, Color::White);
      renderer.drawRect(rect.x, rect.y, rect.width, rect.height, true);
      const int textX = rect.x + (rect.width - widthOf(label)) / 2;
      const int textY = rect.y + (rect.height - lineHeight) / 2;
      renderer.drawText(UI_12_FONT_ID, textX, textY, label, true, EpdFontFamily::BOLD);
    };
    drawTouchButton(minusRect, "-");
    drawTouchButton(plusRect, "+");
  }

  // Live preview of the resulting wall-clock time, so users can verify against a watch.
  {
    char timeBuf[9];
    const auto encoded = static_cast<uint8_t>(quarters + BIAS_QUARTER_HOURS);
    if (halClock.formatTime(timeBuf, sizeof(timeBuf), encoded, dstAuto, SETTINGS.clockFormat == 1)) {
      char offsetBuf[16];
      HalClock::formatUtcOffset(offsetBuf, sizeof(offsetBuf), halClock.effectiveOffsetQ(encoded, dstAuto));
      // Sized for the longest translated label.
      char preview[80];
      snprintf(preview, sizeof(preview), "%s %s (%s)", tr(STR_CURRENT_TIME), timeBuf, offsetBuf);
      renderer.drawCenteredText(UI_10_FONT_ID, centreY + 90, preview);
    } else {
      const char* message = syncFollows ? tr(STR_CLOCK_SYNC_NEXT) : tr(STR_CLOCK_SYNC_TO_PREVIEW);
      int y = centreY + 90;
      for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, message, pageWidth - 40, 3)) {
        renderer.drawCenteredText(UI_10_FONT_ID, y, line.c_str());
        y += renderer.getLineHeight(UI_10_FONT_ID);
      }
    }
  }

  // Rebuild the app's touch hit rects over the legacy-drawn controls (the
  // screen builder draws nothing, so the visuals above are untouched).
  renderUi();

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_NEXT_FIELD), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer();
}
