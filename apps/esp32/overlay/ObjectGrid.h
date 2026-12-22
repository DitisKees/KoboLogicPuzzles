#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace klp {
enum class ObjectKind { Tents, Battleships, Akari };
inline bool objectGame(std::string_view game) {return game=="tents"||game=="battleships"||game=="akari";}
inline ObjectKind objectKind(std::string_view game) {return game=="tents"?ObjectKind::Tents:game=="battleships"?ObjectKind::Battleships:ObjectKind::Akari;}
enum class ObjectState : uint8_t { Open, Matched, Conflict };
struct ObjectAnalysis {
  std::vector<ObjectState> cells,rows,columns;
  std::vector<uint8_t> lit;
  std::vector<int> fleetRemaining;
  int conflicts=0,unlit=0,placed=0,target=0;
  bool solved=false;
  // Akari progress counts rule satisfaction, not manually marked cells.
  int white=0,safeLit=0,numbered=0,satisfied=0;
  int akariDone() const {return safeLit+satisfied;}
  int akariTotal() const {return white+numbered;}
  std::string akariProgressLabel() const {
    const int total=akariTotal(),done=akariDone();
    const int percent=total?std::min(solved?100:99,100*done/total):0;
    return done>0&&percent==0?"<1%":std::to_string(percent)+"%";
  }
};
struct ObjectGrid {
  int width=0,height=0;
  ObjectKind kind=ObjectKind::Tents;
  // Tents/Battleships use the server givens directly. Akari uses '.' for
  // playable, '#' for an unnumbered wall, and '0'..'4' for numbered walls.
  std::string givens;
  std::vector<int> rows,columns,fleet;
  int size() const {return width*height;}
  int at(int x,int y) const {return x>=0&&x<width&&y>=0&&y<height?y*width+x:-1;}
  int next(int i,int dir) const {
    constexpr int dx[]={0,1,0,-1},dy[]={-1,0,1,0};
    return at(i%width+dx[dir],i/width+dy[dir]);
  }
  bool locked(int i) const {return givens[i]!='.';}
  char fixedMark(int i) const {
    if(kind==ObjectKind::Akari||givens[i]=='t'||givens[i]=='.')return '.';
    return givens[i]=='x'?'x':'#';
  }
  std::string blank() const {
    std::string out(size(),'.');for(int i=0;i<size();++i)out[i]=fixedMark(i);return out;
  }
  int target() const {
    if(kind==ObjectKind::Tents)return static_cast<int>(std::count(givens.begin(),givens.end(),'t'));
    int count=0;for(size_t i=0;i<fleet.size();++i)count+=static_cast<int>(i+1)*fleet[i];return count;
  }
  bool valid() const {
    if(width<1||width>50||height<1||height>50||givens.size()!=static_cast<size_t>(size()))return false;
    if(kind==ObjectKind::Akari)return rows.empty()&&columns.empty()&&fleet.empty()&&givens.find('.')!=std::string::npos&&givens.find_first_not_of(".#01234")==std::string::npos;
    auto totals=[&](const std::vector<int>& v,int length,int capacity,int count) {
      if(v.size()!=static_cast<size_t>(length))return false;
      int low=0,high=0;for(int n:v){if(n< -1||n>capacity)return false;if(n<0)high+=capacity;else{low+=n;high+=n;}}
      return count>=low&&count<=high;
    };
    if(kind==ObjectKind::Tents) {
      if(!fleet.empty()||givens.find_first_not_of(".t#x")!=std::string::npos)return false;
    } else {
      if(fleet.empty()||fleet.size()>static_cast<size_t>(std::max(width,height))||givens.find_first_not_of(".x#onsemw")!=std::string::npos)return false;
      for(int n:fleet)if(n<0||n>size())return false;
    }
    const int count=target();
    return count>0&&count<=size()&&totals(rows,height,width,count)&&totals(columns,width,height,count);
  }
  bool validMarks(std::string_view marks,bool complete=false) const {
    if(marks.size()!=givens.size()||marks.find_first_not_of(".#x")!=std::string_view::npos)return false;
    for(int i=0;i<size();++i)if(locked(i)&&marks[i]!=fixedMark(i))return false;
    return !complete||analyze(marks).solved;
  }
  // Iterative augmenting paths avoid recursion on a 50×50 board. Every
  // tree owns exactly one distinct side-adjacent tent, even ambiguous pairs.
  bool hasMatching(std::string_view marks,bool includeUnknown=false,int* unmatched=nullptr) const {
    std::vector<int16_t> owner(size(),-1),parent(size()),assignment(size(),-1),queue;
    std::vector<uint8_t> seen(size());queue.reserve(size());
    for(int root=0;root<size();++root)if(givens[root]=='t') {
      std::fill(seen.begin(),seen.end(),0);std::fill(parent.begin(),parent.end(),-1);
      queue.clear();queue.push_back(static_cast<int16_t>(root));seen[root]=1;
      int free=-1;
      for(size_t p=0;p<queue.size()&&free<0;++p) {
        int tree=queue[p];
        for(int d=0;d<4;++d) {
          int j=next(tree,d);
          if(j<0||parent[j]>=0||!(marks[j]=='#'||(includeUnknown&&givens[j]=='.'&&marks[j]=='.')))continue;
          parent[j]=static_cast<int16_t>(tree);
          if(owner[j]<0){free=j;break;}
          int nextTree=owner[j];if(!seen[nextTree]){seen[nextTree]=1;queue.push_back(static_cast<int16_t>(nextTree));}
        }
      }
      if(free<0){if(unmatched)*unmatched=root;return false;}
      while(free>=0) {
        int tree=parent[free],previous=assignment[tree];
        owner[free]=static_cast<int16_t>(tree);assignment[tree]=static_cast<int16_t>(free);free=previous;
      }
    }
    return true;
  }
  char shipShape(int i,std::string_view marks) const {
    const char clue=givens[i];
    auto black=[&](int dir){int j=next(i,dir);return j>=0&&marks[j]=='#';};
    bool n=black(0),e=black(1),s=black(2),w=black(3);
    if(clue!='.'&&clue!='#'&&clue!='m')return clue;
    if((n||s)&&(e||w))return '#';
    if(clue=='m')return n||s?'|':e||w?'=':'m';
    if(n&&s)return '|';
    if(e&&w)return '=';
    return n?'s':e?'w':s?'n':w?'e':clue=='#'?'#':'o';
  }
  ObjectAnalysis analyze(std::string_view marks) const {
    ObjectAnalysis a;a.cells.assign(size(),ObjectState::Open);
    auto conflict=[&](int i){a.cells[i]=ObjectState::Conflict;};
    auto black=[&](int i){return marks[i]=='#';};
    if(kind==ObjectKind::Akari) {
      a.lit.assign(size(),0);bool solved=true;
      std::vector<uint8_t> safeLit(size(),0);
      auto segments=[&](int lineCount,int length,int stride,int startStride,bool safeOnly) {
        for(int line=0;line<lineCount;++line) {
          int start=line*startStride;
          for(int offset=0;offset<length;) {
            if(locked(start+offset*stride)){++offset;continue;}
            int begin=offset,lamps=0;
            while(offset<length&&!locked(start+offset*stride)){
              int i=start+offset*stride;
              lamps+=black(i)&&(!safeOnly||a.cells[i]!=ObjectState::Conflict);
              ++offset;
            }
            if(lamps)for(int k=begin;k<offset;++k) {
              int i=start+k*stride;
              if(safeOnly)safeLit[i]=1;
              else {
                a.lit[i]=1;
                if(lamps>1&&black(i)){conflict(i);solved=false;}
              }
            }
          }
        }
      };
      // Resolve all conflicting lamps before counting illumination from valid lamps.
      segments(height,width,1,width,false);segments(width,height,width,1,false);
      segments(height,width,1,width,true);segments(width,height,width,1,true);
      for(int i=0;i<size();++i) {
        if(!locked(i)){
          ++a.white;a.safeLit+=safeLit[i]!=0;
          if(!a.lit[i]){++a.unlit;solved=false;}a.placed+=black(i);continue;
        }
        if(givens[i]=='#')continue;
        ++a.numbered;
        int targetValue=givens[i]-'0',lamps=0,unknown=0;
        for(int d=0;d<4;++d){int j=next(i,d);if(j>=0&&!locked(j)){lamps+=black(j);unknown+=marks[j]=='.';}}
        if(lamps!=targetValue)solved=false;
        if(lamps>targetValue||lamps+unknown<targetValue)conflict(i);
        else if(lamps==targetValue){a.cells[i]=ObjectState::Matched;++a.satisfied;}
      }
      a.solved=solved;
    } else {
      a.target=target();a.rows.resize(height);a.columns.resize(width);
      auto line=[&](int start,int count,int stride,int targetValue) {
        if(targetValue<0)return ObjectState::Open;
        int n=0,unknown=0;
        for(int k=0;k<count;++k){int i=start+k*stride;n+=black(i);unknown+=!locked(i)&&marks[i]=='.';}
        return n==targetValue?ObjectState::Matched:n>targetValue||n+unknown<targetValue?ObjectState::Conflict:ObjectState::Open;
      };
      bool totals=true,local=true;
      for(int y=0;y<height;++y){a.rows[y]=line(y*width,width,1,rows[y]);if(rows[y]>=0&&a.rows[y]!=ObjectState::Matched)totals=false;}
      for(int x=0;x<width;++x){a.columns[x]=line(x,height,width,columns[x]);if(columns[x]>=0&&a.columns[x]!=ObjectState::Matched)totals=false;}
      for(int i=0;i<size();++i)if(black(i)) {
        ++a.placed;
        for(int dy=0;dy<=1;++dy)for(int dx=-1;dx<=1;++dx) {
          if(dy==0&&dx!=1)continue;
          if(kind==ObjectKind::Battleships&&(dx==0||dy==0))continue;
          int j=at(i%width+dx,i/width+dy);
          if(j>=0&&black(j)){conflict(i);conflict(j);local=false;}
        }
        if(kind==ObjectKind::Tents) {
          bool tree=false;for(int d=0;d<4;++d){int j=next(i,d);if(j>=0&&givens[j]=='t')tree=true;}
          if(!tree){conflict(i);local=false;}
        }
      }
      if(kind==ObjectKind::Tents) {
        // A tree with no possible side neighbour is a definite conflict.
        for(int i=0;i<size();++i)if(givens[i]=='t') {
          bool candidate=false;for(int d=0;d<4;++d){int j=next(i,d);if(j>=0&&(black(j)||(!locked(j)&&marks[j]=='.')))candidate=true;}
          if(!candidate){conflict(i);local=false;}
        }
        int unmatched=-1;
        bool paired=false;
        if(a.placed==a.target) {
          paired=hasMatching(marks,false,&unmatched);
          if(!paired)conflict(unmatched);
        }
        a.solved=local&&totals&&paired;
      } else {
        a.fleetRemaining=fleet;auto all=fleet;
        std::vector<uint8_t> seen(size());std::vector<std::vector<int16_t>> closed(fleet.size());
        for(int start=0;start<size();++start)if(black(start)&&!seen[start]) {
          std::vector<int16_t> ship{static_cast<int16_t>(start)};seen[start]=1;
          for(size_t k=0;k<ship.size();++k)for(int d=0;d<4;++d) {
            int j=next(ship[k],d);if(j>=0&&black(j)&&!seen[j]){seen[j]=1;ship.push_back(static_cast<int16_t>(j));}
          }
          std::sort(ship.begin(),ship.end());int first=ship.front(),last=ship.back(),len=static_cast<int>(ship.size());
          bool horizontal=first/width==last/width;
          bool straight=horizontal?last-first==len-1:last-first==(len-1)*width;
          if(!horizontal)for(int i:ship)if(i%width!=first%width)straight=false;
          auto warn=[&]{for(int i:ship)conflict(i);};
          if(!straight||len>static_cast<int>(fleet.size())){warn();local=false;continue;}
          bool finalShape=true;
          auto blocked=[&](int i,int dir){int j=next(i,dir);return j<0||marks[j]!='.'||locked(j);};
          bool ended=len==1?(givens[first]=='o'||(blocked(first,0)&&blocked(first,1)&&blocked(first,2)&&blocked(first,3))):
            horizontal?(givens[first]=='w'||blocked(first,3))&&(givens[last]=='e'||blocked(last,1)):
            (givens[first]=='n'||blocked(first,0))&&(givens[last]=='s'||blocked(last,2));
          for(size_t k=0;k<ship.size();++k) {
            char given=givens[ship[k]];
            char shape=len==1?'o':k==0?(horizontal?'w':'n'):k+1==ship.size()?(horizontal?'e':'s'):'m';
            if(given!='.'&&given!='#'&&given!=shape) {
              finalShape=false;
              bool impossible=given=='o';
              if(len>1) {
                if(given=='w')impossible=!horizontal||k!=0;
                if(given=='e')impossible=!horizontal||k+1!=ship.size();
                if(given=='n')impossible=horizontal||k!=0;
                if(given=='s')impossible=horizontal||k+1!=ship.size();
              }
              if(ended||impossible){warn();local=false;}
            }
          }
          if(!finalShape)local=false; // only used for final completion
          --all[len-1];
          if(ended) {
            auto& group=closed[len-1];group.insert(group.end(),ship.begin(),ship.end());
            if(--a.fleetRemaining[len-1]<0)for(int i:group)conflict(i);
          }
        }
        a.solved=local&&totals&&std::all_of(all.begin(),all.end(),[](int n){return n==0;});
        if(a.solved)a.fleetRemaining=all;
      }
    }
    a.conflicts=static_cast<int>(std::count(a.cells.begin(),a.cells.end(),ObjectState::Conflict)+std::count(a.rows.begin(),a.rows.end(),ObjectState::Conflict)+std::count(a.columns.begin(),a.columns.end(),ObjectState::Conflict));
    return a;
  }
};
}
