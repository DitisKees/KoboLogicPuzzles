#pragma once
#include "activities/Activity.h"
#include "LibraryStore.h"
#include "LogigramView.h"

namespace klp {
class LogigramActivity final : public Activity {
  SavedBoard saved;
  RefreshPolicy refresh;
  LogigramViewport viewport;
  TouchMotion motion;
  GridAssists assists;
  enum class Dialog {None,Tools,Settings};
  Dialog dialog=Dialog::None;
  int cluePages=1;
  bool enabled(int action) const;
  Rect gridArea() const;
  bool viewDirty=false;
  std::vector<std::pair<Rect,int>> targets;
  std::vector<std::string> undo,redo;
  int page=0,error=-1,focus=-1;
  bool clues=false,saveFailed=false;
  char mode='c';
  std::string status;
  void commit(std::string next);
  bool flush();
  void tapped(int action);
 public:
  LogigramActivity(GfxRenderer& g,MappedInputManager& input,SavedBoard b,int interval):
    Activity("Logic Grid",g,input),saved(std::move(b)),refresh(interval) {}
  bool isPuzzleBoard() const override{return true;}
  void onEnter() override;
  void onExit() override{flush();Activity::onExit();}
  void prepareForSleep() override{motion.reset();flush();}
  void loop() override;
  void render(RenderLock&&) override;
};
}
