#pragma once

#include <GfxRenderer.h>

#include "activities/Activity.h"
#include "components/UiAppHost.h"
#include "util/ButtonNavigator.h"

struct Rect;

// Picker for the standard (winter) UTC offset and the daylight saving mode.
// Four editable fields; Confirm cycles fields, Up raises the value and Down lowers it.
// Supports the full IANA UTC offset range in 15 minute steps, including oddball zones like Nepal (+5:45).
// The UiAppHost app only registers touch hit rects over the legacy-drawn
// controls (four fields plus -/+); all visuals stay on the legacy draws.
class ClockOffsetActivity final : public Activity, private UiAppHost {
 public:
  // syncFollows: a clock sync opens after this picker.
  explicit ClockOffsetActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool syncFollows = false);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  ButtonNavigator buttonNavigator;
  const bool syncFollows;

  enum Field { FIELD_SIGN = 0, FIELD_HOURS = 1, FIELD_MINUTES = 2, FIELD_DST = 3, FIELD_COUNT };
  Field activeField = FIELD_HOURS;

  // Working copy, saved back to SETTINGS on exit. Signed offset in quarter hours.
  int quarters = 0;
  bool dstAuto = true;

  // True while the routed snapshot carries a tap release: field contact (held
  // frames) only selects, the release additionally toggles the sign field.
  bool routedRelease = false;

  void loadFromSettings();
  void saveToSettings() const;
  void adjustActiveField(int delta);
  Rect getDstRect() const;
  void formatDstText(char* buf, size_t bufSize) const;
  void getFieldRects(Rect& signRect, Rect& hoursRect, Rect& minutesRect) const;
  void getTouchControlRects(Rect& minusRect, Rect& plusRect) const;
  void buildOffsetScreen(UiScreen& screen);
  static void offsetScreen(UiScreen& screen, void* user);
  static void onFieldEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onStepEvent(const freeink::ui::ActionEvent& event, void* user);
};
