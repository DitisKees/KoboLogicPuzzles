#pragma once
#include "activities/Activity.h"
#include "LibraryStore.h"
#include "LoopView.h"

namespace klp {
class LoopActivity final : public Activity {
  enum class Mode { Draw, Cross, Clear, Trace, Pan };
  enum class Dialog { None, Tools, Check, Ends, Checkpoint, Restart, Notice };
  SavedBoard saved;
  LoopBoard board;
  LoopViewport viewport;
  std::string basePath,checkpoint,notice,status,stroke;
  Mode mode=Mode::Draw;
  Dialog dialog=Dialog::None;
  int endpoints=2,trace=-1,error=-1;
  bool overview=false,progressDirty=false,viewDirty=false,saveFailed=false;
  bool active=false,drag=false;Point start{},last{};double startX=0,startY=0;char strokeMark='?';
  RefreshPolicy refresh;
  bool flush();
  void changed(bool);
  bool enabled(Action) const;
  void action(Action,const PuzzleLayout&);
  void tap(Point,const PuzzleLayout&);
  void modalTap(Point,const PuzzleLayout&);
  void strokeAt(const LoopView&,Point);
  void extendStroke(const LoopView&,Point);
  void renderBoard(const LoopView&,bool);
  void renderModal();
 public:
  LoopActivity(GfxRenderer& g,MappedInputManager& input,SavedBoard b,int interval=defaultFullRefreshInterval):
    Activity("Logic Puzzles",g,input),saved(std::move(b)),board(saved.definition.loop,saved.marks),
    viewport(saved.definition.loop),basePath(boardPath(saved.definition.id)),refresh(interval) {}
  bool isPuzzleBoard() const override {return true;}
  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
};
}
