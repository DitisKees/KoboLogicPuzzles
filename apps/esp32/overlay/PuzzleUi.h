#pragma once
#include "GridMarks.h"
#include "RefreshPolicy.h"
#include <algorithm>
#include <array>
#include <cstdlib>

namespace klp {
struct Point { int x = 0, y = 0; };
struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool contains(Point p) const { return p.x >= x && p.y >= y && p.x < x+w && p.y < y+h; }
  Point center() const { return {x+w/2, y+h/2}; }
};
enum class Action {
  Home, Checkpoint, Overview, Fill, Cross, Clear, Cycle, Pan, Restart,
  Undo, Redo, Minus, Plus, Clue, Check, Tools, Fit, Refresh, None
};
struct Button { Action action; Rect box; };
inline constexpr std::array<Action, 8> playActions =
    {Action::Fill, Action::Cross, Action::Clear, Action::Cycle, Action::Pan, Action::Undo, Action::Minus, Action::Plus};
inline constexpr std::array<Action, 7> toolActions =
    {Action::Redo, Action::Check, Action::Clue, Action::Checkpoint, Action::Restart, Action::Fit, Action::Refresh};

struct PuzzleLayout {
  static constexpr int margin = 8, gap = 4, headerHeight = 44, buttonHeight = 48;
  Rect title, status, board;
  std::array<Button, 11> buttons{};
  static PuzzleLayout make(int w, int h, bool includeCycle=true,int edgeMargin=0) {
    PuzzleLayout result;
    const int usable = w-2*margin;
    const int bottom = h-margin-buttonHeight;
    const int titleX=margin+88+gap, overviewX=w-margin-72-gap-88;
    result.title = {titleX,margin,overviewX-gap-titleX,headerHeight};
    result.buttons[0]={Action::Home,{margin,margin,88,headerHeight}};
    result.buttons[1]={Action::Overview,{overviewX,margin,88,headerHeight}};
    result.buttons[2]={Action::Tools,{w-margin-72,margin,72,headerHeight}};
    result.status = {margin,bottom-25,usable,21};
    const int boardTop=margin+headerHeight+gap;
    const int boardMargin=std::max(margin,std::min(edgeMargin,(w-1)/2));
    result.board = {boardMargin,boardTop,w-2*boardMargin,result.status.y-gap-boardTop};
    const int span=usable+gap;
    const int count=static_cast<int>(playActions.size())-(includeCycle?0:1);
    int i=0;
    for(auto action:playActions) {
      if(!includeCycle&&action==Action::Cycle)continue;
      const int left=i*span/count,right=(i+1)*span/count-gap;
      result.buttons[3+i]={action,{margin+left,bottom,right-left,buttonHeight}};
      ++i;
    }
    if(!includeCycle)result.buttons.back()={Action::None,{}};
    return result;
  }
  Action hit(Point p) const {
    for (auto button : buttons) if (button.box.contains(p)) return button.action;
    return Action::None;
  }
};
struct ToolsLayout {
  Rect box, close, settings;
  std::array<Button,7> buttons{};
  static ToolsLayout make(int w,int h,bool gameSettings=false) {
    const int width=std::min(w-24,440), height=gameSettings?352:302;
    Rect box={(w-width)/2,(h-height)/2,width,height};
    ToolsLayout result{box,{box.x+12,box.y+height-54,width-24,44},{},{}};
    if(gameSettings) result.settings={box.x+12,box.y+238,width-24,44};
    const int bw=(width-12*2-8)/2;
    for (std::size_t i=0;i<toolActions.size();++i)
      result.buttons[i]={toolActions[i],{box.x+12+static_cast<int>(i%2)*(bw+8),
        box.y+38+static_cast<int>(i/2)*50,bw,44}};
    result.buttons.back().box={box.x+12,box.y+188,width-24,44};
    return result;
  }
};

struct AssistLayout {
  Rect box, close;
  std::array<Rect,4> toggles{};
  int count=0;
  static AssistLayout make(int w,int h,bool nonogram=false) {
    const int count=nonogram?4:3, width=std::min(w-24,440), height=102+50*count;
    Rect box={(w-width)/2,(h-height)/2,width,height};
    AssistLayout result{box,{box.x+12,box.y+height-54,width-24,44},{},count};
    for(int i=0;i<count;++i) result.toggles[i]={box.x+12,box.y+38+i*50,width-24,44};
    return result;
  }
};

// A single native digit scale for every clue in an orientation, including
// two-digit values. Font advances are 12.4 fixed point, scale is 8.8.
struct ClueTypography {
  int scale=256,advance=1,height=1,gap=1;
  static ClueTypography fit(int advanceFP,int top,int maxWidth,int maxHeight,int digits) {
    // Prefer the unscaled native glyphs whenever they fit. In a 20px
    // column two native digits fit using their built-in side bearings.
    const int nativeAdvance=(advanceFP+8)/16;
    if(top<=maxHeight-2 && digits*nativeAdvance<=maxWidth-2)
      return {256,nativeAdvance,top,digits*nativeAdvance+digits-1<=maxWidth-2?1:0};
    // At reduced scales reserve an extra pixel between digits, since
    // rounded glyph advances can otherwise touch.
    int scale=std::max(1,std::min({256,(maxWidth-2-(digits-1))*4096/(digits*advanceFP),
                                  (maxHeight-2)*256/top}));
    auto advance=[&](){return std::max(1,(advanceFP*scale+2048)/4096);};
    while(scale>1 && digits*advance()+digits-1>maxWidth-2) --scale;
    return {scale,advance(),std::max(1,(top*scale+255)/256),1};
  }
};
// Fit dense run lists without hiding the grid behind oversized clue gutters.
// Keep gutter sizes stable while panning and recalculate only for a zoom level.
struct ClueWindow { int first=0, used=0; bool overflow=false; };
struct NonogramGutters {
  int left=0, top=0, pitch=12;
  int rowWidth(int value) const { return pitch+(value>=10?6:0); }
  Rect grid(Rect area) const { return {area.x+left,area.y+top,area.w-left,area.h-top}; }
  template<class Runs,class Width>
  static ClueWindow window(const Runs& runs,int capacity,int ellipsis,Width width) {
    int total=0;
    for (int n:runs) total+=width(n);
    if (total<=capacity) return {0,total,false};
    int used=ellipsis,first=static_cast<int>(runs.size());
    while (first>0 && used+width(runs[first-1])<=capacity) used+=width(runs[--first]);
    return {first,used,true};
  }
  template<class Lines>
  static NonogramGutters make(Rect area,int zoom,const Lines& rows,const Lines& cols) {
    NonogramGutters g;
    g.pitch=12+2*std::clamp(zoom+2,0,5);
    int left=g.rowWidth(0),top=g.pitch;
    for (const auto& runs:rows) {
      int width=0;
      for (int n:runs) width+=g.rowWidth(n);
      left=std::max(left,width);
    }
    for (const auto& runs:cols) top=std::max(top,static_cast<int>(runs.size())*g.pitch);
    g.left=std::min(area.w/4,left+3);
    g.top=std::min(area.h/4,top+3);
    return g;
  }
};

struct GridView {
  Rect bounds;
  int cell = 1, columns = 1, rows = 1, firstX = 0, firstY = 0;
  bool hit(Point point, Cell& out, bool extend = false) const {
    if (!extend && !bounds.contains(point)) return false;
    const int x = std::clamp(point.x-bounds.x, 0, bounds.w-1);
    const int y = std::clamp(point.y-bounds.y, 0, bounds.h-1);
    out = {firstX+x/cell, firstY+y/cell};
    return true;
  }
  Rect cellRect(Cell c) const {
    return {bounds.x+(c.x-firstX)*cell, bounds.y+(c.y-firstY)*cell, cell, cell};
  }
  bool contains(Cell c) const {
    return c.x >= firstX && c.x < firstX+columns && c.y >= firstY && c.y < firstY+rows;
  }
};

// Independent of rendering or puzzle rules; all zooms expose whole cells and
// clip the viewport to the board. Fit is a real zoom level, not an always-fit
// rendering constraint.
class GridViewport {
 public:
  static constexpr int minZoom = -2, maxZoom = 3;
  int zoom = 0, firstX = 0, firstY = 0;
  GridView view(Rect area, int width, int height, bool overview = false) const {
    const int fit = std::max(1, std::min((area.w-2)/width, (area.h-2)/height));
    constexpr int percents[] = {56, 75, 100, 125, 160, 200};
    const int base = std::max(20, std::min(64, fit));
    const int requested = std::max(12, base*percents[zoom-minZoom]/100);
    const int cell = overview ? fit : std::min(requested, std::max(1, std::min(area.w-2, area.h-2)));
    const int cols = std::min(width, std::max(1, (area.w-2)/cell));
    const int rows = std::min(height, std::max(1, (area.h-2)/cell));
    const Rect bounds = {area.x+(area.w-cols*cell)/2, area.y+(area.h-rows*cell)/2, cols*cell, rows*cell};
    return {bounds,cell,cols,rows,overview ? 0 : std::clamp(firstX,0,width-cols),
            overview ? 0 : std::clamp(firstY,0,height-rows)};
  }
  void clamp(Rect area, int width, int height) {
    const auto v = view(area,width,height);
    firstX=v.firstX; firstY=v.firstY;
  }
  void reveal(Rect area, int width, int height, Cell c) {
    const auto v = view(area,width,height);
    firstX = c.x-v.columns/2; firstY = c.y-v.rows/2;
    clamp(area,width,height);
  }
  void zoomTo(int next, GridView before, Rect area, int width, int height, Cell anchor) {
    if (!before.contains(anchor))
      anchor={before.firstX+before.columns/2,before.firstY+before.rows/2};
    zoom=std::clamp(next,minZoom,maxZoom);
    const auto after=view(area,width,height);
    firstX=anchor.x-(anchor.x-before.firstX)*after.columns/before.columns;
    firstY=anchor.y-(anchor.y-before.firstY)*after.rows/before.rows;
    clamp(area,width,height);
  }
  bool changeZoom(int delta, Rect area, int width, int height) {
    const int next = std::clamp(zoom+delta,minZoom,maxZoom);
    if (next == zoom) return false;
    zoom=next;
    clamp(area,width,height);
    return true;
  }
  bool panTo(int startX, int startY, Point start, Point end, Rect area, int width, int height) {
    const auto before = view(area,width,height);
    const auto rounded = [cell=before.cell](int n) {
      return (n>=0 ? n+cell/2 : n-cell/2)/cell;
    };
    firstX=startX+rounded(start.x-end.x);
    firstY=startY+rounded(start.y-end.y);
    clamp(area,width,height);
    return firstX!=before.firstX || firstY!=before.firstY;
  }
};

struct TouchMotion {
  bool active = false, dragging = false;
  Point start{}, last{};
  Cell cell{};
  int originX = 0, originY = 0;
  void begin(Point point, Cell c, const GridView& view) {
    active=true; dragging=false; start=last=point; cell=c;
    originX=view.firstX; originY=view.firstY;
  }
  bool move(Point point) {
    last=point;
    const bool started = !dragging && (std::abs(point.x-start.x)>=9 || std::abs(point.y-start.y)>=9);
    dragging = dragging || started;
    return started;
  }
  void reset() { *this={}; }
};
// Track a grid stroke without drawing while the finger is down. The SDK's
// release tap classifier tolerates finger-roll drift up to 60px; when no
// drag was observed, require a deliberate 28px movement across cells.
inline bool trackGridStroke(GridMarks& marks, TouchMotion& motion, const GridView& view,
                            InputMode mode, Point point, bool releasedTap=false) {
  if (!motion.active) return false;
  Cell target;
  view.hit(point,target,true);
  if (!motion.dragging) {
    if (mode!=InputMode::Pan && target==motion.cell) return false;
    if (releasedTap && (std::abs(point.x-motion.start.x)<28 &&
                        std::abs(point.y-motion.start.y)<28)) return false;
  }
  const bool started=motion.move(point);
  if (motion.dragging && mode!=InputMode::Pan) {
    if (started) marks.beginStroke(motion.cell,mode);
    marks.extendStroke(target);
  }
  return started;
}
// A short island-to-island movement is a valid Hashi stroke even when the
// reader classifies it as a tap. Non-adjacent finger rolls remain taps.
inline bool hashiReleaseMoves(const TouchMotion& motion,Point end,bool tapped,bool adjacent,bool pan) {
  return motion.dragging||adjacent||!tapped||
     (pan&&(std::abs(end.x-motion.start.x)>=28||std::abs(end.y-motion.start.y)>=28));
}
}  // namespace klp
