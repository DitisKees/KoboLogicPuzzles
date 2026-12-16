#pragma once
#include "Galaxies.h"
#include "LoopView.h"

namespace klp {
// Grid coordinates are half-cell units, matching the API's centers.
inline int galaxyCell(const GalaxyGraph& g,const LoopView& v,Point p) {
  if(!v.area.contains(p))return -1;
  auto q=v.world(p);
  if(q.x<0||q.y<0||q.x>=2*g.width||q.y>=2*g.height)return -1;
  return static_cast<int>(q.y/2)*g.width+static_cast<int>(q.x/2);
}
inline int galaxyHit(const GalaxyGraph& g,const LoopView& v,Point p) {
  if(galaxyCell(g,v,p)<0)return -1;
  auto q=v.world(p);double x=q.x/2,y=q.y/2;
  int row=static_cast<int>(std::lround(y)),col=static_cast<int>(std::lround(x));
  double dx=std::abs(x-col),dy=std::abs(y-row),radius=std::min(.29,10.0/(2*v.scale));
  bool horizontal=row>0&&row<g.height&&dy<=radius;
  bool vertical=col>0&&col<g.width&&dx<=radius;
  if(horizontal&&vertical) {
    // At a precise intersection there is no unique edge to edit.
    if(std::abs(dx-dy)*2*v.scale<2)return -1;
    horizontal=dy<dx;vertical=!horizontal;
  }
  if(horizontal)return g.horizontal(row,static_cast<int>(x));
  if(vertical)return g.vertical(static_cast<int>(y),col);
  return -1;
}
}
