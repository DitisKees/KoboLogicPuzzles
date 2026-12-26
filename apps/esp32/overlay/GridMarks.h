#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace klp {
enum class Mark : uint8_t { Unknown, Black, White };
enum class InputMode : uint8_t { Fill, Cross, Clear, Cycle, Pan };

inline Mark markFor(InputMode mode, Mark current) {
  switch (mode) {
    case InputMode::Fill: return Mark::Black;
    case InputMode::Cross: return Mark::White;
    case InputMode::Clear: return Mark::Unknown;
    case InputMode::Cycle:
      return current == Mark::Unknown ? Mark::Black :
             current == Mark::Black ? Mark::White : Mark::Unknown;
    case InputMode::Pan: return current;
  }
  return current;
}

struct Cell {
  int x = 0, y = 0;
  bool operator==(Cell other) const { return x == other.x && y == other.y; }
};

// A stroke is provisional until release. Use a bounded ring of snapshots:
// up to 100 undoable moves, targeting a 12 KiB history budget (at least
// two snapshots) for larger grid games.
class GridMarks {
 public:
  const int width, height, cells;
  using Board = std::vector<Mark>;
  const std::size_t historyCapacity;
  Board marks;
  Board initial;
  std::vector<uint8_t> locked;
  explicit GridMarks(int w=10, int h=10)
      : width(w), height(h), cells(w*h),
        historyCapacity(std::max<std::size_t>(2, std::min<std::size_t>(101, 12000 / cells))),
        marks(cells), initial(cells), locked(cells), history(historyCapacity, marks) {}
  Board blank() const { return initial; }
  void lockCell(int i,Mark mark) {locked[i]=1;initial[i]=mark;marks[i]=mark;snapshot(0)[i]=mark;}

 private:
  std::vector<Board> history;
  std::size_t head = 0, count = 1, cursor = 0;
  struct Stroke {
    bool active = false;
    Cell start{}, last{};
    Mark mark = Mark::Unknown;
    int axis = 0;  // 1 horizontal, 2 vertical
  } stroke;
  Board& snapshot(std::size_t i) { return history[(head + i) % historyCapacity]; }
  const Board& snapshot(std::size_t i) const { return history[(head + i) % historyCapacity]; }
  bool record() {
    if (marks == snapshot(cursor)) return false;
    count = cursor + 1;  // a new action branches from the current state
    if (count == historyCapacity) {
      head = (head + 1) % historyCapacity;
      --count;
    }
    cursor = count++;
    snapshot(cursor) = marks;
    return true;
  }
  bool apply(Cell c, Mark mark) {
    if (!inBounds(c.x, c.y)) return false;
    const int i=c.y*width+c.x;
    if(locked[i])return false;
    auto& previous = marks[i];
    if (previous == mark) return false;
    previous = mark;
    return true;
  }

 protected:
  // Valid until the next history mutation. The ring always keeps at least
  // two snapshots so a committed move can be compared with its predecessor.
  const Board* previousSnapshot() const { return cursor ? &snapshot(cursor-1) : nullptr; }

 public:
  bool inBounds(int x, int y) const { return x >= 0 && x < width && y >= 0 && y < height; }
  Mark at(Cell c) const { return marks[c.y * width + c.x]; }
  bool canUndo() const { return cursor != 0; }
  bool canRedo() const { return cursor + 1 < count; }
  bool strokeActive() const { return stroke.active; }
  void load(const Board& next) {
    if (next.size()!=marks.size()) return;
    marks = next;
    for(int i=0;i<cells;++i)if(locked[i])marks[i]=initial[i];
    head = cursor = 0;
    count = 1;
    snapshot(0) = marks;
    stroke = {};
  }
  bool replace(const Board& next) {
    if (next.size()!=marks.size()) return false;
    if (stroke.active) cancelStroke();
    marks = next;
    for(int i=0;i<cells;++i)if(locked[i])marks[i]=initial[i];
    return record();
  }
  bool set(int x, int y, Mark mark) {
    if (stroke.active || mark > Mark::White || !apply({x, y}, mark)) return false;
    return record();
  }
  bool beginStroke(Cell c, InputMode mode) {
    if (stroke.active || mode == InputMode::Pan || !inBounds(c.x, c.y) || locked[c.y*width+c.x]) return false;
    Mark mark = markFor(mode, at(c));
    if (mark == at(c)) mark = Mark::Unknown;
    stroke = {true, c, c, mark, 0};
    return apply(c, mark);
  }
  bool extendStroke(Cell c) {
    if (!stroke.active || !inBounds(c.x, c.y)) return false;
    if (!stroke.axis) {
      const int dx = std::abs(c.x - stroke.start.x), dy = std::abs(c.y - stroke.start.y);
      if (dx == 0 && dy == 0) return false;
      stroke.axis = dy > dx ? 2 : 1;
    }
    if (stroke.axis == 1) c.y = stroke.start.y;
    else c.x = stroke.start.x;
    bool changed = false;
    for (int y = std::min(c.y, stroke.last.y); y <= std::max(c.y, stroke.last.y); ++y)
      for (int x = std::min(c.x, stroke.last.x); x <= std::max(c.x, stroke.last.x); ++x)
        changed = apply({x, y}, stroke.mark) || changed;
    stroke.last = c;
    return changed;
  }
  bool finishStroke() {
    if (!stroke.active) return false;
    stroke = {};
    return record();
  }
  void cancelStroke() {
    if (stroke.active) marks = snapshot(cursor);
    stroke = {};
  }
  bool undo() {
    if (stroke.active || !canUndo()) return false;
    marks = snapshot(--cursor);
    return true;
  }
  bool redo() {
    if (stroke.active || !canRedo()) return false;
    marks = snapshot(++cursor);
    return true;
  }
};
}  // namespace klp
