#include "GalaxiesActivity.h"
#include <Arduino.h>
#include <HalStorage.h>
#include <cstdio>
#include "fontIds.h"

namespace klp {
namespace {
const char* label(Action a,bool overview) {
  switch(a) {
    case Action::Home:return "Library";case Action::Overview:return overview?"Grid":"Overview";
    case Action::Tools:return "Tools";case Action::Fill:return "Wall";case Action::Cross:return "Open";
    case Action::Clear:return "Clear";case Action::Cycle:return "Region";case Action::Pan:return "Pan";
    case Action::Undo:return "Undo";case Action::Redo:return "Redo";case Action::Clue:return "Info";
    case Action::Minus:return "-";case Action::Plus:return "+";case Action::Check:return "Check";
    case Action::Checkpoint:return "Checkpoint";case Action::Restart:return "Restart";case Action::Fit:return "Fit grid";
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

bool GalaxiesActivity::flush() {
  if(progressDirty) {
    saved.updateMarks(board.marks,board.state.complete);
    if(saveBoard(saved)) progressDirty=false;
  }
  if(viewDirty) {
    char raw[96];std::snprintf(raw,sizeof(raw),"KLP-GALAXY-VIEW-1\n%d %d %d\n",viewport.zoom,
       static_cast<int>(std::lround(viewport.cx)),static_cast<int>(std::lround(viewport.cy)));
    if(atomicWrite(basePath+".view",raw)) viewDirty=false;
  }
  saveFailed=progressDirty || viewDirty;return !progressDirty;
}
void GalaxiesActivity::onEnter() {
  Activity::onEnter();
  auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  viewport.zoom=viewport.fit(l.board)*viewport.edgeSize<18?1:0;
  std::string raw;
  if(Storage.readFileToString("KLP",basePath+".checkpoint",maxGalaxyEdges+16,raw) &&
     raw.substr(0,13)=="KLP-GALAXY-1\n" && board.graph.validMarks(raw.substr(13))) checkpoint=raw.substr(13);
  if(Storage.readFileToString("KLP",basePath+".view",96,raw)) {
    int z,x,y;char extra;
    if(std::sscanf(raw.c_str(),"KLP-GALAXY-VIEW-1\n%2d %8d %8d %c",&z,&x,&y,&extra)==3 &&
       z>=0 && z<=LoopViewport::maxZoom && x>=0 && y>=0 && x<=viewport.width && y<=viewport.height) {
      viewport.zoom=z;viewport.cx=x;viewport.cy=y;
    }
  }
  viewport.clamp(l.board);requestUpdate();
}
void GalaxiesActivity::onExit(){active=false;flush();Activity::onExit();}
void GalaxiesActivity::prepareForSleep(){active=false;stroke.clear();flush();}
void GalaxiesActivity::changed(bool commit) {
  if(!commit) return;
  region=error=-1;progressDirty=true;status.clear();
  if(++edits%12==0) fullRefresh=true;
  flush();
}
bool GalaxiesActivity::enabled(Action a) const {
  return a==Action::Undo?board.canUndo():a==Action::Redo?board.canRedo():
         a==Action::Minus?viewport.zoom>0:a==Action::Plus?viewport.zoom<LoopViewport::maxZoom:true;
}
void GalaxiesActivity::action(Action a,const PuzzleLayout& l) {
  if(!enabled(a)) return;
  status.clear();
  if(isMode(a)) {mode=a==Action::Fill?Mode::Draw:a==Action::Cross?Mode::Cross:a==Action::Clear?Mode::Clear:a==Action::Cycle?Mode::Region:Mode::Pan;return;}
  if(a==Action::Undo||a==Action::Redo){changed(a==Action::Undo?board.undo():board.redo());return;}
  if(a==Action::Overview){overview=!overview;return;}
  if(a==Action::Tools){dialog=Dialog::Tools;return;}
  if(a==Action::Check){dialog=Dialog::Check;return;}
  if(a==Action::Clue){dialog=Dialog::Info;return;}
  if(a==Action::Checkpoint){dialog=Dialog::Checkpoint;return;}
  if(a==Action::Restart){dialog=Dialog::Restart;return;}
  if(a==Action::Plus||a==Action::Minus||a==Action::Fit) {
    viewport.zoomTo(l.board,a==Action::Fit?0:viewport.zoom+(a==Action::Plus?1:-1));overview=false;viewDirty=true;flush();
  }
}
void GalaxiesActivity::strokeAt(const LoopView& v,Point p) {
  int e=galaxyHit(board.graph,v,p);
  if(e<0) return;
  if(strokeMark=='?') {
    char requested=mode==Mode::Draw?'#':mode==Mode::Cross?'x':'.';
    strokeMark=board.marks[e]==requested?'.':requested;
  }
  if(board.graph.canMark(e,strokeMark,core))stroke[e]=strokeMark;
  else status="A wall cannot touch a center";
}
void GalaxiesActivity::extendStroke(const LoopView& v,Point p) {
  int n=std::max(1,(std::max(std::abs(p.x-last.x),std::abs(p.y-last.y))+3)/4);
  for(int i=1;i<=n;++i) strokeAt(v,{last.x+(p.x-last.x)*i/n,last.y+(p.y-last.y)*i/n});
}
void GalaxiesActivity::tap(Point p,const PuzzleLayout& l) {
  auto a=l.hit(p);if(a!=Action::None){action(a,l);return;}
  if(!l.board.contains(p)) return;
  auto v=viewport.view(l.board,overview);
  if(overview){auto world=v.world(p);overview=false;if(viewport.zoom==0) viewport.zoom=1;viewport.reveal(l.board,world);viewDirty=true;flush();return;}
  if(mode==Mode::Pan) return;
  if(mode==Mode::Region) {
    region=galaxyCell(board.graph,v,p);return;
  }
  stroke=board.marks;strokeMark='?';strokeAt(v,p);changed(board.replace(std::move(stroke)));
}
void GalaxiesActivity::modalTap(Point p,const PuzzleLayout& l) {
  if(dialog==Dialog::Tools) {
    auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
    if(m.close.contains(p)) dialog=Dialog::None;
    for(const auto& b:m.buttons) if(b.box.contains(p)&&enabled(b.action)){dialog=Dialog::None;action(b.action,l);break;}
    return;
  }
  auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  int which=-1;for(int i=0;i<3;++i) if(m.buttons[i].contains(p)) which=i;
  if(which<0) return;
  if(dialog==Dialog::Info) {dialog=Dialog::None;return;}
  if(which==2){dialog=Dialog::None;return;}
  if(dialog==Dialog::Checkpoint) {
    if(which==0) {
      if(atomicWrite(basePath+".checkpoint","KLP-GALAXY-1\n"+board.marks)){checkpoint=board.marks;notice="Checkpoint saved";}
      else notice="Checkpoint could not be saved";
      dialog=Dialog::Notice;
    } else if(which==1&&!checkpoint.empty()){changed(board.replace(checkpoint));dialog=Dialog::None;}
  } else if(dialog==Dialog::Restart&&which==1){changed(board.replace(board.graph.blank()));dialog=Dialog::None;}
  else if(dialog==Dialog::Check&&which==1) {
    int e=board.firstError(saved.definition.solution);
    if(e<0) for(int i=0;i<board.graph.edgeCount();++i)
      if(board.marks[i]=='#' && !board.graph.canMark(i,'#',core)){e=i;break;}
    if(e>=0) {
      error=e;auto edge=board.graph.edge(e);
      overview=false;viewport.reveal(l.board,{2.0*edge.x+(edge.horizontal?1:0),2.0*edge.y+(edge.horizontal?0:1)});viewDirty=true;flush();dialog=Dialog::None;
    }
  }
}
void GalaxiesActivity::loop() {
  auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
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
      if(mode!=Mode::Pan&&mode!=Mode::Region) {stroke=board.marks;strokeAt(v,start);}
    }
    if(active && held) {
      Point p{hx,hy};
      drag=drag||std::abs(p.x-start.x)>=9||std::abs(p.y-start.y)>=9;
      if(drag && mode!=Mode::Pan&&mode!=Mode::Region) extendStroke(v,p);
      last=p;
    } else if(active&&(released||tapped)) {
      if(drag) {
        if(mode==Mode::Pan) {viewport.pan(l.board,startX,startY,start,last);viewDirty=true;flush();}
        else if(mode!=Mode::Region) changed(board.replace(std::move(stroke)));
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
void GalaxiesActivity::renderBoard(const LoopView& v,bool miniature) {
  const auto& g=board.graph;const int selected=mode==Mode::Region&&region>=0?board.state.group[region]:-1;
  const bool picture=miniature&&g.picture&&board.state.complete;
  const int pitch=static_cast<int>(2*v.scale);
  auto coords=[&](int x,int y){auto p=v.screen({x,y});return Point{static_cast<int>(std::lround(p.x)),static_cast<int>(std::lround(p.y))};};
  auto rect=[&](int x,int y,int w,int h,bool black,bool gray=false) {
    int a=std::max(x,v.area.x),b=std::max(y,v.area.y),c=std::min(x+w,v.area.x+v.area.w),d=std::min(y+h,v.area.y+v.area.h);
    if(c<=a||d<=b)return;
    if(gray)renderer.fillRectDither(a,b,c-a,d-b,Color::LightGray);
    else renderer.fillRect(a,b,c-a,d-b,black);
  };
  auto segment=[&](int x,int y,int x2,int y2,int thick,bool gray) {
    auto a=coords(x,y),b=coords(x2,y2);
    rect(a.x-thick/2,a.y-thick/2,b.x-a.x+thick,b.y-a.y+thick,true,gray);
  };
  // Only fully closed, symmetric single-center regions reveal their
  // color. The solution is never used to shade progress.
  for(int y=0;y<g.height;++y)for(int x=0;x<g.width;++x) {
    int i=y*g.width+x;auto a=coords(2*x,2*y),b=coords(2*x+2,2*y+2);
    if(board.state.color[i]==2)rect(a.x,a.y,b.x-a.x,b.y-a.y,true,!picture);
    if(!picture && selected>=0 && board.state.group[i]==selected && pitch>=8)
      rect(a.x+2,a.y+2,3,3,true);
  }
  if(picture)return;
  // Grid before walls and clue circles. Faint guides in completed
  // regions, bold boundaries, short ticks for explicit openings.
  for(int i=0;i<g.edgeCount();++i) {
    auto e=g.edge(i);int x=2*e.x,y=2*e.y,x2=x+(e.horizontal?2:0),y2=y+(e.horizontal?0:2);
    char mark=board.marks[i];
    if(mark=='#')segment(x,y,x2,y2,miniature?2:3,false);
    else {
      const bool closed=board.state.color[e.a]!=0&&board.state.group[e.a]==board.state.group[e.b];
      segment(x,y,x2,y2,1,closed||mark=='x');
      if(mark=='x'&&!miniature&&pitch>=10) {
        auto m=coords((x+x2)/2,(y+y2)/2);
        // Same short perpendicular mark as the plugin.
        rect(m.x-(e.horizontal?1:3),m.y-(e.horizontal?3:1),e.horizontal?3:7,e.horizontal?7:3,true);
      }
    }
    if(i==error) {
      auto m=coords((x+x2)/2,(y+y2)/2);
      if(v.area.contains({m.x-6,m.y-6})&&v.area.contains({m.x+6,m.y+6}))renderer.drawRect(m.x-6,m.y-6,13,13,2,true);
    }
  }
  segment(0,0,2*g.width,0,3,false);segment(0,0,0,2*g.height,3,false);
  segment(0,2*g.height,2*g.width,2*g.height,3,false);segment(2*g.width,0,2*g.width,2*g.height,3,false);
  for(auto c:g.centers) {
    auto p=coords(c.x,c.y);int radius=std::clamp(static_cast<int>(pitch*.16),2,12),halo=radius+1;
    if(!v.area.contains({p.x-halo,p.y-halo})||!v.area.contains({p.x+halo,p.y+halo}))continue;
    // Render clipped-size circles using horizontal runs; white halo keeps
    // black and white center markers visible on shaded cells and guides.
    for(int y=-halo;y<=halo;++y) {
      int ext=static_cast<int>(std::sqrt(halo*halo-y*y));rect(p.x-ext,p.y+y,2*ext+1,1,false);
    }
    for(int y=-radius;y<=radius;++y) {
      int ext=static_cast<int>(std::sqrt(radius*radius-y*y));rect(p.x-ext,p.y+y,2*ext+1,1,true);
    }
    if(!c.black) {
      int inner=std::max(1,radius-1);
      for(int y=-inner;y<=inner;++y) {
        int ext=static_cast<int>(std::sqrt(inner*inner-y*y));rect(p.x-ext,p.y+y,2*ext+1,1,false);
      }
    }
  }
}
void GalaxiesActivity::renderModal() {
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
  if(dialog==Dialog::Info) {
    line(12,"One center per symmetric region");
    line(48,"No walls may touch a center.");
    line(80,"Wall closes; Open excludes a wall.");
    line(112,"Region highlights connected cells.");
  } else if(dialog==Dialog::Check) {
    line(12,board.state.complete?"Solved!":"Check galaxies");
    line(44,std::to_string(board.state.closedCells)+" / "+std::to_string(board.graph.cells())+" cells completed");
    line(76,std::to_string(board.state.blockedWalls)+" center wall conflicts");
    line(108,saved.definition.solution.empty()?"No reference solution":board.firstError(saved.definition.solution)>=0?"Incorrect mark found":"No incorrect marks found");
    button(renderer,m.buttons[1],"Locate error",false,board.firstError(saved.definition.solution)>=0||board.state.blockedWalls);
  } else if(dialog==Dialog::Checkpoint) {
    line(12,"Puzzle checkpoint");line(48,checkpoint.empty()?"Save marks to return to later":"A checkpoint is saved");
    button(renderer,m.buttons[0],checkpoint.empty()?"Save checkpoint":"Replace checkpoint");
    button(renderer,m.buttons[1],"Restore checkpoint",false,!checkpoint.empty());
  } else if(dialog==Dialog::Restart) {
    line(12,"Clear all walls and exclusions?");line(48,"You can undo this action");button(renderer,m.buttons[1],"Restart");
  } else line(24,notice);
  button(renderer,m.buttons[2],"Close");
}
void GalaxiesActivity::render(RenderLock&&) {
  auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());auto v=viewport.view(l.board,overview);
  renderer.clearScreen();
  std::string title=saved.definition.displayTitle().empty()?"Galaxies":saved.definition.displayTitle();
  while(!title.empty()&&renderer.getTextWidth(SMALL_FONT_ID,title.c_str())>l.title.w-4){size_t n=title.size()-1;while(n>0&&(static_cast<unsigned char>(title[n])&0xc0)==0x80)--n;title.resize(n);}
  text(renderer,l.title,title.c_str(),true,SMALL_FONT_ID);renderBoard(v,overview);
  if(overview && !(board.graph.picture&&board.state.complete)) {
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
  else if(!status.empty())msg=status;
  else if(mode==Mode::Region&&region>=0) {
    auto group=board.state.group[region];int n=static_cast<int>(std::count(board.state.group.begin(),board.state.group.end(),group));
    msg=std::to_string(n)+" cells | "+(board.state.color[region]?"Region completed":"Region unresolved");
  }
  else if(board.state.blockedWalls)msg="Wall touches center - Check";
  else if(mode==Mode::Region)msg="Tap a cell to highlight its region";
  else if(mode==Mode::Pan)msg="Swipe to pan";
  else msg=std::to_string(board.state.closedCells)+"/"+std::to_string(board.graph.cells())+" cells completed";
  text(renderer,l.status,msg.c_str(),true,SMALL_FONT_ID);
  for(auto b:l.buttons) {bool activeMode=(b.action==Action::Fill&&mode==Mode::Draw)||(b.action==Action::Cross&&mode==Mode::Cross)||(b.action==Action::Clear&&mode==Mode::Clear)||(b.action==Action::Cycle&&mode==Mode::Region)||(b.action==Action::Pan&&mode==Mode::Pan);button(renderer,b.box,label(b.action,overview),activeMode||(b.action==Action::Overview&&overview),enabled(b.action));}
  if(dialog!=Dialog::None)renderModal();
  renderer.displayBuffer(fullRefresh?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
#ifdef SIMULATOR
  LOG_INF("KLP","KLP_SIM_GALAXY %s %d %d",board.marks.substr(0,16).c_str(),board.state.closedCells,static_cast<int>(board.state.complete));
  LOG_INF("KLP","KLP_SIM_GALAXY_UI %d %d %d %d",static_cast<int>(mode),region,viewport.zoom,static_cast<int>(overview));
  LOG_INF("KLP","KLP_SIM_GALAXY_VIEW %d %d %d",static_cast<int>(std::lround(v.x)),static_cast<int>(std::lround(v.y)),static_cast<int>(std::lround(v.scale*1000)));
#endif
  fullRefresh=false;
}
}
