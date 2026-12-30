#include "LoopActivity.h"
#include <Arduino.h>
#include <HalStorage.h>
#include <cstdio>
#include <utility>
#include "fontIds.h"

namespace klp {
namespace {
const char* label(Action a,bool overview) {
  switch(a) {
    case Action::Home:return "Library";case Action::Overview:return overview?"Grid":"Overview";
    case Action::Tools:return "Tools";case Action::Fill:return "Draw";case Action::Cross:return "Cross";
    case Action::Clear:return "Clear";case Action::Cycle:return "Trace";case Action::Pan:return "Pan";
    case Action::Undo:return "Undo";case Action::Redo:return "Redo";case Action::Clue:return "Ends";
    case Action::Minus:return "-";case Action::Plus:return "+";case Action::Check:return "Check";
    case Action::Checkpoint:return "Checkpoint";case Action::Restart:return "Restart";case Action::Fit:return "Fit grid";case Action::Refresh:return "Refresh screen";
    default:return "";
  }
}
bool isMode(Action a) {return a==Action::Fill || a==Action::Cross || a==Action::Clear || a==Action::Cycle || a==Action::Pan;}
void text(const GfxRenderer& g, Rect r, const char* value, bool black=true,
          int font=UI_10_FONT_ID, bool bold=false) {
  const auto style=bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  if (g.getTextWidth(font,value,style)>r.w-4 || g.getLineHeight(font)>r.h)
    font=SMALL_FONT_ID;
  if (g.getTextWidth(font,value,style)>r.w-2 || g.getLineHeight(font)>r.h) return;
  g.drawText(font,r.x+(r.w-g.getTextWidth(font,value,style))/2,
             r.y+(r.h-g.getLineHeight(font))/2,value,black,style);
}
void button(const GfxRenderer& g, Rect r, const char* value, bool active=false, bool enabled=true) {
  if (active) g.fillRect(r.x,r.y,r.w,r.h);
  else if (enabled) g.drawRect(r.x,r.y,r.w,r.h);
  else {
    g.fillRectDither(r.x,r.y,r.w,1,Color::LightGray);
    g.fillRectDither(r.x,r.y+r.h-1,r.w,1,Color::LightGray);
    g.fillRectDither(r.x,r.y,1,r.h,Color::LightGray);
    g.fillRectDither(r.x+r.w-1,r.y,1,r.h,Color::LightGray);
  }
  text(g,r,value,!active);
}
struct ModalLayout {
  Rect box;
  std::array<Rect,3> buttons;
  static ModalLayout make(int w,int h) {
    const int width=std::min(w-64,440), height=std::min(h-64,320);
    Rect r={(w-width)/2,(h-height)/2,width,height};
    return {r, {{{r.x+16,r.y+r.h-156,r.w-32,44},
                 {r.x+16,r.y+r.h-105,r.w-32,44},
                 {r.x+16,r.y+r.h-54,r.w-32,44}}}};
  }
};
}

bool LoopActivity::flush() {
  if(progressDirty) {
    saved.updateMarks(board.marks,board.state.complete);
    if(saveBoard(saved)) progressDirty=false;
  }
  if(viewDirty) {
    char raw[96];std::snprintf(raw,sizeof(raw),"KLP-LOOP-VIEW-1\n%d %d %d %d\n",viewport.zoom,
       static_cast<int>(std::lround(viewport.cx)),static_cast<int>(std::lround(viewport.cy)),endpoints);
    if(atomicWrite(basePath+".view",raw)) viewDirty=false;
  }
  saveFailed=progressDirty || viewDirty;return !progressDirty;
}
void LoopActivity::onEnter() {
  Activity::onEnter();
  auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),true,puzzleEdgeMargin());
  viewport.zoom=viewport.fit(l.board)*viewport.edgeSize<18?1:0;
  std::string raw;
  if(Storage.readFileToString("KLP",basePath+".checkpoint",maxLoopEdges+16,raw) &&
     raw.substr(0,11)=="KLP-LOOP-1\n" && board.graph.validMarks(raw.substr(11))) checkpoint=raw.substr(11);
  if(Storage.readFileToString("KLP",basePath+".view",96,raw)) {
    int z,x,y,e;char extra;
    if(std::sscanf(raw.c_str(),"KLP-LOOP-VIEW-1\n%2d %8d %8d %1d %c",&z,&x,&y,&e,&extra)==4 &&
       z>=0 && z<=LoopViewport::maxZoom && x>=0 && y>=0 && x<=viewport.width && y<=viewport.height && e>=0 && e<=2) {
      viewport.zoom=z;viewport.cx=x;viewport.cy=y;endpoints=e;
    }
  }
  viewport.clamp(l.board);requestUpdate();
}
void LoopActivity::onExit(){active=false;flush();Activity::onExit();}
void LoopActivity::prepareForSleep(){active=false;stroke.clear();flush();}
void LoopActivity::changed(bool commit) {
  if(!commit) return;
  trace=error=-1;progressDirty=true;status.clear();
  flush();
}
bool LoopActivity::enabled(Action a) const {
  return a==Action::Undo?board.canUndo():a==Action::Redo?board.canRedo():
         a==Action::Minus?viewport.zoom>0:a==Action::Plus?viewport.zoom<LoopViewport::maxZoom:true;
}
void LoopActivity::action(Action a,const PuzzleLayout& l) {
  if(!enabled(a)) return;
  if(a==Action::Refresh){refresh.requestFull();return;}
  status.clear();
  if(isMode(a)) {mode=a==Action::Fill?Mode::Draw:a==Action::Cross?Mode::Cross:a==Action::Clear?Mode::Clear:a==Action::Cycle?Mode::Trace:Mode::Pan;return;}
  if(a==Action::Undo||a==Action::Redo){changed(a==Action::Undo?board.undo():board.redo());return;}
  if(a==Action::Overview){overview=!overview;return;}
  if(a==Action::Tools){dialog=Dialog::Tools;return;}
  if(a==Action::Check){dialog=Dialog::Check;return;}
  if(a==Action::Clue){dialog=Dialog::Ends;return;}
  if(a==Action::Checkpoint){dialog=Dialog::Checkpoint;return;}
  if(a==Action::Restart){dialog=Dialog::Restart;return;}
  if(a==Action::Plus||a==Action::Minus||a==Action::Fit) {
    viewport.zoomTo(l.board,a==Action::Fit?0:viewport.zoom+(a==Action::Plus?1:-1));overview=false;viewDirty=true;flush();
  }
}
void LoopActivity::strokeAt(const LoopView& v,Point p) {
  int e=v.hit(board.graph,p,std::clamp(viewport.edgeSize*v.scale/5,4.0,10.0));
  if(e<0) return;
  if(strokeMark=='?') {
    char requested=mode==Mode::Draw?'#':mode==Mode::Cross?'x':'.';
    strokeMark=board.marks[e]==requested?'.':requested;
  }
  stroke[e]=strokeMark;
}
void LoopActivity::extendStroke(const LoopView& v,Point p) {
  int n=std::max(1,(std::max(std::abs(p.x-last.x),std::abs(p.y-last.y))+3)/4);
  for(int i=1;i<=n;++i) strokeAt(v,{last.x+(p.x-last.x)*i/n,last.y+(p.y-last.y)*i/n});
}
void LoopActivity::tap(Point p,const PuzzleLayout& l) {
  auto a=l.hit(p);if(a!=Action::None){action(a,l);return;}
  if(!l.board.contains(p)) return;
  auto v=viewport.view(l.board,overview);
  if(overview){auto world=v.world(p);overview=false;if(viewport.zoom==0) viewport.zoom=1;viewport.reveal(l.board,world);viewDirty=true;flush();return;}
  if(mode==Mode::Pan) return;
  if(mode==Mode::Trace) {
    int e=v.hit(board.graph,p,std::clamp(viewport.edgeSize*v.scale/5,4.0,10.0));
    trace=e>=0 && board.marks[e]=='#'?e:-1;return;
  }
  stroke=board.marks;strokeMark='?';strokeAt(v,p);changed(board.replace(std::move(stroke)));
}
void LoopActivity::modalTap(Point p,const PuzzleLayout& l) {
  if(dialog==Dialog::Tools) {
    auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
    if(m.close.contains(p)) dialog=Dialog::None;
    for(const auto& b:m.buttons) if(b.box.contains(p)&&enabled(b.action)){dialog=Dialog::None;action(b.action,l);break;}
    return;
  }
  auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  int which=-1;for(int i=0;i<3;++i) if(m.buttons[i].contains(p)) which=i;
  if(which<0) return;
  if(dialog==Dialog::Ends) {endpoints=which;viewDirty=true;flush();dialog=Dialog::None;return;}
  if(which==2){dialog=Dialog::None;return;}
  if(dialog==Dialog::Checkpoint) {
    if(which==0) {
      if(atomicWrite(basePath+".checkpoint","KLP-LOOP-1\n"+board.marks)){checkpoint=board.marks;notice="Checkpoint saved";}
      else notice="Checkpoint could not be saved";
      dialog=Dialog::Notice;
    } else if(which==1&&!checkpoint.empty()){changed(board.replace(checkpoint));dialog=Dialog::None;}
  } else if(dialog==Dialog::Restart&&which==1){changed(board.replace(board.graph.blank()));dialog=Dialog::None;}
  else if(dialog==Dialog::Check&&which==1) {
    int e=board.firstError(saved.definition.solution);
    if(e<0) {
      for(size_t i=0;i<board.graph.edges.size();++i) {
        auto edge=board.graph.edges[i];
        if(board.state.degree[edge.first]>2 || board.state.degree[edge.second]>2){e=static_cast<int>(i);break;}
      }
      if(e<0) for(size_t i=0;i<board.graph.faces.size();++i) if(board.state.faceState[i]==2){e=board.graph.faces[i].edges[0];break;}
    }
    if(e>=0) {
      error=e;auto edge=board.graph.edges[e];auto a=board.graph.vertices[edge.first],b=board.graph.vertices[edge.second];
      overview=false;viewport.reveal(l.board,{(a.x+b.x)/2.0,(a.y+b.y)/2.0});viewDirty=true;flush();dialog=Dialog::None;
    }
  }
}
void LoopActivity::loop() {
  auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),true,puzzleEdgeMargin());
  if(!active && (mappedInput.wasReleased(MappedInputManager::Button::Back)||mappedInput.wasBackGesture())) {
    bool close=false;{RenderLock lock(*this);if(dialog!=Dialog::None) dialog=Dialog::None;else close=flush();}
    if(close) finish();else requestUpdate();return;
  }
  int px=0,py=0,hx=0,hy=0,tx=0,ty=0;
  bool pressed=mappedInput.wasScreenTouchPressed(px,py),held=mappedInput.isScreenTouchHeld(hx,hy),
    tapped=mappedInput.wasScreenTapped(tx,ty),released=mappedInput.wasScreenTouchReleased();
  if(!pressed&&!tapped&&!active) return;
  if(!pressed&&!tapped&&!held&&!released)return;
  bool redraw=false,close=false;
  {
    RenderLock lock(*this);auto v=viewport.view(l.board);
    if(pressed && dialog==Dialog::None && !overview && l.board.contains({px,py})) {
      active=true;drag=false;start=last={px,py};startX=viewport.cx;startY=viewport.cy;strokeMark='?';
      if(mode!=Mode::Pan&&mode!=Mode::Trace) {stroke=board.marks;strokeAt(v,start);}
    }
    if(active && held) {
      Point p{hx,hy};
      drag=drag||std::abs(p.x-start.x)>=9||std::abs(p.y-start.y)>=9;
      if(drag && mode!=Mode::Pan&&mode!=Mode::Trace) extendStroke(v,p);
      last=p;
    } else if(active&&(released||tapped)) {
      if(drag) {
        if(mode==Mode::Pan) {viewport.pan(l.board,startX,startY,start,last);viewDirty=true;flush();}
        else if(mode!=Mode::Trace) changed(board.replace(std::move(stroke)));
      } else if(tapped) tap({tx,ty},l);
      active=false;stroke.clear();redraw=true;
    } else if(tapped) {
      if(dialog!=Dialog::None) modalTap({tx,ty},l);
      else if(l.hit({tx,ty})==Action::Home) close=flush();
      else tap({tx,ty},l);
      redraw=true;
    }
  }
  if(close)finish();else if(redraw)requestUpdate();
}
void LoopActivity::renderBoard(const LoopView& v,bool miniature) {
  // One bounded rasterizer for every edge orientation. Use a fixed pixel
  // pattern for wide gray strokes (overlapping stamps cannot make them black)
  // and a step-based pattern for single-pixel guides, even on diagonal edges.
  enum class Ink { Black, Guide, Light };
  auto segment=[&](RealPoint a,RealPoint b,int thick,Ink ink) {
    if(!v.clip(a,b,thick)) return;
    int x=static_cast<int>(std::lround(a.x)),y=static_cast<int>(std::lround(a.y)),ex=static_cast<int>(std::lround(b.x)),ey=static_cast<int>(std::lround(b.y));
    int dx=std::abs(ex-x),dy=-std::abs(ey-y),sx=x<ex?1:-1,sy=y<ey?1:-1,err=dx+dy;
    int step=0;
    for(;;) {
      for(int oy=-thick/2;oy<(thick+1)/2;++oy)for(int ox=-thick/2;ox<(thick+1)/2;++ox) {
        Point p{x+ox,y+oy};
        const int phase=(thick==1?step:p.x+2*p.y)&3;
        if(v.area.contains(p)&&(ink==Ink::Black || phase<(ink==Ink::Guide?3:2)))
          renderer.drawPixel(p.x,p.y,true);
      }
      if(x==ex&&y==ey)break;
      ++step;int e2=2*err;if(e2>=dy){err+=dy;x+=sx;}if(e2<=dx){err+=dx;y+=sy;}
    }
  };
  const int selected=mode==Mode::Trace&&trace>=0?board.state.edgeGroup[trace]:-1;
  const double pitch=viewport.edgeSize*v.scale;
  const auto style=LoopStrokeStyle::forPitch(pitch,miniature);
  auto endpointsFor=[&](size_t i) {
    const auto e=board.graph.edges[i];
    return std::pair{v.screen(board.graph.vertices[e.first]),v.screen(board.graph.vertices[e.second])};
  };
  // Guides first. Break only the crossed edge's guide around its midpoint,
  // rather than erasing other edges or vertices of a dense irregular grid.
  for(size_t i=0;i<board.graph.edges.size();++i) if(board.marks[i]!='#') {
    const auto [a,b]=endpointsFor(i);
    if(board.marks[i]=='x' && !miniature) {
      const auto cross=LoopCrossGeometry::make(a,b,style);
      const auto m=cross.center,u=cross.unit;
      if(cross.radius>0) {
        segment(a,{m.x-u.x*cross.gap,m.y-u.y*cross.gap},1,Ink::Light);
        segment({m.x+u.x*cross.gap,m.y+u.y*cross.gap},b,1,Ink::Light);
      }
    } else if(board.marks[i]=='x' || board.state.fulfilledEdge[i]) segment(a,b,1,Ink::Light);
    else segment(a,b,miniature?1:style.guide,Ink::Guide);
  }
  if(!miniature) {
    if(pitch>=10) for(size_t i=0;i<board.graph.vertices.size();++i) {
      // The walls themselves already mark their incident vertices.
      if(board.state.degree[i]!=0) continue;
      auto p=v.screen(board.graph.vertices[i]);
      int x=static_cast<int>(std::lround(p.x)),y=static_cast<int>(std::lround(p.y));
      if(v.area.contains({x-style.dot/2,y-style.dot/2}) &&
         v.area.contains({x+(style.dot-1)/2,y+(style.dot-1)/2}))
        renderer.fillRect(x-style.dot/2,y-style.dot/2,style.dot,style.dot);
    }
    for(size_t i=0;i<board.graph.edges.size();++i) if(board.marks[i]=='x') {
      const auto [a,b]=endpointsFor(i);
      const auto cross=LoopCrossGeometry::make(a,b,style);
      if(cross.radius<=0) continue;
      const auto m=cross.center,u=cross.unit;const double r=cross.radius;
      const RealPoint armA{r*(u.x-u.y),r*(u.y+u.x)},armB{r*(u.x+u.y),r*(u.y-u.x)};
      segment({m.x-armA.x,m.y-armA.y},{m.x+armA.x,m.y+armA.y},cross.stroke,Ink::Black);
      segment({m.x-armB.x,m.y-armB.y},{m.x+armB.x,m.y+armB.y},cross.stroke,Ink::Black);
    }
  }
  // Draw walls last so they are continuous at shared vertices and remain
  // visibly distinct from both undecided guides and explicit crosses.
  for(size_t i=0;i<board.graph.edges.size();++i) if(board.marks[i]=='#') {
    const auto [a,b]=endpointsFor(i);
    const bool active=selected>=0&&selected==board.state.edgeGroup[i];
    segment(a,b,style.wall+(active&&!miniature?2:0),selected>=0&&!active?Ink::Light:Ink::Black);
  }
  if(error>=0 && static_cast<size_t>(error)<board.graph.edges.size()) {
    const auto [a,b]=endpointsFor(error);
    int x=static_cast<int>(std::lround((a.x+b.x)/2)),y=static_cast<int>(std::lround((a.y+b.y)/2));
    if(v.area.contains({x-6,y-6})&&v.area.contains({x+6,y+6})) renderer.drawRect(x-6,y-6,13,13,2,true);
  }
  if(miniature) return;
  // Face labels are placed at the server's actual clue positions.
  const int size=std::clamp(static_cast<int>(pitch*.43),7,24);
  for(size_t i=0;i<board.graph.faces.size();++i) {
    const auto& f=board.graph.faces[i];if(f.clue<0) continue;
    auto p=v.screen({f.x,f.y});int x=static_cast<int>(std::lround(p.x)),y=static_cast<int>(std::lround(p.y));
    const auto num=std::to_string(f.clue);
    int32_t advance=150;int top=12;renderer.getCodepointMetrics(SMALL_FONT_ID,'0',EpdFontFamily::REGULAR,advance,top);
    auto type=ClueTypography::fit(std::max<int32_t>(1,advance),std::max(1,top),size,size,static_cast<int>(num.size()));
    const int w=static_cast<int>(num.size())*type.advance+(static_cast<int>(num.size())-1)*type.gap;
    Rect r{x-w/2-1,y-type.height/2-1,w+2,type.height+2};
    if(!v.area.contains({r.x,r.y})||!v.area.contains({r.x+r.w-1,r.y+r.h-1}))continue;
    int pos=x-w/2;
    const auto state=board.state.faceState[i];
    const int ink=loopClueInk(state,type.height);
    // Fade only the glyph's ink. Unlike clearing or dithering its entire
    // rectangle, this cannot erase a wall or shared edge behind the label.
    for(char c:num) pos+=renderer.drawScaledCodepoint(SMALL_FONT_ID,c,EpdFontFamily::REGULAR,pos,r.y+1+type.height,type.scale,ink)+type.gap;
    if(state==2) renderer.drawRect(r.x,r.y,r.w,r.h);
  }
  for(size_t i=0;i<board.graph.vertices.size();++i) {
    auto p=v.screen(board.graph.vertices[i]);int x=static_cast<int>(std::lround(p.x)),y=static_cast<int>(std::lround(p.y));
    if(!v.area.contains({x-2,y-2})||!v.area.contains({x+2,y+2}))continue;
    if(board.state.degree[i]>2) {renderer.drawRect(x-2,y-2,5,5,2,true);continue;}
    if(!endpoints||board.state.degree[i]!=1) continue;
    int g=board.state.vertexGroup[i];if(g<0)continue;
    if(endpoints==1||pitch<18||board.state.groups[g].endpoints!=2||board.state.groups[g].junctions>0) renderer.drawRect(x-2,y-2,5,5);
    else {
      auto label=LoopGraph::label(board.state.groups[g].rank);
      const int w=renderer.getTextWidth(SMALL_FONT_ID,label.c_str())+4,h=renderer.getLineHeight(SMALL_FONT_ID);
      Rect r{x+3,y-h-2,w,h};
      if(!v.area.contains({r.x,r.y})||!v.area.contains({r.x+r.w-1,r.y+r.h-1}))r={x-w-3,y+3,w,h};
      if(v.area.contains({r.x,r.y})&&v.area.contains({r.x+r.w-1,r.y+r.h-1})) {
        renderer.fillRect(r.x,r.y,r.w,r.h,false);text(renderer,r,label.c_str(),true,SMALL_FONT_ID);
      }
    }
  }
}
void LoopActivity::renderModal() {
  if(dialog==Dialog::Tools) {
    auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
    renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2,true);
    text(renderer,{m.box.x+12,m.box.y+4,m.box.w-24,30},"Puzzle tools",true,UI_10_FONT_ID,true);
    for(auto b:m.buttons) button(renderer,b.box,label(b.action,overview),false,enabled(b.action));
    button(renderer,m.close,"Close");return;
  }
  auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2,true);
  auto line=[&](int y,const std::string& value){text(renderer,{m.box.x+12,m.box.y+y,m.box.w-24,28},value.c_str());};
  if(dialog==Dialog::Ends) {
    line(12,"Wall sequence endpoints");line(48,"Longest sequence gets A, then B, C...");
    for(int i=0;i<3;++i) button(renderer,m.buttons[i],i==0?"Off":i==1?"Markers":"Matching labels",endpoints==i);
    return;
  }
  if(dialog==Dialog::Check) {
    line(12,board.state.complete?"Solved!":"Check loop");
    line(44,std::to_string(board.state.badFaces)+" conflicting clues; "+std::to_string(board.state.junctions)+" junctions");
    line(76,std::to_string(board.state.groups.size())+" wall sequences; "+std::to_string(board.state.closed)+" closed");
    line(108,saved.definition.solution.empty()?"No reference solution":board.firstError(saved.definition.solution)>=0?"Incorrect mark found":"No incorrect marks found");
    button(renderer,m.buttons[1],"Locate error",false,board.firstError(saved.definition.solution)>=0||board.state.badFaces||board.state.junctions);
  } else if(dialog==Dialog::Checkpoint) {
    line(12,"Puzzle checkpoint");line(48,checkpoint.empty()?"Save marks to return to later":"A checkpoint is saved");
    button(renderer,m.buttons[0],checkpoint.empty()?"Save checkpoint":"Replace checkpoint");
    button(renderer,m.buttons[1],"Restore checkpoint",false,!checkpoint.empty());
  } else if(dialog==Dialog::Restart) {
    line(12,"Clear all walls and exclusions?");line(48,"You can undo this action");button(renderer,m.buttons[1],"Restart");
  } else line(24,notice);
  button(renderer,m.buttons[2],"Close");
}
void LoopActivity::render(RenderLock&&) {
  auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),true,puzzleEdgeMargin());auto v=viewport.view(l.board,overview);
  renderer.clearScreen();
  std::string title=saved.definition.displayTitle().empty()?"Slitherlink":saved.definition.displayTitle();
  while(!title.empty()&&renderer.getTextWidth(SMALL_FONT_ID,title.c_str())>l.title.w-4){size_t n=title.size()-1;while(n>0&&(static_cast<unsigned char>(title[n])&0xc0)==0x80)--n;title.resize(n);}
  text(renderer,l.title,title.c_str(),true,SMALL_FONT_ID);renderBoard(v,overview);
  if(overview) {
    auto detail=viewport.view(l.board);auto a=detail.world({l.board.x,l.board.y}),b=detail.world({l.board.x+l.board.w-1,l.board.y+l.board.h-1});
    auto p=v.screen({static_cast<int>(std::clamp(a.x,0.0,viewport.width)),static_cast<int>(std::clamp(a.y,0.0,viewport.height))});
    auto q=v.screen({static_cast<int>(std::clamp(b.x,0.0,viewport.width)),static_cast<int>(std::clamp(b.y,0.0,viewport.height))});
    int x=static_cast<int>(p.x),y=static_cast<int>(p.y),w=std::max(1,static_cast<int>(q.x)-x),h=std::max(1,static_cast<int>(q.y)-y);
    if(l.board.contains({x,y})&&l.board.contains({x+w-1,y+h-1}))renderer.drawRect(x,y,w,h,2,true);
  }
  std::string msg=status;
  if(saveFailed)msg="Progress or view not saved";
  else if(board.state.complete)msg="Solved!";
  else if(overview)msg="Tap overview to jump";
  else if(mode==Mode::Trace&&trace>=0&&board.state.edgeGroup[trace]>=0){const auto& g=board.state.groups[board.state.edgeGroup[trace]];msg=LoopGraph::label(g.rank)+" | "+std::to_string(g.length)+" walls | "+(g.closed()?"Closed loop":std::to_string(g.endpoints)+" ends");}
  else if(board.state.badFaces||board.state.junctions)msg=std::to_string(board.state.badFaces)+" conflicting clues | "+std::to_string(board.state.junctions)+" junctions";
  else if(board.state.closed)msg=board.state.groups.size()>1?"Disconnected closed loop - Check":"Closed loop - check remaining clues";
  else if(mode==Mode::Trace)msg="Tap a wall to highlight its sequence";
  else if(mode==Mode::Pan)msg="Swipe to pan";
  else msg=saved.definition.loopTiling+" | "+std::to_string(board.graph.faces.size())+" cells";
  text(renderer,l.status,msg.c_str(),true,SMALL_FONT_ID);
  for(auto b:l.buttons) {bool activeMode=(b.action==Action::Fill&&mode==Mode::Draw)||(b.action==Action::Cross&&mode==Mode::Cross)||(b.action==Action::Clear&&mode==Mode::Clear)||(b.action==Action::Cycle&&mode==Mode::Trace)||(b.action==Action::Pan&&mode==Mode::Pan);button(renderer,b.box,label(b.action,overview),activeMode||(b.action==Action::Overview&&overview),enabled(b.action));}
  if(dialog!=Dialog::None)renderModal();
  renderer.displayBuffer(refresh.next(overview)?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
}
}
