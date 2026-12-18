#include "LinkAPixActivity.h"
#include <Arduino.h>
#include <HalStorage.h>
#include <cstdio>
#include "fontIds.h"

namespace klp {
namespace {
const char* label(Action a,bool overview) {
  switch(a) {
    case Action::Home:return "Library";case Action::Overview:return overview?"Grid":"Overview";
    case Action::Tools:return "Tools";case Action::Fill:return "Draw";case Action::Cross:return "White";
    case Action::Clear:return "Clear";case Action::Pan:return "Pan";
    case Action::Undo:return "Undo";case Action::Redo:return "Redo";case Action::Clue:return "Rules";
    case Action::Minus:return "-";case Action::Plus:return "+";case Action::Check:return "Check";
    case Action::Checkpoint:return "Checkpoint";case Action::Restart:return "Restart";case Action::Fit:return "Fit grid";
    default:return "";
  }
}
bool isMode(Action a) {return a==Action::Fill || a==Action::Cross || a==Action::Clear || a==Action::Pan;}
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

bool LinkAPixActivity::flush() {
  if(progressDirty) {
    saved.updateMarks(board.marks,board.state.complete);
    if(saveBoard(saved))progressDirty=false;
  }
  if(viewDirty) {
    char raw[64];std::snprintf(raw,sizeof(raw),"KLP-LINK-VIEW-1\n%d %d %d\n",viewport.zoom,viewport.firstX,viewport.firstY);
    if(atomicWrite(basePath+".view",raw))viewDirty=false;
  }
  saveFailed=progressDirty||viewDirty;return !progressDirty;
}
int LinkAPixActivity::fitZoom(const PuzzleLayout& l,bool readable) const {
  for(int z=0;z>=GridViewport::minZoom;--z) {
    auto candidate=viewport;candidate.zoom=z;
    auto v=candidate.view(l.board,board.graph.width,board.graph.height);
    if(v.columns==board.graph.width&&v.rows==board.graph.height)return z;
  }
  return readable?0:GridViewport::minZoom;
}
void LinkAPixActivity::onEnter() {
  Activity::onEnter();auto l=layout();viewport.zoom=fitZoom(l,true);
  const auto& g=board.graph;std::string raw;
  if(Storage.readFileToString("KLP",basePath+".checkpoint",g.cells()+16,raw)&&raw.substr(0,11)=="KLP-LINK-1\n"&&g.validMarks(raw.substr(11)))checkpoint=raw.substr(11);
  if(Storage.readFileToString("KLP",basePath+".view",64,raw)) {
    int z,x,y;char extra;
    if(std::sscanf(raw.c_str(),"KLP-LINK-VIEW-1\n%3d %3d %3d %c",&z,&x,&y,&extra)==3&&z>=GridViewport::minZoom&&
       z<=GridViewport::maxZoom&&x>=0&&x<g.width&&y>=0&&y<g.height){viewport.zoom=z;viewport.firstX=x;viewport.firstY=y;}
  }
  viewport.clamp(l.board,g.width,g.height);
  // A board of only single-cell clues is already solved without a gesture.
  if(board.state.complete&&!saved.completed){progressDirty=true;flush();}
  requestUpdate();
}
void LinkAPixActivity::onExit(){finishStroke();motion.reset();flush();Activity::onExit();}
void LinkAPixActivity::prepareForSleep(){finishStroke();motion.reset();flush();}
void LinkAPixActivity::changed(bool commit) {
  if(!commit)return;
  selected=error=-1;progressDirty=true;status.clear();
  if(++edits%12==0)fullRefresh=true;
  flush();
}
bool LinkAPixActivity::enabled(Action a) const {
  return a==Action::Undo?board.canUndo():a==Action::Redo?board.canRedo():
         a==Action::Minus?viewport.zoom>GridViewport::minZoom:a==Action::Plus?viewport.zoom<GridViewport::maxZoom:a!=Action::None;
}
void LinkAPixActivity::action(Action a,const PuzzleLayout& l) {
  if(!enabled(a))return;
  status.clear();
  if(isMode(a)) {
    mode=a==Action::Fill?Mode::Draw:a==Action::Cross?Mode::White:a==Action::Clear?Mode::Clear:Mode::Pan;
    if(mode!=Mode::Draw)selected=-1;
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
bool LinkAPixActivity::extend(int target) {
  bool moved=stroke.extend(board.state,board.marks,target);status=stroke.feedback;
  if(moved) {
    preview=stroke.marks(board.state,board.marks);previewState=board.graph.analyze(preview);
    // Never paint or commit malformed connectivity, even in a preview.
    if(!previewState.valid){preview.clear();stroke.reset();status="Invalid path";return false;}
  }
  return moved;
}
void LinkAPixActivity::finishStroke() {
  if(stroke.active()) {
    int tail=stroke.complete()?-1:stroke.tail();auto next=stroke.marks(board.state,board.marks);
    const auto feedback=status;stroke.reset();preview.clear();previewState={};
    const bool commit=board.replace(std::move(next));changed(commit);
    if(commit){selected=board.graph.canStart(board.state,tail)?tail:-1;status=feedback;}
  }
  previewPending=false;
}
void LinkAPixActivity::clearCell(int i) {
  int p=board.state.owner[i];auto next=board.marks;
  if(p>=0)for(int c:board.state.paths[p])next[c]='.';
  else if(next[i]=='x')next[i]='.';
  changed(board.replace(std::move(next)));
}
void LinkAPixActivity::tap(Point p,const PuzzleLayout& l) {
  const auto a=l.hit(p);if(a!=Action::None){action(a,l);return;}
  Cell c;const auto& g=board.graph;
  if(!view(l,overview).hit(p,c))return;
  if(overview){overview=false;viewport.reveal(l.board,g.width,g.height,c);viewDirty=true;flush();return;}
  const int i=index(c);status.clear();
  if(mode==Mode::Clear){clearCell(i);return;}
  if(mode==Mode::White) {
    if(g.clues[i]||board.state.owner[i]>=0){status="Only an unused cell can be marked white";return;}
    auto next=board.marks;next[i]=next[i]=='x'?'.':'x';changed(board.replace(std::move(next)));return;
  }
  if(mode!=Mode::Draw)return;
  if(selected>=0&&selected!=i&&(selected%g.width==i%g.width||selected/g.width==i/g.width)) {
    if(stroke.begin(board.state,selected)) {
      const bool moved=extend(i);finishStroke();if(moved||!status.empty())return;
    }
  }
  selected=selected!=i&&g.canStart(board.state,i)?i:-1;
}
void LinkAPixActivity::modalTap(Point p,const PuzzleLayout& l) {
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
      if(atomicWrite(basePath+".checkpoint","KLP-LINK-1\n"+board.marks)){checkpoint=board.marks;notice="Checkpoint saved";}
      else notice="Checkpoint could not be saved";
      dialog=Dialog::Notice;
    } else if(which==1&&!checkpoint.empty()){changed(board.replace(checkpoint));dialog=Dialog::None;}
  } else if(dialog==Dialog::Restart&&which==1){changed(board.replace(board.graph.blank()));dialog=Dialog::None;}
  else if(dialog==Dialog::Check&&which==1) {
    const int i=board.graph.firstError(board.marks,saved.definition.solution);
    if(i>=0){error=i;overview=false;viewport.reveal(l.board,board.graph.width,board.graph.height,cell(i));viewDirty=true;flush();dialog=Dialog::None;}
  }
}
void LinkAPixActivity::loop() {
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
        if(motion.dragging&&mode==Mode::Draw) {
          if(start){status.clear();stroke.begin(board.state,index(motion.cell));}
          Cell target;
          if(stroke.active()&&v.hit({hx,hy},target,true)) {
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
void LinkAPixActivity::renderBoard(const GridView& v,bool miniature) {
  const auto& g=board.graph;const auto& state=preview.empty()?board.state:previewState;
  const auto& marks=preview.empty()?board.marks:preview;
  const bool picture=miniature&&state.complete;
  const int anchor=stroke.active()?stroke.tail():selected;
  const int active=anchor>=0?state.owner[anchor]:-1;
  const int pitch=v.cell;
  for(int y=v.firstY;y<v.firstY+v.rows;++y)for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    const int i=y*g.width+x;auto r=v.cellRect({x,y});auto c=r.center();
    if(miniature) {
      if(state.ink[i])renderer.fillRect(r.x,r.y,r.w,r.h);
      else if(linkMask(marks[i])>0||g.clues[i])renderer.fillRectDither(r.x,r.y,r.w,r.h,Color::LightGray);
      continue;
    }
    if(state.ink[i])renderer.fillRect(r.x+1,r.y+1,r.w-1,r.h-1);
    else {
      int mask=linkMask(marks[i]);
      if(mask>0) {
        const bool focus=active>=0&&state.owner[i]==active;
        int thick=std::max(2,pitch/(focus?4:6)),cx=c.x-thick/2,cy=c.y-thick/2;
        auto line=[&](int a,int b,int w,int h) {if(focus)renderer.fillRect(a,b,w,h);else renderer.fillRectDither(a,b,w,h,Color::DarkGray);};
        if(mask&1)line(cx,r.y,thick,c.y-r.y+1);
        if(mask&2)line(c.x,cy,r.x+r.w-c.x,thick);
        if(mask&4)line(cx,c.y,thick,r.y+r.h-c.y);
        if(mask&8)line(r.x,cy,c.x-r.x+1,thick);
        line(cx,cy,thick,thick);
      } else if(marks[i]=='x')renderer.fillRect(c.x-pitch/6,c.y-1,std::max(3,pitch/3),2);
    }
    if(g.clues[i]) {
      const auto number=std::to_string(g.clues[i]);
      Rect inner{r.x+2,r.y+2,r.w-3,r.h-3};
      int font=pitch>=30?UI_10_FONT_ID:SMALL_FONT_ID;
      if(renderer.getLineHeight(font)>inner.h-2||renderer.getTextWidth(font,number.c_str())>inner.w-2)font=SMALL_FONT_ID;
      if(renderer.getLineHeight(font)<=inner.h-2&&renderer.getTextWidth(font,number.c_str())<=inner.w-2) {
        if(!state.ink[i]&&state.owner[i]>=0) {
          int w=renderer.getTextWidth(font,number.c_str())+2,h=renderer.getLineHeight(font);
          renderer.fillRect(c.x-w/2,c.y-h/2,w,h,false);
        }
        text(renderer,inner,number.c_str(),!state.ink[i],font);
      } else if(!state.ink[i]) {
        int32_t advance=150;int top=12;
        renderer.getCodepointMetrics(SMALL_FONT_ID,'0',EpdFontFamily::REGULAR,advance,top);
        auto type=ClueTypography::fit(std::max<int32_t>(1,advance),std::max(1,top),inner.w,inner.h,static_cast<int>(number.size()));
        const int w=number.size()*type.advance+(number.size()-1)*type.gap;
        if(w<=inner.w&&type.height<=inner.h) {
          int pos=c.x-w/2,y0=c.y-type.height/2;
          if(state.owner[i]>=0)renderer.fillRect(pos-1,y0,w+2,type.height+1,false);
          for(char digit:number)pos+=renderer.drawScaledCodepoint(SMALL_FONT_ID,digit,EpdFontFamily::REGULAR,pos,y0+type.height,type.scale)+type.gap;
        }
      }
    }
    if(i==anchor)renderer.drawRect(r.x+1,r.y+1,r.w-2,r.h-2,2,!state.ink[i]);
    if(i==error){renderer.drawRect(r.x+2,r.y+2,r.w-4,r.h-4,2,false);renderer.drawRect(r.x+4,r.y+4,r.w-8,r.h-8,1,true);}
  }
  if(picture)return;
  if(!miniature) {
    for(int i=0;i<=v.columns;++i) {
      int x=v.bounds.x+i*pitch;
      renderer.fillRectDither(x,v.bounds.y,1,v.bounds.h+1,Color::DarkGray);
    }
    for(int i=0;i<=v.rows;++i) {
      int y=v.bounds.y+i*pitch;
      renderer.fillRectDither(v.bounds.x,y,v.bounds.w+1,1,Color::DarkGray);
    }
    renderer.drawRect(v.bounds.x,v.bounds.y,v.bounds.w+1,v.bounds.h+1);
  } else {
    auto detail=view(layout());
    auto first=v.cellRect({detail.firstX,detail.firstY});
    renderer.drawRect(first.x,first.y,detail.columns*pitch,detail.rows*pitch,2,true);
  }
}
void LinkAPixActivity::renderModal() {
  if(dialog==Dialog::Tools) {
    auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
    renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2,true);
    text(renderer,{m.box.x+12,m.box.y+4,m.box.w-24,30},"Puzzle tools",true,UI_10_FONT_ID,true);
    for(auto b:m.buttons)button(renderer,b.box,label(b.action,overview),false,enabled(b.action));
    button(renderer,m.close,"Close");return;
  }
  auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2,true);
  auto line=[&](int y,const std::string& value){text(renderer,{m.box.x+12,m.box.y+y,m.box.w-24,28},value.c_str());};
  if(dialog==Dialog::Rules) {
    line(12,"Connect equal numbers.");
    line(44,"Use exactly that many cells.");
    line(76,"Drag or tap along rows and columns.");
    line(108,"Backtrack or hold a path to clear.");
    line(140,"1 is filled; white marks are optional.");
  } else if(dialog==Dialog::Check) {
    line(12,board.state.complete?"Solved!":"Check paths");
    line(44,std::to_string(board.state.confirmed)+" / "+std::to_string(board.state.required)+" pairs connected");
    const int e=board.graph.firstError(board.marks,saved.definition.solution);
    line(76,saved.definition.solution.empty()?"No reference solution":e>=0?"Incorrect mark found":"No incorrect marks found");
    button(renderer,m.buttons[1],"Locate error",false,e>=0);
  } else if(dialog==Dialog::Checkpoint) {
    line(12,"Puzzle checkpoint");line(48,checkpoint.empty()?"Save marks to return to later":"A checkpoint is saved");
    button(renderer,m.buttons[0],checkpoint.empty()?"Save checkpoint":"Replace checkpoint");
    button(renderer,m.buttons[1],"Restore checkpoint",false,!checkpoint.empty());
  } else if(dialog==Dialog::Restart) {
    line(12,"Clear all paths and white marks?");line(48,"You can undo this action");button(renderer,m.buttons[1],"Restart");
  } else line(24,notice);
  button(renderer,m.buttons[2],"Close");
}
void LinkAPixActivity::render(RenderLock&&) {
  auto l=layout();auto v=view(l,overview);renderer.clearScreen();
  std::string title=saved.definition.displayTitle().empty()?"Link-a-Pix":saved.definition.displayTitle();
  while(!title.empty()&&renderer.getTextWidth(SMALL_FONT_ID,title.c_str())>l.title.w-4){size_t n=title.size()-1;while(n>0&&(static_cast<unsigned char>(title[n])&0xc0)==0x80)--n;title.resize(n);}
  text(renderer,l.title,title.c_str(),true,SMALL_FONT_ID);renderBoard(v,overview);
  const auto& state=preview.empty()?board.state:previewState;
  std::string msg=status;
  if(saveFailed)msg="Progress or view not saved";
  else if(state.complete)msg=overview?"Finished picture":"Solved!";
  else if(overview)msg="Tap overview to jump";
  else if(!status.empty())msg=status;
  else if(stroke.active())msg=std::to_string(stroke.length())+" / "+std::to_string(stroke.required())+" cells";
  else if(mode==Mode::Draw&&selected>=0) {
    int p=state.owner[selected],n=p>=0?static_cast<int>(state.paths[p].size()):1,clue=p>=0?board.graph.clues[state.paths[p].front()]:board.graph.clues[selected];
    msg=std::to_string(n)+" / "+std::to_string(clue)+" cells";
  } else if(mode==Mode::Pan)msg="Swipe to pan";
  else msg=std::to_string(state.confirmed)+" / "+std::to_string(state.required)+" pairs connected";
  text(renderer,l.status,msg.c_str(),true,SMALL_FONT_ID);
  for(auto b:l.buttons)if(b.action!=Action::None) {
    bool activeMode=(b.action==Action::Fill&&mode==Mode::Draw)||(b.action==Action::Cross&&mode==Mode::White)||
      (b.action==Action::Clear&&mode==Mode::Clear)||(b.action==Action::Pan&&mode==Mode::Pan);
    button(renderer,b.box,label(b.action,overview),activeMode||(b.action==Action::Overview&&overview),enabled(b.action));
  }
  if(dialog!=Dialog::None)renderModal();
  renderer.displayBuffer(fullRefresh?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
#ifdef SIMULATOR
  LOG_INF("KLP","KLP_SIM_LINK %s %d %d",board.marks.substr(0,20).c_str(),board.state.confirmed,static_cast<int>(board.state.complete));
  LOG_INF("KLP","KLP_SIM_LINK_UI %d %d %d %d",static_cast<int>(mode),selected,viewport.zoom,static_cast<int>(overview));
  LOG_INF("KLP","KLP_SIM_LINK_VIEW %d %d %d %d %d",v.bounds.x,v.bounds.y,v.cell,v.firstX,v.firstY);
#endif
  fullRefresh=false;
}
}
