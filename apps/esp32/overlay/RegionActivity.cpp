#include "RegionActivity.h"
#include <Arduino.h>
#include <HalStorage.h>
#include <cstdio>
#include "fontIds.h"

namespace klp {
namespace {
const char* label(Action a,bool overview,bool fillomino) {
  switch(a) {
    case Action::Home:return "Library";case Action::Overview:return overview?"Grid":"Overview";
    case Action::Tools:return "Tools";case Action::Fill:return fillomino?"Enter":"Draw";case Action::Cross:return "Number";case Action::Cycle:return "Pick";
    case Action::Clear:return fillomino?"Clear":"Delete";case Action::Pan:return "Pan";
    case Action::Undo:return "Undo";case Action::Redo:return "Redo";case Action::Clue:return "Rules";
    case Action::Minus:return "-";case Action::Plus:return "+";case Action::Check:return "Check";
    case Action::Checkpoint:return "Checkpoint";case Action::Restart:return "Restart";case Action::Fit:return "Fit grid";
    default:return "";
  }
}
bool isMode(Action a) {return a==Action::Fill || a==Action::Clear || a==Action::Cycle || a==Action::Pan;}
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

bool RegionActivity::flush() {
  if(progressDirty) {
    saved.updateMarks(board.marks,board.state.complete);
    if(saveBoard(saved))progressDirty=false;
  }
  if(viewDirty) {
    char raw[64];std::snprintf(raw,sizeof(raw),"KLP-REGION-VIEW-1\n%d %d %d\n",viewport.zoom,viewport.firstX,viewport.firstY);
    if(atomicWrite(basePath+".view",raw))viewDirty=false;
  }
  saveFailed=progressDirty||viewDirty;return !progressDirty;
}
int RegionActivity::fitZoom(const PuzzleLayout& l,bool readable) const {
  for(int z=0;z>=GridViewport::minZoom;--z) {
    auto candidate=viewport;candidate.zoom=z;
    auto v=candidate.view(l.board,board.graph.width,board.graph.height);
    if(v.columns==board.graph.width&&v.rows==board.graph.height)return z;
  }
  return readable?0:GridViewport::minZoom;
}
void RegionActivity::onEnter() {
  Activity::onEnter();auto l=layout();viewport.zoom=fitZoom(l,true);
  const auto& g=board.graph;std::string raw;
  if(Storage.readFileToString("KLP",basePath+".checkpoint",(g.fillomino?g.cells():12*g.cells())+13,raw)&&raw.substr(0,13)=="KLP-REGION-1\n"&&g.validMarks(raw.substr(13))){checkpoint=raw.substr(13);hasCheckpoint=true;}
  if(Storage.readFileToString("KLP",basePath+".view",64,raw)) {
    int z,x,y;char extra;
    if(std::sscanf(raw.c_str(),"KLP-REGION-VIEW-1\n%3d %3d %3d %c",&z,&x,&y,&extra)==3&&z>=GridViewport::minZoom&&
       z<=GridViewport::maxZoom&&x>=0&&x<g.width&&y>=0&&y<g.height){viewport.zoom=z;viewport.firstX=x;viewport.firstY=y;}
  }
  viewport.clamp(l.board,g.width,g.height);
  requestUpdate();
}
void RegionActivity::onExit(){finishStroke();motion.reset();flush();Activity::onExit();}
void RegionActivity::prepareForSleep(){finishStroke();motion.reset();flush();}
void RegionActivity::changed(bool commit) {
  if(!commit)return;
  selected=error=-1;progressDirty=true;status.clear();
  if(++edits%12==0)fullRefresh=true;
  flush();
}
bool RegionActivity::enabled(Action a) const {
  return a==Action::Undo?board.canUndo():a==Action::Redo?board.canRedo():
         a==Action::Minus?viewport.zoom>GridViewport::minZoom:a==Action::Plus?viewport.zoom<GridViewport::maxZoom:a!=Action::None;
}
void RegionActivity::action(Action a,const PuzzleLayout& l) {
  if(!enabled(a))return;
  status.clear();
  if(isMode(a)) {
    mode=a==Action::Fill?Mode::Draw:a==Action::Clear?Mode::Clear:a==Action::Cycle?Mode::Pick:Mode::Pan;
    selected=-1;
    return;
  }
  if(a==Action::Cross&&board.graph.fillomino){dialog=Dialog::Number;return;}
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
PuzzleLayout RegionActivity::layout()const {
  auto l=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  if(!board.graph.fillomino) {
    constexpr Action controls[]={Action::Fill,Action::Clear,Action::Pan,Action::Undo,Action::Minus,Action::Plus};
    int span=l.board.w+PuzzleLayout::gap,y=l.buttons[3].box.y;
    for(int i=0;i<8;++i) {
      if(i>=6){l.buttons[i+3]={Action::None,{}};continue;}
      int left=i*span/6,right=(i+1)*span/6-PuzzleLayout::gap;
      l.buttons[i+3]={controls[i],{PuzzleLayout::margin+left,y,right-left,PuzzleLayout::buttonHeight}};
    }
  }
  return l;
}
Rect RegionActivity::numberBox()const {
  const int w=std::min(renderer.getScreenWidth()-24,480),h=104+48*((board.graph.cells()+7)/8);
  return {(renderer.getScreenWidth()-w)/2,(renderer.getScreenHeight()-h)/2,w,h};
}
Rect RegionActivity::numberButton(int n)const {
  auto b=numberBox();int span=(b.w-16)/8;
  return {b.x+8+(n-1)%8*span,b.y+38+(n-1)/8*48,span-4,44};
}
bool RegionActivity::extend(int target) {
  const auto& g=board.graph;
  if(g.fillomino) {
    if(tail<0)return false;
    bool changed=false;int x=tail%g.width,y=tail/g.width;
    // Fill each row/column segment between sampled touch positions; a
    // diagonal sample only enters its destination, never invents a corner.
    if(x==target%g.width||y==target/g.width) {
      int step=x==target%g.width?g.width:1;
      for(int i=std::min(tail,target);i<=std::max(tail,target);i+=step)changed=g.number(preview,i,mode==Mode::Clear?0:number)||changed;
    } else changed=g.number(preview,target,mode==Mode::Clear?0:number);
    tail=target;if(changed)previewState=g.analyze(preview);return changed;
  }
  auto next=board.marks;
  if(!g.rectangle(next,tail,target)) {
    // A blocked rectangle must not commit an older, valid preview.
    preview=board.marks;previewState=board.state;status="Rectangle overlaps or is unchanged";return true;
  }
  preview=std::move(next);previewState=g.analyze(preview);
  int area=(std::abs(tail/g.width-target/g.width)+1)*(std::abs(tail%g.width-target%g.width)+1);
  status="Rectangle area: "+std::to_string(area)+(previewState.matched[tail]?" | Matched":" | Check clue");return true;
}
void RegionActivity::finishStroke() {
  if(previewActive) {
    previewActive=false;tail=-1;
    auto next=std::move(preview);preview.clear();previewState={};
    changed(board.replace(std::move(next)));
  }
  previewPending=false;
}
void RegionActivity::clearCell(int i) {
  auto next=board.marks;const auto& g=board.graph;
  bool edited=g.fillomino?g.number(next,i,0):g.rectangle(next,i,i,true);
  if(edited)changed(board.replace(std::move(next)));
}
int RegionActivity::locateError()const {return board.graph.firstError(board.marks,saved.definition.solution);}
void RegionActivity::tap(Point p,const PuzzleLayout& l) {
  auto a=l.hit(p);if(a!=Action::None){action(a,l);return;}
  Cell c;const auto& g=board.graph;const auto v=view(l,overview);
  if(!v.hit(p,c))return;
  if(overview){overview=false;viewport.reveal(l.board,g.width,g.height,c);viewDirty=true;flush();return;}
  int i=index(c);status.clear();
  if(mode==Mode::Clear){clearCell(i);return;}
  if(mode==Mode::Pan)return;
  if(mode==Mode::Groups){selected=board.state.owner[i]>=0?i:-1;return;}
  if(g.fillomino) {
    if(mode==Mode::Pick){int n=regionValue(board.marks[i]);if(n>0){number=n;mode=Mode::Draw;}return;}
    auto next=board.marks;if(g.number(next,i,number))changed(board.replace(std::move(next)));
  } else {
    if(selected<0){
      if(g.clues[i]==1&&board.state.owner[i]<0){auto next=board.marks;if(g.rectangle(next,i,i))changed(board.replace(std::move(next)));}
      else selected=i;
      return;
    }
    auto next=board.marks;if(g.rectangle(next,selected,i))changed(board.replace(std::move(next)));
    else status="Rectangle overlaps or is unchanged";
    selected=-1;
  }
}
void RegionActivity::modalTap(Point p,const PuzzleLayout& l) {
  if(dialog==Dialog::Number) {
    for(int n=1;n<=board.graph.cells();++n)if(numberButton(n).contains(p)){number=n;mode=Mode::Draw;dialog=Dialog::None;return;}
    auto b=numberBox();if(Rect{b.x+8,b.y+b.h-54,b.w-16,44}.contains(p))dialog=Dialog::None;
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
  if(dialog==Dialog::Rules&&board.graph.fillomino&&which==1){mode=mode==Mode::Groups?Mode::Draw:Mode::Groups;selected=-1;dialog=Dialog::None;}
  else if(dialog==Dialog::Checkpoint) {
    if(which==0) {
      if(atomicWrite(basePath+".checkpoint","KLP-REGION-1\n"+board.marks)){checkpoint=board.marks;hasCheckpoint=true;notice="Checkpoint saved";}
      else notice="Checkpoint could not be saved";
      dialog=Dialog::Notice;
    } else if(which==1&&hasCheckpoint){changed(board.replace(checkpoint));dialog=Dialog::None;}
  } else if(dialog==Dialog::Restart&&which==1){changed(board.replace(board.graph.blank()));dialog=Dialog::None;}
  else if(dialog==Dialog::Check&&which==1) {
    const int i=locateError();
    if(i>=0){error=i;overview=false;viewport.reveal(l.board,board.graph.width,board.graph.height,cell(i));viewDirty=true;flush();dialog=Dialog::None;}
  }
}
void RegionActivity::loop() {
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
      if(!motion.dragging&&mode!=Mode::Pan&&mode!=Mode::Pick&&mode!=Mode::Groups&&mappedInput.wasScreenLongPress(lx,ly)) {
        selected=-1;clearCell(index(motion.cell));motion.reset();redraw=true;
      } else {
        const bool start=motion.move({hx,hy});
        if(motion.dragging&&(mode==Mode::Draw||(board.graph.fillomino&&mode==Mode::Clear))) {
          if(start){status.clear();selected=-1;preview=board.marks;previewState=board.state;previewActive=true;tail=index(motion.cell);if(board.graph.fillomino)extend(tail);}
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
void RegionActivity::renderBoard(const GridView& v,bool miniature) {
  const auto& g=board.graph;const auto& state=previewActive?previewState:board.state;
  const auto& marks=previewActive?preview:board.marks;int pitch=v.cell;
  const int focus=mode==Mode::Groups&&selected>=0?state.owner[selected]:-1;
  for(int y=v.firstY;y<v.firstY+v.rows;++y)for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    int i=y*g.width+x;auto r=v.cellRect({x,y});auto c=r.center();
    if(state.matched[i]||(!miniature&&focus>=0&&state.owner[i]==focus))renderer.fillRectDither(r.x+1,r.y+1,r.w-1,r.h-1,Color::LightGray);
    if(state.owner[i]>=0) {
      const int thick=std::max(2,pitch/(focus>=0&&state.owner[i]==focus?8:15));
      for(int d=0;d<4;++d) {
        int j=g.neighbor(i,d);if(j>=0&&state.owner[j]==state.owner[i])continue;
        if(d==0)renderer.fillRect(r.x,r.y,r.w,thick);
        if(d==1)renderer.fillRect(r.x+r.w-thick,r.y,thick,r.h);
        if(d==2)renderer.fillRect(r.x,r.y+r.h-thick,r.w,thick);
        if(d==3)renderer.fillRect(r.x,r.y,thick,r.h);
      }
    }
    renderer.fillRectDither(r.x,r.y,r.w,1,Color::DarkGray);
    renderer.fillRectDither(r.x,r.y,1,r.h,Color::DarkGray);
    int value=g.fillomino?regionValue(marks[i]):g.clues[i];
    if(value>0&&pitch>=10) {
      auto digits=std::to_string(value);
      auto style=g.clues[i]?EpdFontFamily::BOLD:EpdFontFamily::REGULAR;
      int32_t advance=150;int top=12;
      renderer.getCodepointMetrics(SMALL_FONT_ID,'0',style,advance,top);
      auto type=ClueTypography::fit(std::max<int32_t>(1,advance),std::max(1,top),r.w-6,r.h-6,static_cast<int>(digits.size()));
      int w=static_cast<int>(digits.size())*type.advance+(static_cast<int>(digits.size())-1)*type.gap;
      int pos=c.x-w/2,baseline=c.y+type.height/2;
      if(w>0&&w<r.w-2&&type.height>0&&type.height<r.h-2) {
        renderer.fillRect(pos-1,baseline-type.height,w+2,type.height+1,false);
        for(char d:digits)pos+=renderer.drawScaledCodepoint(SMALL_FONT_ID,d,style,pos,baseline,type.scale)+type.gap;
      }
    }
    if(g.fillomino&&g.clues[i]&&pitch>=16)renderer.fillRect(r.x+3,r.y+3,3,3);
    if(!miniature&&i==selected&&!g.fillomino)renderer.drawRect(r.x+2,r.y+2,r.w-4,r.h-4,2);
    if(!miniature&&pitch>=12&&(state.conflict[i]||i==error)) {
      renderer.drawRect(r.x+3,r.y+3,r.w-6,r.h-6,2,false);
      renderer.drawRect(r.x+4,r.y+4,r.w-8,r.h-8,1,true);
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
void RegionActivity::renderNumber(){
  auto b=numberBox();renderer.fillRect(b.x,b.y,b.w,b.h,false);renderer.drawRect(b.x,b.y,b.w,b.h,2);
  text(renderer,{b.x+8,b.y+4,b.w-16,30},"Select region size",true,UI_10_FONT_ID,true);
  for(int n=1;n<=board.graph.cells();++n)button(renderer,numberButton(n),std::to_string(n).c_str(),n==number);
  button(renderer,{b.x+8,b.y+b.h-54,b.w-16,44},"Cancel");
}
void RegionActivity::renderModal() {
  const auto& g=board.graph;
  if(dialog==Dialog::Number){renderNumber();return;}
  if(dialog==Dialog::Tools) {
    auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
    renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
    text(renderer,{m.box.x+12,m.box.y+4,m.box.w-24,30},"Puzzle tools",true,UI_10_FONT_ID,true);
    for(auto b:m.buttons)button(renderer,b.box,label(b.action,overview,g.fillomino),false,enabled(b.action));
    button(renderer,m.close,"Close");return;
  }
  auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
  auto line=[&](int y,const std::string& value){text(renderer,{m.box.x+12,m.box.y+y,m.box.w-24,28},value.c_str());};
  if(dialog==Dialog::Rules) {
    if(g.fillomino) {
      line(10,"Fill every cell with its region size.");
      line(38,"Equal neighbors belong to one region.");
      line(66,"Each region must contain that many cells.");
      line(94,"Number selects a size; Pick copies a cell.");
      line(130,"Tap or drag to non-givens.");
      button(renderer,m.buttons[1],mode==Mode::Groups?"Exit group inspection":"Inspect groups");
    } else {
      line(10,"Cover the board with rectangles.");
      line(38,"Each contains exactly one number.");
      line(66,"The number must equal its area.");
      line(94,"Tap opposite corners or drag.");
      line(130,"Delete removes the whole rectangle.");
    }
  } else if(dialog==Dialog::Check) {
    line(10,board.state.complete?"Solved!":"Check regions");
    line(42,std::to_string(board.state.correct)+" / "+std::to_string(g.cells())+" cells in matching regions");
    line(74,std::to_string(board.state.conflicts)+" conflicting cells");
    int e=locateError();
    line(106,e>=0?"Incorrect mark or rule violation":"No conflicting marks found");
    button(renderer,m.buttons[1],"Locate error",false,e>=0);
  } else if(dialog==Dialog::Checkpoint) {
    line(12,"Puzzle checkpoint");line(48,!hasCheckpoint?"Save marks to return to later":"A checkpoint is saved");
    button(renderer,m.buttons[0],!hasCheckpoint?"Save checkpoint":"Replace checkpoint");
    button(renderer,m.buttons[1],"Restore checkpoint",false,hasCheckpoint);
  } else if(dialog==Dialog::Restart) {
    line(12,"Clear all entered regions?");line(48,"You can undo this action");button(renderer,m.buttons[1],"Restart");
  } else line(24,notice);
  button(renderer,m.buttons[2],"Close");
}
void RegionActivity::render(RenderLock&&) {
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
  else if(mode==Mode::Groups) {
    int owner=selected>=0?state.owner[selected]:-1;
    msg=owner<0?"Groups: tap a number to inspect":"Region "+std::to_string(std::count(state.owner.begin(),state.owner.end(),owner))+" / "+std::to_string(regionValue(board.marks[selected]))+" cells";
  }
  else if(mode==Mode::Pick)msg="Tap a number to copy it";
  else if(mode==Mode::Pan)msg="Swipe to pan";
  else if(!g.fillomino&&selected>=0)msg="Tap the opposite corner";
  else msg=(g.fillomino?"Size "+std::to_string(number)+" | ":"")+std::to_string(state.correct)+" / "+std::to_string(g.cells())+" cells matched";
  text(renderer,l.status,msg.c_str(),true,SMALL_FONT_ID);
  for(auto b:l.buttons) {
    if(b.action==Action::None)continue;
    bool active=(b.action==Action::Fill&&mode==Mode::Draw)||(b.action==Action::Clear&&mode==Mode::Clear)||
      (b.action==Action::Cycle&&mode==Mode::Pick)||(b.action==Action::Pan&&mode==Mode::Pan);
    auto value=b.action==Action::Cross?"Num "+std::to_string(number):std::string(label(b.action,overview,g.fillomino));
    button(renderer,b.box,value.c_str(),active||(b.action==Action::Overview&&overview),enabled(b.action));
  }
  if(dialog!=Dialog::None)renderModal();
  renderer.displayBuffer(fullRefresh?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
#ifdef SIMULATOR
  LOG_INF("KLP","KLP_SIM_REGION %s %s %d",saved.definition.game.c_str(),board.marks.c_str(),static_cast<int>(board.state.complete));
  LOG_INF("KLP","KLP_SIM_REGION_UI %d %d %d %d %d",static_cast<int>(mode),selected,number,viewport.zoom,static_cast<int>(overview));
  LOG_INF("KLP","KLP_SIM_REGION_VIEW %d %d %d %d %d",v.bounds.x,v.bounds.y,v.cell,v.firstX,v.firstY);
  if(dialog==Dialog::Number)LOG_INF("KLP","KLP_SIM_NUMBER");
  if(dialog==Dialog::Tools)LOG_INF("KLP","KLP_SIM_TOOLS");
#endif
  fullRefresh=false;
}
}
