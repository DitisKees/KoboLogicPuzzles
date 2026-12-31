#pragma once
#include "PuzzleUi.h"

namespace klp {
// Full traditional triangular grid. Coordinates are zero-based; storage stays
// in canonical category-pair order (the same order used by the server).
struct LogigramGrid {
  int n,k;
  int side() const {return n*(k-1);}
  int rowCategory(int row) const {return row/n;}
  int columnCategory(int col) const {return k-1-col/n;}
  int index(Cell c) const {
    if(c.x<0||c.y<0||c.x>=side()||c.y>=side())return -1;
    const int a=rowCategory(c.y),b=columnCategory(c.x);
    if(a>=b)return -1;
    const int pair=a*(2*k-a-1)/2+b-a-1;
    return pair*n*n+(c.y%n)*n+c.x%n;
  }
  Cell position(int index) const {
    if(index<0||index>=k*(k-1)/2*n*n)return {-1,-1};
    int pair=index/(n*n);
    for(int a=0;a<k-1;++a)for(int b=a+1;b<k;++b)if(pair--==0)
      return {(k-1-b)*n+index%n,a*n+(index%(n*n))/n};
    return {-1,-1};
  }
};
struct LogigramLayout {
  static Rect area(int w,int h,int edgeMargin=0) {
    const auto layout=PuzzleLayout::make(w,h,true,edgeMargin);
    const int left=std::min(w/3,std::max(88,w*28/100)),header=std::min(h*24/100,std::max(85,w*28/100));
    return {layout.board.x+left,layout.board.y+header,layout.board.w-left-2,layout.board.h-header-2};
  }
};
struct LogigramViewport {
  static constexpr int maxZoom=5;
  int zoom=0,firstX=0,firstY=0;
  GridView view(Rect area,int side) const {
    constexpr int factors[]={100,150,225,330,500,700};
    const int fit=std::max(1,std::min({100,area.w/side,area.h/side}));
    const int cell=std::max(1,std::min({area.w,area.h,fit*factors[std::clamp(zoom,0,maxZoom)]/100}));
    const int columns=std::max(1,std::min(side,area.w/cell)),rows=std::max(1,std::min(side,area.h/cell));
    return {{area.x,area.y,columns*cell,rows*cell},cell,columns,rows,
      std::clamp(firstX,0,side-columns),std::clamp(firstY,0,side-rows)};
  }
  void clamp(Rect area,int side) {
    auto v=view(area,side);firstX=v.firstX;firstY=v.firstY;
  }
  void reveal(Rect area,int side,Cell c) {
    auto v=view(area,side);firstX=c.x-v.columns/2;firstY=c.y-v.rows/2;clamp(area,side);
  }
  void zoomBy(Rect area,int side,int delta,bool fit=false,Cell focus={-1,-1}) {
    auto v=view(area,side);
    const Cell center=v.contains(focus)?focus:zoom==0?Cell{v.firstX,v.firstY}:Cell{v.firstX+v.columns/2,v.firstY+v.rows/2};
    zoom=fit?0:std::clamp(zoom+delta,0,maxZoom);
    if(fit){firstX=firstY=0;}else reveal(area,side,center);
  }
  bool pan(Rect area,int side,Point start,Point end,int originX,int originY) {
    auto before=view(area,side);
    auto round=[cell=before.cell](int v){return (v>=0?v+cell/2:v-cell/2)/cell;};
    firstX=originX+round(start.x-end.x);firstY=originY+round(start.y-end.y);clamp(area,side);
    return firstX!=before.firstX||firstY!=before.firstY;
  }
};
}
