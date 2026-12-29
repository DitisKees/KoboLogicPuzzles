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
inline int flickDistance(Point start,Point end) {
  return std::max(std::abs(end.x-start.x),std::abs(end.y-start.y));
}
// Deliberate directional gestures need not leave the starting island. Keep
// the threshold in physical pixels, not a large fraction of a zoomed cell.
inline int flickThreshold(const GridView& view) {return std::clamp(view.cell/4,8,12);}
enum class HashiFlickKind { Tap, Edge, NoIsland, Diagonal, NoNeighbor };
struct HashiFlickResult {HashiFlickKind kind=HashiFlickKind::Tap;int edge=-1;};
inline HashiFlickResult hashiFlick(const HashiGraph& graph,const GridView& view,Point start,Point end) {
  const int dx=end.x-start.x,dy=end.y-start.y,ax=std::abs(dx),ay=std::abs(dy);
  const int major=std::max(ax,ay),minor=std::min(ax,ay),threshold=flickThreshold(view);
  if(major<threshold)return {};
  const int from=swipeIsland(graph,view,start);
  if(from<0)return {HashiFlickKind::NoIsland};
  // Require a distinctly axial direction even when the flick overshoots.
  // An approximately diagonal finger roll must not edit another bridge.
  if(major<=2*minor)
    return {HashiFlickKind::Diagonal};
  const bool horizontal=ax>ay;
  const auto a=graph.islands[from].cell();
  for(size_t i=0;i<graph.edges.size();++i){
    const auto e=graph.edges[i];
    int other=e.first==from?e.second:e.second==from?e.first:-1;
    if(other<0)continue;
    const auto b=graph.islands[other].cell();
    const int span=horizontal?b.x-a.x:b.y-a.y;
    if((horizontal?a.y==b.y:a.x==b.x)&&span!=0&&((span>0)==((horizontal?dx:dy)>0))) {
      // Canonical Hashi edges connect only immediate neighbors. Neither a
      // short flick nor an overshoot can skip one or select a different row.
      if(!view.contains(b))return {HashiFlickKind::NoNeighbor};
      return {HashiFlickKind::Edge,static_cast<int>(i)};
    }
  }
  return {HashiFlickKind::NoNeighbor};
}
inline int hashiSwipeEdge(const HashiGraph& graph,const GridView& view,Point start,Point end) {
  return hashiFlick(graph,view,start,end).edge;
}
// The A4 controller's last sample can drift or retreat as the finger lifts.
// Track the largest movement during the entire contact, including movement
// within the same island. Only a verified single-contact release can use it.
struct HashiTouchMotion : TouchMotion {
  Point peak{};
  void begin(Point point,Cell c,const GridView& view) {
    TouchMotion::begin(point,c,view);peak=point;
  }
  bool move(Point point) {
    if(flickDistance(start,point)>flickDistance(start,peak))peak=point;
    return TouchMotion::move(point);
  }
  HashiFlickResult flick(const HashiGraph& graph,const GridView& view,Point down,Point up) const {
    // A missed press still has the SDK's raw release pair. Never use a peak
    // from an earlier contact with a different down sample.
    if(active && start.x==down.x && start.y==down.y && flickDistance(down,peak)>flickDistance(down,up))up=peak;
    return hashiFlick(graph,view,down,up);
  }
  void reset(){*this={};}
};
}
