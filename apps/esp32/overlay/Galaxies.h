#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace klp {
inline constexpr size_t maxGalaxyEdges=4900,maxGalaxyRecordBytes=56000,maxGalaxyDefinitionBytes=240000;
struct GalaxyCenter {int x=0,y=0;bool black=false;};
struct GalaxyGraph {
  int width=0,height=0;
  std::vector<GalaxyCenter> centers;
  bool picture=false;
  int cells() const {return width*height;}
  int horizontalCount() const {return width*(height-1);}
  int edgeCount() const {return horizontalCount()+height*(width-1);}
  int horizontal(int row,int col) const {return (row-1)*width+col;}
  int vertical(int row,int col) const {return horizontalCount()+row*(width-1)+col-1;}
  struct Edge {int a,b,x,y;bool horizontal;};
  Edge edge(int e) const {
    if(e<horizontalCount()) return {e,e+width,e%width,e/width+1,true};
    const int v=e-horizontalCount(),y=v/(width-1),x=v%(width-1);
    const int a=y*width+x;return {a,a+1,x+1,y,false};
  }
  std::vector<int16_t> coreOwners() const {
    std::vector<int16_t> owners(cells(),-1);
    for(size_t i=0;i<centers.size();++i) {
      auto c=centers[i];
      for(int y=(c.y-1)/2;y<=c.y/2;++y) for(int x=(c.x-1)/2;x<=c.x/2;++x)
        owners[y*width+x]=static_cast<int16_t>(i);
    }
    return owners;
  }
  bool valid() const {
    if(width<1||height<1||width>50||height>50||centers.empty()||centers.size()>static_cast<size_t>(cells())) return false;
    bool black=false,white=false;int previous=-1;
    std::vector<bool> used(cells());
    for(auto c:centers) {
      if(c.x<1||c.x>=2*width||c.y<1||c.y>=2*height) return false;
      const int order=c.y*2*width+c.x;if(order<=previous)return false;previous=order;
      black|=c.black;white|=!c.black;
      for(int y=(c.y-1)/2;y<=c.y/2;++y) for(int x=(c.x-1)/2;x<=c.x/2;++x) {
        int n=y*width+x;if(used[n])return false;used[n]=true;
      }
    }
    return !picture || (black&&white);
  }
  std::string blank() const {return std::string(edgeCount(),'.');}
  bool canMark(int e,char mark,const std::vector<int16_t>& core) const {
    if(e<0||e>=edgeCount())return false;
    if(mark!='#')return true;
    auto p=edge(e);return core[p.a]<0||core[p.a]!=core[p.b];
  }
  struct State {
    // color: 0 unresolved, 1 valid white region, 2 valid black region.
    std::vector<uint8_t> color;
    std::vector<int16_t> group,owner;
    int closedCells=0,blockedWalls=0,internalWalls=0;
    bool complete=false;
  };
  State analyze(std::string_view marks) const {
    State s;const int n=cells();s.color.resize(n);s.group.resize(n);s.owner.assign(n,-1);
    std::vector<int16_t> parent(n),core=coreOwners(),first(centers.size(),-1);
    std::vector<bool> invalid(n);
    for(int i=0;i<n;++i) parent[i]=static_cast<int16_t>(i);
    auto root=[&](int a){while(parent[a]!=a){parent[a]=parent[parent[a]];a=parent[a];}return a;};
    for(int i=0;i<edgeCount();++i) {
      auto p=edge(i);
      if(marks[i]!='#') parent[root(p.b)]=static_cast<int16_t>(root(p.a));
    }
    for(int i=0;i<n;++i) s.group[i]=static_cast<int16_t>(root(i));
    for(int i=0;i<n;++i) if(core[i]>=0) {
      int g=s.group[i],owner=core[i];
      if(s.owner[g]>=0 && s.owner[g]!=owner)invalid[g]=true;
      s.owner[g]=static_cast<int16_t>(owner);
      if(first[owner]>=0&&first[owner]!=g) {invalid[g]=true;invalid[first[owner]]=true;}
      else first[owner]=static_cast<int16_t>(g);
    }
    for(int i=0;i<edgeCount();++i) if(marks[i]=='#') {
      auto p=edge(i);
      if(!canMark(i,'#',core)){++s.blockedWalls;invalid[s.group[p.a]]=invalid[s.group[p.b]]=true;}
      if(s.group[p.a]==s.group[p.b]){invalid[s.group[p.a]]=true;++s.internalWalls;}
    }
    for(int i=0;i<n;++i) {
      int g=s.group[i],o=s.owner[g];
      if(o<0||invalid[g])continue;
      auto c=centers[o];int x=c.x-1-i%width,y=c.y-1-i/width;
      if(x<0||x>=width||y<0||y>=height||s.group[y*width+x]!=g)invalid[g]=true;
    }
    for(int i=0;i<n;++i) {
      int g=s.group[i],o=s.owner[g];
      if(o<0||invalid[g])continue;
      s.color[i]=centers[o].black?2:1;++s.closedCells;
    }
    s.complete=s.closedCells==n;return s;
  }
  bool validMarks(std::string_view marks,bool completed=false) const {
    return marks.size()==static_cast<size_t>(edgeCount())&&marks.find_first_not_of(".#x")==std::string_view::npos&&(!completed||analyze(marks).complete);
  }
  bool validSolution(std::string_view s) const {return s.find('.')==std::string_view::npos&&validMarks(s,true);}
  // Fixed five-character center encoding using printable ASCII hex pairs:
  // x and y each two hex digits (1..99), followed by the black flag.
  std::string compact() const {
    std::string s;const char* hex="0123456789abcdef";s.reserve(centers.size()*5);
    for(auto c:centers){s+=hex[c.x>>4];s+=hex[c.x&15];s+=hex[c.y>>4];s+=hex[c.y&15];s+=c.black?'1':'0';}
    return s;
  }
  bool restore(int w,int h,bool p,std::string_view s) {
    if(w<1||h<1||w>50||h>50||s.empty()||s.size()%5||s.size()>static_cast<size_t>(w*h*5))return false;
    GalaxyGraph g;g.width=w;g.height=h;g.picture=p;g.centers.reserve(s.size()/5);
    auto digit=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
    for(size_t i=0;i<s.size();i+=5){
      int a=digit(s[i]),b=digit(s[i+1]),c=digit(s[i+2]),d=digit(s[i+3]);
      if(a<0||b<0||c<0||d<0||(s[i+4]!='0'&&s[i+4]!='1'))return false;
      g.centers.push_back({a*16+b,c*16+d,s[i+4]=='1'});
    }
    if(!g.valid())return false;
    *this=std::move(g);return true;
  }
};
}
