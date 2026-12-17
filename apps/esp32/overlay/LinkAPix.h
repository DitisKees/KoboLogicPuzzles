#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace klp {
inline constexpr size_t maxLinkRecordBytes=24000,maxLinkDefinitionBytes=240000;
inline constexpr char linkHex[]="0123456789abcdef";
inline int linkMask(char c) {
  if(c=='.'||c=='x')return 0;
  if(c>='1'&&c<='9')return c-'0';
  if(c>='a'&&c<='f')return c-'a'+10;
  return -1;
}
struct LinkGraph {
  int width=0,height=0;
  // Zero means no clue. Monochrome only, matching the KOReader client.
  std::vector<uint16_t> clues;
  int cells() const {return width*height;}
  int neighbor(int i,int direction) const {
    switch(direction) {
      case 0:return i>=width?i-width:-1;
      case 1:return i%width+1<width?i+1:-1;
      case 2:return i+width<cells()?i+width:-1;
      case 3:return i%width>0?i-1:-1;
      default:return -1;
    }
  }
  int direction(int a,int b) const {
    if(a<0||b<0||a>=cells()||b>=cells())return -1;
    for(int d=0;d<4;++d)if(neighbor(a,d)==b)return d;
    return -1;
  }
  bool valid() const {
    if(width<1||width>50||height<1||height>50||clues.size()!=static_cast<size_t>(cells()))return false;
    std::vector<uint16_t> count(cells()+1);int used=0,numbered=0;
    for(auto c:clues) {
      if(c>cells())return false;
      if(c){++count[c];++numbered;used+=c==1?2:c;}
    }
    if(!numbered||used>2*cells())return false;
    for(size_t i=2;i<count.size();++i)if(count[i]%2)return false;
    return true;
  }
  std::string blank() const {return std::string(cells(),'.');}
  using Path=std::vector<uint16_t>;
  struct State {
    std::vector<Path> paths;
    std::vector<int16_t> owner;
    std::vector<bool> ink;
    int required=0,confirmed=0;
    bool valid=false,complete=false;
  };
  State analyze(std::string_view marks) const {
    State s;const int n=cells();
    if(marks.size()!=static_cast<size_t>(n))return s;
    s.owner.assign(n,-1);s.ink.resize(n);
    std::vector<uint8_t> masks(n);
    for(int i=0;i<n;++i) {
      int m=linkMask(marks[i]);
      if(m<0||(marks[i]=='x'&&clues[i]))return s;
      int degree=0;for(int d=0;d<4;++d)degree+=(m>>d)&1;
      if(degree>2||(clues[i]&&degree&&(clues[i]==1||degree!=1)))return s;
      masks[i]=static_cast<uint8_t>(m);s.ink[i]=clues[i]==1;
      if(clues[i]>1)++s.required;
    }
    s.required/=2;
    for(int i=0;i<n;++i)for(int d=0;d<4;++d)if(masks[i]&(1<<d)) {
      int next=neighbor(i,d);
      if(next<0||!(masks[next]&(1<<((d+2)%4))))return s;
    }
    // Every nonempty connection must belong to a clue-anchored nonbranching
    // path. Open paths are allowed, but must still have room for a matching end.
    for(int i=0;i<n;++i)if(clues[i]>1&&masks[i]&&s.owner[i]<0) {
      Path path;int prior=-1,cell=i;
      while(cell>=0) {
        if(s.owner[cell]>=0||path.size()>=clues[i])return s;
        s.owner[cell]=static_cast<int16_t>(s.paths.size());path.push_back(static_cast<uint16_t>(cell));
        int next=-1;
        for(int d=0;d<4;++d)if(masks[cell]&(1<<d)) {
          int candidate=neighbor(cell,d);if(candidate!=prior)next=candidate;
        }
        prior=cell;cell=next;
      }
      if(clues[prior]) {
        if(clues[prior]!=clues[i]||path.size()!=clues[i])return s;
        ++s.confirmed;for(int p:path)s.ink[p]=true;
      } else if(path.size()>=clues[i])return s;
      s.paths.push_back(std::move(path));
    }
    for(int i=0;i<n;++i)if(masks[i]&&s.owner[i]<0)return s;
    s.valid=true;s.complete=s.confirmed==s.required;return s;
  }
  bool validMarks(std::string_view marks,bool completed=false) const {
    auto state=analyze(marks);return state.valid&&(!completed||state.complete);
  }
  bool validSolution(std::string_view marks) const {
    return marks.find('x')==std::string_view::npos&&validMarks(marks,true);
  }
  bool appendPath(std::string& marks,const Path& path) const {
    if(path.size()<2||path.size()>static_cast<size_t>(cells())||marks.size()!=static_cast<size_t>(cells()))return false;
    // The destination is disposable if validation fails. Checking each
    // occupied cell prevents duplicate/overlapping solution paths.
    for(size_t j=0;j<path.size();++j) {
      int i=path[j];if(i>=cells()||marks[i]!='.')return false;
      int mask=0;
      if(j){int d=direction(i,path[j-1]);if(d<0)return false;mask|=1<<d;}
      if(j+1<path.size()){int d=direction(i,path[j+1]);if(d<0)return false;mask|=1<<d;}
      marks[i]=linkHex[mask];
    }
    return true;
  }
  int firstError(std::string_view marks,std::string_view solution) const {
    if(solution.size()!=marks.size())return -1;
    for(size_t i=0;i<marks.size();++i) {
      const int drawn=linkMask(marks[i]),expected=linkMask(solution[i]);
      if((drawn&expected)!=drawn||(marks[i]=='x'&&expected!=0))return static_cast<int>(i);
    }
    return -1;
  }
  bool canStart(const State& state,int i) const {
    if(i<0||i>=cells()||!state.valid)return false;
    if(clues[i]>1)return true;
    const int p=state.owner[i];
    return p>=0&&state.paths[p].back()==i&&!clues[i];
  }
  // Constant size (3 hex digits/cell) avoids large nested JSON records.
  std::string compact() const {
    std::string out;out.reserve(clues.size()*3);
    for(auto c:clues){out+=linkHex[(c>>8)&15];out+=linkHex[(c>>4)&15];out+=linkHex[c&15];}
    return out;
  }
  bool restore(int w,int h,std::string_view raw) {
    if(w<1||w>50||h<1||h>50||raw.size()!=static_cast<size_t>(w*h*3))return false;
    LinkGraph g;g.width=w;g.height=h;g.clues.reserve(w*h);
    auto digit=[](char c){return c=='0'?0:linkMask(c);};
    for(size_t i=0;i<raw.size();i+=3) {
      int a=digit(raw[i]),b=digit(raw[i+1]),c=digit(raw[i+2]);
      if(a<0||b<0||c<0||raw.substr(i,3).find_first_not_of("0123456789abcdef")!=std::string_view::npos)return false;
      g.clues.push_back(static_cast<uint16_t>(a*256+b*16+c));
    }
    if(!g.valid())return false;
    *this=std::move(g);return true;
  }
};

// In-flight path editor. The original board stays immutable until release;
// any accepted stroke is a single history entry, even when joining paths.
// A path may be resumed from its open tip or shortened by backtracking.
class LinkStroke {
  const LinkGraph& graph;
  int original=-1,joined=-1;
  bool pendingReplace=false,modified=false;
 public:
  LinkGraph::Path path;
  const char* feedback="";
  explicit LinkStroke(const LinkGraph& g):graph(g){}
  void reset(){original=joined=-1;pendingReplace=modified=false;path.clear();feedback="";}
  bool begin(const LinkGraph::State& state,int cell) {
    reset();if(!graph.canStart(state,cell))return false;
    original=state.owner[cell];
    if(original<0)path.push_back(static_cast<uint16_t>(cell));
    else {
      path=state.paths[original];const bool closed=graph.clues[path.back()]!=0;
      if(closed&&path.front()==cell)std::reverse(path.begin(),path.end());
      pendingReplace=!closed&&path.front()==cell;
    }
    return true;
  }
  bool active() const{return !path.empty();}
  int tail() const{return active()?(pendingReplace?path.front():path.back()):-1;}
  int length() const{return pendingReplace?1:static_cast<int>(path.size());}
  int required() const{return active()?graph.clues[path.front()]:0;}
  bool complete() const{return active()&&!pendingReplace&&path.size()>1&&graph.clues[path.back()]!=0;}
  bool extend(const LinkGraph::State& state,std::string_view marks,int target) {
    if(!active()||joined>=0||target<0||target>=graph.cells())return false;
    int from=tail();
    if(from==target)return false;
    if(from%graph.width!=target%graph.width&&from/graph.width!=target/graph.width){feedback="Move along a row or column";return false;}
    int step=from%graph.width==target%graph.width?(target>from?graph.width:-graph.width):(target>from?1:-1);
    bool changed=false;feedback="";
    while(from!=target) {
      const int next=from+step;
      auto existing=std::find(path.begin(),path.end(),next);
      if(!pendingReplace&&existing!=path.end()) {
        path.erase(existing+1,path.end());from=next;changed=modified=true;continue;
      }
      const int needed=required(),used=length(),owner=state.owner[next],clue=graph.clues[next];
      if(owner>=0&&owner!=original) {
        const auto& other=state.paths[owner];
        if(graph.clues[other.front()]!=needed||graph.clues[other.back()]||other.back()!=next) {
          feedback="Use the open end of a matching path";break;
        }
        if(used+static_cast<int>(other.size())!=needed){feedback="Joined path must match the clue length";break;}
        if(pendingReplace)path.resize(1);
        path.insert(path.end(),other.rbegin(),other.rend());joined=owner;pendingReplace=false;changed=modified=true;break;
      }
      if(marks[next]=='x'){feedback="That cell is marked white";break;}
      if(clue&&(clue!=needed||next==path.front())){feedback="Choose an equal number";break;}
      if(clue&&used+1!=needed){feedback="Path must match the clue length";break;}
      if(!clue&&used+1>=needed){feedback="End on a matching clue";break;}
      if(pendingReplace)path.resize(1);
      path.push_back(static_cast<uint16_t>(next));pendingReplace=false;from=next;changed=modified=true;
      if(clue)break;
    }
    return changed;
  }
  std::string marks(const LinkGraph::State& state,std::string_view originalMarks) const {
    std::string result(originalMarks);if(!modified)return result;
    for(int p:{original,joined})if(p>=0)for(int i:state.paths[p])result[i]='.';
    if(path.size()>1&&!graph.appendPath(result,path))return std::string(originalMarks);
    return result;
  }
};
}
