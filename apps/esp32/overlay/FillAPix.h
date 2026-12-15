#pragma once
#include "GridMarks.h"
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>

namespace klp {
inline constexpr int maxGridSide=50;
inline bool validDimensions(int w,int h) { return w>0 && h>0 && w<=maxGridSide && h<=maxGridSide; }

using Runs = std::vector<uint8_t>;
inline bool validRuns(const Runs& runs,int length) {
  int used=0;
  for(auto n:runs) { if(!n || n>length) return false; used+=n+1; }
  return runs.empty() || used-1<=length;
}
inline Runs blackRuns(std::string_view line) {
  Runs runs; int n=0;
  for(char c:line) { if(c=='#') ++n; else if(n) {runs.push_back(n);n=0;} }
  if(n) runs.push_back(n);
  return runs;
}
// Exact line feasibility; unknowns may be either white or black.
// DP states are a consumed prefix and the number of completed clue runs.
inline bool feasibleLine(std::string_view line,const Runs& runs) {
  const size_t n=line.size();
  if(n>maxGridSide || !validRuns(runs,static_cast<int>(n))) return false;
  std::array<bool,maxGridSide+1> reachable{},next{};
  reachable[0]=true;
  for(size_t k=0;k<=runs.size();++k) {
    for(size_t pos=0;pos<n;++pos)
      if(reachable[pos] && line[pos]!='#') reachable[pos+1]=true;
    if(k==runs.size()) return reachable[n];
    next.fill(false);
    for(size_t pos=0;pos<n;++pos) {
      size_t end=pos+runs[k];
      if(!reachable[pos] || end>n || (k+1<runs.size() && end==n)) continue;
      bool ok=true;
      for(size_t i=pos;i<end;++i) if(line[i]=='x') ok=false;
      if(end<n && line[end]=='#') ok=false;
      if(ok) next[end<n?end+1:end]=true;
    }
    reachable=next;
  }
  return false;
}
struct FillDefinition {
  int width=10, height=10;
  std::string id, key, title="Heart", source, clues, solution;
  std::string game="fill-a-pix";
  std::vector<Runs> rowClues{},columnClues{};
  std::string originalTitle{},metadataFingerprint{};
  int difficultyQuarter=0,solvability=0;
  bool nonogram() const {return game=="nonogram";}
  bool valid() const {
    if(difficultyQuarter!=0 && (difficultyQuarter<4 || difficultyQuarter>20)) return false;
    if(solvability<0 || solvability>6) return false;
    if(nonogram()) {
      if(!validDimensions(width,height) || rowClues.size()!=static_cast<size_t>(height) ||
         columnClues.size()!=static_cast<size_t>(width) || !clues.empty() ||
         (!solution.empty() && (solution.size()!=static_cast<size_t>(width*height) ||
            solution.find_first_not_of("#.")!=std::string::npos))) return false;
      for(int y=0;y<height;++y)
        if(!validRuns(rowClues[y],width) || (!solution.empty() && blackRuns(std::string_view(solution).substr(y*width,width))!=rowClues[y])) return false;
      for(int x=0;x<width;++x) {
        if(!validRuns(columnClues[x],height)) return false;
        if(!solution.empty()) {
          std::string line; for(int y=0;y<height;++y) line+=solution[y*width+x];
          if(blackRuns(line)!=columnClues[x]) return false;
        }
      }
      return true;
    }
    if(game!="fill-a-pix" || !rowClues.empty() || !columnClues.empty()) return false;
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
    if(definition.nonogram()) return -1;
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
  std::string line(bool row,int index) const {
    std::string result;
    for(int i=0;i<(row?width:height);++i) {
      const auto m=at(row?Cell{i,index}:Cell{index,i});
      result+=m==Black?'#':m==White?'x':'.';
    }
    return result;
  }
  ClueState lineState(bool row,int index) const {
    const auto& clues=(row?definition.rowClues:definition.columnClues)[index];
    auto marks=line(row,index);
    if(blackRuns(marks)==clues)
      return marks.find('.')==std::string::npos?ClueState::Satisfied:ClueState::Matched;
    return feasibleLine(marks,clues)?ClueState::Open:ClueState::Conflict;
  }
  bool solved() const {
    if(definition.nonogram()) {
      for(int y=0;y<height;++y) if(blackRuns(line(true,y))!=definition.rowClues[y]) return false;
      for(int x=0;x<width;++x) if(blackRuns(line(false,x))!=definition.columnClues[x]) return false;
      return true;
    }
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
        if (clue(x,y)>=0 && counts(x,y).black != clue(x,y)) return false;
    return true;
  }
  bool hasSolution() const { return !definition.solution.empty(); }
  Check check() const {
    Check result;
    if(definition.nonogram()) {
      for(bool row:{true,false}) for(int i=0;i<(row?height:width);++i) {
        auto state=lineState(row,i);
        result.conflicts+=state==ClueState::Conflict;
        result.unfinished+=state==ClueState::Conflict || state==ClueState::Open;
      }
    }
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const auto state = definition.nonogram()?ClueState::Absent:clueState(x,y);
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
