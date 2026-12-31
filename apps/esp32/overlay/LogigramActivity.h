#pragma once
#include "activities/Activity.h"
#include "LibraryStore.h"
#include "PuzzleUi.h"

namespace klp {
class LogigramActivity final : public Activity {
  SavedBoard saved;
  RefreshPolicy refresh;
  std::vector<std::pair<int,int>> pairs;
  std::vector<std::pair<Rect,int>> targets;
  std::vector<std::string> undo,redo;
  int pair=0,page=0,error=-1;
  bool clues=false,saveFailed=false;
  char mode='c';
  std::string status;
  void commit(std::string next);
  bool flush();
  void tapped(int action);
 public:
  LogigramActivity(GfxRenderer& g,MappedInputManager& input,SavedBoard b,int interval):
    Activity("Logic Grid",g,input),saved(std::move(b)),refresh(interval) {
      for(int a=0;a<saved.definition.height-1;++a)for(int c=a+1;c<saved.definition.height;++c)pairs.emplace_back(a,c);
    }
  bool isPuzzleBoard() const override{return true;}
  void onEnter() override{Activity::onEnter();requestUpdate();}
  void onExit() override{flush();Activity::onExit();}
  void prepareForSleep() override{flush();}
  void loop() override;
  void render(RenderLock&&) override;
};
}
