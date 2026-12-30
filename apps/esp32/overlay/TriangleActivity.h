#pragma once
#include "activities/Activity.h"
#include "LibraryStore.h"
#include "PuzzleUi.h"

namespace klp {
class TriangleActivity final : public Activity {
  enum class Mode { Triangle, White, Clear, Cycle, Pan };
  enum class Dialog { None, Tools, Check, Rules, Checkpoint, Restart, Notice, Direction };
  SavedBoard saved;
  EdgeBoard<TriangleGrid> board;
  GridViewport viewport;
  TouchMotion motion;
  std::string basePath,checkpoint,notice,status,preview;
  TriangleGrid::State previewState;
  Mode mode=Mode::Cycle;
  Dialog dialog=Dialog::None;
  int selected=-1,error=-1,number=1,tail=-1;
  char strokeMark='.';
  bool previewActive=false,hasCheckpoint=false;
  bool overview=false,progressDirty=false,viewDirty=false,saveFailed=false,previewPending=false;
  RefreshPolicy refresh;
  unsigned long lastPreview=0;
  PuzzleLayout layout()const;
  int index(Cell c)const{return c.y*board.graph.width+c.x;}
  Cell cell(int i)const{return {i%board.graph.width,i/board.graph.width};}
  GridView view(const PuzzleLayout& l,bool all=false)const{return viewport.view(l.board,board.graph.width,board.graph.height,all);}
  bool flush();
  void changed(bool);
  int fitZoom(const PuzzleLayout&,bool readable)const;
  bool enabled(Action)const;
  void action(Action,const PuzzleLayout&);
  void tap(Point,const PuzzleLayout&);
  void modalTap(Point,const PuzzleLayout&);
  void finishStroke();
  bool extend(int target);
  void renderDirection();
  Rect directionBox()const;
  Rect directionButton(int n)const;
  void clearCell(int i);
  int locateError()const;
  void renderBoard(const GridView&,bool);
  void renderModal();
 public:
  TriangleActivity(GfxRenderer& g,MappedInputManager& input,SavedBoard b,int interval=defaultFullRefreshInterval):
    Activity("Logic Puzzles",g,input),saved(std::move(b)),board(saved.definition.triangles,saved.marks),
    basePath(boardPath(saved.definition.id)),refresh(interval) {}
  bool isPuzzleBoard() const override {return true;}
  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
};
}
