#pragma once
#include "GridMarks.h"
#include <string>
#include <string_view>

namespace klp {
inline bool regionGame(std::string_view game){return game=="shikaku"||game=="fillomino";}
inline constexpr std::string_view regionAlphabet=".123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
inline constexpr size_t maxRegionMarks=50*50*12,maxRegionRecordBytes=80000,maxRegionDefinitionBytes=120000;
inline int regionValue(char c){auto p=regionAlphabet.find(c);return p==std::string_view::npos?-1:static_cast<int>(p);}
struct RegionRect {
  int top,left,bottom,right;
  int area()const{return (bottom-top+1)*(right-left+1);}
  int first(int width)const{return top*width+left;}
  bool operator==(const RegionRect& r)const{return top==r.top&&left==r.left&&bottom==r.bottom&&right==r.right;}
};
struct RegionGrid {
  int width=0,height=0;
  bool fillomino=false;
  std::vector<int> clues;
  int cells()const{return width*height;}
  bool valid()const {
    if(width<1||height<1||width>50||height>50||clues.size()!=static_cast<size_t>(cells()))return false;
    if(fillomino&&(width<2||height<2||width>12||height>12||cells()>=static_cast<int>(regionAlphabet.size())))return false;
    int sum=0;for(int n:clues){if(n<0||n>cells())return false;sum+=n;}
    return fillomino||sum==cells();
  }
  std::string blank()const {
    if(!fillomino)return {};
    std::string marks;for(int n:clues)marks+=regionAlphabet[n];return marks;
  }
  int neighbor(int i,int d)const {
    int x=i%width,y=i/width;
    if(d==0)--y;else if(d==1)++x;else if(d==2)++y;else --x;
    return x>=0&&x<width&&y>=0&&y<height?y*width+x:-1;
  }
  std::string encode(const std::vector<RegionRect>& rectangles)const {
    std::string s;for(auto r:rectangles){if(!s.empty())s+=';';s+=std::to_string(r.top)+","+std::to_string(r.left)+","+std::to_string(r.bottom)+","+std::to_string(r.right);}return s;
  }
  struct State {
    bool complete=false,valid=false;
    int covered=0,correct=0,conflicts=0;
    std::vector<int> owner;
    std::vector<bool> matched,conflict;
    std::vector<RegionRect> rectangles;
  };
  State analyze(std::string_view marks)const {
    State s;if(!valid())return s;
    s.owner.assign(cells(),-1);s.matched.assign(cells(),false);s.conflict.assign(cells(),false);
    if(fillomino) {
      if(marks.size()!=static_cast<size_t>(cells()))return s;
      for(int i=0;i<cells();++i){int n=regionValue(marks[i]);if(n<0||n>cells()||(clues[i]&&n!=clues[i]))return s;}
      int group=0;std::vector<int> members;members.reserve(cells());
      for(int i=0;i<cells();++i) {
        int n=regionValue(marks[i]);if(!n||s.owner[i]>=0)continue;
        members.clear();members.push_back(i);s.owner[i]=group++;
        bool open=false;
        for(size_t p=0;p<members.size();++p)for(int d=0;d<4;++d) {
          int j=neighbor(members[p],d);if(j<0)continue;
          if(marks[j]=='.')open=true;
          if(marks[j]==marks[i]&&s.owner[j]<0){s.owner[j]=s.owner[i];members.push_back(j);}
        }
        int count=static_cast<int>(members.size());bool match=count==n,bad=count>n||(!open&&count<n);
        s.covered+=count;if(match)s.correct+=count;if(bad)s.conflicts+=count;
        for(int j:members){s.matched[j]=match;s.conflict[j]=bad;}
      }
    } else {
      if(marks.size()>static_cast<size_t>(cells())*12)return s;
      size_t pos=0;int previous=-1;
      auto read=[&](int& n,char delimiter) {
        size_t start=pos;n=0;
        while(pos<marks.size()&&marks[pos]>='0'&&marks[pos]<='9'){
          if(pos-start>=2)return false;
          n=n*10+marks[pos++]-'0';
        }
        if(pos==start||(pos-start>1&&marks[start]=='0'))return false;
        if(delimiter==';'&&pos==marks.size())return true;
        if(pos==marks.size()||marks[pos++]!=delimiter)return false;
        return delimiter!=';'||pos<marks.size();
      };
      while(pos<marks.size()) {
        RegionRect r{};
        if(!read(r.top,',')||!read(r.left,',')||!read(r.bottom,',')||!read(r.right,';')||
           r.top>r.bottom||r.left>r.right||r.bottom>=height||r.right>=width||r.first(width)<=previous)return s;
        previous=r.first(width);int count=0,value=0,group=static_cast<int>(s.rectangles.size());
        for(int y=r.top;y<=r.bottom;++y)for(int x=r.left;x<=r.right;++x){
          int i=y*width+x;if(s.owner[i]>=0)return s;s.owner[i]=group;
          if(clues[i]){++count;value=clues[i];}
        }
        bool match=count==1&&value==r.area();s.covered+=r.area();if(match)s.correct+=r.area();else s.conflicts+=r.area();
        for(int y=r.top;y<=r.bottom;++y)for(int x=r.left;x<=r.right;++x){int i=y*width+x;s.matched[i]=match;s.conflict[i]=!match;}
        s.rectangles.push_back(r);
      }
    }
    s.valid=true;s.complete=s.correct==cells();return s;
  }
  bool validMarks(std::string_view marks,bool completed=false)const {auto s=analyze(marks);return s.valid&&(!completed||s.complete);}
  bool number(std::string& marks,int i,int value)const {
    if(!fillomino||i<0||i>=cells()||clues[i]||value<0||value>cells()||marks[i]==regionAlphabet[value])return false;
    marks[i]=regionAlphabet[value];return true;
  }
  bool rectangle(std::string& marks,int a,int b,bool erase=false)const {
    if(fillomino||a<0||a>=cells()||b<0||b>=cells())return false;
    auto s=analyze(marks);if(!s.valid)return false;
    int previous=s.owner[a];
    if(erase&&previous<0)return false;
    if(previous>=0)s.rectangles.erase(s.rectangles.begin()+previous);
    if(!erase) {
      RegionRect r{std::min(a/width,b/width),std::min(a%width,b%width),std::max(a/width,b/width),std::max(a%width,b%width)};
      for(int y=r.top;y<=r.bottom;++y)for(int x=r.left;x<=r.right;++x){int owner=s.owner[y*width+x];if(owner>=0&&owner!=previous)return false;}
      s.rectangles.push_back(r);
    }
    std::sort(s.rectangles.begin(),s.rectangles.end(),[&](auto x,auto y){return x.first(width)<y.first(width);});
    auto next=encode(s.rectangles);if(next==marks)return false;marks=std::move(next);return true;
  }
  int firstError(std::string_view marks,std::string_view solution)const {
    auto s=analyze(marks);if(!s.valid||s.complete)return -1;
    auto expected=analyze(solution);
    if(expected.complete) {
      if(fillomino){for(int i=0;i<cells();++i)if(marks[i]!='.'&&marks[i]!=solution[i])return i;}
      else for(auto r:s.rectangles){int i=r.first(width);if(!(r==expected.rectangles[expected.owner[i]]))return i;}
    }
    for(int i=0;i<cells();++i)if(s.conflict[i])return i;
    return -1;
  }
};
}
