#pragma once
#include "Loop.h"
#include "PuzzleUi.h"

namespace klp {
struct RealPoint {double x=0,y=0;};
// Keep irregular-grid guides legible, with visibly heavier walls and crosses.
struct LoopStrokeStyle {
  int guide,wall,dot,crossRadius,crossStroke;
  static LoopStrokeStyle forPitch(double pitch,bool miniature=false) {
    const int guide=pitch>=16?2:1;
    return {guide,miniature?2:std::max(guide+3,std::min(9,static_cast<int>(pitch/8))),
      std::clamp(static_cast<int>(pitch/14),2,4),
      std::clamp(static_cast<int>(pitch/6),5,9),
      std::clamp(static_cast<int>(pitch/18),2,3)};
  }
};
// Fulfilled clues recede behind the still-actionable numbers. Keep a little
// more ink on tiny glyphs where removing half the pixels would be illegible.
inline int loopClueInk(uint8_t state,int glyphHeight) {return state==1?(glyphHeight<10?3:2):4;}
struct LoopCrossGeometry {
  RealPoint center,unit;
  double radius=0,gap=0;
  int stroke=1;
  static LoopCrossGeometry make(RealPoint a,RealPoint b,const LoopStrokeStyle& style) {
    const double dx=b.x-a.x,dy=b.y-a.y,length=std::hypot(dx,dy);
    if(length<=0) return {};
    // Short sides of irregular polygons need smaller marks than the median
    // edge pitch suggests. Leave both ends of the guide intact.
    const double radius=std::min(static_cast<double>(style.crossRadius),length/4);
    const int stroke=std::clamp(static_cast<int>(length/6),1,style.crossStroke);
    return {{(a.x+b.x)/2,(a.y+b.y)/2},{dx/length,dy/length},
      radius,std::min(length*.45,radius+stroke+1),stroke};
  }
};
struct LoopView {
  Rect area;double x=0,y=0,scale=1;
  RealPoint screen(LoopPoint p) const{return {x+p.x*scale,y+p.y*scale};}
  RealPoint world(Point p) const{return {(p.x-x)/scale,(p.y-y)/scale};}
  // Liang-Barsky clipping, before rounding to pixels. Never pass an
  // off-screen endpoint (even of a diagonal) to the firmware renderer.
  bool clip(RealPoint& a,RealPoint& b,int margin=0) const {
    double lo=0,hi=1,dx=b.x-a.x,dy=b.y-a.y;
    auto boundary=[&](double p,double q) {
      if(p==0) return q>=0;
      const double r=q/p;
      if(p<0) lo=std::max(lo,r);else hi=std::min(hi,r);
      return lo<=hi;
    };
    if(!boundary(-dx,a.x-area.x+margin)||!boundary(dx,area.x+area.w-1+margin-a.x)||
       !boundary(-dy,a.y-area.y+margin)||!boundary(dy,area.y+area.h-1+margin-a.y)) return false;
    b={a.x+hi*dx,a.y+hi*dy};a={a.x+lo*dx,a.y+lo*dy};return true;
  }
  int hit(const LoopGraph& graph,Point p,double tolerance) const {
    if(!area.contains(p)) return -1;
    auto q=world(p);double limit=tolerance/scale,best=limit*limit;int chosen=-1;bool ambiguous=false;
    for(size_t i=0;i<graph.edges.size();++i) {
      auto e=graph.edges[i];auto a=graph.vertices[e.first],b=graph.vertices[e.second];
      const double dx=b.x-a.x,dy=b.y-a.y;
      // Use the finite segment, never its infinite supporting line.
      double t=std::clamp(((q.x-a.x)*dx+(q.y-a.y)*dy)/(dx*dx+dy*dy),0.0,1.0);
      // A junction is not a suitable touch target. Avoid accidental edits.
      if(t<0.08 || t>0.92) continue;
      const double x=q.x-a.x-t*dx,y=q.y-a.y-t*dy,d=x*x+y*y;
      if(d<best) {ambiguous=chosen>=0 && (best-d)*scale*scale<2.0;best=d;chosen=static_cast<int>(i);}
      else if(chosen>=0 && (d-best)*scale*scale<2.0) ambiguous=true;
    }
    return ambiguous?-1:chosen;
  }
};
struct LoopViewport {
  static constexpr int maxZoom=7;
  double width=1,height=1,edgeSize=1,cx=0,cy=0;
  int zoom=0;
  LoopViewport(double w,double h,double step):width(w),height(h),edgeSize(step),cx(w/2),cy(h/2) {}
  explicit LoopViewport(const LoopGraph& g) {
    std::vector<double> lengths;lengths.reserve(g.edges.size());
    for(auto p:g.vertices){width=std::max(width,static_cast<double>(p.x));height=std::max(height,static_cast<double>(p.y));}
    for(auto e:g.edges){auto a=g.vertices[e.first],b=g.vertices[e.second];lengths.push_back(std::hypot(b.x-a.x,b.y-a.y));}
    if(!lengths.empty()){auto middle=lengths.begin()+lengths.size()/2;std::nth_element(lengths.begin(),middle,lengths.end());edgeSize=std::max(1.0,*middle);}
    cx=width/2;cy=height/2;
  }
  double fit(Rect a) const {return std::max(0.000001,std::min((a.w-12)/width,(a.h-12)/height));}
  double scale(Rect a,int z) const {
    double f=fit(a);if(z==0) return f;
    constexpr double factors[]={1,1,1.25,1.6,2,2.5,3.2,4};
    return std::max(f*1.25,20/edgeSize)*factors[std::clamp(z,1,maxZoom)];
  }
  void clamp(Rect a) {
    double s=scale(a,zoom);
    auto axis=[&](double c,double size,int pixels){double half=(pixels-12)/2/s;return 2*half>=size?size/2:std::clamp(c,half,size-half);};
    cx=axis(cx,width,a.w);cy=axis(cy,height,a.h);
  }
  LoopView view(Rect a,bool overview=false) const {
    double s=scale(a,overview?0:zoom);
    double x=overview?width/2:cx,y=overview?height/2:cy;
    if(width*s<=a.w-12)x=width/2;
    if(height*s<=a.h-12)y=height/2;
    return {a,a.center().x-x*s,a.center().y-y*s,s};
  }
  void zoomTo(Rect a,int next) {zoom=std::clamp(next,0,maxZoom);clamp(a);}
  void reveal(Rect a,RealPoint p) {cx=p.x;cy=p.y;clamp(a);}
  void pan(Rect a,double x,double y,Point from,Point to) {double s=scale(a,zoom);cx=x+(from.x-to.x)/s;cy=y+(from.y-to.y)/s;clamp(a);}
};
}
