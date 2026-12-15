#pragma once
#include "GridMarks.h"
#include <string>
#include <string_view>

namespace klp {
inline constexpr int maxGridSide=50;
inline bool validDimensions(int w,int h) { return w>0 && h>0 && w<=maxGridSide && h<=maxGridSide; }

struct FillDefinition {
  int width=10, height=10;
  std::string id, key, title="Heart", source, clues, solution;
  bool valid() const {
    if (!validDimensions(width,height) || clues.size()!=static_cast<size_t>(width*height) ||
        (!solution.empty() && solution.size()!=clues.size())) return false;
    bool numbered=false;
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
      const auto clue=clues[y*width+x];
      const int capacity=(1+(x>0)+(x+1<width))*(1+(y>0)+(y+1<height));
      if (clue!='.' && (clue<'0' || clue>'0'+capacity)) return false;
      numbered |= clue!='.';
      if (!solution.empty()) {
        if (solution[y*width+x]!='#' && solution[y*width+x]!='.') return false;
        int n=0;
        for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx)
          if(x+dx>=0 && x+dx<width && y+dy>=0 && y+dy<height)
            n+=solution[(y+dy)*width+x+dx]=='#';
        if(clue!='.' && n!=clue-'0') return false;
      }
    }
    return numbered;
  }
};

// Original sample: a heart. Each number counts black cells in its clipped 3x3 neighbourhood.
class FillAPix : public GridMarks {
 public:
  static constexpr int side = 10;
  using Mark = klp::Mark;
  static constexpr Mark Unknown = Mark::Unknown, Black = Mark::Black, White = Mark::White;
  static constexpr std::array<std::string_view, side> picture = {
      "..........", ".###..###.", "##########", "##########", ".########.",
      "..######..", "...####...", "....##....", "..........", ".........."};
  static FillDefinition demo() {
    FillDefinition d;
    for(auto line:picture) d.solution+=line;
    for(int y=0;y<side;++y) for(int x=0;x<side;++x) {
      int n=0;
      for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx)
        if(x+dx>=0 && y+dy>=0 && x+dx<side && y+dy<side)
          n+=picture[y+dy][x+dx]=='#';
      d.clues+=static_cast<char>('0'+n);
    }
    return d;
  }
  const FillDefinition definition;
  explicit FillAPix(FillDefinition d=demo())
      : GridMarks(d.width,d.height),definition(std::move(d)) {}
  enum class ClueState { Open, Matched, Satisfied, Conflict, Absent };
  struct Counts { int black = 0, undecided = 0; };
  struct Check { int conflicts = 0, unfinished = 0, errors = 0, remaining = 0, firstError = -1; };

  int clue(int x, int y) const {
    char c=definition.clues[y*width+x]; return c=='.' ? -1 : c-'0';
  }
  Counts counts(int x, int y) const {
    Counts result;
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx)
        if (inBounds(x+dx,y+dy)) {
          const auto mark = at({x+dx,y+dy});
          result.black += mark == Black;
          result.undecided += mark == Unknown;
        }
    return result;
  }
  ClueState clueState(int x, int y) const {
    const int target = clue(x, y);
    if(target<0) return ClueState::Absent;
    const auto c = counts(x, y);
    if (c.black == target) return c.undecided ? ClueState::Matched : ClueState::Satisfied;
    if (c.black > target || c.black + c.undecided < target) return ClueState::Conflict;
    return ClueState::Open;
  }
  bool solved() const {
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
        if (clue(x,y)>=0 && counts(x,y).black != clue(x,y)) return false;
    return true;
  }
  bool hasSolution() const { return !definition.solution.empty(); }
  Check check() const {
    Check result;
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const auto state = clueState(x,y);
        result.conflicts += state == ClueState::Conflict;
        result.unfinished += state == ClueState::Conflict || state == ClueState::Open;
        const auto mark = at({x,y});
        if (!hasSolution()) continue;
        const bool black = definition.solution[y*width+x] == '#';
        if ((mark == Black && !black) || (mark == White && black)) {
          ++result.errors;
          if (result.firstError == -1) result.firstError = y*width+x;
        }
        result.remaining += mark == Unknown && black;
      }
    return result;
  }

  static std::string serialize(const Board& board) {
    std::string out = "KLP-FAP-1\n";
    for (auto m : board) out += static_cast<char>('0'+static_cast<uint8_t>(m));
    return out;
  }
  std::string serialize() const { return serialize(marks); }
  bool parse(std::string_view data, Board& output) const {
    constexpr std::string_view prefix = "KLP-FAP-1\n";
    if(data.size()!=prefix.size()+static_cast<size_t>(cells) || data.substr(0,prefix.size())!=prefix) return false;
    Board next(cells);
    for(int i=0;i<cells;++i) {
      char c=data[prefix.size()+i];
      if(c<'0'||c>'2') return false;
      next[i]=static_cast<Mark>(c-'0');
    }
    output=std::move(next);
    return true;
  }
  bool restore(std::string_view data) {
    Board next;
    if (!parse(data, next)) return false;
    load(next);
    return true;
  }
  static std::string apiMarks(const Board& b) {
    std::string out; out.reserve(b.size());
    for (auto m:b) out+=m==Black?'#':m==White?'x':'.';
    return out;
  }
  static bool parseApiMarks(std::string_view data,int cells,Board& out) {
    if(data.size()!=static_cast<size_t>(cells)) return false;
    Board next; next.reserve(cells);
    for(char c:data) {
      if(c!='#' && c!='x' && c!='.') return false;
      next.push_back(c=='#'?Black:c=='x'?White:Unknown);
    }
    out=std::move(next); return true;
  }
};
}  // namespace klp
