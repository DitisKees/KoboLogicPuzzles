#pragma once
#include "Hashi.h"
#include "PuzzleUi.h"

namespace klp {
// Snap a physical finger to the nearest visible island. On dense boards,
// exact cells take priority; ambiguous equal-distance touches do not edit.
inline int swipeIsland(const HashiGraph& graph,const GridView& view,Point p) {
  Cell c;
  if(!view.hit(p,c))return -1;
  int best=-1, distance=0;bool tied=false;
  const int radius=std::max(view.cell/2+2,std::min(22,view.cell));
  for(size_t i=0;i<graph.islands.size();++i) {
    auto cell=graph.islands[i].cell();
    if(!view.contains(cell))continue;
    if(cell==c)return static_cast<int>(i);
    auto center=view.cellRect(cell).center();
    const int dx=p.x-center.x,dy=p.y-center.y,d=dx*dx+dy*dy;
    if(d>radius*radius)continue;
    if(best<0||d<distance){best=static_cast<int>(i);distance=d;tied=false;}
    else if(d==distance)tied=true;
  }
  return tied?-1:best;
}
inline int hashiSwipeEdge(const HashiGraph& graph,const GridView& view,Point start,Point end) {
  if(!view.bounds.contains(end))return -1;
  const int from=swipeIsland(graph,view,start);
  if(from<0)return -1;
  const int to=swipeIsland(graph,view,end);
  const auto dx=end.x-start.x,dy=end.y-start.y;
  if(std::max(std::abs(dx),std::abs(dy))<std::max(5,view.cell/3))return -1;
  if(to>=0&&to!=from)return graph.edgeBetween(from,to);
  if(std::max(std::abs(dx),std::abs(dy))<std::max(14,view.cell/2))return -1;
  // A4 may stop reporting the finger slightly before it reaches the island.
  // Accept a clear axial swipe starting on an island toward its immediate
  // neighbor, but never skip another island or cross axes.
  const bool horizontal=std::abs(dx)>std::abs(dy);
  if(std::max(std::abs(dx),std::abs(dy))<2*std::min(std::abs(dx),std::abs(dy)))return -1;
  const auto a=view.cellRect(graph.islands[from].cell()).center();
  for(size_t i=0;i<graph.edges.size();++i){
    const auto e=graph.edges[i];
    int other=e.first==from?e.second:e.second==from?e.first:-1;
    if(other<0||!view.contains(graph.islands[other].cell()))continue;
    const auto b=view.cellRect(graph.islands[other].cell()).center();
    const int span=horizontal?b.x-a.x:b.y-a.y;
    const int delta=horizontal?end.x-a.x:end.y-a.y;
    const int transverse=horizontal?end.y-a.y:end.x-a.x;
    if((horizontal?a.y==b.y:a.x==b.x)&&span!=0&&
       ((span>0)==(delta>0))&&std::abs(transverse)<=std::max(7,view.cell/2)&&
       std::abs(delta)>=std::max(10,view.cell/3)&&std::abs(delta)<=std::abs(span)+view.cell/2)
      return static_cast<int>(i);
  }
  return -1;
}
}
