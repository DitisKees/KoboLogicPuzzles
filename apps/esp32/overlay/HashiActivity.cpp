#include "HashiActivity.h"
#include <Arduino.h>
#include <HalStorage.h>
#include <cstdio>
#include "fontIds.h"

namespace klp {
namespace {
const char* label(Action a,bool overview) {
  switch(a) {
    case Action::Home:return "Library";case Action::Overview:return overview?"Grid":"Overview";
    case Action::Tools:return "Tools";case Action::Fill:return "Bridge";case Action::Cross:return "No br.";
    case Action::Clear:return "Clear";case Action::Cycle:return "Groups";case Action::Pan:return "Pan";
    case Action::Undo:return "Undo";case Action::Redo:return "Redo";case Action::Clue:return "Island";
    case Action::Minus:return "-";case Action::Plus:return "+";case Action::Check:return "Check";
    case Action::Checkpoint:return "Checkpoint";case Action::Restart:return "Restart";case Action::Fit:return "Fit grid";case Action::Refresh:return "Refresh screen";
    default:return "";
  }
}
HashiMode modeFor(Action a) {
  return a==Action::Fill?HashiMode::Bridge:a==Action::Cross?HashiMode::NoBridge:a==Action::Clear?HashiMode::Clear:
         a==Action::Cycle?HashiMode::Groups:HashiMode::Pan;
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

bool HashiActivity::flush() {
  if(progressDirty) {
    saved.updateMarks(board.marks,board.state.complete);
    if(saveBoard(saved)) progressDirty=false;
  }
  if(viewDirty) {
    char raw[64];std::snprintf(raw,sizeof(raw),"KLP-VIEW-1\n%d %d %d\n",viewport.zoom,viewport.firstX,viewport.firstY);
    if(atomicWrite(basePath+".view",raw)) viewDirty=false;
  }
  saveFailed=progressDirty || viewDirty;
  return !progressDirty;
}
void HashiActivity::onEnter() {
  Activity::onEnter();
  std::string raw;
  if(Storage.readFileToString("KLP",std::string(libraryDir)+"/hashi-guides",3,raw))candidateGuides=raw!="off";
  if(Storage.readFileToString("KLP",basePath+".checkpoint",maxHashiEdges+16,raw) &&
     raw.substr(0,12)=="KLP-HASHI-1\n" && board.graph.validMarks(raw.substr(12))) checkpoint=raw.substr(12);
  if(Storage.readFileToString("KLP",basePath+".view",64,raw)) {
    int z,x,y;char extra;
    if(std::sscanf(raw.c_str(),"KLP-VIEW-1\n%3d %3d %3d %c",&z,&x,&y,&extra)==3 &&
       z>=GridViewport::minZoom && z<=GridViewport::maxZoom && x>=0 && y>=0 && x<board.graph.width && y<board.graph.height)
      {viewport.zoom=z;viewport.firstX=x;viewport.firstY=y;}
  }
  const auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),true,puzzleEdgeMargin());
  viewport.clamp(l.board,board.graph.width,board.graph.height);requestUpdate();
}
void HashiActivity::onExit() {flush();Activity::onExit();}
void HashiActivity::prepareForSleep() {motion.reset();flush();}
void HashiActivity::changed(bool commit) {
  if(!commit) return;
  error=-1;progressDirty=true;status.clear();
  flush();
}
int HashiActivity::islandAt(const GridView& v,Point p) const {
  Cell c;if(!v.hit(p,c)) return -1;
  for(size_t i=0;i<board.graph.islands.size();++i) if(board.graph.islands[i].cell()==c) return static_cast<int>(i);
  return -1;
}
int HashiActivity::edgeAt(const GridView& v,Point p) const {
  if(!v.bounds.contains(p)) return -1;
  int found=-1;const int tolerance=std::max(3,std::min(8,v.cell/4));
  for(size_t i=0;i<board.graph.edges.size();++i) {
    auto e=board.graph.edges[i];auto a=v.cellRect(board.graph.islands[e.first].cell()).center();
    auto b=v.cellRect(board.graph.islands[e.second].cell()).center();
    bool hit=a.y==b.y?std::abs(p.y-a.y)<=tolerance && p.x>a.x && p.x<b.x:
                       std::abs(p.x-a.x)<=tolerance && p.y>a.y && p.y<b.y;
    if(hit) {if(found>=0) return -1;found=static_cast<int>(i);}
  }
  return found;
}
void HashiActivity::edit(int edge) {
  if(edge<0) {status="Select two neighboring islands";return;}
  if(mode==HashiMode::Bridge && board.marks[edge]!='2' && board.graph.blocked(edge,board.marks)) {
    status="Bridges cannot cross";return;
  }
  changed(board.edit(edge,mode));selected=-1;
}
bool HashiActivity::enabled(Action a) const {
  return a==Action::Undo?board.canUndo():a==Action::Redo?board.canRedo():
         a==Action::Minus?viewport.zoom>GridViewport::minZoom:a==Action::Plus?viewport.zoom<GridViewport::maxZoom:true;
}
void HashiActivity::action(Action a,const PuzzleLayout& l) {
  if(!enabled(a)) return;
  if(a==Action::Refresh){refresh.requestFull();return;}
  status.clear();
  if(isMode(a)) {mode=modeFor(a);return;}
  if(a==Action::Undo || a==Action::Redo) {changed(a==Action::Undo?board.undo():board.redo());return;}
  if(a==Action::Overview) {overview=!overview;return;}
  if(a==Action::Tools) {dialog=Dialog::Tools;return;}
  if(a==Action::Check) {dialog=Dialog::Check;return;}
  if(a==Action::Clue) {dialog=Dialog::Island;return;}
  if(a==Action::Checkpoint) {dialog=Dialog::Checkpoint;return;}
  if(a==Action::Restart) {dialog=Dialog::Restart;return;}
  if(a==Action::Plus || a==Action::Minus || a==Action::Fit) {
    auto before=viewport.view(l.board,board.graph.width,board.graph.height);
    int next=viewport.zoom+(a==Action::Plus?1:-1);
    if(a==Action::Fit) {next=0;for(;next>GridViewport::minZoom;--next) {
      auto candidate=viewport;candidate.zoom=next;auto v=candidate.view(l.board,board.graph.width,board.graph.height);
      if(v.columns==board.graph.width && v.rows==board.graph.height) break;
    }}
    viewport.zoomTo(next,before,l.board,board.graph.width,board.graph.height,
      selected>=0?board.graph.islands[selected].cell():Cell{-1,-1});
    overview=false;viewDirty=true;flush();
  }
}
void HashiActivity::tap(Point p,const PuzzleLayout& l) {
  auto a=l.hit(p);if(a!=Action::None) {action(a,l);return;}
  auto v=viewport.view(l.board,board.graph.width,board.graph.height,overview);
  Cell c;if(!v.hit(p,c)) return;
  if(overview) {overview=false;viewport.reveal(l.board,board.graph.width,board.graph.height,c);viewDirty=true;flush();return;}
  if(mode==HashiMode::Pan) return;
  status.clear();
  const int island=islandAt(v,p);
  if(mode==HashiMode::Groups) {selected=island;return;}
  if(island>=0) {
    if(selected==island) {selected=-1;return;}
    if(selected>=0) {int e=board.graph.edgeBetween(selected,island);if(e>=0) {edit(e);return;}}
    selected=island;return;
  }
  if(selected<0) edit(edgeAt(v,p));
  else {status="Select another island or tap it to cancel";}
}
void HashiActivity::modalTap(Point p,const PuzzleLayout& l) {
  if(dialog==Dialog::Tools) {
    auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
    if(m.close.contains(p)) dialog=Dialog::None;
    for(const auto& b:m.buttons) if(b.box.contains(p) && enabled(b.action)) {dialog=Dialog::None;action(b.action,l);break;}
    return;
  }
  auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  int which=-1;for(int i=0;i<3;++i) if(m.buttons[i].contains(p)) which=i;
  if(which==2) {dialog=Dialog::None;return;}
  if(dialog==Dialog::Island&&which==1) {
    if(atomicWrite(std::string(libraryDir)+"/hashi-guides",candidateGuides?"off":"on"))candidateGuides=!candidateGuides;
    else {notice="Could not save candidate guide setting";dialog=Dialog::Notice;}
  } else if(dialog==Dialog::Checkpoint) {
    if(which==0) {
      if(atomicWrite(basePath+".checkpoint","KLP-HASHI-1\n"+board.marks)) {checkpoint=board.marks;notice="Checkpoint saved";}
      else notice="Checkpoint could not be saved";
      dialog=Dialog::Notice;
    } else if(which==1 && !checkpoint.empty()) {changed(board.replace(checkpoint));dialog=Dialog::None;}
  } else if(dialog==Dialog::Restart && which==1) {
    changed(board.replace(board.graph.blank()));selected=-1;dialog=Dialog::None;
  } else if(dialog==Dialog::Check && which==1 && board.firstError()>=0) {
    error=board.firstError();auto e=board.graph.edges[error];auto a=board.graph.islands[e.first],b=board.graph.islands[e.second];
    viewport.reveal(l.board,board.graph.width,board.graph.height,{(a.x+b.x)/2,(a.y+b.y)/2});
    overview=false;viewDirty=true;flush();dialog=Dialog::None;
  }
}
void HashiActivity::loop() {
  const auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),true,puzzleEdgeMargin());
  int px=0,py=0,hx=0,hy=0,tx=0,ty=0,sx=0,sy=0,ex=0,ey=0;
  const bool pressed=mappedInput.wasScreenTouchPressed(px,py),held=mappedInput.isScreenTouchHeld(hx,hy),
    tapped=mappedInput.wasScreenTapped(tx,ty),released=mappedInput.wasScreenTouchReleased(),
    singleRelease=mappedInput.wasScreenTouchReleasedAt(sx,sy,ex,ey),
    back=mappedInput.wasReleased(MappedInputManager::Button::Back);
  if(!pressed&&!tapped&&!released&&!singleRelease&&!back&&!(motion.active&&held))return;
  bool redraw=false,close=false;
  {
    RenderLock lock(*this);
    auto v=viewport.view(l.board,board.graph.width,board.graph.height);
    Cell releaseCell;
    const bool boardRelease=singleRelease&&dialog==Dialog::None&&!overview&&v.hit({sx,sy},releaseCell);
    if(back && !boardRelease && !motion.active) {
      if(dialog!=Dialog::None)dialog=Dialog::None;else close=flush();
      redraw=true;
    } else {
      if(pressed) {
        motion.reset();
        Cell c;if(dialog==Dialog::None&&!overview&&v.hit({px,py},c))motion.begin({px,py},c,v);
      }
      // Prioritize release over held state and SDK tap classification. The
      // physical controller can classify short island-to-island swipes as taps.
      if(boardRelease) {
        if(mode==HashiMode::Pan) {
          if(!motion.active)motion.begin({sx,sy},releaseCell,v);
          if(hashiReleaseMoves(motion,{ex,ey},tapped,false,true)) {
            motion.move({ex,ey});
            if(motion.dragging) {
              viewDirty=viewport.panTo(motion.originX,motion.originY,motion.start,motion.last,l.board,board.graph.width,board.graph.height)||viewDirty;flush();
            }
          }
        } else if(mode==HashiMode::Groups) {
          if(tapped&&!motion.dragging)tap({tx,ty},l);
        } else {
          const auto flick=motion.flick(board.graph,v,{sx,sy},{ex,ey});
          switch(flick.kind) {
            case HashiFlickKind::Edge:edit(flick.edge);break;
            case HashiFlickKind::Tap:
              if(tapped)tap({tx,ty},l);
              else status="Flick farther from the island";
              break;
            case HashiFlickKind::NoIsland:status="Start flick on an island";break;
            case HashiFlickKind::Diagonal:status="Flick straight toward a neighbor";break;
            case HashiFlickKind::NoNeighbor:status="No visible neighbor in that direction";break;
          }
        }
        motion.reset();redraw=true;
      } else if(released || tapped || singleRelease) {
        if(tapped&&!motion.dragging) {
          if(dialog!=Dialog::None)modalTap({tx,ty},l);
          else if(l.hit({tx,ty})==Action::Home)close=flush();
          else tap({tx,ty},l);
        } else if(released&&motion.active&&motion.dragging&&mode!=HashiMode::Pan&&mode!=HashiMode::Groups) {
          status="Swipe cancelled - try again";
        }
        motion.reset();redraw=true;
      } else if(motion.active&&held) {
        // Observe sub-cell motion too: a directional flick may not leave its
        // starting island before the controller reports release.
        if(mode!=HashiMode::Groups||islandAt(v,{hx,hy})!=islandAt(v,motion.start))motion.move({hx,hy});
      }
    }
  }
  if(close)finish();else if(redraw)requestUpdate();
}
void HashiActivity::renderBoard(const GridView& v,bool miniature) {
  const int radius=std::max(2,std::min(17,v.cell/2-2));
  const int group=mode==HashiMode::Groups && selected>=0?board.state.group[selected]:-1;
  // Clip each segment before rendering. Connections with both endpoints
  // outside the viewport still appear when passing through it.
  auto segment=[&](Point a,Point b,int off,int thick,bool faded) {
    Rect r;
    if(a.y==b.y) r={a.x,a.y+off-thick/2,b.x-a.x+1,thick};
    else r={a.x+off-thick/2,a.y,thick,b.y-a.y+1};
    const int right=std::min(r.x+r.w,v.bounds.x+v.bounds.w),bottom=std::min(r.y+r.h,v.bounds.y+v.bounds.h);
    r.x=std::max(r.x,v.bounds.x);r.y=std::max(r.y,v.bounds.y);r.w=right-r.x;r.h=bottom-r.y;
    if(r.w<=0 || r.h<=0) return;
    if(faded) renderer.fillRectDither(r.x,r.y,r.w,r.h,Color::LightGray);
    else renderer.fillRect(r.x,r.y,r.w,r.h);
  };
  for(size_t i=0;i<board.graph.edges.size();++i) {
    auto e=board.graph.edges[i];auto a=v.cellRect(board.graph.islands[e.first].cell()).center();
    auto b=v.cellRect(board.graph.islands[e.second].cell()).center();
    const int n=bridges(board.marks[i]);
    const bool faded=group>=0 && board.state.group[e.first]!=group;
    const bool active=group>=0 && !faded;
    if(n) {
      const int thick=miniature?1:active?3:2;
      if(n==1) segment(a,b,0,thick,faded);
      else {const int gap=miniature?1:std::max(2,v.cell/12);segment(a,b,-gap,thick,faded);segment(a,b,gap,thick,faded);}
    } else if(board.marks[i]=='x') {
      Point p{(a.x+b.x)/2,(a.y+b.y)/2};int r=miniature?1:3;
      if(v.bounds.contains({p.x-r,p.y-r}) && v.bounds.contains({p.x+r,p.y+r})) {
        renderer.drawLine(p.x-r,p.y-r,p.x+r,p.y+r);renderer.drawLine(p.x-r,p.y+r,p.x+r,p.y-r);
      }
    } else if(!miniature && (error==static_cast<int>(i) || (candidateGuides && selected>=0 && mode!=HashiMode::Groups &&
                (selected==e.first || selected==e.second) && !board.graph.blocked(static_cast<int>(i),board.marks)))) {
      // Only guides for the selected island; the rest of the board stays clean.
      if(a.y==b.y) {
        if(a.y>=v.bounds.y && a.y<v.bounds.y+v.bounds.h)
          for(int x=std::max(a.x,v.bounds.x);x<std::min(b.x,v.bounds.x+v.bounds.w);x+=4) renderer.fillRect(x,a.y,1,1);
      } else if(a.x>=v.bounds.x && a.x<v.bounds.x+v.bounds.w)
        for(int y=std::max(a.y,v.bounds.y);y<std::min(b.y,v.bounds.y+v.bounds.h);y+=4) renderer.fillRect(a.x,y,1,1);
    }
    if(error==static_cast<int>(i)) {
      Point p{(a.x+b.x)/2,(a.y+b.y)/2};constexpr int r=5;
      if(v.bounds.contains({p.x-r,p.y-r}) && v.bounds.contains({p.x+r,p.y+r}))
        renderer.drawRect(p.x-r,p.y-r,2*r+1,2*r+1,2,true);
    }
  }
  for(size_t i=0;i<board.graph.islands.size();++i) {
    auto island=board.graph.islands[i];if(!v.contains(island.cell())) continue;
    auto p=v.cellRect(island.cell()).center();
    const bool done=board.state.degree[i]==island.clue,over=board.state.degree[i]>island.clue;
    const int border=(!miniature && (static_cast<int>(i)==selected || over))?2:1;
    // A solid black island with a white clue is immediately distinguishable
    // on a monochrome panel, even after fast refreshes. Keep the clue readable.
    for(int y=-radius;y<=radius;++y) {
      int x=radius;while(x*x+y*y>radius*radius) --x;
      renderer.fillRect(p.x-x,p.y+y,2*x+1,1);
      const int inner=radius-border;
      if(!done && inner>0 && std::abs(y)<=inner) {
        int ix=inner;while(ix*ix+y*y>inner*inner) --ix;
        renderer.fillRect(p.x-ix,p.y+y,2*ix+1,1,false);
      }
    }
    if(radius>=4) {
      char digit[2]={static_cast<char>('0'+island.clue),0};
      if(done) {
        // Use the reader font wherever it fits. Dense zoom levels use a
        // small high-contrast numeral rather than shrinking white text away.
        const int font=SMALL_FONT_ID;
        if(renderer.getLineHeight(font)<=radius*2-2 && renderer.getTextWidth(font,digit,EpdFontFamily::BOLD)<=radius*2-4)
          text(renderer,{p.x-radius,p.y-radius,radius*2+1,radius*2+1},digit,false,font,true);
        else {
          static constexpr uint16_t masks[]={0x0,0x2c97,0x73e7,0x73cf,0x5bc9,0x79cf,0x79ef,0x7292,0x7bef};
          const int scale=std::max(1,radius/4),left=p.x-(3*scale)/2,top=p.y-(5*scale)/2;
          for(int y=0;y<5;++y)for(int x=0;x<3;++x)
            if(masks[island.clue]&(uint16_t(1)<<(14-3*y-x)))renderer.fillRect(left+x*scale,top+y*scale,scale,scale,false);
        }
      } else {
        int32_t advance=150;int top=12;
        renderer.getCodepointMetrics(SMALL_FONT_ID,'0'+island.clue,EpdFontFamily::REGULAR,advance,top);
        auto type=ClueTypography::fit(std::max<int32_t>(1,advance),std::max(1,top),2*radius-1,2*radius-1,1);
        renderer.drawScaledCodepoint(SMALL_FONT_ID,'0'+island.clue,EpdFontFamily::REGULAR,p.x-type.advance/2,p.y+(type.height+1)/2,type.scale);
      }
    }
    if(done&&!miniature&&static_cast<int>(i)==selected)
      renderer.drawRect(p.x-radius-1,p.y-radius-1,2*radius+3,2*radius+3);
    if(over && !miniature) renderer.drawRect(p.x-radius-1,p.y-radius-1,2*radius+3,2*radius+3);
  }
}
void HashiActivity::renderModal() {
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
  if(dialog==Dialog::Check) {
    line(12,board.state.complete?"Solved!":"Check puzzle");
    line(44,std::to_string(board.state.overfilled)+" overfilled islands");
    line(76,std::to_string(board.state.groups)+" groups; "+std::to_string(board.state.closedGroups)+" closed");
    line(108,board.firstError()>=0?"Incorrect bridge or exclusion found":"No incorrect marks found");
    button(renderer,m.buttons[1],"Locate error",false,board.firstError()>=0);
  } else if(dialog==Dialog::Island) {
    line(12,"Island details");
    if(selected<0) line(48,"Tap an island first");
    else {
      auto island=board.graph.islands[selected];line(48,"Clue "+std::to_string(island.clue)+" | Bridges "+std::to_string(board.state.degree[selected]));
      line(80,"Group "+LoopGraph::label(board.state.groupRank[board.state.group[selected]])+": "+std::to_string(board.state.groupSize[board.state.group[selected]])+" islands");
      line(112,board.state.closed[board.state.group[selected]]?"Closed group":"Group not closed");
    }
    button(renderer,m.buttons[1],candidateGuides?"Candidate bridges: On":"Candidate bridges: Off");
  } else if(dialog==Dialog::Checkpoint) {
    line(12,"Puzzle checkpoint");line(48,checkpoint.empty()?"Save marks to return to later":"A checkpoint is saved");
    button(renderer,m.buttons[0],checkpoint.empty()?"Save checkpoint":"Replace checkpoint");
    button(renderer,m.buttons[1],"Restore checkpoint",false,!checkpoint.empty());
  } else if(dialog==Dialog::Restart) {
    line(12,"Clear all bridges and exclusions?");line(48,"You can undo this action");button(renderer,m.buttons[1],"Restart");
  } else line(24,notice);
  button(renderer,m.buttons[2],"Close");
}
void HashiActivity::render(RenderLock&&) {
  const auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),true,puzzleEdgeMargin());
  const auto detail=viewport.view(l.board,board.graph.width,board.graph.height);
  const auto v=viewport.view(l.board,board.graph.width,board.graph.height,overview);
  renderer.clearScreen();
  std::string title=saved.definition.displayTitle().empty()?"Hashi":saved.definition.displayTitle();
  while(!title.empty() && renderer.getTextWidth(SMALL_FONT_ID,title.c_str())>l.title.w-4) {
    size_t n=title.size()-1;while(n>0 && (static_cast<unsigned char>(title[n])&0xc0)==0x80) --n;title.resize(n);
  }
  text(renderer,l.title,title.c_str(),true,SMALL_FONT_ID);
  renderBoard(v,overview);
  if(overview) {
    auto p=v.cellRect({detail.firstX,detail.firstY});
    renderer.drawRect(p.x,p.y,detail.columns*v.cell,detail.rows*v.cell,2,true);
  }
  std::string msg=status;
  if(saveFailed) msg="Progress or view not saved";
  else if(board.state.complete) msg="Solved!";
  else if(overview) msg="Tap overview to jump";
  else if(msg.empty() && board.state.overfilled) msg=std::to_string(board.state.overfilled)+" overfilled islands";
  else if(msg.empty() && mode==HashiMode::Groups && selected>=0) {
    auto g=board.state.group[selected];msg="Group "+LoopGraph::label(board.state.groupRank[g])+": "+std::to_string(board.state.groupSize[g])+" islands"+(board.state.closed[g]?" | Closed group":"");
  } else if(msg.empty() && board.state.closedGroups) msg=std::to_string(board.state.closedGroups)+" closed groups - Check";
  else if(msg.empty() && mode==HashiMode::Groups) msg="Tap an island to highlight its group";
  else if(msg.empty() && mode==HashiMode::Pan) msg="Swipe to pan | "+std::to_string(detail.firstX+1)+","+std::to_string(detail.firstY+1);
  else if(msg.empty()) msg=selected>=0?"Tap neighboring island to connect":"Tap two islands or flick from one";
  text(renderer,l.status,msg.c_str(),true,SMALL_FONT_ID);
  for(auto b:l.buttons) button(renderer,b.box,label(b.action,overview),
      (isMode(b.action) && modeFor(b.action)==mode) || (b.action==Action::Overview && overview),enabled(b.action));
  if(dialog!=Dialog::None) renderModal();
  renderer.displayBuffer(refresh.next(overview)?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
}
}
