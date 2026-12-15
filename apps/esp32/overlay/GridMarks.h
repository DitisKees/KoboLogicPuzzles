#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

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
template<int Width, int Height>
class GridMarks {
 public:
  static constexpr int width = Width, height = Height, cells = Width * Height;
  using Board = std::array<Mark, cells>;
  static constexpr std::size_t historyCapacity =
      std::max<std::size_t>(2, std::min<std::size_t>(101, 12000 / sizeof(Board)));
  Board marks{};

 private:
  std::array<Board, historyCapacity> history{};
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
    auto& previous = marks[c.y * width + c.x];
    if (previous == mark) return false;
    previous = mark;
    return true;
  }

 public:
  static bool inBounds(int x, int y) { return x >= 0 && x < width && y >= 0 && y < height; }
  Mark at(Cell c) const { return marks[c.y * width + c.x]; }
  bool canUndo() const { return cursor != 0; }
  bool canRedo() const { return cursor + 1 < count; }
  bool strokeActive() const { return stroke.active; }
  void load(const Board& next) {
    marks = next;
    head = cursor = 0;
    count = 1;
    snapshot(0) = marks;
    stroke = {};
  }
  bool replace(const Board& next) {
    if (stroke.active) cancelStroke();
    marks = next;
    return record();
  }
  bool set(int x, int y, Mark mark) {
    if (stroke.active || mark > Mark::White || !apply({x, y}, mark)) return false;
    return record();
  }
  bool beginStroke(Cell c, InputMode mode) {
    if (stroke.active || mode == InputMode::Pan || !inBounds(c.x, c.y)) return false;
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
