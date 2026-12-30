"""Integrate configurable, capability-aware side gestures with CrossPoint."""


def apply_edge_gestures(root, replace):
    p = "src/CrossPointSettings.h"
    replace(root,p,"#include <BoardConfig.h>",'#include <BoardConfig.h>\n\n#include "klp/EdgeGestures.h"')
    replace(root,p,"  uint8_t frontlightBrightness = 60;",'''  // Stable action identifiers; UI choices can be filtered by hardware.
  uint8_t edgeLeftUp = static_cast<uint8_t>(klp::defaultSideActions[0]);
  uint8_t edgeLeftDown = static_cast<uint8_t>(klp::defaultSideActions[1]);
  uint8_t edgeRightUp = static_cast<uint8_t>(klp::defaultSideActions[2]);
  uint8_t edgeRightDown = static_cast<uint8_t>(klp::defaultSideActions[3]);
  uint8_t frontlightBrightness = 60;''')
    # Add English and Dutch labels; all other languages inherit English via
    # upstream's existing i18n fallback and compression generator.
    translations = root / "lib/I18n/translations"
    for filename, labels in {
        "english.yaml": ["Left edge: swipe up", "Left edge: swipe down", "Right edge: swipe up",
                         "Right edge: swipe down", "Increase brightness", "Decrease brightness",
                         "Increase warmth", "Decrease warmth"],
        "dutch.yaml": ["Linkerrand: omhoog vegen", "Linkerrand: omlaag vegen", "Rechterrand: omhoog vegen",
                       "Rechterrand: omlaag vegen", "Helderheid verhogen", "Helderheid verlagen",
                       "Warmte verhogen", "Warmte verlagen"],
    }.items():
        keys = ["EDGE_LEFT_UP", "EDGE_LEFT_DOWN", "EDGE_RIGHT_UP", "EDGE_RIGHT_DOWN",
                "BRIGHTER", "DARKER", "WARMER", "COOLER"]
        file = translations / filename
        source = file.read_text()
        if any(f"STR_KLP_{key}:" in source for key in keys):
            raise RuntimeError(f"Existing gesture translations in {filename}")
        file.write_text(source.rstrip() + "\n\n" + "\n".join(
            f'STR_KLP_{key}: "{label}"' for key, label in zip(keys, labels)) + "\n")
    p = "src/SettingsList.cpp"
    # Base entries retain every enum index for JSON serialization/migration.
    replace(root,p,"  // The reader-menu gesture choice only makes sense",'''  if (BoardConfig::hasTouch()) {
    for (unsigned i = 0; i < 4; ++i) {
      emit(SettingInfo::StaticEnum(klp::edgeGestureLabels[i], klp::edgeGestureFields[i],
                                   klp::edgeActionLabels, klp::edgeGestureKeys[i], StrId::STR_CAT_CONTROLS));
    }
  }
  // The reader-menu gesture choice only makes sense''')
    p = "src/SettingsList.h"
    replace(root,p,'#include "HomeButtonSettings.h"','#include "HomeButtonSettings.h"\n#include "klp/EdgeGestureSettings.h"')
    replace(root,p,"    buildFontOptions(s, registry);",'''    buildFontOptions(s, registry);
    if (klp::isEdgeGestureSetting(s.nameId)) {
      // Device/web option indices are filtered; persisted IDs never shift.
      const auto field = s.valuePtr;
      std::vector<uint8_t> ids;
      const auto caps = klp::edgeCapabilities();
      s.staticEnumValues = {};
      s.enumValues.clear();
      for (uint8_t i = 0; i < static_cast<uint8_t>(klp::EdgeAction::Count); ++i) {
        if (klp::availableEdgeAction(static_cast<klp::EdgeAction>(i), caps)) {
          ids.push_back(i);
          s.enumValues.push_back(klp::edgeActionLabels[i]);
        }
      }
      s.valuePtr = nullptr;
      s.valueGetter = [field, ids]() -> uint8_t {
        const auto it = std::find(ids.begin(), ids.end(), SETTINGS.*field);
        return it == ids.end() ? 0 : static_cast<uint8_t>(it - ids.begin());
      };
      s.valueSetter = [field, ids](uint8_t index) {
        if (index < ids.size()) SETTINGS.*field = ids[index];
      };
    }''')
    p = "src/activities/settings/SettingsActivity.cpp"
    replace(root,p,"      return field == &CrossPointSettings::touchReaderControls || field == &CrossPointSettings::pageTurnGesture ||",
            "      return klp::isEdgeGestureSetting(setting.nameId) || field == &CrossPointSettings::touchReaderControls || field == &CrossPointSettings::pageTurnGesture ||")
    p = "src/MappedInputManager.h"
    replace(root,p,'#include "util/HomeButtonInput.h"','#include "util/HomeButtonInput.h"\n#include "klp/EdgeGestures.h"')
    replace(root,p,"  bool wasLightPanelGesture() const;","  bool wasLightPanelGesture() const;\n  klp::SideSwipe sideSwipe() const;")
    p = "src/MappedInputManager.cpp"
    replace(root,p,"bool MappedInputManager::wasLightPanelGesture() const { return wasTopEdgeDownSwipe(); }",
            '''bool MappedInputManager::wasLightPanelGesture() const { return wasTopEdgeDownSwipe(); }

klp::SideSwipe MappedInputManager::sideSwipe() const {
  int sx = 0, sy = 0, ex = 0, ey = 0;
  if (!decodeSwipe(sx, sy, ex, ey)) return klp::SideSwipe::None;
  return klp::classifySideSwipe(sx, sy, ex, ey, renderer.getScreenWidth(), renderer.getScreenHeight());
}''')
    p = "src/activities/Activity.h"
    replace(root,p,'#include "util/ScreenshotInfo.h"','#include "util/ScreenshotInfo.h"\n#include "klp/EdgeGestures.h"')
    replace(root,p,"  virtual bool isReaderActivity() const { return false; }",'''  virtual bool isReaderActivity() const { return false; }
  virtual bool isPuzzleBoard() const { return false; }
  void setPuzzleEdgeGestures(bool enabled) { puzzleEdgeGestures = enabled; }
  bool allowsSideGestures() const { return !isPuzzleBoard() || puzzleEdgeGestures; }
  // Enabled puzzle boards keep the exact gesture band outside playable cells.
  int puzzleEdgeMargin() const { return puzzleEdgeGestures ? klp::edgeBand(renderer.getScreenWidth()) : 0; }''')
    replace(root,p,"  ActivityResult result;","  ActivityResult result;\n  bool puzzleEdgeGestures = false;")
    p = "src/activities/ActivityManager.cpp"
    replace(root,p,'#include "CrossPointSettings.h"','#include "CrossPointSettings.h"\n#include "klp/EdgeGestureSettings.h"')
    replace(root,p,"    // Note: do not hold a lock here, the loop() method must be responsible for acquire one if needed",'''    // Existing top/bottom and Home gestures win first. Do not route a
    // side swipe through an active puzzle unless the user opted in (in which
    // case its board layout reserves the same side bands), or the light panel.
    if (mappedInput.hasTouch() && currentActivity->allowsSideGestures() &&
        currentActivity->name != "FrontlightPanel") {
      const auto action = klp::configuredEdgeAction(mappedInput.sideSwipe());
      if (action != klp::EdgeAction::Off) {
        haptic_feedback::touchAction();
        if (action == klp::EdgeAction::Refresh) {
          if (!handleForcedRefresh()) {
            RenderLock lock;
            renderer.displayBuffer(HalDisplay::FULL_REFRESH);
          }
        } else {
          // No E-ink redraw for a light-only adjustment.
          klp::performEdgeLightAction(action);
        }
        // Never also dispatch this release as a page swipe, pan, or tap.
        return;
      }
    }

    // Note: do not hold a lock here, the loop() method must be responsible for acquire one if needed''')
