#pragma once
#include "activities/Activity.h"
#include "LibraryStore.h"
#include "PuzzleUi.h"

namespace klp {
class CellLoopActivity final : public Activity {
  enum class Mode { Draw, Mark, Clear, Trace, Pan };
  enum class Dialog { None, Tools, Check, Rules, Checkpoint, Restart, Notice };
  SavedBoard saved;
  EdgeBoard<CellLoopGraph> board;
  GridViewport viewport;
  TouchMotion motion;
  std::string basePath,checkpoint,notice,status,preview;
  CellLoopGraph::State previewState;
  Mode mode=Mode::Draw;
  Dialog dialog=Dialog::None;
  int selected=-1,trace=-1,error=-1,tail=-1,strokeAdd=-1;
  struct Step{int from,to;char beforeFrom,beforeTo;};
  std::vector<Step> steps;
  bool overview=false,progressDirty=false,viewDirty=false,saveFailed=false,fullRefresh=true,previewPending=false;
  unsigned edits=0;
  unsigned long lastPreview=0;
  PuzzleLayout layout()const{return PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());}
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
  void clearCell(int i);
  int locateError()const;
  void renderBoard(const GridView&,bool);
  void renderModal();
 public:
  CellLoopActivity(GfxRenderer& g,MappedInputManager& input,SavedBoard b):
    Activity("Logic Puzzles",g,input),saved(std::move(b)),board(saved.definition.cellLoop,saved.marks),
    basePath(boardPath(saved.definition.id)) {}
  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
};
}
