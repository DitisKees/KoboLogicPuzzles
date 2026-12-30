#pragma once
#include "activities/Activity.h"
#include "FillAPix.h"
#include "LibraryStore.h"
#include "PuzzleUi.h"

namespace klp {
class PuzzleActivity final : public Activity {
  enum class Dialog { None, Clue, Check, Checkpoint, Restart, Notice, Tools, Settings };
  SavedBoard saved;
  FillAPix puzzle;
  GridAssists assists;
  std::string basePath;
  bool downloaded=false;
  GridViewport viewport;
  InputMode mode = InputMode::Fill;
  TouchMotion motion;
  Cell selected{};
  int checkTarget = -1;
  size_t fleetPage=0;
  bool overview = false, groupInspect=false;
  int inspected=-1;
  Dialog dialog = Dialog::None;
  std::string notice;
  FillAPix::Board checkpoint{};
  bool hasCheckpoint = false;
  bool progressDirty = false, viewDirty = false, saveFailed = false;
  bool nonogramStartPending = false;
  RefreshPolicy refresh;
  bool saveProgress();
  bool saveView();
  void flush();
  void finishMotion(const PuzzleLayout& layout);
  void changed(bool committed);
  void commitStroke();
  bool isNewNonogram() const;
  void followChange(const PuzzleLayout& layout, const FillAPix::Board& before);
  bool buttonEnabled(Action action) const;
  void onAction(Action action, const PuzzleLayout& layout);
  void onTap(Point p, const PuzzleLayout& layout);
  void onDialogTap(Point p);
  int fitZoom(const PuzzleLayout& layout,bool preferReadable) const;
  void setZoom(int next,const PuzzleLayout& layout);
  NonogramGutters gutters(const PuzzleLayout& layout,int zoom) const;
  Rect boardArea(const PuzzleLayout& layout,bool inOverview=false,int zoom=99) const;
  Rect placementArea(Rect area,int zoom) const;
  void renderNonogramClues(const GridView& view,const PuzzleLayout& layout);
  void renderGrid(const GridView& view);
  std::vector<uint8_t> inspectedGroup()const;
  void renderShading(const GridView& view);
  void renderObjects(const GridView& view,bool overview=false);
  void renderPlacementClues(const GridView& view);
  void renderOverview(const GridView& view, const GridView& detail);
  void renderDialog();
 public:
  PuzzleActivity(GfxRenderer& renderer, MappedInputManager& input,int interval=defaultFullRefreshInterval)
     : Activity("Logic Puzzles", renderer, input), puzzle(), basePath(std::string(libraryDir)+"/heart-v1"),refresh(interval) {}
  PuzzleActivity(GfxRenderer& renderer, MappedInputManager& input,SavedBoard board,int interval=defaultFullRefreshInterval)
     : Activity("Logic Puzzles", renderer, input), saved(std::move(board)), puzzle(saved.definition),
       basePath(boardPath(saved.definition.id)), downloaded(true),refresh(interval) {}
  bool isPuzzleBoard() const override {return true;}
  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
};
}
