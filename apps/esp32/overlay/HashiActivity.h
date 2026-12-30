#pragma once
#include "activities/Activity.h"
#include "LibraryStore.h"
#include "HashiSwipe.h"

namespace klp {
class HashiActivity final : public Activity {
  enum class Dialog { None, Tools, Check, Island, Checkpoint, Restart, Notice };
  SavedBoard saved;
  HashiBoard board;
  std::string basePath,checkpoint,notice,status;
  GridViewport viewport;
  HashiTouchMotion motion;
  HashiMode mode=HashiMode::Bridge;
  Dialog dialog=Dialog::None;
  int selected=-1,error=-1;
  bool candidateGuides=true,overview=false,progressDirty=false,viewDirty=false,saveFailed=false;
  RefreshPolicy refresh;
  bool flush();
  void changed(bool);
  int islandAt(const GridView&,Point) const;
  int edgeAt(const GridView&,Point) const;
  void edit(int);
  void tap(Point,const PuzzleLayout&);
  void action(Action,const PuzzleLayout&);
  void modalTap(Point,const PuzzleLayout&);
  void renderBoard(const GridView&,bool);
  void renderModal();
  bool enabled(Action) const;
 public:
  HashiActivity(GfxRenderer& g,MappedInputManager& input,SavedBoard b,int interval=defaultFullRefreshInterval):
    Activity("Logic Puzzles",g,input),saved(std::move(b)),
    board(saved.definition.hashiGraph(),saved.definition.solution,saved.marks),basePath(boardPath(saved.definition.id)),refresh(interval) {}
  bool isPuzzleBoard() const override {return true;}
  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
};
}
