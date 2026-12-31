#include "LogigramActivity.h"
#include "fontIds.h"
#include <sstream>
#include <HalStorage.h>
#include <cstdio>

namespace klp {
namespace {
void text(const GfxRenderer& g,Rect r,const char* value,bool center,int font) {
  const int width=g.getTextWidth(font,value),height=g.getLineHeight(font);
  if(r.w<4||height>r.h)return;
  auto displayed=width>r.w-4?g.truncatedText(font,value,r.w-4):std::string(value);
  const int shownWidth=g.getTextWidth(font,displayed.c_str());
  g.drawText(font,r.x+(center?(r.w-shownWidth)/2:2),r.y+(r.h-height)/2,displayed.c_str(),true,EpdFontFamily::REGULAR);
}
void button(const GfxRenderer& g,Rect r,const char* value,bool active=false,bool enabled=true) {
  if(active)g.fillRect(r.x,r.y,r.w,r.h);
  else if(enabled)g.drawRect(r.x,r.y,r.w,r.h);
  else {
    g.fillRectDither(r.x,r.y,r.w,1,Color::LightGray);
    g.fillRectDither(r.x,r.y+r.h-1,r.w,1,Color::LightGray);
    g.fillRectDither(r.x,r.y,1,r.h,Color::LightGray);
    g.fillRectDither(r.x+r.w-1,r.y,1,r.h,Color::LightGray);
  }
  int font=UI_10_FONT_ID;
  if(g.getTextWidth(font,value)>r.w-4||g.getLineHeight(font)>r.h)font=SMALL_FONT_ID;
  const int width=g.getTextWidth(font,value),height=g.getLineHeight(font);
  if(width<=r.w-2&&height<=r.h)g.drawText(font,r.x+(r.w-width)/2,r.y+(r.h-height)/2,value,!active,EpdFontFamily::REGULAR);
}
constexpr int gridAction=10000,checkAction=10001,backAction=10002,prevAction=10003,nextAction=10004,
  cycleAction=10005,yesAction=10006,noAction=10007,clearAction=10008,undoAction=10009,redoAction=10010,minusAction=10011,fitAction=10012,plusAction=10013,
  toolsAction=10014,settingsAction=10015,dialogClose=10016,refreshAction=10017,
  excludeAction=10018,lastAction=10019,propagateAction=10020,
  labelAction=20000,categoryAction=21000;
}
Rect LogigramActivity::gridArea() const {
  return LogigramLayout::area(renderer.getScreenWidth(),renderer.getScreenHeight(),puzzleEdgeMargin());
}
void LogigramActivity::onEnter() {
  Activity::onEnter();
  if(!loadGridAssists(assists))status="Game settings unreadable; defaults in use";
  std::string raw;
  if(Storage.readFileToString("KLP",boardPath(saved.definition.id)+".view",64,raw)) {
    int z,x,y;char extra;
    if(std::sscanf(raw.c_str(),"KLP-VIEW-1\n%3d %3d %3d %c",&z,&x,&y,&extra)==3&&
      z>=0&&z<=LogigramViewport::maxZoom&&x>=0&&y>=0&&
      x<(saved.definition.height-1)*saved.definition.width&&y<(saved.definition.height-1)*saved.definition.width) {
      viewport.zoom=z;viewport.firstX=x;viewport.firstY=y;
    }
  }
  viewport.clamp(gridArea(),(saved.definition.height-1)*saved.definition.width);requestUpdate();
}
bool LogigramActivity::flush(){
  if(saveFailed)saveFailed=!saveBoard(saved);
  if(viewDirty){
    char raw[64];std::snprintf(raw,sizeof(raw),"KLP-VIEW-1\n%d %d %d\n",viewport.zoom,viewport.firstX,viewport.firstY);
    if(atomicWrite(boardPath(saved.definition.id)+".view",raw))viewDirty=false;
  }
  return !saveFailed;
}
void LogigramActivity::commit(std::string next) {
  if(next==saved.marks)return;
  undo.push_back(saved.marks);if(undo.size()>60)undo.erase(undo.begin());
  redo.clear();error=-1;status.clear();
  const bool solved=saved.definition.logigram.validMarks(saved.definition.width,saved.definition.solution,next,true);
  saved.updateMarks(std::move(next),solved);saveFailed=!saveBoard(saved);
}
bool LogigramActivity::enabled(int action) const {
  if(action==undoAction)return !undo.empty();
  if(action==redoAction)return !redo.empty();
  if(action==minusAction)return viewport.zoom>0;
  if(action==plusAction)return viewport.zoom<LogigramViewport::maxZoom;
  if(action==prevAction)return page>0;
  if(action==nextAction)return page+1<cluePages;
  return true;
}
void LogigramActivity::tapped(int action) {
  if(!enabled(action))return;
  const auto& d=saved.definition;const auto& g=d.logigram;const int n=d.width;
  if(action==toolsAction){dialog=Dialog::Tools;return;}
  if(action==settingsAction){dialog=Dialog::Settings;return;}
  if(action==dialogClose){dialog=Dialog::None;return;}
  if(action==refreshAction){dialog=Dialog::None;refresh.requestFull();return;}
  if(action==excludeAction||action==lastAction||action==propagateAction){
    GridAssists next;
    if(!loadGridAssists(next)){status="Game settings unreadable";dialog=Dialog::None;return;}
    bool& option=action==excludeAction?next.logigram.exclude:action==lastAction?next.logigram.last:next.logigram.propagate;
    option=!option;
    if(saveGridAssists(next))assists=next;
    else {status="Game settings could not be saved";dialog=Dialog::None;}
    return;
  }
  dialog=Dialog::None;
  if(action==gridAction){clues=!clues;return;}
  const LogigramGrid grid{n,d.height};
  if(action==prevAction){page=std::max(0,page-1);return;}
  if(action==nextAction){++page;return;}
  if(action==minusAction||action==plusAction||action==fitAction){
    clues=false;
    viewport.zoomBy(gridArea(),grid.side(),action==plusAction?1:-1,action==fitAction,grid.position(focus));
    viewDirty=true;flush();return;
  }
  if(action>=categoryAction){status=g.categories[action-categoryAction].label;return;}
  if(action>=labelAction){
    int index=action-labelAction;
    status=g.categories[index/n].label+": "+g.categories[index/n].values[index%n];return;
  }
  if(action==checkAction) {
    clues=false;error=-1;status="No incorrect marks";
    for(int i=0;i<g.cells(n);++i)if(saved.marks[i]!='.'&&saved.marks[i]!=d.solution[i]) {
      error=i;focus=i;viewport.reveal(gridArea(),grid.side(),grid.position(i));viewDirty=true;flush();clues=false;status="Incorrect mark highlighted";break;
    }
    return;
  }
  if(action==cycleAction||action==yesAction||action==noAction||action==clearAction){mode=action==cycleAction?'c':action==yesAction?'+':action==noAction?'x':'.';return;}
  if(action==undoAction||action==redoAction) {
    auto& from=action==undoAction?undo:redo;auto& to=action==undoAction?redo:undo;
    if(from.empty())return;
    to.push_back(saved.marks);auto next=std::move(from.back());from.pop_back();
    saved.updateMarks(next,g.validMarks(n,d.solution,next,true));saveFailed=!saveBoard(saved);error=-1;status.clear();return;
  }
  if(action<0||action>=static_cast<int>(saved.marks.size()))return;
  auto next=saved.marks;
  if(action>=g.cells(n))next[action]=next[action]=='1'?'0':'1';
  else {
    focus=action;next[action]=mode=='c'?(next[action]=='.'?'+':next[action]=='+'?'x':'.'):mode;
    if(next[action]!=saved.marks[action]&&next[action]!='.')g.applyAssists(n,next,assists.logigram);
  }
  commit(std::move(next));
}
void LogigramActivity::loop() {
  int px=0,py=0,hx=0,hy=0,tx=0,ty=0,sx=0,sy=0,ex=0,ey=0;
  const bool pressed=mappedInput.wasScreenTouchPressed(px,py),held=mappedInput.isScreenTouchHeld(hx,hy),
    tappedScreen=mappedInput.wasScreenTapped(tx,ty),released=mappedInput.wasScreenTouchReleased(),
    singleRelease=mappedInput.wasScreenTouchReleasedAt(sx,sy,ex,ey),
    back=mappedInput.wasReleased(MappedInputManager::Button::Back),backGesture=mappedInput.wasBackGesture();
  if(!pressed&&!released&&!singleRelease&&!tappedScreen&&!back&&!backGesture&&!(motion.active&&held))return;
  bool redraw=false,close=false;
  {
    RenderLock lock(*this);
    const auto area=gridArea();const int side=(saved.definition.height-1)*saved.definition.width;
    const auto v=viewport.view(area,side);
    // A drag beginning in the grid takes precedence over the SDK tap/back
    // classifier, even if the release lies in the toolbar.
    const auto layout=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),true,puzzleEdgeMargin());
    const Rect panRegion={layout.board.x,layout.board.y,area.x-layout.board.x+v.bounds.w,v.bounds.h+area.y-layout.board.y};
    auto canPan=[&](Point p){return dialog==Dialog::None&&!clues&&panRegion.contains(p);};
    auto tap=[&](Point p){
      for(const auto& t:targets)if(t.first.contains(p)){
        if(t.second==backAction)close=flush();else tapped(t.second);
        return;
      }
      Cell c;
      if(dialog==Dialog::None&&!clues&&v.hit(p,c)){
        const int index=LogigramGrid{saved.definition.width,saved.definition.height}.index(c);
        if(index>=0)tapped(index);
      }
    };
    if(pressed){motion.reset();if(canPan({px,py}))motion.begin({px,py},{},v);}
    const bool gridRelease=singleRelease&&canPan({sx,sy});
    if(gridRelease){
      if(!motion.active)motion.begin({sx,sy},{},v);
      const int dx=ex-motion.start.x,dy=ey-motion.start.y;
      const bool dragged=motion.dragging||std::abs(dx)>=12||std::abs(dy)>=12;
      if(dragged){
        focus=-1;
        if(viewport.pan(area,side,motion.start,{ex,ey},motion.originX,motion.originY)){viewDirty=true;flush();}
      }else if(tappedScreen)tap({tx,ty});
      motion.reset();redraw=true;
    }else if(released&&motion.active){
      if(motion.dragging){
        focus=-1;
        if(viewport.pan(area,side,motion.start,motion.last,motion.originX,motion.originY)){viewDirty=true;flush();}
      }else if(tappedScreen)tap({tx,ty});
      motion.reset();redraw=true;
    }else if(back||backGesture){
      if(dialog!=Dialog::None)dialog=Dialog::None;else close=flush();redraw=true;
    }
    else if(tappedScreen){tap({tx,ty});motion.reset();redraw=true;}
    else if(motion.active&&held)motion.move({hx,hy});
  }
  if(close)finish();else if(redraw)requestUpdate();
}
void LogigramActivity::render(RenderLock&&) {
  renderer.clearScreen();targets.clear();
  const auto& d=saved.definition;const auto& g=d.logigram;const int n=d.width;
  const int w=renderer.getScreenWidth(),h=renderer.getScreenHeight();
  const auto layout=PuzzleLayout::make(w,h,true,puzzleEdgeMargin());
  const int margin=PuzzleLayout::margin,top=layout.board.y,bottom=layout.status.y;
  auto control=[&](Rect r,const char* caption,int action,bool active=false){
    button(renderer,r,caption,active,enabled(action));targets.emplace_back(r,action);
  };
  auto label=[&](Rect r,const std::string& value,bool center=true){text(renderer,r,value.c_str(),center,SMALL_FONT_ID);};
  label(layout.title,d.displayTitle().empty()?"Logic Grid":d.displayTitle());
  control(layout.buttons[0].box,"Library",backAction);
  control(layout.buttons[1].box,clues?"Grid":"Clues",gridAction);
  control(layout.buttons[2].box,"Tools",toolsAction);
  if(clues) {
    std::vector<std::pair<std::string,int>> lines;
    auto wrap=[&](const std::string& value,int id){
      std::istringstream input(value);std::string word,line;
      while(input>>word) {
        auto next=line.empty()?word:line+" "+word;
        if(!line.empty()&&renderer.getTextWidth(SMALL_FONT_ID,next.c_str())>w-4*margin-28){lines.emplace_back(line,id);line=word;}else line=next;
      }
      if(!line.empty())lines.emplace_back(line,id);
    };
    wrap(g.story,-1);
    for(const auto& cat:g.categories){std::string values=cat.label+": ";for(size_t i=0;i<cat.values.size();++i){if(i)values+=", ";values+=cat.values[i];}wrap(values,-1);}
    for(size_t i=0;i<g.hints.size();++i)wrap(std::to_string(i+1)+". "+g.hints[i],g.cells(n)+i);
    const int lineHeight=32,capacity=std::max(1,(bottom-top-10)/lineHeight),pages=std::max(1,(static_cast<int>(lines.size())+capacity-1)/capacity);
    cluePages=pages;page=std::clamp(page,0,pages-1);
    for(int i=0;i<capacity&&page*capacity+i<static_cast<int>(lines.size());++i) {
      const auto& line=lines[page*capacity+i];Rect r={margin,top+8+i*lineHeight,w-2*margin,lineHeight};
      const bool checked=line.second>=0&&saved.marks[line.second]=='1';
      label(r,(checked?"[x] ":"")+line.first,false);
      if(line.second>=0)targets.emplace_back(r,line.second);
    }
    control(layout.buttons[3].box,"Prev",prevAction);
    control(layout.buttons[10].box,"Next",nextAction);
    control(layout.buttons[8].box,"Undo",undoAction);
    control(layout.buttons[9].box,"Redo",redoAction);
    label(layout.status,std::to_string(page+1)+" / "+std::to_string(pages));
  } else {
    const LogigramGrid grid{n,d.height};
    const auto area=gridArea();
    viewport.clamp(area,grid.side());
    const auto v=viewport.view(area,grid.side());
    const int gridX=v.bounds.x,gridY=v.bounds.y,cell=v.cell,header=gridY-top;
    const int font=cell>=renderer.getLineHeight(SMALL_FONT_ID)+2?SMALL_FONT_ID:UI_10_FONT_ID,lh=renderer.getLineHeight(font);
    // Sticky row labels and rotated column labels follow the viewport.
    for(int c=0;c<v.columns;++c){
      const int col=v.firstX+c,b=grid.columnCategory(col),x=gridX+c*cell;
      const auto& cat=g.categories[b];const auto& value=cat.values[col%n];
      Rect r={x,top+22,cell,header-22};
      renderer.drawRect(r.x,r.y,r.w,r.h);
      targets.emplace_back(r,labelAction+b*n+col%n);
      if(cell>=lh){
        auto caption=renderer.truncatedText(font,value.c_str(),r.h-4);
        const auto oldClip=renderer.getClipRect();
        renderer.setClipRect(r.x+1,r.y+1,std::max(0,r.w-2),std::max(0,r.h-2));
        renderer.drawTextRotated90CW(font,x+(cell-lh)/2,gridY-3,caption.c_str());
        renderer.setClipRect(oldClip[0],oldClip[1],oldClip[2],oldClip[3]);
      }
      if(c==0||col%n==0){
        const int span=std::min(v.columns-c,n-col%n)*cell;
        Rect group={x,top,span,22};
        label(group,cat.label);targets.emplace_back(group,categoryAction+b);
      }
    }
    for(int r=0;r<v.rows;++r){
      const int row=v.firstY+r,a=grid.rowCategory(row),y=gridY+r*cell;
      const auto& cat=g.categories[a];const auto& value=cat.values[row%n];
      const int left=std::max(margin,puzzleEdgeMargin()),groupWidth=renderer.getLineHeight(UI_10_FONT_ID)+6;
      Rect rowLabel={left+groupWidth,y,gridX-left-groupWidth,cell};
      renderer.drawRect(rowLabel.x,rowLabel.y,rowLabel.w,rowLabel.h);
      text(renderer,rowLabel,value.c_str(),true,font);
      targets.emplace_back(rowLabel,labelAction+a*n+row%n);
      if(r==0||row%n==0){
        Rect group={left,y,groupWidth,std::min(v.rows-r,n-row%n)*cell};
        renderer.drawRect(group.x,group.y,group.w,group.h);
        auto caption=renderer.truncatedText(UI_10_FONT_ID,cat.label.c_str(),std::max(1,group.h-4));
        const auto oldClip=renderer.getClipRect();
        renderer.setClipRect(group.x+1,group.y+1,std::max(0,group.w-2),std::max(0,group.h-2));
        renderer.drawTextRotated90CW(UI_10_FONT_ID,left+3,group.y+group.h-3,caption.c_str());
        renderer.setClipRect(oldClip[0],oldClip[1],oldClip[2],oldClip[3]);
        targets.emplace_back(group,categoryAction+a);
      }
      for(int c=0;c<v.columns;++c){
        const int col=v.firstX+c,index=grid.index({col,row});
        if(index<0)continue;
        Rect region=v.cellRect({col,row});
        renderer.drawRect(region.x,region.y,cell,cell);
        const int thick=std::max(1,std::min(3,cell/4));
        if(col%n==0)renderer.fillRect(region.x,region.y,thick,cell);
        if(row%n==0)renderer.fillRect(region.x,region.y,cell,thick);
        if(col%n==n-1)renderer.fillRect(region.x+cell-thick,region.y,thick,cell);
        if(row%n==n-1)renderer.fillRect(region.x,region.y+cell-thick,cell,thick);
        if(error==index)renderer.drawRect(region.x,region.y,cell,cell,std::min(4,thick+1));
        const int inset=std::max(2,cell/4),x1=region.x+inset,y1=region.y+inset,x2=region.x+cell-inset-1,y2=region.y+cell-inset-1;
        if(saved.marks[index]=='x'){
          const int length=std::max(1,cell*55/100),weight=std::max(1,std::min(5,cell*7/100));
          renderer.fillRect(region.x+(cell-length)/2,region.y+(cell-weight)/2,length,weight);
        }else if(x2>=x1&&y2>=y1&&saved.marks[index]=='+'){
            renderer.drawLine(x1,(y1+y2)/2,(x1+x2)/2,y2,2,true);
            renderer.drawLine((x1+x2)/2,y2,x2,y1,2,true);
        }
      }
    }
    const char* names[]={"Yes","No","Clear","Cycle","Fit","Undo","-","+"};
    const int actions[]={yesAction,noAction,clearAction,cycleAction,fitAction,undoAction,minusAction,plusAction};
    const char modes[]={'+','x','.','c',' ',' ',' ',' '};
    for(int i=0;i<8;++i)control(layout.buttons[3+i].box,names[i],actions[i],mode==modes[i]);
    label(layout.status,(saveFailed||viewDirty)?"Save failed":saved.completed?"Solved!":status.empty()?"Swipe to pan":status);
  }
  // Match the native puzzle tools and game-settings dialogs, not the
  // full-width edge-to-edge buttons of the first Logic Grid implementation.
  if(dialog==Dialog::Tools){
    targets.clear();
    const auto m=ToolsLayout::make(w,h);
    renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);
    renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
    label({m.box.x+12,m.box.y+4,m.box.w-24,30},"Puzzle tools");
    control(m.buttons[0].box,"Redo",redoAction);
    control(m.buttons[1].box,"Check",checkAction);
    control(m.buttons[2].box,clues?"Grid":"Clues",gridAction);
    control(m.buttons[3].box,"Fit grid",fitAction);
    control({m.buttons[4].box.x,m.buttons[4].box.y,m.box.w-24,m.buttons[4].box.h},"Refresh screen",refreshAction);
    control(m.buttons.back().box,"Game settings",settingsAction);
    control(m.close,"Close",dialogClose);
  }else if(dialog==Dialog::Settings){
    targets.clear();
    const auto m=AssistLayout::make(w,h);
    renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);
    renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
    label({m.box.x+12,m.box.y+4,m.box.w-24,30},"Logic Grid settings");
    const char* names[]={"Auto exclude alternatives","Auto confirm last possibility","Auto propagate known relations"};
    const bool flags[]={assists.logigram.exclude,assists.logigram.last,assists.logigram.propagate};
    for(int i=0;i<3;++i){
      auto caption=std::string(names[i])+(flags[i]?" - On":" - Off");
      control(m.toggles[i],caption.c_str(),excludeAction+i);
    }
    control(m.close,"Close",dialogClose);
  }
  renderer.displayBuffer(refresh.next(false)?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
}
}
