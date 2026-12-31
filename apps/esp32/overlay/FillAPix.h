#pragma once
#include "Logigram.h"
#include "GridMarks.h"
#include "Hashi.h"
#include "Loop.h"
#include "Galaxies.h"
#include "LinkAPix.h"
#include "Shading.h"
#include "ObjectGrid.h"
#include "CellLoop.h"
#include "Regions.h"
#include "Shakashaka.h"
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
// Each bit p records whether the first k runs can fit in the first p
// cells. A line has at most 50 cells and 25 runs, so both forward and
// reversed prefix tables fit in a few hundred bytes, including on the A4.
inline constexpr int maxLineRuns=(maxGridSide+1)/2;
using LinePrefixes=std::array<uint64_t,maxLineRuns+1>;
inline bool prefixFits(uint64_t mask,int p) { return (mask & (uint64_t{1}<<p))!=0; }
inline bool canPrecedeRun(uint64_t mask,std::string_view line,int first,bool reverse=false) {
  return first==0 ? prefixFits(mask,0) :
      line[reverse?line.size()-first:first-1]!='#' && prefixFits(mask,first-1);
}
inline LinePrefixes linePrefixes(std::string_view line,const Runs& runs,bool reverse=false) {
  LinePrefixes prefixes{};
  const int n=static_cast<int>(line.size()), m=static_cast<int>(runs.size());
  std::array<int,maxGridSide+1> crossed{};
  auto mark=[&](int pos){return line[reverse?n-1-pos:pos];};
  prefixes[0]=1;
  for(int p=1;p<=n;++p) {
    crossed[p]=crossed[p-1]+(mark(p-1)=='x');
    if(mark(p-1)!='#' && prefixFits(prefixes[0],p-1)) prefixes[0]|=uint64_t{1}<<p;
  }
  for(int k=1;k<=m;++k) {
    const int count=runs[reverse?m-k:k-1];
    for(int p=1;p<=n;++p) {
      const int first=p-count;
      if((mark(p-1)!='#' && prefixFits(prefixes[k],p-1)) ||
         (first>=0 && crossed[p]==crossed[first] && canPrecedeRun(prefixes[k-1],line,first,reverse)))
        prefixes[k]|=uint64_t{1}<<p;
    }
  }
  return prefixes;
}
inline bool feasibleLine(std::string_view line,const Runs& runs) {
  if(line.size()>maxGridSide || !validRuns(runs,static_cast<int>(line.size()))) return false;
  return prefixFits(linePrefixes(line,runs)[runs.size()],static_cast<int>(line.size()));
}
// A nonempty result is the only compatible complete pattern, not an
// overlap hint. Use the same polynomial feasibility tables as clue rendering.
inline std::string uniqueLine(std::string_view line,const Runs& runs) {
  const int n=static_cast<int>(line.size()), m=static_cast<int>(runs.size());
  if(n>maxGridSide || !validRuns(runs,n)) return {};
  const auto prefix=linePrefixes(line,runs);
  if(!prefixFits(prefix[m],n)) return {};
  const auto suffix=linePrefixes(line,runs,true);
  std::array<int,maxGridSide+1> crossed{};
  for(int p=1;p<=n;++p) crossed[p]=crossed[p-1]+(line[p-1]=='x');
  std::string pattern(n,'x');
  for(int k=0;k<m;++k) {
    int placement=-1;
    const int count=runs[k];
    for(int first=0;first+count<=n;++first) {
      const int end=first+count;
      if(crossed[end]!=crossed[first] || !canPrecedeRun(prefix[k],line,first) ||
         !canPrecedeRun(suffix[m-k-1],line,n-end,true)) continue;
      if(placement!=-1) return {};
      placement=first;
    }
    if(placement==-1) return {};
    std::fill_n(pattern.begin()+placement,count,'#');
  }
  return pattern;
}
enum class NonogramAssistMode : uint8_t { Off, AtStart, EveryMove };
inline NonogramAssistMode parseNonogramAssistMode(std::string_view value) {
  return value=="start"?NonogramAssistMode::AtStart:
      value=="every_move"?NonogramAssistMode::EveryMove:NonogramAssistMode::Off;
}
inline const char* nonogramAssistModeName(NonogramAssistMode mode) {
  return mode==NonogramAssistMode::AtStart?"start":mode==NonogramAssistMode::EveryMove?"every_move":"off";
}
struct GridAssists {
  NonogramAssistMode nonogramAutoTrivial=NonogramAssistMode::Off;
  bool fillAutoZeros=false, fillAutoMax=false, fillAutoMatched=false;
  bool nonogramNumbers=false;
  LogigramAssists logigram{};
};
struct LineClues {
  bool complete=false, impossible=false;
  uint32_t fulfilled=0;
  bool done(size_t index) const { return complete || (index<maxLineRuns && (fulfilled & (uint32_t{1}<<index))); }
};
// Match the KOReader rule: all matching black runs complete a line even
// with undecided white cells. Otherwise a single clue is fulfilled only
// when EVERY compatible placement locates that run at the same fully
// black segment. Never consult the solution or cross additional cells.
inline LineClues analyzeLine(std::string_view line,const Runs& runs) {
  const int n=static_cast<int>(line.size()), m=static_cast<int>(runs.size());
  if(n>maxGridSide || !validRuns(runs,n)) return {false,true,0};
  if(blackRuns(line)==runs) return {true,false,(uint32_t{1}<<m)-1};
  const auto prefix=linePrefixes(line,runs);
  if(!prefixFits(prefix[m],n)) return {false,true,0};
  if(line.find('#')==std::string_view::npos) return {};
  const auto suffix=linePrefixes(line,runs,true);
  std::array<int,maxGridSide+1> crossed{},filled{};
  for(int p=1;p<=n;++p) {
    crossed[p]=crossed[p-1]+(line[p-1]=='x');
    filled[p]=filled[p-1]+(line[p-1]=='#');
  }
  LineClues result;
  for(int k=0;k<m;++k) {
    bool found=false,done=false;
    const int count=runs[k];
    for(int first=0;first+count<=n;++first) {
      const int end=first+count;
      if(crossed[end]!=crossed[first] || !canPrecedeRun(prefix[k],line,first) ||
         !canPrecedeRun(suffix[m-k-1],line,n-end,true)) continue;
      if(found || filled[end]-filled[first]!=count) {done=false;break;}
      found=done=true;
    }
    if(done) result.fulfilled|=uint32_t{1}<<k;
  }
  return result;
}
struct FillDefinition {
  int width=10, height=10;
  std::string id, key, title="Heart", source, clues, solution;
  std::string game="fill-a-pix";
  std::vector<Runs> rowClues{},columnClues{};
  std::string originalTitle{},metadataFingerprint{};
  std::vector<std::pair<std::string,std::string>> titleTranslations{};
  bool titlesCached=false;
  std::string displayLanguage="en"; // transient UI choice, not board progress
  std::string titleFor(std::string_view language)const {
    if(language!="original")for(const auto& entry:titleTranslations)if(entry.first==language&&!entry.second.empty())return entry.second;
    if(language=="en"&&!titlesCached)return title;
    auto value=originalTitle.empty()?title:originalTitle;
    for(char& c:value)if(static_cast<unsigned char>(c)<32)c=' ';
    if(value.size()>240){size_t n=240;while(n>0&&(static_cast<unsigned char>(value[n])&0xc0)==0x80)--n;value.resize(n);}
    return value;
  }
  std::string displayTitle()const{return titleFor(displayLanguage);}

  int difficultyQuarter=0,solvability=0;
  int qualityHundredths=0,complexityPercent=-1;
  std::string namedDifficulty{},namedSolvability{};
  LoopGraph loop{};
  std::string loopTiling{},loopDifficulty{};
  GalaxyGraph galaxy{};
  LinkGraph link{};
  ShadeGrid shade{};
  ObjectGrid object{};
  CellLoopGraph cellLoop{};
  RegionGrid region{};
  TriangleGrid triangles{};
  Logigram logigram{};
  bool logicgrid() const {return game=="logicgrid";}
  bool shakashaka() const {return triangleGame(game); }
  bool regions() const {return regionGame(game); }
  bool cellLoops() const {return cellLoopGame(game);}
  bool objects() const {return objectGame(game);}
  bool placement() const {return objects() && object.kind!=ObjectKind::Akari;}
  bool basicGrid() const {return !shading()&&!objects()&&!regions()&&!cellLoops()&&!shakashaka();}
  bool shading() const {return shadingGame(game);}
  bool linkapix() const {return game=="link-a-pix";}
  bool galaxies() const {return game=="galaxies";}
  bool slitherlink() const {return game=="slitherlink";}
  bool hashi() const {return game=="hashi";}
  HashiGraph hashiGraph() const {HashiGraph g;g.build(width,height,clues);return g;}
  bool nonogram() const {return game=="nonogram";}
  bool valid() const {
    if(difficultyQuarter!=0 && (difficultyQuarter<4 || difficultyQuarter>20)) return false;
    if(solvability<0 || solvability>6) return false;
    if(logicgrid())return logigram.valid(width,height,solution);
    if(shakashaka())return triangles.width==width&&triangles.height==height&&triangles.valid()&&(solution.empty()||triangles.validMarks(solution,true));
    if(regions())return region.width==width&&region.height==height&&region.fillomino==(game=="fillomino")&&region.valid()&&(solution.empty()||region.validMarks(solution,true));
    if(cellLoops())return cellLoop.width==width&&cellLoop.height==height&&cellLoop.yajilin==(game=="yajilin")&&cellLoop.valid()&&(solution.empty()||cellLoop.validMarks(solution,true));
    if(objects()) return object.width==width && object.height==height && object.kind==objectKind(game) && object.valid() && (solution.empty() || object.validMarks(solution,true));
    if(shading()) return shade.width==width && shade.height==height && shade.kind==shadeKind(game) && shade.valid() && (solution.empty() || shade.validMarks(solution,true));
    if(linkapix()) return validDimensions(width,height) && link.width==width && link.height==height && link.valid() && (solution.empty() || link.validSolution(solution));
    if(galaxies()) return validDimensions(width,height) && galaxy.width==width && galaxy.height==height && galaxy.valid() && (solution.empty() || galaxy.validSolution(solution));
    if(slitherlink()) return validDimensions(width,height) && validLoopTiling(loopTiling) && loop.valid() && (solution.empty() || loop.validSolution(solution));
    if(hashi()) {
      HashiGraph g;return rowClues.empty() && columnClues.empty() && g.build(width,height,clues) && g.validSolution(solution);
    }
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
      : GridMarks(d.width,d.height),definition(std::move(d)) {
    if(definition.shading())for(int i=0;i<cells;++i)if(definition.shade.locked(i))lockCell(i,definition.shade.kind==ShadeKind::Nurikabe?White:Unknown);
    if(definition.objects())for(int i=0;i<cells;++i)if(definition.object.locked(i)) {
      char mark=definition.object.fixedMark(i);lockCell(i,mark=='#'?Black:mark=='x'?White:Unknown);
    }
  }
  enum class ClueState { Open, Matched, Satisfied, Conflict, Absent };
  struct Counts { int black = 0, undecided = 0; };
  struct Check { int conflicts = 0, unfinished = 0, errors = 0, remaining = 0, firstError = -1; };

  int clue(int x, int y) const {
    if(definition.nonogram() || !definition.basicGrid()) return -1;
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
 private:
  std::string line(const Board& board,bool row,int index) const {
    std::string result;
    for(int i=0;i<(row?width:height);++i) {
      const auto m=board[row?index*width+i:i*width+index];
      result+=m==Black?'#':m==White?'x':'.';
    }
    return result;
  }
  // Match KOReader: only lines that have just become complete are crossed.
  // At puzzle start, there is no previous board (empty clues are complete).
  bool crossCompletedLines(const Board* before) {
    if(!definition.nonogram() || strokeActive()) return false;
    std::array<bool,maxGridSide*2> affected{};
    if(before) {
      // Only a change to the filled cells can newly satisfy a run sequence.
      for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
        const int i=y*width+x;
        if((marks[i]==Black)!=((*before)[i]==Black)) {
          affected[y]=true;
          affected[height+x]=true;
        }
      }
    } else std::fill_n(affected.begin(),height+width,true);
    bool changed=false;
    for(int key=0;key<height+width;++key) if(affected[key]) {
      const bool row=key<height;
      const int index=row?key:key-height;
      const auto& clues=(row?definition.rowClues:definition.columnClues)[index];
      const auto current=line(row,index);
      if(current.find('.')==std::string::npos || blackRuns(current)!=clues ||
         (before && blackRuns(line(*before,row,index))==clues)) continue;
      for(int i=0;i<static_cast<int>(current.size());++i) {
        auto& mark=marks[row?index*width+i:i*width+index];
        if(mark==Unknown){mark=White;changed=true;}
      }
    }
    // Record a separate automatic move, without re-running it on undo/redo.
    return changed && replace(marks);
  }
 public:
  std::string line(bool row,int index) const { return line(marks,row,index); }
  bool finishStroke() {
    if(!GridMarks::finishStroke()) return false;
    crossCompletedLines(previousSnapshot());
    return true;
  }
  bool autoCrossAtStart() { return crossCompletedLines(nullptr); }
  LineClues lineClues(bool row,int index) const {
    return analyzeLine(line(row,index),(row?definition.rowClues:definition.columnClues)[index]);
  }
  ClueState lineState(bool row,int index) const {
    const auto& clues=(row?definition.rowClues:definition.columnClues)[index];
    auto marks=line(row,index);
    if(blackRuns(marks)==clues)
      return marks.find('.')==std::string::npos?ClueState::Satisfied:ClueState::Matched;
    return feasibleLine(marks,clues)?ClueState::Open:ClueState::Conflict;
  }
  // Deductions only write unknown cells; a whole automatic batch has its own
  // history snapshot. Undo/redo and checkpoint restoration never invoke it.
  bool applyAssists(const GridAssists& options,bool atStart=false) {
    if(strokeActive() || !definition.basicGrid()) return false;
    bool changed=false;
    if(definition.nonogram()) {
      if(options.nonogramAutoTrivial!=NonogramAssistMode::EveryMove &&
         !(atStart && options.nonogramAutoTrivial==NonogramAssistMode::AtStart)) return false;
      std::array<bool,maxGridSide*2> pending{};
      std::fill_n(pending.begin(),height+width,true);
      for(;;) {
        const auto it=std::find(pending.begin(),pending.end(),true);
        if(it==pending.end()) break;
        const int key=static_cast<int>(it-pending.begin());
        *it=false;
        const bool row=key<height;
        const int index=row?key:key-height;
        const auto current=line(row,index);
        if(current.find('.')==std::string::npos) continue;
        const auto pattern=uniqueLine(current,(row?definition.rowClues:definition.columnClues)[index]);
        if(pattern.empty()) continue;
        for(int p=0;p<static_cast<int>(current.size());++p) if(current[p]=='.') {
          marks[row?index*width+p:p*width+index]=pattern[p]=='#'?Black:White;
          pending[row?height+p:p]=true;
          changed=true;
        }
      }
    } else {
      if(!options.fillAutoZeros && !options.fillAutoMax && !options.fillAutoMatched) return false;
      auto scan=[&](bool matched) {
        for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
          const int target=clue(x,y);
          if(target<0) continue;
          const auto c=counts(x,y);
          if(!c.undecided) continue;
          const int capacity=(1+(x>0)+(x+1<width))*(1+(y>0)+(y+1<height));
          Mark mark=Unknown;
          if(matched) {
            if(options.fillAutoMatched && target>0 && c.black==target) mark=White;
          } else if(options.fillAutoZeros && target==0 && !c.black) mark=White;
          else if(options.fillAutoMax && target==capacity && c.black+c.undecided==capacity) mark=Black;
          if(mark==Unknown) continue;
          for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx)
            if(inBounds(x+dx,y+dy)) {
              auto& cell=marks[(y+dy)*width+x+dx];
              if(cell==Unknown){cell=mark;changed=true;}
            }
        }
      };
      if(options.fillAutoZeros || options.fillAutoMax) scan(false);
      if(options.fillAutoMatched) scan(true);
    }
    return changed && replace(marks);
  }
  bool solved() const {
    if(definition.objects())return definition.object.validMarks(apiMarks(marks),true);
    if(definition.shading())return definition.shade.validMarks(apiMarks(marks),true);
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
    if(definition.objects()) {
      auto a=definition.object.analyze(apiMarks(marks));result.conflicts=a.conflicts;
      if(definition.object.kind==ObjectKind::Akari)result.unfinished=a.white-a.safeLit+a.numbered-a.satisfied;
      else {
        for(auto state:a.rows)result.unfinished+=state!=ObjectState::Matched;
        for(auto state:a.columns)result.unfinished+=state!=ObjectState::Matched;
        for(size_t i=0;i<a.rows.size();++i)result.unfinished-=definition.object.rows[i]<0;
        for(size_t i=0;i<a.columns.size();++i)result.unfinished-=definition.object.columns[i]<0;
      }
    }
    if(definition.shading()) {
      auto a=definition.shade.analyze(apiMarks(marks));result.conflicts=a.conflicts;
      for(int i=0;i<cells;++i)if(marks[i]==Unknown&&!definition.shade.locked(i))++result.unfinished;
    }
    if(definition.nonogram()) {
      for(bool row:{true,false}) for(int i=0;i<(row?height:width);++i) {
        auto state=lineState(row,i);
        result.conflicts+=state==ClueState::Conflict;
        result.unfinished+=state==ClueState::Conflict || state==ClueState::Open;
      }
    }
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const auto state = (definition.nonogram()||!definition.basicGrid())?ClueState::Absent:clueState(x,y);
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
    if(definition.objects()&&!definition.object.validMarks(apiMarks(next)))return false;
    if(definition.shading()&&!definition.shade.validMarks(apiMarks(next)))return false;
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
