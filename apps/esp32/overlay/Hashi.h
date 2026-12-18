#pragma once
#include "GridMarks.h"
#include <string>
#include <string_view>

namespace klp {
// Keep connection boards bounded independently of grid dimensions. This
// covers the 50x50 generated boards (at most 30% islands).
inline constexpr int maxHashiIslands=750, maxHashiEdges=1500;
struct HashiIsland { uint8_t x,y,clue; Cell cell() const {return {x,y};} };
struct HashiEdge {
  uint16_t first,second;
  bool operator==(const HashiEdge& e) const {return first==e.first && second==e.second;}
  bool operator<(const HashiEdge& e) const {return first<e.first || (first==e.first && second<e.second);}
};
inline int bridges(char mark) {return mark=='1'?1:mark=='2'?2:0;}
struct HashiGraph {
  int width=0,height=0;
  std::vector<HashiIsland> islands;
  std::vector<HashiEdge> edges;
  // Canonical x-major islands and lexicographically sorted nearest-neighbor
  // edges, exactly as defined by API v2. Local storage needs only the grid.
  bool build(int w,int h,std::string_view clues) {
    if(w<1 || h<1 || w>50 || h>50 || clues.size()!=static_cast<size_t>(w*h)) return false;
    width=w;height=h;islands.clear();edges.clear();
    std::array<int,50> lastRow{},lastCol{};lastRow.fill(-1);lastCol.fill(-1);
    for(int x=0;x<w;++x) for(int y=0;y<h;++y) {
      const char c=clues[y*w+x];if(c=='.') continue;
      if(c<'1' || c>'8' || islands.size()>=maxHashiIslands) return false;
      const auto i=static_cast<uint16_t>(islands.size());
      islands.push_back({static_cast<uint8_t>(x),static_cast<uint8_t>(y),static_cast<uint8_t>(c-'0')});
      if(lastRow[y]>=0) edges.push_back({static_cast<uint16_t>(lastRow[y]),i});
      if(lastCol[x]>=0) edges.push_back({static_cast<uint16_t>(lastCol[x]),i});
      lastRow[y]=lastCol[x]=i;
    }
    std::sort(edges.begin(),edges.end());
    return islands.size()>=2 && !edges.empty() && edges.size()<=maxHashiEdges;
  }
  std::string blank() const {return std::string(edges.size(),'.');}
  int edgeBetween(int first,int second) const {
    if(first<0 || second<0 || first==second || first>=static_cast<int>(islands.size()) || second>=static_cast<int>(islands.size())) return -1;
    HashiEdge e{static_cast<uint16_t>(std::min(first,second)),static_cast<uint16_t>(std::max(first,second))};
    const auto it=std::lower_bound(edges.begin(),edges.end(),e);
    return it!=edges.end() && *it==e?static_cast<int>(it-edges.begin()):-1;
  }
  bool crosses(int lhs,int rhs) const {
    const auto a=islands[edges[lhs].first],b=islands[edges[lhs].second];
    const auto c=islands[edges[rhs].first],d=islands[edges[rhs].second];
    if(a.y==b.y && c.x==d.x) return a.x<c.x && c.x<b.x && c.y<a.y && a.y<d.y;
    if(a.x==b.x && c.y==d.y) return c.x<a.x && a.x<d.x && a.y<c.y && c.y<b.y;
    return false;
  }
  bool blocked(int id,std::string_view marks) const {
    for(size_t i=0;i<edges.size();++i) if(bridges(marks[i]) && crosses(id,static_cast<int>(i))) return true;
    return false;
  }
  bool compatible(std::string_view marks) const {
    if(marks.size()!=edges.size() || marks.find_first_not_of(".x12")!=std::string_view::npos) return false;
    // At most one horizontal and one vertical edge can pass through an
    // empty grid cell. Detect crossing in O(total spans), not O(edges^2).
    std::vector<uint8_t> occupied(width*height);
    for(size_t i=0;i<edges.size();++i) if(bridges(marks[i])) {
      const auto a=islands[edges[i].first],b=islands[edges[i].second];
      const bool horizontal=a.y==b.y;
      const int count=horizontal?b.x-a.x:b.y-a.y;
      for(int p=1;p<count;++p) {
        const int pos=horizontal?a.y*width+a.x+p:(a.y+p)*width+a.x;
        if(occupied[pos] && occupied[pos]!=(horizontal?1:2)) return false;
        occupied[pos]=horizontal?1:2;
      }
    }
    return true;
  }
  struct Analysis {
    std::vector<uint8_t> degree;
    std::vector<uint16_t> group,groupSize,groupRank;
    std::vector<bool> closed;
    int groups=0,closedGroups=0,overfilled=0;
    bool degreesMatch=false,complete=false;
  };
  Analysis analyze(std::string_view marks,bool inspectClosed=true) const {
    Analysis a;
    a.degree.resize(islands.size());a.group.resize(islands.size());a.groupSize.resize(islands.size());
    a.closed.resize(islands.size());
    for(size_t i=0;i<islands.size();++i) a.group[i]=static_cast<uint16_t>(i);
    auto root=[&](uint16_t i) {
      while(a.group[i]!=i) {a.group[i]=a.group[a.group[i]];i=a.group[i];}
      return i;
    };
    for(size_t i=0;i<edges.size();++i) {
      const auto e=edges[i];const int n=bridges(marks[i]);
      a.degree[e.first]+=n;a.degree[e.second]+=n;
      if(n) {const auto x=root(e.first),y=root(e.second);if(x!=y) a.group[y]=x;}
    }
    a.degreesMatch=true;
    for(size_t i=0;i<islands.size();++i) {
      a.group[i]=root(static_cast<uint16_t>(i));
      ++a.groupSize[a.group[i]];
      a.degreesMatch &= a.degree[i]==islands[i].clue;
      a.overfilled+=a.degree[i]>islands[i].clue;
    }
    std::vector<int> order,first(islands.size(),width*height);
    for(size_t i=0;i<islands.size();++i)first[a.group[i]]=std::min(first[a.group[i]],islands[i].y*width+islands[i].x);
    for(size_t i=0;i<a.groupSize.size();++i)if(a.groupSize[i])order.push_back(static_cast<int>(i));
    std::sort(order.begin(),order.end(),[&](int x,int y){return a.groupSize[x]!=a.groupSize[y]?a.groupSize[x]>a.groupSize[y]:first[x]<first[y];});
    a.groups=static_cast<int>(order.size());a.groupRank.resize(islands.size());
    for(size_t i=0;i<order.size();++i)a.groupRank[order[i]]=static_cast<uint16_t>(i);

    a.complete=a.degreesMatch && a.groups==1; // callers validate crossings
    if(inspectClosed && a.groups>1) {
      // Mark occupied cells once instead of searching every bridge for
      // every candidate exit from a group.
      std::vector<uint8_t> occupied(width*height);
      auto span=[&](size_t i,auto visit) {
        const auto e=edges[i];const auto b=islands[e.first],c=islands[e.second];
        const bool horizontal=b.y==c.y;
        const int length=horizontal?c.x-b.x:c.y-b.y;
        for(int p=1;p<length;++p)
          visit(horizontal?b.y*width+b.x+p:(b.y+p)*width+b.x,horizontal?1:2);
      };
      for(size_t i=0;i<edges.size();++i) if(bridges(marks[i]))
        span(i,[&](int pos,int direction){occupied[pos]=direction;});
      for(size_t i=0;i<a.groupSize.size();++i) a.closed[i]=a.groupSize[i]>0;
      for(size_t i=0;i<edges.size();++i) {
        const auto e=edges[i];const auto x=a.group[e.first],y=a.group[e.second];
        if(x==y || marks[i]=='x' || a.degree[e.first]>=islands[e.first].clue ||
           a.degree[e.second]>=islands[e.second].clue || (!a.closed[x] && !a.closed[y])) continue;
        bool crossing=false;
        span(i,[&](int pos,int direction){crossing|=occupied[pos] && occupied[pos]!=direction;});
        if(!crossing) a.closed[x]=a.closed[y]=false;
      }
      for(bool closed:a.closed) a.closedGroups+=closed;
    }
    return a;
  }
  bool validMarks(std::string_view marks,bool complete=false) const {
    return compatible(marks) && (!complete || analyze(marks,false).complete);
  }
  bool validSolution(std::string_view solution) const {
    if(solution.size()!=edges.size() || solution.find_first_not_of("012")!=std::string_view::npos) return false;
    std::string marks(solution);for(char& c:marks) if(c=='0') c='.';
    return validMarks(marks,true);
  }
};
enum class HashiMode { Bridge, NoBridge, Clear, Groups, Pan };
class HashiBoard {
  std::vector<std::string> history;
  size_t cursor=0,capacity=2;
 public:
  HashiGraph graph;
  std::string marks,solution;
  HashiGraph::Analysis state;
  explicit HashiBoard(HashiGraph g,std::string answer,std::string initial)
      :graph(std::move(g)),marks(std::move(initial)),solution(std::move(answer)) {
    if(!graph.validMarks(marks)) marks=graph.blank();
    capacity=std::max<size_t>(2,std::min<size_t>(101,12000/std::max<size_t>(1,graph.edges.size())));
    history.push_back(marks);state=graph.analyze(marks);
  }
  bool canUndo() const {return cursor>0;}
  bool canRedo() const {return cursor+1<history.size();}
  bool replace(std::string next) {
    if(next==marks || !graph.validMarks(next)) return false;
    history.resize(cursor+1);
    if(history.size()==capacity) history.erase(history.begin());
    marks=std::move(next);history.push_back(marks);cursor=history.size()-1;
    state=graph.analyze(marks);return true;
  }
  bool edit(int id,HashiMode mode) {
    if(id<0 || id>=static_cast<int>(marks.size()) || mode==HashiMode::Pan || mode==HashiMode::Groups) return false;
    const char before=marks[id];
    const char after=mode==HashiMode::Bridge?(before=='1'?'2':before=='2'?'.':'1'):
                     mode==HashiMode::NoBridge?(before=='x'?'.':'x'):'.';
    if(bridges(after) && graph.blocked(id,marks)) return false;
    auto next=marks;next[id]=after;return replace(std::move(next));
  }
  bool undo() {if(!canUndo()) return false;marks=history[--cursor];state=graph.analyze(marks);return true;}
  bool redo() {if(!canRedo()) return false;marks=history[++cursor];state=graph.analyze(marks);return true;}
  int firstError() const {
    if(solution.empty()) return -1;
    for(size_t i=0;i<marks.size();++i)
      if(bridges(marks[i])>solution[i]-'0' || (marks[i]=='x' && solution[i]!='0')) return static_cast<int>(i);
    return -1;
  }
};
}
