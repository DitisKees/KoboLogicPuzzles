#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace klp {
// Independent limits on nominal size and actual graph complexity. All
// supported tessellations use the server's canonical vertex/edge order.
inline constexpr size_t maxLoopVertices=4000,maxLoopEdges=6000,maxLoopFaces=3000;
inline constexpr int maxLoopCoordinate=20000000;
inline constexpr size_t maxLoopRecordBytes=240000,maxLoopDefinitionBytes=480000;
inline constexpr std::array<std::string_view,23> loopTilings={
  "square","triangular","honeycomb","snub-square","cairo","great-hexagonal","octagonal",
  "kites","floret","dodecagonal","great-dodecagonal","penrose-kite-dart","penrose-rhombs",
  "great-great-dodecagonal","kagome","compass-dodecagonal","hats","spectres",
  "altair","snowflake","laves","rhombille","septistar"};
inline bool validLoopTiling(std::string_view s) {
  return std::find(loopTilings.begin(),loopTilings.end(),s)!=loopTilings.end();
}
struct LoopPoint {int x=0,y=0;};
struct LoopEdge {uint16_t first=0,second=0;};
struct LoopFace {int x=0,y=0,clue=-1;std::vector<uint16_t> edges;};
struct LoopGraph {
  std::vector<LoopPoint> vertices;
  std::vector<LoopEdge> edges;
  std::vector<LoopFace> faces;
  bool valid() const {
    if(vertices.size()<3 || vertices.size()>maxLoopVertices || edges.size()<3 ||
       edges.size()>maxLoopEdges || faces.empty() || faces.size()>maxLoopFaces) return false;
    auto coordinate=[](int n){return n>=0 && n<=maxLoopCoordinate;};
    for(size_t i=0;i<vertices.size();++i) {
      auto a=vertices[i];if(!coordinate(a.x) || !coordinate(a.y)) return false;
      if(i) {auto b=vertices[i-1];if(a.x<b.x || (a.x==b.x && a.y<=b.y)) return false;}
    }
    for(size_t i=0;i<edges.size();++i) {
      auto a=edges[i];if(a.first>=a.second || a.second>=vertices.size()) return false;
      if(i) {auto b=edges[i-1];if(a.first<b.first || (a.first==b.first && a.second<=b.second)) return false;}
    }
    std::vector<uint8_t> incidence(edges.size());
    for(const auto& f:faces) {
      if(!coordinate(f.x) || !coordinate(f.y) || f.edges.size()<3 || f.edges.size()>64 ||
         f.clue<-1 || f.clue>static_cast<int>(f.edges.size())) return false;
      int previous=-1;
      for(auto e:f.edges) {
        if(e>=edges.size() || e<=previous || ++incidence[e]>2) return false;
        previous=e;
      }
    }
    return std::all_of(incidence.begin(),incidence.end(),[](auto n){return n>0;});
  }
  std::string blank() const {return std::string(edges.size(),'.');}
  bool validMarks(std::string_view marks,bool completed=false) const {
    if(marks.size()!=edges.size() || marks.find_first_not_of(".#x")!=std::string_view::npos) return false;
    return !completed || analyze(marks).complete;
  }
  bool validSolution(std::string_view s) const {return !s.empty() && s.find('x')==std::string_view::npos && validMarks(s,true);}
  struct Group {
    int length=0,endpoints=0,junctions=0,rank=0;
    LoopPoint anchor{maxLoopCoordinate+1,maxLoopCoordinate+1};
    bool closed() const {return endpoints==0 && junctions==0;}
  };
  struct State {
    // 0=unfulfilled, 1=matched, 2=impossible, 3=no clue.
    std::vector<uint8_t> degree,faceState;
    std::vector<int> edgeGroup,vertexGroup;
    std::vector<Group> groups;
    std::vector<bool> fulfilledEdge;
    int badFaces=0,junctions=0,closed=0,walls=0;
    bool complete=false;
  };
  State analyze(std::string_view marks) const {
    State s;s.degree.resize(vertices.size());s.faceState.resize(faces.size());
    s.edgeGroup.assign(edges.size(),-1);s.vertexGroup.assign(vertices.size(),-1);
    s.fulfilledEdge.resize(edges.size());
    bool all=true;
    for(size_t i=0;i<faces.size();++i) {
      const auto& f=faces[i];
      if(f.clue<0) {s.faceState[i]=3;continue;}
      int n=0,unknown=0;for(auto e:f.edges) {n+=marks[e]=='#';unknown+=marks[e]=='.';}
      if(n==f.clue) {s.faceState[i]=1;for(auto e:f.edges) if(marks[e]!='#') s.fulfilledEdge[e]=true;}
      else {all=false;if(n>f.clue || n+unknown<f.clue) {s.faceState[i]=2;++s.badFaces;}}
    }
    std::vector<uint16_t> parent(vertices.size());
    for(size_t i=0;i<parent.size();++i) parent[i]=static_cast<uint16_t>(i);
    auto root=[&](uint16_t a){while(parent[a]!=a){parent[a]=parent[parent[a]];a=parent[a];}return a;};
    for(size_t i=0;i<edges.size();++i) if(marks[i]=='#') {
      auto e=edges[i];++s.walls;if(s.degree[e.first]<255) ++s.degree[e.first];if(s.degree[e.second]<255) ++s.degree[e.second];
      auto a=root(e.first),b=root(e.second);if(a!=b) parent[b]=a;
    }
    std::vector<int> groups(vertices.size(),-1);
    for(size_t i=0;i<edges.size();++i) if(marks[i]=='#') {
      const auto e=edges[i];auto r=root(e.first);
      if(groups[r]<0) {groups[r]=static_cast<int>(s.groups.size());s.groups.emplace_back();}
      int g=groups[r];s.edgeGroup[i]=g;s.vertexGroup[e.first]=s.vertexGroup[e.second]=g;++s.groups[g].length;
    }
    auto before=[](LoopPoint a,LoopPoint b){return a.y<b.y || (a.y==b.y && a.x<b.x);};
    for(size_t i=0;i<vertices.size();++i) if(s.vertexGroup[i]>=0) {
      auto& g=s.groups[s.vertexGroup[i]];
      const int n=s.degree[i];
      if(n==1) {
        if(g.endpoints==0 || before(vertices[i],g.anchor)) g.anchor=vertices[i];
        ++g.endpoints;
      } else {
        if(n>2){++g.junctions;++s.junctions;}
        if(g.endpoints==0 && before(vertices[i],g.anchor)) g.anchor=vertices[i];
      }
    }
    std::vector<size_t> rank(s.groups.size());
    for(size_t i=0;i<rank.size();++i) {rank[i]=i;s.closed+=s.groups[i].closed();}
    std::sort(rank.begin(),rank.end(),[&](size_t a,size_t b){
      const auto& x=s.groups[a];const auto& y=s.groups[b];
      if(x.length!=y.length) return x.length>y.length;
      if(before(x.anchor,y.anchor)) return true;
      if(before(y.anchor,x.anchor)) return false;
      return a<b;
    });
    for(size_t i=0;i<rank.size();++i) s.groups[rank[i]].rank=static_cast<int>(i);
    s.complete=all && s.groups.size()==1 && s.groups[0].closed();
    return s;
  }
  static std::string label(int rank) {
    std::string out;for(int n=rank+1;n>0;n=(n-1)/26) out.insert(out.begin(),static_cast<char>('A'+(n-1)%26));return out;
  }
  // Compact text in local JSON avoids retaining thousands of JSON objects
  // whenever the offline library is enumerated. Bounds checked on decode.
  std::string compact() const {
    std::string s;auto add=[&](int n){s+=std::to_string(n);s+=',';};
    add(static_cast<int>(vertices.size()));add(static_cast<int>(edges.size()));add(static_cast<int>(faces.size()));
    for(auto p:vertices) {add(p.x);add(p.y);}
    for(auto e:edges) {add(e.first);add(e.second);}
    for(const auto& f:faces) {add(f.x);add(f.y);add(f.clue+1);add(static_cast<int>(f.edges.size()));for(auto e:f.edges) add(e);}
    return s;
  }
  bool restore(std::string_view s) {
    size_t pos=0;auto read=[&](int& n,int cap){
      n=0;size_t start=pos;
      while(pos<s.size() && s[pos]>='0' && s[pos]<='9') {
        int digit=s[pos++]-'0';if(n>cap/10 || (n==cap/10 && digit>cap%10)) return false;n=n*10+digit;
      }
      return pos>start && pos<s.size() && s[pos++]==',';
    };
    int v,e,f;if(!read(v,maxLoopVertices)||!read(e,maxLoopEdges)||!read(f,maxLoopFaces)) return false;
    LoopGraph g;g.vertices.reserve(v);g.edges.reserve(e);g.faces.reserve(f);
    for(int i=0;i<v;++i){LoopPoint p;if(!read(p.x,maxLoopCoordinate)||!read(p.y,maxLoopCoordinate)) return false;g.vertices.push_back(p);}
    for(int i=0;i<e;++i){int a,b;if(!read(a,v)||!read(b,v)) return false;g.edges.push_back({static_cast<uint16_t>(a),static_cast<uint16_t>(b)});}
    for(int i=0;i<f;++i){LoopFace a;int n,c;if(!read(a.x,maxLoopCoordinate)||!read(a.y,maxLoopCoordinate)||!read(c,65)||!read(n,64)) return false;a.clue=c-1;
      for(int j=0;j<n;++j){int edge;if(!read(edge,e)) return false;a.edges.push_back(static_cast<uint16_t>(edge));}g.faces.push_back(std::move(a));}
    if(pos!=s.size() || !g.valid()) return false;
    *this=std::move(g);return true;
  }
};
template<class Graph> class EdgeBoard {
  std::vector<std::string> history;
  size_t cursor=0,capacity=2;
 public:
  const Graph& graph;
  std::string marks;
  typename Graph::State state;
  explicit EdgeBoard(const Graph& g,std::string initial,size_t maxSnapshotSize=0):graph(g),marks(std::move(initial)) {
    if(!graph.validMarks(marks)) marks=graph.blank();
    capacity=std::max<size_t>(2,std::min<size_t>(101,18000/std::max<size_t>(1,std::max(marks.size(),maxSnapshotSize))));
    history.push_back(marks);state=graph.analyze(marks);
  }
  bool canUndo() const{return cursor>0;}
  bool canRedo() const{return cursor+1<history.size();}
  bool replace(std::string next) {
    if(next==marks || !graph.validMarks(next)) return false;
    history.resize(cursor+1);if(history.size()==capacity) history.erase(history.begin());
    marks=std::move(next);history.push_back(marks);cursor=history.size()-1;state=graph.analyze(marks);return true;
  }
  bool undo(){if(!canUndo()) return false;marks=history[--cursor];state=graph.analyze(marks);return true;}
  bool redo(){if(!canRedo()) return false;marks=history[++cursor];state=graph.analyze(marks);return true;}
  int firstError(std::string_view solution) const {
    if(solution.size()!=marks.size()) return -1;
    for(size_t i=0;i<marks.size();++i) if((marks[i]=='#' && solution[i]!='#')||(marks[i]=='x' && solution[i]=='#')) return static_cast<int>(i);
    return -1;
  }
};
using LoopBoard=EdgeBoard<LoopGraph>;
}
