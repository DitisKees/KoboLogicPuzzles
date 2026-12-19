#include "CellLoopActivity.h"
#include <Arduino.h>
#include <HalStorage.h>
#include <cstdio>
#include "fontIds.h"

namespace klp {
namespace {
const char* label(Action a,bool overview,bool yajilin) {
  switch(a) {
    case Action::Home:return "Library";case Action::Overview:return overview?"Grid":"Overview";
    case Action::Tools:return "Tools";case Action::Fill:return "Draw";case Action::Cross:return yajilin?"Shade":"Cross";case Action::Cycle:return "Trace";
    case Action::Clear:return "Clear";case Action::Pan:return "Pan";
    case Action::Undo:return "Undo";case Action::Redo:return "Redo";case Action::Clue:return "Rules";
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

bool CellLoopActivity::flush() {
  if(progressDirty) {
    saved.updateMarks(board.marks,board.state.complete);
    if(saveBoard(saved))progressDirty=false;
  }
  if(viewDirty) {
    char raw[64];std::snprintf(raw,sizeof(raw),"KLP-CELL-LOOP-VIEW-1\n%d %d %d\n",viewport.zoom,viewport.firstX,viewport.firstY);
    if(atomicWrite(basePath+".view",raw))viewDirty=false;
  }
  saveFailed=progressDirty||viewDirty;return !progressDirty;
}
int CellLoopActivity::fitZoom(const PuzzleLayout& l,bool readable) const {
  for(int z=0;z>=GridViewport::minZoom;--z) {
    auto candidate=viewport;candidate.zoom=z;
    auto v=candidate.view(l.board,board.graph.width,board.graph.height);
    if(v.columns==board.graph.width&&v.rows==board.graph.height)return z;
  }
  return readable?0:GridViewport::minZoom;
}
void CellLoopActivity::onEnter() {
  Activity::onEnter();auto l=layout();viewport.zoom=fitZoom(l,true);
  const auto& g=board.graph;std::string raw;
  if(Storage.readFileToString("KLP",basePath+".checkpoint",g.cells()+16,raw)&&raw.substr(0,16)=="KLP-CELL-LOOP-1\n"&&g.validMarks(raw.substr(16)))checkpoint=raw.substr(16);
  if(Storage.readFileToString("KLP",basePath+".view",64,raw)) {
    int z,x,y;char extra;
    if(std::sscanf(raw.c_str(),"KLP-CELL-LOOP-VIEW-1\n%3d %3d %3d %c",&z,&x,&y,&extra)==3&&z>=GridViewport::minZoom&&
       z<=GridViewport::maxZoom&&x>=0&&x<g.width&&y>=0&&y<g.height){viewport.zoom=z;viewport.firstX=x;viewport.firstY=y;}
  }
  viewport.clamp(l.board,g.width,g.height);
  requestUpdate();
}
void CellLoopActivity::onExit(){finishStroke();motion.reset();flush();Activity::onExit();}
void CellLoopActivity::prepareForSleep(){finishStroke();motion.reset();flush();}
void CellLoopActivity::changed(bool commit) {
  if(!commit)return;
  selected=trace=error=-1;progressDirty=true;status.clear();
  if(++edits%12==0)fullRefresh=true;
  flush();
}
bool CellLoopActivity::enabled(Action a) const {
  return a==Action::Undo?board.canUndo():a==Action::Redo?board.canRedo():
         a==Action::Minus?viewport.zoom>GridViewport::minZoom:a==Action::Plus?viewport.zoom<GridViewport::maxZoom:a!=Action::None;
}
void CellLoopActivity::action(Action a,const PuzzleLayout& l) {
  if(!enabled(a))return;
  status.clear();
  if(isMode(a)) {
    mode=a==Action::Fill?Mode::Draw:a==Action::Cross?Mode::Mark:a==Action::Clear?Mode::Clear:a==Action::Cycle?Mode::Trace:Mode::Pan;
    selected=trace=-1;
    return;
  }
  if(a==Action::Undo||a==Action::Redo){changed(a==Action::Undo?board.undo():board.redo());return;}
  if(a==Action::Overview){overview=!overview;return;}
  if(a==Action::Tools){dialog=Dialog::Tools;return;}
  if(a==Action::Check){dialog=Dialog::Check;return;}
  if(a==Action::Clue){dialog=Dialog::Rules;return;}
  if(a==Action::Checkpoint){dialog=Dialog::Checkpoint;return;}
  if(a==Action::Restart){dialog=Dialog::Restart;return;}
  if(a==Action::Plus||a==Action::Minus||a==Action::Fit) {
    const auto& g=board.graph;const auto before=view(l);
    viewport.zoomTo(a==Action::Fit?fitZoom(l,false):viewport.zoom+(a==Action::Plus?1:-1),before,l.board,g.width,g.height,
                    selected>=0?cell(selected):Cell{-1,-1});
    overview=false;viewDirty=true;flush();
  }
}
bool CellLoopActivity::extend(int target) {
  const auto& g=board.graph;
  if(tail<0||target==tail||(tail%g.width!=target%g.width&&tail/g.width!=target/g.width))return false;
  bool moved=false;
  while(tail!=target&&steps.size()<static_cast<size_t>(4*g.cells())) {
    int next=tail+(tail%g.width==target%g.width?(target>tail?g.width:-g.width):(target>tail?1:-1));
    if(!steps.empty()&&steps.back().from==next&&steps.back().to==tail) {
      auto step=steps.back();steps.pop_back();preview[step.from]=step.beforeFrom;preview[step.to]=step.beforeTo;tail=next;moved=true;
      if(steps.empty())strokeAdd=-1;
      continue;
    }
    if(strokeAdd<0)strokeAdd=g.edgePresent(preview,tail,next)?0:1;
    const bool present=g.edgePresent(preview,tail,next);
    const char a=preview[tail],b=preview[next];
    if(!g.editEdge(preview,tail,next,strokeAdd!=0)&&present!=(strokeAdd!=0)) {
      status="Blocked edge - clear or change direction";break;
    }
    steps.push_back({tail,next,a,b});tail=next;moved=true;status.clear();
  }
  if(moved)previewState=g.analyze(preview);
  return moved;
}
void CellLoopActivity::finishStroke() {
  if(!preview.empty()) {
    std::string next=std::move(preview);preview.clear();previewState={};steps.clear();
    int end=tail;tail=-1;strokeAdd=-1;
    const bool committed=board.replace(std::move(next));changed(committed);
    if(committed&&mode==Mode::Draw)selected=end;
  }
  previewPending=false;
}
void CellLoopActivity::clearCell(int i) {
  auto next=board.marks;if(board.graph.clearCell(next,i))changed(board.replace(std::move(next)));
}
int CellLoopActivity::locateError()const {
  int i=board.graph.firstError(board.marks,saved.definition.solution);
  if(i>=0)return i;
  for(size_t j=0;j<board.state.conflict.size();++j)if(board.state.conflict[j])return static_cast<int>(j);
  return -1;
}
void CellLoopActivity::tap(Point p,const PuzzleLayout& l) {
  auto a=l.hit(p);if(a!=Action::None){action(a,l);return;}
  Cell c;const auto& g=board.graph;const auto v=view(l,overview);
  if(!v.hit(p,c))return;
  if(overview){overview=false;viewport.reveal(l.board,g.width,g.height,c);viewDirty=true;flush();return;}
  int i=index(c);status.clear();
  if(mode==Mode::Clear){clearCell(i);return;}
  if(mode==Mode::Trace){trace=board.state.owner[i]>=0?(trace==i?-1:i):-1;return;}
  if(mode==Mode::Mark) {
    auto next=board.marks;
    if(g.markCell(next,i))changed(board.replace(std::move(next)));
    else status="Clear the cell before marking";
    return;
  }
  if(mode!=Mode::Draw)return;
  // Tapping near a shared border toggles that edge, as on KOReader.
  // Tapping the centers of adjacent cells also works on small screens.
  auto r=v.cellRect(c);
  const int distances[]={p.y-r.y,r.x+r.w-1-p.x,r.y+r.h-1-p.y,p.x-r.x};
  int dir=static_cast<int>(std::min_element(distances,distances+4)-distances);
  int other=g.neighbor(i,dir);
  if(distances[dir]<=v.cell/4&&other>=0&&v.contains(cell(other))) {
    auto next=board.marks;
    if(g.toggleEdge(next,i,other))changed(board.replace(std::move(next)));
    else status="Blocked edge";
    selected=-1;return;
  }
  if(g.locked(i)||board.marks[i]=='#'||board.marks[i]=='x'){selected=-1;return;}
  if(selected>=0&&g.direction(selected,i)>=0) {
    auto next=board.marks;
    if(g.toggleEdge(next,selected,i)){changed(board.replace(std::move(next)));selected=i;}
    else status="Blocked edge";
  } else selected=selected==i?-1:i;
}
void CellLoopActivity::modalTap(Point p,const PuzzleLayout& l) {
  if(dialog==Dialog::Tools) {
    auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
    if(m.close.contains(p))dialog=Dialog::None;
    for(const auto& b:m.buttons)if(b.box.contains(p)&&enabled(b.action)){dialog=Dialog::None;action(b.action,l);break;}
    return;
  }
  auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  int which=-1;for(int i=0;i<3;++i)if(m.buttons[i].contains(p))which=i;
  if(which<0)return;
  if(which==2){dialog=Dialog::None;return;}
  if(dialog==Dialog::Checkpoint) {
    if(which==0) {
      if(atomicWrite(basePath+".checkpoint","KLP-CELL-LOOP-1\n"+board.marks)){checkpoint=board.marks;notice="Checkpoint saved";}
      else notice="Checkpoint could not be saved";
      dialog=Dialog::Notice;
    } else if(which==1&&!checkpoint.empty()){changed(board.replace(checkpoint));dialog=Dialog::None;}
  } else if(dialog==Dialog::Restart&&which==1){changed(board.replace(board.graph.blank()));dialog=Dialog::None;}
  else if(dialog==Dialog::Check&&which==1) {
    const int i=locateError();
    if(i>=0){error=i;overview=false;viewport.reveal(l.board,board.graph.width,board.graph.height,cell(i));viewDirty=true;flush();dialog=Dialog::None;}
  }
}
void CellLoopActivity::loop() {
  const auto l=layout();
  if(!motion.active&&(mappedInput.wasReleased(MappedInputManager::Button::Back)||mappedInput.wasBackGesture())) {
    bool close=false;{RenderLock lock(*this);if(dialog!=Dialog::None)dialog=Dialog::None;else close=flush();}
    if(close)finish();else requestUpdate();return;
  }
  int px=0,py=0,hx=0,hy=0,tx=0,ty=0;
  bool pressed=mappedInput.wasScreenTouchPressed(px,py),held=mappedInput.isScreenTouchHeld(hx,hy),
    tapped=mappedInput.wasScreenTapped(tx,ty),released=mappedInput.wasScreenTouchReleased();
  if(!pressed&&!tapped&&!motion.active)return;
  if(!pressed&&!tapped&&!held&&!released)return;
  bool redraw=false,close=false;
  {
    RenderLock lock(*this);auto v=view(l);
    if(pressed&&dialog==Dialog::None&&!overview) {
      Cell c;
      if(v.hit({px,py},c)) {
        if(motion.active)finishStroke();
        motion.begin({px,py},c,v);
      }
    }
    if(motion.active&&held) {
      int lx=0,ly=0;
      if(!motion.dragging&&mode!=Mode::Pan&&mode!=Mode::Trace&&mappedInput.wasScreenLongPress(lx,ly)) {
        selected=-1;clearCell(index(motion.cell));motion.reset();redraw=true;
      } else {
        const bool start=motion.move({hx,hy});
        if(motion.dragging&&mode==Mode::Draw) {
          if(start){status.clear();preview=board.marks;previewState=board.state;tail=index(motion.cell);steps.clear();strokeAdd=-1;}
          Cell target;
          if(tail>=0&&v.hit({hx,hy},target,true)) {
            previewPending=extend(index(target))||previewPending;
            auto now=millis();
            if(previewPending&&(start||now-lastPreview>=180)){lastPreview=now;previewPending=false;redraw=true;}
          }
        }
      }
    } else if(motion.active&&(released||tapped)) {
      bool dragged=motion.dragging;
      if(dragged&&mode==Mode::Pan) {viewDirty=viewport.panTo(motion.originX,motion.originY,motion.start,motion.last,l.board,board.graph.width,board.graph.height)||viewDirty;flush();}
      else finishStroke();
      motion.reset();
      if(!dragged&&tapped)tap({tx,ty},l);
      redraw=true;
    } else if(tapped) {
      if(dialog!=Dialog::None)modalTap({tx,ty},l);
      else if(l.hit({tx,ty})==Action::Home)close=flush();
      else tap({tx,ty},l);
      redraw=true;
    }
  }
  if(close)finish();else if(redraw)requestUpdate();
}
void CellLoopActivity::renderBoard(const GridView& v,bool miniature) {
  const auto& g=board.graph;const auto& state=preview.empty()?board.state:previewState;
  const auto& marks=preview.empty()?board.marks:preview;
  const int focus=trace>=0?state.owner[trace]:-1;
  const int pitch=v.cell;
  for(int x=0;x<=v.columns;++x)renderer.fillRectDither(v.bounds.x+x*pitch,v.bounds.y,1,v.bounds.h+1,Color::DarkGray);
  for(int y=0;y<=v.rows;++y)renderer.fillRectDither(v.bounds.x,v.bounds.y+y*pitch,v.bounds.w+1,1,Color::DarkGray);
  for(int y=v.firstY;y<v.firstY+v.rows;++y)for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    const int i=y*g.width+x;auto r=v.cellRect({x,y});auto c=r.center();
    const int value=cellLoopValue(marks[i]),clue=g.clues[i];
    const int radius=std::max(2,pitch/4);
    auto circle=[&](int rad,bool black){
      for(int dy=-rad;dy<=rad;++dy){int dx=rad;while(dx*dx+dy*dy>rad*rad)--dx;renderer.fillRect(c.x-dx,c.y+dy,dx*2+1,1,black);}
    };
    if(g.yajilin) {
      if(g.locked(i)) {
        renderer.fillRectDither(r.x+2,r.y+2,r.w-3,r.h-3,Color::LightGray);
        // Keep number and direction distinct even at minimum detail zoom.
        const auto number=std::to_string(clue%100);
        int32_t advance=150;int top=12;
        renderer.getCodepointMetrics(SMALL_FONT_ID,'0',EpdFontFamily::REGULAR,advance,top);
        const auto type=ClueTypography::fit(std::max<int32_t>(1,advance),std::max(1,top),r.w/2-3,r.h-5,static_cast<int>(number.size()));
        int w=static_cast<int>(number.size())*type.advance+(static_cast<int>(number.size())-1)*type.gap;
        int pos=r.x+r.w/4-w/2,baseline=c.y+type.height/2;
        renderer.fillRect(pos-1,baseline-type.height,w+2,type.height+1,false);
        for(char d:number)pos+=renderer.drawScaledCodepoint(SMALL_FONT_ID,d,EpdFontFamily::REGULAR,pos,baseline,type.scale)+type.gap;
        int cx=r.x+3*r.w/4,cy=c.y,len=std::max(3,pitch/5),wing=std::max(2,pitch/11);
        constexpr int dx[]={0,1,0,-1},dy[]={-1,0,1,0};
        int dir=clue/100,ex=cx+dx[dir]*len,ey=cy+dy[dir]*len;
        renderer.drawLine(cx-dx[dir]*len,cy-dy[dir]*len,ex,ey);
        renderer.drawLine(ex,ey,ex-dx[dir]*wing-dy[dir]*wing,ey-dy[dir]*wing+dx[dir]*wing);
        renderer.drawLine(ex,ey,ex-dx[dir]*wing+dy[dir]*wing,ey-dy[dir]*wing-dx[dir]*wing);
      } else if(value==16)renderer.fillRect(r.x+2,r.y+2,r.w-3,r.h-3);
    } else if(clue) {
      circle(radius,true);if(clue==1)circle(std::max(1,radius-2),false);
    }
    if(value>0&&value<16) {
      const bool faded=focus>=0&&state.owner[i]!=focus;
      int thick=std::max(2,pitch/(focus>=0&&state.owner[i]==focus?5:9));
      int cx=c.x-thick/2,cy=c.y-thick/2;
      auto line=[&](int a,int b,int w,int h){if(faded)renderer.fillRectDither(a,b,w,h,Color::LightGray);else renderer.fillRect(a,b,w,h);};
      if(value&1)line(cx,r.y,thick,c.y-r.y+1);
      if(value&2)line(c.x,cy,r.x+r.w-c.x,thick);
      if(value&4)line(cx,c.y,thick,r.y+r.h-c.y);
      if(value&8)line(r.x,cy,c.x-r.x+1,thick);
      line(cx,cy,thick,thick);
      if(!g.yajilin&&clue==2) {
        // Keep a black pearl visibly black with a narrow white line
        // inside its center, matching the loop's direction.
        int inner=std::max(1,radius-thick/2),thin=std::max(1,thick/3);
        if(value&1)renderer.fillRect(c.x-thin/2,c.y-inner,thin,inner+1,false);
        if(value&2)renderer.fillRect(c.x,c.y-thin/2,inner+1,thin,false);
        if(value&4)renderer.fillRect(c.x-thin/2,c.y,thin,inner+1,false);
        if(value&8)renderer.fillRect(c.x-inner,c.y-thin/2,inner+1,thin,false);
        renderer.fillRect(c.x-thin/2,c.y-thin/2,thin,thin,false);
      }
    } else if(marks[i]=='x') {
      int z=std::max(2,pitch/8);renderer.drawLine(c.x-z,c.y-z,c.x+z,c.y+z);renderer.drawLine(c.x-z,c.y+z,c.x+z,c.y-z);
    }
    if(state.clues[i]==CellLoopGraph::ClueState::Matched) {
      // Mark a fulfilled clue in a corner without obscuring a pearl,
      // arrow or line.
      int z=std::max(2,pitch/10),px=r.x+r.w-z-3,py=r.y+r.h-z-3;
      renderer.drawLine(px-z,py,px,py+z/2);renderer.drawLine(px,py+z/2,px+z,py-z);
    }
    if(!miniature&&mode==Mode::Trace&&state.owner[i]>=0) {
      const auto& group=state.groups[state.owner[i]];
      if(std::find(group.ends.begin(),group.ends.end(),i)!=group.ends.end()) {
        auto lbl=cellLoopLabel(group.rank);int w=renderer.getTextWidth(SMALL_FONT_ID,lbl.c_str())+4,h=renderer.getLineHeight(SMALL_FONT_ID)+2;
        if(w<=r.w-2&&h<=r.h-2) {
          renderer.fillRect(r.x+1,r.y+1,w,h,false);
          text(renderer,{r.x+1,r.y+1,w,h},lbl.c_str(),true,SMALL_FONT_ID,true);
        }
      }
    }
    if(!miniature&&i==selected&&mode==Mode::Draw)renderer.drawRect(r.x+2,r.y+2,r.w-4,r.h-4,2);
    if(!miniature&&(state.conflict[i]||i==error)) {
      renderer.drawRect(r.x+2,r.y+2,r.w-4,r.h-4,2,false);
      renderer.drawRect(r.x+3,r.y+3,r.w-6,r.h-6,1,true);
    }
  }
  renderer.drawRect(v.bounds.x,v.bounds.y,v.bounds.w+1,v.bounds.h+1);
  if(miniature) {
    auto detail=view(layout());auto first=v.cellRect({detail.firstX,detail.firstY});
    if(detail.columns<g.width||detail.rows<g.height) {
      renderer.drawRect(first.x,first.y,detail.columns*pitch,detail.rows*pitch,4,false);
      renderer.drawRect(first.x,first.y,detail.columns*pitch,detail.rows*pitch,2,true);
    }
  }
}
void CellLoopActivity::renderModal() {
  const auto& g=board.graph;
  if(dialog==Dialog::Tools) {
    auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
    renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
    text(renderer,{m.box.x+12,m.box.y+4,m.box.w-24,30},"Puzzle tools",true,UI_10_FONT_ID,true);
    for(auto b:m.buttons)button(renderer,b.box,label(b.action,overview,g.yajilin),false,enabled(b.action));
    button(renderer,m.close,"Close");return;
  }
  auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
  auto line=[&](int y,const std::string& value){text(renderer,{m.box.x+12,m.box.y+y,m.box.w-24,28},value.c_str());};
  if(dialog==Dialog::Rules) {
    if(g.yajilin) {
      line(10,"Shade cells that do not touch by an edge.");
      line(38,"Arrows count black cells to the board edge.");
      line(66,"Loop through every other non-clue cell.");
      line(94,"The loop must be single and closed.");
    } else {
      line(10,"One closed loop through every pearl.");
      line(38,"White: straight, turn before or after.");
      line(66,"Black: turn, straight on both sides.");
      line(94,"Cross unused cells if helpful.");
    }
    line(130,"Tap shared edges or drag through cells.");
    line(158,"Trace highlights a component.");
  } else if(dialog==Dialog::Check) {
    line(10,board.state.complete?"Solved!":"Check loop");
    line(42,std::to_string(board.state.groups.size())+" path groups | "+std::to_string(board.state.conflicts)+" conflicting cells");
    line(74,std::to_string(board.state.matched)+" / "+std::to_string(board.state.required)+" clues matched");
    int e=locateError();
    line(106,e>=0?"Incorrect mark or rule violation":"No conflicting marks found");
    button(renderer,m.buttons[1],"Locate error",false,e>=0);
  } else if(dialog==Dialog::Checkpoint) {
    line(12,"Puzzle checkpoint");line(48,checkpoint.empty()?"Save marks to return to later":"A checkpoint is saved");
    button(renderer,m.buttons[0],checkpoint.empty()?"Save checkpoint":"Replace checkpoint");
    button(renderer,m.buttons[1],"Restore checkpoint",false,!checkpoint.empty());
  } else if(dialog==Dialog::Restart) {
    line(12,"Clear all paths and marks?");line(48,"You can undo this action");button(renderer,m.buttons[1],"Restart");
  } else line(24,notice);
  button(renderer,m.buttons[2],"Close");
}
void CellLoopActivity::render(RenderLock&&) {
  const auto& g=board.graph;auto l=layout();auto v=view(l,overview);renderer.clearScreen();
  std::string title=saved.definition.displayTitle().empty()?gameName(saved.definition.game):saved.definition.displayTitle();
  while(!title.empty()&&renderer.getTextWidth(SMALL_FONT_ID,title.c_str())>l.title.w-4){size_t n=title.size()-1;while(n>0&&(static_cast<unsigned char>(title[n])&0xc0)==0x80)--n;title.resize(n);}
  text(renderer,l.title,title.c_str(),true,SMALL_FONT_ID);renderBoard(v,overview);
  const auto& state=preview.empty()?board.state:previewState;std::string msg;
  if(saveFailed)msg="Progress or view not saved";
  else if(state.complete)msg="Solved!";
  else if(overview)msg="Tap overview to jump";
  else if(!status.empty())msg=status;
  else if(state.conflicts)msg=std::to_string(state.conflicts)+" conflicting cells - Check";
  else if(mode==Mode::Trace&&trace>=0&&state.owner[trace]>=0) {
    const auto& group=state.groups[state.owner[trace]];
    msg="Path "+cellLoopLabel(group.rank)+" | "+std::to_string(group.members.size())+" cells"+(group.closed?" | Closed":"");
  } else if(mode==Mode::Trace)msg="Tap a path to highlight it";
  else if(mode==Mode::Pan)msg="Swipe to pan";
  else msg=std::to_string(state.matched)+" / "+std::to_string(state.required)+" clues | "+std::to_string(state.groups.size())+" paths";
  text(renderer,l.status,msg.c_str(),true,SMALL_FONT_ID);
  for(auto b:l.buttons) {
    bool active=(b.action==Action::Fill&&mode==Mode::Draw)||(b.action==Action::Cross&&mode==Mode::Mark)||
      (b.action==Action::Clear&&mode==Mode::Clear)||(b.action==Action::Cycle&&mode==Mode::Trace)||(b.action==Action::Pan&&mode==Mode::Pan);
    button(renderer,b.box,label(b.action,overview,g.yajilin),active||(b.action==Action::Overview&&overview),enabled(b.action));
  }
  if(dialog!=Dialog::None)renderModal();
  renderer.displayBuffer(fullRefresh?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
#ifdef SIMULATOR
  LOG_INF("KLP","KLP_SIM_CELL_LOOP %s %s %d",saved.definition.game.c_str(),board.marks.c_str(),static_cast<int>(board.state.complete));
  LOG_INF("KLP","KLP_SIM_CELL_LOOP_UI %d %d %d %d %d",static_cast<int>(mode),selected,trace,viewport.zoom,static_cast<int>(overview));
  LOG_INF("KLP","KLP_SIM_CELL_LOOP_VIEW %d %d %d %d %d",v.bounds.x,v.bounds.y,v.cell,v.firstX,v.firstY);
  if(dialog==Dialog::Tools)LOG_INF("KLP","KLP_SIM_TOOLS");
#endif
  fullRefresh=false;
}
}
