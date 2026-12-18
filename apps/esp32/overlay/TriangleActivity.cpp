#include "TriangleActivity.h"
#include <Arduino.h>
#include <HalStorage.h>
#include <cstdio>
#include "fontIds.h"

namespace klp {
namespace {
const char* label(Action a,bool overview,bool /*triangle*/) {
  switch(a) {
    case Action::Home:return "Library";case Action::Overview:return overview?"Grid":"Overview";
    case Action::Tools:return "Tools";case Action::Fill:return "Corner";case Action::Cross:return "White";case Action::Cycle:return "Cycle";
    case Action::Clear:return "Clear";case Action::Pan:return "Pan";
    case Action::Undo:return "Undo";case Action::Redo:return "Redo";case Action::Clue:return "Rules";
    case Action::Minus:return "-";case Action::Plus:return "+";case Action::Check:return "Check";
    case Action::Checkpoint:return "Checkpoint";case Action::Restart:return "Restart";case Action::Fit:return "Fit grid";
    default:return "";
  }
}
bool isMode(Action a) {return a==Action::Cross || a==Action::Clear || a==Action::Cycle || a==Action::Pan;}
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

bool TriangleActivity::flush() {
  if(progressDirty) {
    saved.updateMarks(board.marks,board.state.complete);
    if(saveBoard(saved))progressDirty=false;
  }
  if(viewDirty) {
    char raw[64];std::snprintf(raw,sizeof(raw),"KLP-TRIANGLE-VIEW-1\n%d %d %d\n",viewport.zoom,viewport.firstX,viewport.firstY);
    if(atomicWrite(basePath+".view",raw))viewDirty=false;
  }
  saveFailed=progressDirty||viewDirty;return !progressDirty;
}
int TriangleActivity::fitZoom(const PuzzleLayout& l,bool readable) const {
  for(int z=0;z>=GridViewport::minZoom;--z) {
    auto candidate=viewport;candidate.zoom=z;
    auto v=candidate.view(l.board,board.graph.width,board.graph.height);
    if(v.columns==board.graph.width&&v.rows==board.graph.height)return z;
  }
  return readable?0:GridViewport::minZoom;
}
void TriangleActivity::onEnter() {
  Activity::onEnter();auto l=layout();viewport.zoom=fitZoom(l,true);
  const auto& g=board.graph;std::string raw;
  if(Storage.readFileToString("KLP",basePath+".checkpoint",g.cells()+15,raw)&&raw.substr(0,15)=="KLP-TRIANGLE-1\n"&&g.validMarks(raw.substr(15))){checkpoint=raw.substr(15);hasCheckpoint=true;}
  if(Storage.readFileToString("KLP",basePath+".view",64,raw)) {
    int z,x,y;char extra;
    if(std::sscanf(raw.c_str(),"KLP-TRIANGLE-VIEW-1\n%3d %3d %3d %c",&z,&x,&y,&extra)==3&&z>=GridViewport::minZoom&&
       z<=GridViewport::maxZoom&&x>=0&&x<g.width&&y>=0&&y<g.height){viewport.zoom=z;viewport.firstX=x;viewport.firstY=y;}
  }
  viewport.clamp(l.board,g.width,g.height);
  requestUpdate();
}
void TriangleActivity::onExit(){finishStroke();motion.reset();flush();Activity::onExit();}
void TriangleActivity::prepareForSleep(){finishStroke();motion.reset();flush();}
void TriangleActivity::changed(bool commit) {
  if(!commit)return;
  selected=error=-1;progressDirty=true;status.clear();
  if(++edits%12==0)fullRefresh=true;
  flush();
}
bool TriangleActivity::enabled(Action a) const {
  return a==Action::Undo?board.canUndo():a==Action::Redo?board.canRedo():
         a==Action::Minus?viewport.zoom>GridViewport::minZoom:a==Action::Plus?viewport.zoom<GridViewport::maxZoom:a!=Action::None;
}
void TriangleActivity::action(Action a,const PuzzleLayout& l) {
  if(!enabled(a))return;
  status.clear();
  if(isMode(a)) {
    mode=a==Action::Cross?Mode::White:a==Action::Clear?Mode::Clear:a==Action::Cycle?Mode::Cycle:Mode::Pan;
    selected=-1;
    return;
  }
  if(a==Action::Fill){dialog=Dialog::Direction;return;}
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
PuzzleLayout TriangleActivity::layout()const {
  return PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
}
Rect TriangleActivity::directionBox()const {
  const int w=std::min(renderer.getScreenWidth()-24,320),h=276;
  return {(renderer.getScreenWidth()-w)/2,(renderer.getScreenHeight()-h)/2,w,h};
}
Rect TriangleActivity::directionButton(int n)const {
  auto b=directionBox();int w=(b.w-28)/2;
  constexpr int cols[]={0,1,1,0},rows[]={0,0,1,1};
  return {b.x+10+cols[n-1]*(w+8),b.y+38+rows[n-1]*88,w,80};
}
bool TriangleActivity::extend(int target) {
  const auto& g=board.graph;
  if(tail<0)return false;
  bool edited=false;int x=tail%g.width,y=tail/g.width;
  if(x==target%g.width||y==target/g.width) {
    int step=x==target%g.width?g.width:1;
    for(int i=std::min(tail,target);i<=std::max(tail,target);i+=step)edited=g.mark(preview,i,strokeMark)||edited;
  } else edited=g.mark(preview,target,strokeMark);
  tail=target;if(edited)previewState=g.analyze(preview);return edited;
}
void TriangleActivity::finishStroke() {
  if(previewActive) {
    previewActive=false;tail=-1;
    auto next=std::move(preview);preview.clear();previewState={};
    changed(board.replace(std::move(next)));
  }
  previewPending=false;
}
void TriangleActivity::clearCell(int i) {
  auto next=board.marks;if(board.graph.mark(next,i,'.'))changed(board.replace(std::move(next)));
}
int TriangleActivity::locateError()const {return board.graph.firstError(board.marks,saved.definition.solution);}
void TriangleActivity::tap(Point p,const PuzzleLayout& l) {
  auto a=l.hit(p);if(a!=Action::None){action(a,l);return;}
  Cell c;const auto& g=board.graph;const auto v=view(l,overview);
  if(!v.hit(p,c))return;
  if(overview){overview=false;viewport.reveal(l.board,g.width,g.height,c);viewDirty=true;flush();return;}
  int i=index(c);status.clear();
  if(mode==Mode::Pan||!g.playable(i))return;
  char mark=mode==Mode::Cycle?g.cycle(board.marks[i]):mode==Mode::Triangle?static_cast<char>('0'+number):mode==Mode::White?'x':'.';
  auto next=board.marks;if(g.mark(next,i,mark)){changed(board.replace(std::move(next)));selected=i;}
}
void TriangleActivity::modalTap(Point p,const PuzzleLayout& l) {
  if(dialog==Dialog::Direction) {
    for(int n=1;n<=4;++n)if(directionButton(n).contains(p)){number=n;mode=Mode::Triangle;dialog=Dialog::None;return;}
    auto b=directionBox();if(Rect{b.x+8,b.y+b.h-54,b.w-16,44}.contains(p))dialog=Dialog::None;
    return;
  }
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
      if(atomicWrite(basePath+".checkpoint","KLP-TRIANGLE-1\n"+board.marks)){checkpoint=board.marks;hasCheckpoint=true;notice="Checkpoint saved";}
      else notice="Checkpoint could not be saved";
      dialog=Dialog::Notice;
    } else if(which==1&&hasCheckpoint){changed(board.replace(checkpoint));dialog=Dialog::None;}
  } else if(dialog==Dialog::Restart&&which==1){changed(board.replace(board.graph.blank()));dialog=Dialog::None;}
  else if(dialog==Dialog::Check&&which==1) {
    const int i=locateError();
    if(i>=0){error=i;overview=false;viewport.reveal(l.board,board.graph.width,board.graph.height,cell(i));viewDirty=true;flush();dialog=Dialog::None;}
  }
}
void TriangleActivity::loop() {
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
      if(!motion.dragging&&mode!=Mode::Pan&&mappedInput.wasScreenLongPress(lx,ly)) {
        selected=-1;clearCell(index(motion.cell));motion.reset();redraw=true;
      } else {
        const bool start=motion.move({hx,hy});
        if(motion.dragging&&mode!=Mode::Pan) {
          if(start){
            status.clear();selected=-1;tail=index(motion.cell);
            if(board.graph.playable(tail)){
              preview=board.marks;previewState=board.state;previewActive=true;
              strokeMark=mode==Mode::Cycle?board.graph.cycle(board.marks[tail]):mode==Mode::Triangle?static_cast<char>('0'+number):mode==Mode::White?'x':'.';
              extend(tail);
            } else tail=-1;
          }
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
namespace {
void drawTriangle(const GfxRenderer& renderer,Rect r,int mark) {
  bool left=mark==1||mark==4,top=mark==1||mark==2;
  for(int dy=0;dy<r.h;++dy) {
    int span=((top?r.h-dy:dy+1)*r.w+r.h-1)/r.h;
    renderer.fillRect(left?r.x:r.x+r.w-span,r.y+dy,span,1);
  }
}
}
void TriangleActivity::renderBoard(const GridView& v,bool miniature) {
  const auto& g=board.graph;const auto& state=previewActive?previewState:board.state;
  const auto& marks=previewActive?preview:board.marks;int pitch=v.cell;
  for(int y=v.firstY;y<v.firstY+v.rows;++y)for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    int i=y*g.width+x;auto r=v.cellRect({x,y});auto c=r.center();
    int pad=miniature?0:1;
    Rect inner{r.x+pad,r.y+pad,r.w-pad,r.h-pad};
    if(!g.playable(i)) {
      renderer.fillRect(inner.x,inner.y,inner.w,inner.h);
      if(g.clues[i]>=0&&pitch>=10) {
        int32_t advance=150;int top=12;
        renderer.getCodepointMetrics(SMALL_FONT_ID,'0',EpdFontFamily::BOLD,advance,top);
        auto type=ClueTypography::fit(std::max<int32_t>(1,advance),std::max(1,top),pitch-4,pitch-4,1);
        int pos=c.x-type.advance/2,baseline=c.y+type.height/2;
        renderer.fillRect(pos-1,baseline-type.height-1,type.advance+2,type.height+2,false);
        renderer.drawScaledCodepoint(SMALL_FONT_ID,static_cast<char>('0'+g.clues[i]),EpdFontFamily::BOLD,pos,baseline,type.scale);
        if(state.clueMatched[i])renderer.fillRect(pos-1,c.y,type.advance+2,1);
      }
    } else if(triangle(triangleValue(marks[i])))drawTriangle(renderer,inner,triangleValue(marks[i]));
    else if(marks[i]=='x'&&!miniature&&pitch>=6) {
      int z=std::max(1,pitch/12);renderer.fillRectDither(c.x-z,c.y-z,z*2+1,z*2+1,Color::DarkGray);
    }
    if(!miniature) {
      renderer.fillRectDither(r.x,r.y,r.w,1,Color::DarkGray);
      renderer.fillRectDither(r.x,r.y,1,r.h,Color::DarkGray);
      if(pitch>=12&&(state.conflict[i]||i==error)) {
        renderer.drawRect(r.x+2,r.y+2,r.w-4,r.h-4,2,false);
        renderer.drawRect(r.x+3,r.y+3,r.w-6,r.h-6,1,true);
      }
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
void TriangleActivity::renderDirection(){
  auto b=directionBox();renderer.fillRect(b.x,b.y,b.w,b.h,false);renderer.drawRect(b.x,b.y,b.w,b.h,2);
  text(renderer,{b.x+8,b.y+4,b.w-16,30},"Choose black triangle corner",true,UI_10_FONT_ID,true);
  for(int n=1;n<=4;++n){
    auto r=directionButton(n);renderer.drawRect(r.x,r.y,r.w,r.h,n==number?3:1);auto c=r.center();
    drawTriangle(renderer,{c.x-28,c.y-28,56,56},n);
  }
  button(renderer,{b.x+8,b.y+b.h-54,b.w-16,44},"Cancel");
}
void TriangleActivity::renderModal() {
  const auto& g=board.graph;
  if(dialog==Dialog::Direction){renderDirection();return;}
  if(dialog==Dialog::Tools) {
    auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
    renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
    text(renderer,{m.box.x+12,m.box.y+4,m.box.w-24,30},"Puzzle tools",true,UI_10_FONT_ID,true);
    for(auto b:m.buttons)button(renderer,b.box,label(b.action,overview,true),false,enabled(b.action));
    button(renderer,m.close,"Close");return;
  }
  auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
  auto line=[&](int y,const std::string& value){text(renderer,{m.box.x+12,m.box.y+y,m.box.w-24,28},value.c_str());};
  if(dialog==Dialog::Rules) {
    line(10,"Place black right-angle triangles.");
    line(38,"All white areas must form rectangles.");
    line(66,"Rotated 45-degree rectangles count too.");
    line(94,"Numbers count adjacent triangles.");
    line(130,"Corner chooses a triangle; Cycle rotates.");
    line(158,"White marks a full white cell.");
  } else if(dialog==Dialog::Check) {
    line(10,board.state.complete?"Solved!":"Check white rectangles");
    line(42,std::to_string(board.state.matched)+" / "+std::to_string(board.state.required)+" clues matched");
    line(74,std::to_string(board.state.conflicts)+" conflicting cells");
    int e=locateError();
    line(106,e>=0?"Incorrect mark or rule violation":"No conflicting marks found");
    button(renderer,m.buttons[1],"Locate error",false,e>=0);
  } else if(dialog==Dialog::Checkpoint) {
    line(12,"Puzzle checkpoint");line(48,!hasCheckpoint?"Save marks to return to later":"A checkpoint is saved");
    button(renderer,m.buttons[0],!hasCheckpoint?"Save checkpoint":"Replace checkpoint");
    button(renderer,m.buttons[1],"Restore checkpoint",false,hasCheckpoint);
  } else if(dialog==Dialog::Restart) {
    line(12,"Clear all triangle and white marks?");line(48,"You can undo this action");button(renderer,m.buttons[1],"Restart");
  } else line(24,notice);
  button(renderer,m.buttons[2],"Close");
}
void TriangleActivity::render(RenderLock&&) {
  const auto& g=board.graph;auto l=layout();auto v=view(l,overview);renderer.clearScreen();
  std::string title=saved.definition.displayTitle().empty()?gameName(saved.definition.game):saved.definition.displayTitle();
  while(!title.empty()&&renderer.getTextWidth(SMALL_FONT_ID,title.c_str())>l.title.w-4){size_t n=title.size()-1;while(n>0&&(static_cast<unsigned char>(title[n])&0xc0)==0x80)--n;title.resize(n);}
  text(renderer,l.title,title.c_str(),true,SMALL_FONT_ID);renderBoard(v,overview);
  const auto& state=previewActive?previewState:board.state;std::string msg;
  if(saveFailed)msg="Progress or view not saved";
  else if(state.complete)msg="Solved!";
  else if(overview)msg="Tap overview to jump";
  else if(!status.empty())msg=status;
  else if(state.conflicts)msg=std::to_string(state.conflicts)+" conflicting cells - Check";
  else if(mode==Mode::Pan)msg="Swipe to pan";
  else msg=std::to_string(state.matched)+" / "+std::to_string(state.required)+" clues | "+std::to_string(state.undecided)+" blank";
  text(renderer,l.status,msg.c_str(),true,SMALL_FONT_ID);
  for(auto b:l.buttons) {
    bool active=(b.action==Action::Fill&&mode==Mode::Triangle)||(b.action==Action::Cross&&mode==Mode::White)||(b.action==Action::Clear&&mode==Mode::Clear)||
      (b.action==Action::Cycle&&mode==Mode::Cycle)||(b.action==Action::Pan&&mode==Mode::Pan);
    std::string value=label(b.action,overview,true);
    if(b.action==Action::Fill) {constexpr const char* names[]={"NW","NE","SE","SW"};value=names[number-1];}
    button(renderer,b.box,value.c_str(),active||(b.action==Action::Overview&&overview),enabled(b.action));
  }
  if(dialog!=Dialog::None)renderModal();
  renderer.displayBuffer(fullRefresh?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
#ifdef SIMULATOR
  LOG_INF("KLP","KLP_SIM_TRIANGLE %s %s %d",saved.definition.game.c_str(),board.marks.c_str(),static_cast<int>(board.state.complete));
  LOG_INF("KLP","KLP_SIM_TRIANGLE_UI %d %d %d %d %d",static_cast<int>(mode),selected,number,viewport.zoom,static_cast<int>(overview));
  LOG_INF("KLP","KLP_SIM_TRIANGLE_VIEW %d %d %d %d %d",v.bounds.x,v.bounds.y,v.cell,v.firstX,v.firstY);
  if(dialog==Dialog::Direction)LOG_INF("KLP","KLP_SIM_DIRECTION");
  if(dialog==Dialog::Tools)LOG_INF("KLP","KLP_SIM_TOOLS");
#endif
  fullRefresh=false;
}
}
