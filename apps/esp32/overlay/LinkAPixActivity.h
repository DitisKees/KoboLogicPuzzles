#pragma once
#include "activities/Activity.h"
#include "LibraryStore.h"
#include "PuzzleUi.h"

namespace klp {
class LinkAPixActivity final : public Activity {
  enum class Mode { Draw, White, Clear, Pan };
  enum class Dialog { None, Tools, Check, Rules, Checkpoint, Restart, Notice };
  SavedBoard saved;
  EdgeBoard<LinkGraph> board;
  LinkStroke stroke;
  GridViewport viewport;
  TouchMotion motion;
  std::string basePath,checkpoint,notice,status,preview;
  LinkGraph::State previewState;
  Mode mode=Mode::Draw;
  Dialog dialog=Dialog::None;
  int selected=-1,error=-1;
  bool overview=false,progressDirty=false,viewDirty=false,saveFailed=false,previewPending=false;
  RefreshPolicy refresh;
  unsigned long lastPreview=0;
  PuzzleLayout layout() const {return PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),false,puzzleEdgeMargin());}
  int index(Cell c) const{return c.y*board.graph.width+c.x;}
  Cell cell(int i) const{return {i%board.graph.width,i/board.graph.width};}
  GridView view(const PuzzleLayout& l,bool all=false) const{return viewport.view(l.board,board.graph.width,board.graph.height,all);}
  bool flush();
  void changed(bool);
  int fitZoom(const PuzzleLayout&,bool readable) const;
  bool enabled(Action) const;
  void action(Action,const PuzzleLayout&);
  void tap(Point,const PuzzleLayout&);
  void modalTap(Point,const PuzzleLayout&);
  void finishStroke();
  bool extend(int target);
  void clearCell(int i);
  void renderBoard(const GridView&,bool);
  void renderModal();
 public:
  LinkAPixActivity(GfxRenderer& g,MappedInputManager& input,SavedBoard b,int interval=defaultFullRefreshInterval):
    Activity("Logic Puzzles",g,input),saved(std::move(b)),board(saved.definition.link,saved.marks),
    stroke(board.graph),basePath(boardPath(saved.definition.id)),refresh(interval) {}
  bool isPuzzleBoard() const override {return true;}
  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
};
}
