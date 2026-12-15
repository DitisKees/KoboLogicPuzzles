#pragma once
#include "activities/Activity.h"
#include "FillAPix.h"

namespace klp {
class PuzzleActivity final : public Activity {
  FillAPix puzzle;
  FillAPix::Mark brush = FillAPix::Black;
  bool saveFailed = false;
  bool fullRefresh = true;
  int edits = 0;
  bool save();
 public:
  PuzzleActivity(GfxRenderer& renderer, MappedInputManager& input)
     : Activity("Logic Puzzles", renderer, input) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};
}
