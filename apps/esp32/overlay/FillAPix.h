#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace klp {
// Original sample: a heart. Each number counts black cells in its clipped 3x3 neighbourhood.
class FillAPix {
 public:
  static constexpr int side = 10;
  static constexpr int cells = side * side;
  enum Mark : uint8_t { Unknown, Black, White };
  using Board = std::array<Mark, cells>;
  static constexpr std::array<std::string_view, side> picture = {
      "..........", ".###..###.", "##########", "##########", ".########.",
      "..######..", "...####...", "....##....", "..........", ".........."};
  Board marks{};
  Mark previous = Unknown;
  int previousCell = -1;
  bool inBounds(int x, int y) const { return x >= 0 && x < side && y >= 0 && y < side; }
  int clue(int x, int y) const {
    int count = 0;
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx)
        if (inBounds(x+dx,y+dy) && picture[y+dy][x+dx] == '#') ++count;
    return count;
  }
  bool set(int x, int y, Mark mark) {
    if (!inBounds(x,y) || mark > White || marks[y*side+x] == mark) return false;
    previousCell = y*side+x;
    previous = marks[previousCell];
    marks[previousCell] = mark;
    return true;
  }
  bool undo() {
    if (previousCell < 0) return false;
    marks[previousCell] = previous;
    previousCell = -1;
    return true;
  }
  bool solved() const {
    for (auto m : marks) if (m == Unknown) return false;
    for (int y=0;y<side;++y) for (int x=0;x<side;++x) {
      int count=0;
      for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx)
        if(inBounds(x+dx,y+dy) && marks[(y+dy)*side+x+dx]==Black) ++count;
      if(count != clue(x,y)) return false;
    }
    return true;
  }
  std::string serialize() const {
    std::string out = "KLP-FAP-1\n";
    for (auto m : marks) out += static_cast<char>('0'+m);
    return out;
  }
  bool restore(std::string_view data) {
    constexpr std::string_view prefix = "KLP-FAP-1\n";
    if(data.size()!=prefix.size()+cells || data.substr(0,prefix.size())!=prefix) return false;
    Board next{};
    for(int i=0;i<cells;++i) {
      char c=data[prefix.size()+i];
      if(c<'0'||c>'2') return false;
      next[i]=static_cast<Mark>(c-'0');
    }
    marks=next;
    previousCell=-1;
    return true;
  }
};
struct BoardLayout {
  static constexpr int sideMargin = 32;  // clear the A4 panel insets
  int left, top, cell;
  static BoardLayout fit(int width, int height) {
    const int available = height-230;
    const int usable = width-2*sideMargin < available ? width-2*sideMargin : available;
    const int cell = usable/FillAPix::side;
    return {(width-cell*FillAPix::side)/2, 72, cell};
  }
  bool hit(int px,int py,int& x,int& y) const {
    if(cell<=0||px<left||py<top||px>=left+cell*FillAPix::side||py>=top+cell*FillAPix::side) return false;
    x=(px-left)/cell; y=(py-top)/cell; return true;
  }
};
}
