#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace klp {
inline bool cellLoopGame(std::string_view game){return game=="masyu"||game=="yajilin";}
inline constexpr char cellLoopHex[]="0123456789abcdef";
inline int cellLoopValue(char c) {
  if(c=='.'||c=='x')return 0;
  if(c=='#')return 16;
  if(c>='1'&&c<='9')return c-'0';
  if(c>='a'&&c<='f')return c-'a'+10;
  return -1;
}
inline int cellLoopDegree(int mask){int n=0;for(int d=0;d<4;++d)n+=(mask>>d)&1;return n;}
inline bool cellLoopStraight(int v){return v==5||v==10;}
inline std::string cellLoopLabel(int rank) {
  std::string s;for(++rank;rank>0;rank=(rank-1)/26)s.insert(s.begin(),static_cast<char>('A'+(rank-1)%26));return s;
}
struct CellLoopGraph {
  int width=0,height=0;
  bool yajilin=false;
  std::vector<int> clues;
  int cells()const{return width*height;}
  int neighbor(int i,int d)const {
    if(i<0||i>=cells())return -1;
    switch(d) {
      case 0:return i>=width?i-width:-1;
      case 1:return i%width+1<width?i+1:-1;
      case 2:return i+width<cells()?i+width:-1;
      case 3:return i%width>0?i-1:-1;
      default:return -1;
    }
  }
  int direction(int a,int b)const {for(int d=0;d<4;++d)if(b>=0&&neighbor(a,d)==b)return d;return -1;}
  bool locked(int i)const{return yajilin&&clues[i]>=0;}
  bool valid()const {
    if(width<2||height<2||width>12||height>12||clues.size()!=static_cast<size_t>(cells()))return false;
    bool playable=false;
    for(int c:clues) {
      if(yajilin){if(c< -1||c>=400||(c>=0&&c%100>12))return false;playable|=c==-1;}
      else {if(c<0||c>2)return false;playable|=c>0;}
    }
    return playable;
  }
  std::string blank()const{return std::string(cells(),'.');}
  // The server intentionally accepts imperfect partial masks (even one-sided
  // edges and three-way junctions). Keep them intact on download, highlight
  // the fault, and allow clearing them. Local edits always maintain both ends.
  bool validMarks(std::string_view marks,bool completed=false)const {
    if(marks.size()!=clues.size())return false;
    for(int i=0;i<cells();++i) {
      int v=cellLoopValue(marks[i]);
      if(v<0||(!yajilin&&v==16)||(locked(i)&&marks[i]!='.'))return false;
    }
    return !completed||analyze(marks).complete;
  }
  enum class ClueState:uint8_t{Open,Matched,Conflict};
  struct Group{std::vector<int16_t> members;std::vector<int16_t> ends;bool closed=false;int rank=0;};
  struct State{
    std::vector<ClueState> clues;
    std::vector<int16_t> owner;
    std::vector<uint8_t> conflict;
    std::vector<Group> groups;
    int conflicts=0,open=0,matched=0,required=0,closed=0;
    bool complete=false;
  };
  State analyze(std::string_view marks)const {
    State s;int n=cells();s.clues.assign(n,ClueState::Open);s.owner.assign(n,-1);s.conflict.assign(n,0);
    std::vector<int> values(n);
    for(int i=0;i<n;++i)values[i]=cellLoopValue(marks[i]);
    auto fault=[&](int i){s.conflict[i]=1;};
    auto clueFault=[&](int i){s.clues[i]=ClueState::Conflict;fault(i);};
    auto match=[&](int i){s.clues[i]=ClueState::Matched;++s.matched;};
    auto reciprocal=[&](int i,int d){int j=neighbor(i,d);return j>=0&&(values[j]&(1<<((d+2)%4)))!=0;};
    bool complete=true;
    for(int i=0;i<n;++i) {
      const int v=values[i],degree=cellLoopDegree(v);
      if(v>0&&v<16) {
        if(degree!=2)complete=false;
        if(degree>2)fault(i);
        for(int d=0;d<4;++d)if(v&(1<<d)) {
          if(!reciprocal(i,d)){fault(i);complete=false;}
        }
      }
      if(yajilin) {
        if(locked(i)) {
          ++s.required;int filled=0,possible=0;
          for(int j=neighbor(i,clues[i]/100);j>=0;j=neighbor(j,clues[i]/100)) {
            if(locked(j))continue;
            filled+=values[j]==16;possible+=marks[j]=='.';
          }
          if(filled!=clues[i]%100)complete=false;
          if(filled>clues[i]%100||filled+possible<clues[i]%100)clueFault(i);
          else if(filled==clues[i]%100)match(i);
        } else if(v==16) {
          for(int d:{1,2}){int j=neighbor(i,d);if(j>=0&&values[j]==16){fault(i);fault(j);complete=false;}}
        } else if(v==0){++s.open;complete=false;}
      } else if(clues[i]) {
        ++s.required;
        bool satisfied=false,invalid=marks[i]=='x';
        if(degree==2) {
          if(clues[i]==1) {
            if(!cellLoopStraight(v))invalid=true;
            else {
              int finished=0,turns=0;
              for(int d=0;d<4;++d)if(v&(1<<d)) {
                int j=neighbor(i,d);if(j<0||!reciprocal(i,d)){invalid=true;continue;}
                if(cellLoopDegree(values[j])==2){++finished;if(!cellLoopStraight(values[j]))++turns;}
              }
              if(finished==2&&!turns)invalid=true;
              satisfied=turns>0&&!invalid;
            }
          } else {
            if(cellLoopStraight(v))invalid=true;
            else {
              int straight=0;
              for(int d=0;d<4;++d)if(v&(1<<d)) {
                int j=neighbor(i,d);if(j<0||!reciprocal(i,d)){invalid=true;continue;}
                if(cellLoopDegree(values[j])==2) {
                  if(cellLoopStraight(values[j]))++straight;else invalid=true;
                }
              }
              satisfied=straight==2&&!invalid;
            }
          }
        } else if(degree>2)invalid=true;
        if(invalid)clueFault(i);else if(satisfied)match(i);
        if(!satisfied)complete=false;
      }
    }
    // Only reciprocal edges belong to the same component. Rank longest
    // components first, with row-major start as deterministic tie breaker.
    for(int i=0;i<n;++i)if(values[i]>0&&values[i]<16&&s.owner[i]<0) {
      Group group;group.members.push_back(static_cast<int16_t>(i));s.owner[i]=static_cast<int16_t>(s.groups.size());group.closed=true;
      for(size_t p=0;p<group.members.size();++p) {
        int j=group.members[p],dcount=0;
        for(int d=0;d<4;++d)if((values[j]&(1<<d))&&reciprocal(j,d)) {
          ++dcount;int k=neighbor(j,d);
          if(s.owner[k]<0){s.owner[k]=s.owner[i];group.members.push_back(static_cast<int16_t>(k));}
        }
        if(dcount!=2){group.closed=false;if(dcount<=1)group.ends.push_back(static_cast<int16_t>(j));}
      }
      if(group.closed)++s.closed;
      s.groups.push_back(std::move(group));
    }
    std::vector<int> order;for(size_t i=0;i<s.groups.size();++i)order.push_back(static_cast<int>(i));
    std::sort(order.begin(),order.end(),[&](int a,int b){auto as=s.groups[a].members.size(),bs=s.groups[b].members.size();return as==bs?a<b:as>bs;});
    for(size_t i=0;i<order.size();++i)s.groups[order[i]].rank=static_cast<int>(i);
    // A closed component cannot be extended without undoing an edge. Mark
    // it if it leaves any required pearl/cell or other component outside.
    if(s.closed) {
      bool requiredOutside=false;
      for(int i=0;i<n;++i)if(s.owner[i]<0&&!yajilin&&clues[i]>0)requiredOutside=true;
      if(s.groups.size()>1||requiredOutside)
        for(const auto& group:s.groups)if(group.closed)for(int i:group.members)fault(i);
    }
    s.conflicts=static_cast<int>(std::count(s.conflict.begin(),s.conflict.end(),uint8_t{1}));
    s.complete=complete&&!s.conflicts&&s.groups.size()==1&&s.closed==1;
    return s;
  }
  int firstError(std::string_view marks,std::string_view solution)const {
    if(marks.size()!=solution.size())return -1;
    for(int i=0;i<cells();++i) {
      int v=cellLoopValue(marks[i]),wanted=cellLoopValue(solution[i]);
      if((v==16&&wanted!=16)||(v>0&&v<16&&(v&wanted)!=v)||(marks[i]=='x'&&wanted!=0))return i;
    }
    return -1;
  }
  bool edgePresent(std::string_view marks,int a,int b)const {
    int d=direction(a,b);return d>=0&&(cellLoopValue(marks[a])&(1<<d))&&(cellLoopValue(marks[b])&(1<<((d+2)%4)));
  }
  bool editEdge(std::string& marks,int a,int b,bool add)const {
    int d=direction(a,b);if(d<0||locked(a)||locked(b))return false;
    int u=cellLoopValue(marks[a]),v=cellLoopValue(marks[b]),bit=1<<d,op=1<<((d+2)%4);
    if(u<0||u==16||v<0||v==16)return false;
    int nu=add?u|bit:u&~bit,nv=add?v|op:v&~op;
    if(add&&(marks[a]=='x'||marks[b]=='x'||cellLoopDegree(nu)>2||cellLoopDegree(nv)>2))return false;
    if(nu==u&&nv==v)return false;
    if(nu!=u)marks[a]=nu?cellLoopHex[nu]:'.';
    if(nv!=v)marks[b]=nv?cellLoopHex[nv]:'.';
    return true;
  }
  bool toggleEdge(std::string& marks,int a,int b)const {return editEdge(marks,a,b,!edgePresent(marks,a,b));}
  bool clearCell(std::string& marks,int i)const {
    if(i<0||i>=cells()||locked(i))return false;
    bool changed=marks[i]!='.';marks[i]='.';
    // Also remove any remotely imported one-sided incoming edges.
    for(int d=0;d<4;++d) {
      int j=neighbor(i,d);if(j<0||locked(j))continue;
      int old=cellLoopValue(marks[j]),bit=1<<((d+2)%4);
      if(old>0&&old<16&&(old&bit)){int v=old&~bit;marks[j]=v?cellLoopHex[v]:'.';changed=true;}
    }
    return changed;
  }
  bool markCell(std::string& marks,int i)const {
    if(i<0||i>=cells()||locked(i)||(!yajilin&&clues[i])||(marks[i]!='.'&&marks[i]!='x'&&marks[i]!='#'))return false;
    // Do not conceal a malformed incoming half edge; Clear repairs it first.
    for(int d=0;d<4;++d){int j=neighbor(i,d);if(j>=0&&(cellLoopValue(marks[j])&(1<<((d+2)%4))))return false;}
    char target=yajilin?'#':'x';marks[i]=marks[i]==target?'.':target;return true;
  }
};
}
