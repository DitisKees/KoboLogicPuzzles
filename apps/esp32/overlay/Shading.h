#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace klp {
enum class ShadeKind { Nurikabe, Tapa, Heyawake };
inline bool shadingGame(std::string_view game) {
  return game=="nurikabe" || game=="tapa" || game=="heyawake";
}
inline bool smallShading(std::string_view game) {return game=="tapa" || game=="heyawake";}
inline ShadeKind shadeKind(std::string_view game) {
  return game=="nurikabe"?ShadeKind::Nurikabe:game=="tapa"?ShadeKind::Tapa:ShadeKind::Heyawake;
}
enum class ShadeState : uint8_t { Open, Matched, Conflict };
struct ShadeAnalysis {
  std::vector<ShadeState> state;
  int conflicts=0;
  bool solved=false;
};
struct ShadeGrid {
  int width=0,height=0;
  ShadeKind kind=ShadeKind::Nurikabe;
  std::vector<int> clues;
  int size() const {return width*height;}
  int at(int x,int y) const {return x>=0&&x<width&&y>=0&&y<height?y*width+x:-1;}
  int next(int i,int dir) const {
    constexpr int dx[]={0,1,0,-1},dy[]={-1,0,1,0};
    return at(i%width+dx[dir],i/width+dy[dir]);
  }
  std::array<int,8> ring(int i) const {
    constexpr int dx[]={-1,0,1,1,1,0,-1,-1},dy[]={-1,-1,-1,0,1,1,1,0};
    std::array<int,8> out{};
    for(int k=0;k<8;++k)out[k]=at(i%width+dx[k],i/width+dy[k]);
    return out;
  }
  int room(int i) const {return clues[i]/1000;}
  int roomClue(int i) const {return clues[i]%1000-1;}
  bool locked(int i) const {
    return kind==ShadeKind::Nurikabe?clues[i]>0:kind==ShadeKind::Tapa&&clues[i]>=0;
  }
  bool roomLabel(int i) const {
    return (next(i,0)<0||room(next(i,0))!=room(i))&&(next(i,3)<0||room(next(i,3))!=room(i));
  }
  static int runs(unsigned mask) {
    if(mask==255)return 8;
    unsigned start=0;while(mask&(1u<<start))++start;
    std::array<int,4> lengths{};int n=0,len=0;
    for(unsigned k=1;k<=8;++k) {
      if(mask&(1u<<((start+k)%8)))++len;
      else if(len){lengths[n++]=len;len=0;}
    }
    std::sort(lengths.begin(),lengths.end(),[](int a,int b){return a>b;});
    int code=0;for(int v:lengths)if(v)code=code*10+v;return code;
  }
  static const std::array<int,256>& patterns() {
    static const auto values=[](){std::array<int,256> a{};for(unsigned i=0;i<256;++i)a[i]=runs(i);return a;}();
    return values;
  }
  bool valid() const {
    const int limit=kind==ShadeKind::Nurikabe?50:12,minimum=kind==ShadeKind::Nurikabe?1:2;
    if(width<minimum||height<minimum||width>limit||height>limit||clues.size()!=static_cast<size_t>(size()))return false;
    if(kind==ShadeKind::Nurikabe) {
      int total=0;for(int c:clues){if(c<0||c>size())return false;total+=c;}
      return total>0&&total<size();
    }
    if(kind==ShadeKind::Tapa) {
      bool blank=false;
      for(int c:clues) {
        if(c==-1)blank=true;
        else if(std::find(patterns().begin(),patterns().end(),c)==patterns().end())return false;
      }
      return blank;
    }
    struct Room {int count=0,x0=50,y0=50,x1=-1,y1=-1,clue=-2;};
    std::vector<Room> rooms(size());
    for(int i=0;i<size();++i) {
      if(clues[i]<0||clues[i]>=size()*1000)return false;
      auto& r=rooms[room(i)];const int x=i%width,y=i/width,c=roomClue(i);
      if(r.count && r.clue!=c)return false;
      ++r.count;r.clue=c;r.x0=std::min(r.x0,x);r.x1=std::max(r.x1,x);r.y0=std::min(r.y0,y);r.y1=std::max(r.y1,y);
    }
    for(const auto& r:rooms)if(r.count&&(r.count!=(r.x1-r.x0+1)*(r.y1-r.y0+1)||r.clue>r.count))return false;
    return true;
  }
  std::string blank() const {
    std::string marks(size(),'.');
    if(kind==ShadeKind::Nurikabe)for(int i=0;i<size();++i)if(locked(i))marks[i]='x';
    return marks;
  }
  bool validMarks(std::string_view marks,bool complete=false) const {
    if(marks.size()!=clues.size()||marks.find_first_not_of("#x.")!=std::string_view::npos)return false;
    for(int i=0;i<size();++i)if(locked(i)&&marks[i]!=(kind==ShadeKind::Nurikabe?'x':'.'))return false;
    return !complete||analyze(marks).solved;
  }
  // One flood fill per component. Unknown cells are permitted in reachability
  // checks but never counted as explicitly white in Nurikabe.
  template<class Predicate>
  std::vector<int> flood(int start,std::vector<uint8_t>& seen,Predicate allowed) const {
    std::vector<int> q{start};seen[start]=1;
    for(size_t p=0;p<q.size();++p)for(int d=0;d<4;++d) {
      int j=next(q[p],d);
      if(j>=0&&!seen[j]&&allowed(j)){seen[j]=1;q.push_back(j);}
    }
    return q;
  }
  ShadeAnalysis analyze(std::string_view marks) const {
    ShadeAnalysis result;auto& state=result.state;state.assign(size(),ShadeState::Open);
    auto conflict=[&](int i){state[i]=ShadeState::Conflict;};
    auto matched=[&](int i){if(state[i]!=ShadeState::Conflict)state[i]=ShadeState::Matched;};
    bool complete=true;
    auto black=[&](int i){return marks[i]=='#';};
    auto connected=[&](char selected,bool final) {
      auto chosen=[&](int i){return selected=='#'?black(i):(final? !black(i):marks[i]=='x');};
      auto allowed=[&](int i){return final?chosen(i):selected=='#'?marks[i]!='x'&&!locked(i):!black(i);};
      int first=-1;for(int i=0;i<size();++i)if(chosen(i)){first=i;break;}
      if(first<0)return false;
      std::vector<uint8_t> seen(size());flood(first,seen,allowed);
      bool ok=true;for(int i=0;i<size();++i)if(chosen(i)&&!seen[i]){ok=false;if(!final)conflict(i);}
      return ok;
    };
    if(kind!=ShadeKind::Heyawake) {
      for(int i=0;i<size();++i)if(i%width+1<width&&i/width+1<height&&black(i)&&black(i+1)&&black(i+width)&&black(i+width+1)) {
        conflict(i);conflict(i+1);conflict(i+width);conflict(i+width+1);
      }
      connected('#',false);
      complete=connected('#',true);
    }
    if(kind==ShadeKind::Nurikabe) {
      std::vector<uint8_t> seen(size());
      for(int i=0;i<size();++i) {
        if(marks[i]=='.'){complete=false;continue;}
        if(marks[i]!='x'||seen[i])continue;
        auto component=flood(i,seen,[&](int j){return marks[j]=='x';});
        int count=0,area=0;bool open=false;
        for(int j:component) {
          if(clues[j]>0){++count;area=clues[j];}
          for(int d=0;d<4;++d){int k=next(j,d);if(k>=0&&marks[k]=='.')open=true;}
        }
        bool done=count==1&&static_cast<int>(component.size())==area;
        if(!done)complete=false;
        if(count>1||(count==1&&static_cast<int>(component.size())>area)||(!open&&!done))for(int j:component)conflict(j);
        else if(done)for(int j:component)matched(j);
      }
    } else if(kind==ShadeKind::Tapa) {
      for(int i=0;i<size();++i)if(locked(i)) {
        unsigned fixed=0,available=0;auto neighbors=ring(i);
        for(unsigned k=0;k<8;++k){int j=neighbors[k];if(j>=0&&!locked(j)){if(black(j))fixed|=1u<<k;if(marks[j]!='x')available|=1u<<k;}}
        const bool done=patterns()[fixed]==clues[i];bool feasible=false;
        for(unsigned m=available;;m=(m-1)&available) {
          if((m&fixed)==fixed&&patterns()[m]==clues[i]){feasible=true;break;}
          if(!m)break;
        }
        if(!done)complete=false;
        if(!feasible)conflict(i);else if(done)matched(i);
      }
    } else {
      std::vector<int> counts(size()),unknown(size());
      for(int i=0;i<size();++i) {
        counts[room(i)]+=black(i);unknown[room(i)]+=marks[i]=='.';
        if(black(i))for(int d:{1,2}){int j=next(i,d);if(j>=0&&black(j)){conflict(i);conflict(j);}}
      }
      for(int i=0;i<size();++i) {
        int c=roomClue(i),n=counts[room(i)];
        if(c>=0) {
          if(n!=c)complete=false;
          if(n>c||n+unknown[room(i)]<c)conflict(i);
          else if(n==c)matched(i);
        }
      }
      // Scan runs once per line, counting crossed room boundaries.
      for(int dir:{1,2})for(int start=0;start<size();++start) {
        if(next(start,(dir+2)%4)>=0)continue;
        int previous=-1,rooms=0,explicitRooms=0,whiteStart=-1;
        for(int i=start;i>=0;i=next(i,dir)) {
          if(black(i)){previous=-1;rooms=explicitRooms=0;whiteStart=-1;continue;}
          bool boundary=previous<0||room(previous)!=room(i);
          if(boundary)++rooms;
          if(rooms>=3)complete=false;
          if(marks[i]!='x'){explicitRooms=0;whiteStart=-1;}
          else {
            if(whiteStart<0){whiteStart=i;explicitRooms=1;}else if(boundary)++explicitRooms;
            if(explicitRooms>=3)for(int j=whiteStart;;j=next(j,dir)){conflict(j);if(j==i)break;}
          }
          previous=i;
        }
      }
      connected('x',false);
      if(!connected('x',true))complete=false;
    }
    result.conflicts=static_cast<int>(std::count(state.begin(),state.end(),ShadeState::Conflict));
    result.solved=complete&&!result.conflicts;return result;
  }
};
}
