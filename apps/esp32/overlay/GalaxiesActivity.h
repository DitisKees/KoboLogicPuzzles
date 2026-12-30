#pragma once
#include "activities/Activity.h"
#include "LibraryStore.h"
#include "GalaxiesView.h"

namespace klp {
class GalaxiesActivity final : public Activity {
  enum class Mode { Draw, Cross, Clear, Region, Pan };
  enum class Dialog { None, Tools, Check, Info, Checkpoint, Restart, Notice };
  SavedBoard saved;
  EdgeBoard<GalaxyGraph> board;
  std::vector<int16_t> core;
  LoopViewport viewport;
  std::string basePath,checkpoint,notice,status,stroke;
  Mode mode=Mode::Draw;
  Dialog dialog=Dialog::None;
  int region=-1,error=-1;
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
  GalaxiesActivity(GfxRenderer& g,MappedInputManager& input,SavedBoard b,int interval=defaultFullRefreshInterval):
    Activity("Logic Puzzles",g,input),saved(std::move(b)),board(saved.definition.galaxy,saved.marks),core(board.graph.coreOwners()),
    viewport(2*board.graph.width,2*board.graph.height,2),basePath(boardPath(saved.definition.id)),refresh(interval) {}
  bool isPuzzleBoard() const override {return true;}
  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
};
}
