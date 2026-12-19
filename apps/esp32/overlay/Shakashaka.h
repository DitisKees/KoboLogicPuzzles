#pragma once
#include "GridMarks.h"
#include <string>
#include <string_view>

namespace klp {
inline bool triangleGame(std::string_view game){return game=="shakashaka";}
inline constexpr std::string_view triangleMarks="x1234.";
inline int triangleValue(char c){auto p=triangleMarks.find(c);return p==std::string_view::npos?-1:static_cast<int>(p);}
inline bool triangle(int n){return n>=1&&n<=4;}
// The server's constraint: at every lattice vertex each uninterrupted
// white angular run is 90, 180 or 360 degrees. Opposite runs may touch.
inline bool validTriangleCorner(const std::array<int,4>& tiles) {
  constexpr int whiteSides[]={15,6,12,9,3,0};
  constexpr int first[]={4,8,1,2},second[]={2,4,8,1};
  int sectors=0;
  for(int q=0;q<4;++q) {
    int w=whiteSides[tiles[q]];
    if(w&first[q])sectors|=1<<(2*q);
    if(w&second[q])sectors|=1<<(2*q+1);
  }
  if(sectors==255)return true;
  for(int start=0;start<8;++start) {
    if(!(sectors&(1<<start))||(sectors&(1<<((start+7)%8))))continue;
    int length=1;while(sectors&(1<<((start+length)%8)))++length;
    if(length!=2&&length!=4)return false;
  }
  return true;
}
inline int triangleCornerKey(const std::array<int,4>& a){return ((a[0]*7+a[1])*7+a[2])*7+a[3];}
inline const std::array<bool,2401>& triangleCornerSupport() {
  // 0 full white, 1..4 triangles, 5 blocked, 6 undecided.
  // Enumerate each valid completed corner once and project its possible
  // partial states. No repeated exponential work while drawing.
  static const auto table=[] {
    std::array<bool,2401> result{};
    for(int a=0;a<6;++a)for(int b=0;b<6;++b)for(int c=0;c<6;++c)for(int d=0;d<6;++d) {
      std::array<int,4> tiles{a,b,c,d};if(!validTriangleCorner(tiles))continue;
      for(int mask=0;mask<16;++mask) {
        auto partial=tiles;bool valid=true;
        for(int q=0;q<4;++q)if(mask&(1<<q)){if(tiles[q]==5){valid=false;break;}partial[q]=6;}
        if(valid)result[triangleCornerKey(partial)]=true;
      }
    }
    return result;
  }();
  return table;
}
struct TriangleGrid {
  int width=0,height=0;
  std::vector<int> clues;
  int cells()const{return width*height;}
  bool valid()const {
    return width>=1&&width<=50&&height>=1&&height<=50&&clues.size()==static_cast<size_t>(cells())&&
      std::find(clues.begin(),clues.end(),-2)!=clues.end()&&std::all_of(clues.begin(),clues.end(),[](int c){return c>=-2&&c<=4;});
  }
  bool playable(int i)const{return i>=0&&i<cells()&&clues[i]==-2;}
  int at(int x,int y)const {return x>=0&&x<width&&y>=0&&y<height?y*width+x:-1;}
  int next(int i,int d)const {
    constexpr int dx[]={0,1,0,-1},dy[]={-1,0,1,0};
    return at(i%width+dx[d],i/width+dy[d]);
  }
  std::string blank()const{return std::string(cells(),'.');}
  struct State {
    bool valid=false,complete=false;
    int conflicts=0,matched=0,required=0,undecided=0;
    std::vector<bool> clueMatched,conflict;
  };
  State analyze(std::string_view marks)const {
    State s;if(!valid()||marks.size()!=static_cast<size_t>(cells()))return s;
    for(int i=0;i<cells();++i)if(triangleValue(marks[i])<0||(!playable(i)&&marks[i]!='.'))return s;
    s.valid=true;s.complete=true;s.conflict.assign(cells(),false);s.clueMatched.assign(cells(),false);
    auto tile=[&](int i){return !playable(i)?5:marks[i]=='.'?6:triangleValue(marks[i]);};
    for(int i=0;i<cells();++i) {
      if(playable(i))s.undecided+=marks[i]=='.';
      if(clues[i]<0)continue;
      ++s.required;int n=0,unknown=0;
      for(int d=0;d<4;++d){int t=tile(next(i,d));n+=triangle(t);unknown+=t==6;}
      if(n==clues[i]){s.clueMatched[i]=true;++s.matched;}
      else s.complete=false;
      if(n>clues[i]||n+unknown<clues[i])s.conflict[i]=true;
    }
    const auto& support=triangleCornerSupport();
    for(int y=0;y<=height;++y)for(int x=0;x<=width;++x) {
      std::array<int,4> indices{at(x-1,y-1),at(x,y-1),at(x,y),at(x-1,y)};
      std::array<int,4> partial{},completed{};
      for(int q=0;q<4;++q){partial[q]=tile(indices[q]);completed[q]=partial[q]==6?0:partial[q];}
      if(!support[triangleCornerKey(partial)])for(int i:indices)if(playable(i))s.conflict[i]=true;
      if(!validTriangleCorner(completed))s.complete=false;
    }
    s.conflicts=static_cast<int>(std::count(s.conflict.begin(),s.conflict.end(),true));
    return s;
  }
  bool validMarks(std::string_view marks,bool completed=false)const{auto s=analyze(marks);return s.valid&&(!completed||s.complete);}
  bool mark(std::string& marks,int i,char c)const {
    if(!playable(i)||triangleValue(c)<0||marks[i]==c)return false;
    marks[i]=c;return true;
  }
  char cycle(char c)const {return c=='.'?'1':c=='4'?'x':c=='x'?'.':static_cast<char>(c+1);}
  int firstError(std::string_view marks,std::string_view solution)const {
    auto s=analyze(marks);if(!s.valid||s.complete)return -1;
    if(validMarks(solution,true))
      for(int i=0;i<cells();++i)if(playable(i)&&marks[i]!='.'&&(marks[i]!='x'?marks[i]!=solution[i]:triangle(triangleValue(solution[i]))))return i;
    for(int i=0;i<cells();++i)if(s.conflict[i])return i;
    return -1;
  }
};
}
