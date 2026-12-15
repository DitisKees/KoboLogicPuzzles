#pragma once
#include "GridMarks.h"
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
  Undo, Redo, Minus, Plus, Clue, Check, None
};
struct Button { Action action; Rect box; };
inline constexpr std::array<Action, 3> topActions = {Action::Home, Action::Checkpoint, Action::Overview};
inline constexpr std::array<Action, 6> firstActions =
    {Action::Fill, Action::Cross, Action::Clear, Action::Cycle, Action::Pan, Action::Restart};
inline constexpr std::array<Action, 6> secondActions =
    {Action::Undo, Action::Redo, Action::Minus, Action::Plus, Action::Clue, Action::Check};

struct PuzzleLayout {
  static constexpr int margin = 28, gap = 5, buttonHeight = 44;
  Rect title, status, board;
  std::array<Button, 15> buttons{};
  static PuzzleLayout make(int w, int h) {
    PuzzleLayout result;
    const int usable = w-2*margin;
    const int top = margin, bottom = h-margin-2*buttonHeight-gap;
    result.title = {margin, top+buttonHeight+gap, usable, 30};
    result.status = {margin, bottom-29, usable, 24};
    result.board = {margin, result.title.y+result.title.h+gap, usable,
                    result.status.y-result.title.y-result.title.h-2*gap};
    auto row = [&](auto actions, int y, int offset) {
      const int span = usable + gap;
      for (std::size_t i = 0; i < actions.size(); ++i) {
        const int left = static_cast<int>(i)*span/static_cast<int>(actions.size());
        const int right = static_cast<int>(i+1)*span/static_cast<int>(actions.size())-gap;
        result.buttons[offset+i] = {actions[i], {margin+left,y,right-left,buttonHeight}};
      }
    };
    row(topActions, top, 0);
    row(firstActions, bottom, 3);
    row(secondActions, bottom+buttonHeight+gap, 9);
    return result;
  }
  Action hit(Point p) const {
    for (auto button : buttons) if (button.box.contains(p)) return button.action;
    return Action::None;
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
    const int base = std::max(26, std::min(64, fit));
    const int requested = std::max(18, base*percents[zoom-minZoom]/100);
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
}  // namespace klp
