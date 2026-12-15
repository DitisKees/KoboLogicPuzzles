#include "PuzzleActivity.h"
#include <Arduino.h>
#include <HalStorage.h>
#include <cstdio>
#include "fontIds.h"

namespace klp {
namespace {
const char* label(Action action, bool overview) {
  switch (action) {
    case Action::Home: return "Library";
    case Action::Checkpoint: return "Checkpoint";
    case Action::Overview: return overview ? "Grid" : "Overview";
    case Action::Fill: return "Fill";
    case Action::Cross: return "Cross";
    case Action::Clear: return "Clear";
    case Action::Cycle: return "Cycle";
    case Action::Pan: return "Pan";
    case Action::Restart: return "Restart";
    case Action::Undo: return "Undo";
    case Action::Redo: return "Redo";
    case Action::Minus: return "-";
    case Action::Plus: return "+";
    case Action::Clue: return "Clue";
    case Action::Check: return "Check";
    default: return "";
  }
}
bool isMode(Action action, InputMode mode) {
  return (action==Action::Fill && mode==InputMode::Fill) ||
      (action==Action::Cross && mode==InputMode::Cross) ||
      (action==Action::Clear && mode==InputMode::Clear) ||
      (action==Action::Cycle && mode==InputMode::Cycle) ||
      (action==Action::Pan && mode==InputMode::Pan);
}

void text(const GfxRenderer& g, Rect r, const char* value, bool black=true,
          int font=UI_10_FONT_ID, bool bold=false) {
  const auto style=bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  if (g.getTextWidth(font,value,style)>r.w-4 || g.getLineHeight(font)>r.h)
    font=SMALL_FONT_ID;
  if (g.getTextWidth(font,value,style)>r.w-2 || g.getLineHeight(font)>r.h) return;
  g.drawText(font,r.x+(r.w-g.getTextWidth(font,value,style))/2,
             r.y+(r.h-g.getLineHeight(font))/2,value,black,style);
}
// The smallest zoom can be smaller than the reader's smallest font. Keep
// single-digit clues readable instead of silently dropping them.
void clueDigit(const GfxRenderer& g, Rect r, int digit, bool black) {
  const char value[]={static_cast<char>('0'+digit),0};
  const int font=r.w>=30 ? UI_10_FONT_ID : SMALL_FONT_ID;
  if (g.getLineHeight(font)<=r.h-4 && g.getTextWidth(font,value)<=r.w-4) {
    text(g,r,value,black,font);
    return;
  }
  constexpr uint16_t patterns[]={0x7b6f,0x2492,0x73e7,0x73cf,0x5bc9,0x79cf,0x79ef,0x7249,0x7bef,0x7bcf};
  const int scale=std::max(1,std::min((r.w-4)/3,(r.h-4)/5));
  const int left=r.x+(r.w-3*scale)/2, top=r.y+(r.h-5*scale)/2;
  for (int y=0;y<5;++y) for (int x=0;x<3;++x)
    if (patterns[digit] & (1u<<(14-y*3-x)))
      g.fillRect(left+x*scale,top+y*scale,scale,scale,black);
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
void errorFrame(const GfxRenderer& g, Rect r, int band) {
  g.drawRect(r.x+2,r.y+2,r.w-4,r.h-4,band,false);
  g.drawRect(r.x+2+band,r.y+2+band,r.w-4-2*band,r.h-4-2*band,band,true);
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

bool PuzzleActivity::saveProgress() {
  if (!progressDirty) return true;
  if(downloaded) {
    saved.updateMarks(puzzle);
    if(!saveBoard(saved)) return false;
  } else if(!atomicWrite(basePath+".state",puzzle.serialize())) return false;
  progressDirty=false;
  return true;
}
bool PuzzleActivity::saveView() {
  if (!viewDirty) return true;
  char data[64];
  std::snprintf(data,sizeof(data),"KLP-VIEW-1\n%d %d %d\n",viewport.zoom,viewport.firstX,viewport.firstY);
  if (!atomicWrite(basePath+".view",data)) return false;
  viewDirty=false;
  return true;
}
void PuzzleActivity::flush() {
  const bool progressOk=saveProgress(), viewOk=saveView();
  saveFailed=!progressOk || !viewOk;
}
void PuzzleActivity::onEnter() {
  Activity::onEnter();
  std::string data;
  if(downloaded) {
    FillAPix::Board marks;
    if(FillAPix::parseApiMarks(saved.marks,puzzle.cells,marks)) puzzle.load(marks);
    else saveFailed=true;
  } else if (Storage.readFileToString("KLP",basePath+".state",128,data)) {
    saveFailed=!puzzle.restore(data);
  } else if (Storage.exists((basePath+".state").c_str())) {
    saveFailed=true;
  }
  data.clear();
  if (Storage.readFileToString("KLP",basePath+".checkpoint",puzzle.cells+16,data))
    hasCheckpoint=puzzle.parse(data,checkpoint);
  data.clear();
  if (Storage.readFileToString("KLP",basePath+".view",64,data)) {
    int z,x,y;
    char extra;
    if (std::sscanf(data.c_str(),"KLP-VIEW-1\n%3d %3d %3d %c",&z,&x,&y,&extra)==3 &&
        z>=GridViewport::minZoom && z<=GridViewport::maxZoom &&
        puzzle.inBounds(x,y)) {
      viewport.zoom=z; viewport.firstX=x; viewport.firstY=y;
    }
  }
  viewport.clamp(boardArea(PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight())),
                 puzzle.width,puzzle.height);
  requestUpdate();
}
void PuzzleActivity::onExit() {
  // ActivityManager holds the render lock. An interrupted drag is one move.
  changed(puzzle.finishStroke());
  flush();
  Activity::onExit();
}
void PuzzleActivity::prepareForSleep() {
  changed(puzzle.finishStroke());
  motion.reset();
  flush();
}
void PuzzleActivity::changed(bool committed) {
  if (!committed) return;
  checkTarget=-1;
  progressDirty=true;
  if (++edits%12==0) fullRefresh=true;
  flush();
}
void PuzzleActivity::finishMotion(const PuzzleLayout& layout) {
  if (motion.dragging) {
    if (mode==InputMode::Pan) {
      viewDirty=viewport.panTo(motion.originX,motion.originY,motion.start,motion.last,
                               boardArea(layout),puzzle.width,puzzle.height) || viewDirty;
      flush();
    } else {
      changed(puzzle.finishStroke());
    }
  }
  motion.reset();
  previewPending=false;
}
void PuzzleActivity::followChange(const PuzzleLayout& layout,const FillAPix::Board& before) {
  const auto view=viewport.view(boardArea(layout),puzzle.width,puzzle.height);
  int first=-1;
  for (int i=0;i<puzzle.cells;++i) {
    if (before[i]==puzzle.marks[i]) continue;
    if (view.contains({i%puzzle.width,i/puzzle.width})) return;
    if (first==-1) first=i;
  }
  if (first!=-1) {
    viewport.reveal(boardArea(layout),puzzle.width,puzzle.height,{first%puzzle.width,first/puzzle.width});
    viewDirty=true;
  }
}
bool PuzzleActivity::buttonEnabled(Action action) const {
  if (action==Action::Undo) return puzzle.canUndo();
  if (action==Action::Redo) return puzzle.canRedo();
  if (action==Action::Minus) return viewport.zoom>GridViewport::minZoom;
  if (action==Action::Plus) return viewport.zoom<GridViewport::maxZoom;
  return true;
}
void PuzzleActivity::onAction(Action action,const PuzzleLayout& layout) {
  if (!buttonEnabled(action)) return;
  switch (action) {
    case Action::Fill: mode=InputMode::Fill; break;
    case Action::Cross: mode=InputMode::Cross; break;
    case Action::Clear: mode=InputMode::Clear; break;
    case Action::Cycle: mode=InputMode::Cycle; break;
    case Action::Pan: mode=InputMode::Pan; break;
    case Action::Checkpoint: dialog=Dialog::Checkpoint; break;
    case Action::Restart: dialog=Dialog::Restart; break;
    case Action::Clue: dialog=Dialog::Clue; break;
    case Action::Check: dialog=Dialog::Check; break;
    case Action::Overview: overview=!overview; break;
    case Action::Minus: case Action::Plus:
      overview=false;
      viewDirty=viewport.changeZoom(action==Action::Plus?1:-1,boardArea(layout),puzzle.width,puzzle.height) || viewDirty;
      flush();
      break;
    case Action::Undo: case Action::Redo: {
      const auto before=puzzle.marks;
      const bool moved=action==Action::Undo ? puzzle.undo() : puzzle.redo();
      if (moved && !overview) followChange(layout,before);
      changed(moved);
      break;
    }
    default: break;
  }
}
void PuzzleActivity::onTap(Point p,const PuzzleLayout& layout) {
  const auto action=layout.hit(p);
  if (action!=Action::None) { onAction(action,layout); return; }
  Cell cell;
  const auto v=viewport.view(boardArea(layout,overview),puzzle.width,puzzle.height,overview);
  if (!v.hit(p,cell)) {
    if(puzzle.definition.nonogram() && !overview) {
      // The visible clue gutters remain attached to their visible grid lines.
      if(p.x>=layout.board.x && p.x<v.bounds.x && p.y>=v.bounds.y && p.y<v.bounds.y+v.bounds.h) {
        selected={v.firstX,v.firstY+(p.y-v.bounds.y)/v.cell};dialog=Dialog::Clue;
      } else if(p.y>=layout.board.y && p.y<v.bounds.y && p.x>=v.bounds.x && p.x<v.bounds.x+v.bounds.w) {
        selected={v.firstX+(p.x-v.bounds.x)/v.cell,v.firstY};dialog=Dialog::Clue;
      }
    }
    return;
  }
  selected=cell;
  if (overview) {
    overview=false;
    viewport.reveal(boardArea(layout),puzzle.width,puzzle.height,cell);
    viewDirty=true;
    flush();
  } else if (mode!=InputMode::Pan) {
    puzzle.beginStroke(cell,mode);
    changed(puzzle.finishStroke());
  }
}
void PuzzleActivity::onDialogTap(Point p) {
  const auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  int which=-1;
  for (int i=0;i<3;++i) if(m.buttons[i].contains(p)) which=i;
  if (which<0) return;
  switch (dialog) {
    case Dialog::Checkpoint:
      if (which==0) {
        if (atomicWrite(basePath+".checkpoint",puzzle.serialize())) {
          checkpoint=puzzle.marks; hasCheckpoint=true; notice="Checkpoint saved.";
        } else notice="Checkpoint could not be saved.";
        dialog=Dialog::Notice;
      } else if (which==1 && hasCheckpoint) {
        changed(puzzle.replace(checkpoint));
        dialog=Dialog::None;
      } else if (which==2) dialog=Dialog::None;
      break;
    case Dialog::Restart:
      if (which==1) {
        changed(puzzle.replace(puzzle.blank()));
        dialog=Dialog::None;
      } else if (which==2) dialog=Dialog::None;
      break;
    case Dialog::Check:
      if (which==1 && !puzzle.solved()) {
        const auto result=puzzle.check();
        if (result.firstError!=-1) {
          checkTarget=result.firstError;
          overview=false;
          const auto layout=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
          selected={checkTarget%puzzle.width,checkTarget/puzzle.width};
          viewport.reveal(boardArea(layout),puzzle.width,puzzle.height,selected);
          viewDirty=true; flush();
          dialog=Dialog::None;
        }
      } else if (which==2) dialog=Dialog::None;
      break;
    case Dialog::Clue: case Dialog::Notice:
      if (which==2) dialog=Dialog::None;
      break;
    default: break;
  }
}
void PuzzleActivity::loop() {
  const auto layout=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  // Raw press/held/release events support drags; taps keep CrossPoint's
  // classifier and stationary long-press suppression.
  if (!motion.active && (mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasBackGesture())) {
    bool close=false;
    {
      RenderLock lock(*this);
      if (dialog!=Dialog::None) dialog=Dialog::None;
      else { flush(); close=!progressDirty; }
    }
    if (close) finish();
    else requestUpdate();
    return;
  }
  int pressX=0,pressY=0,heldX=0,heldY=0,tapX=0,tapY=0;
  const bool pressed=mappedInput.wasScreenTouchPressed(pressX,pressY);
  const bool held=mappedInput.isScreenTouchHeld(heldX,heldY);
  const bool tap=mappedInput.wasScreenTapped(tapX,tapY);
  const bool released=mappedInput.wasScreenTouchReleased();
  if (!pressed && !tap && !motion.active) return;
  if (!pressed && !tap && !held && !released) return;
  bool redraw=false, close=false;
  {
    RenderLock lock(*this);
    const auto view=viewport.view(boardArea(layout,overview),puzzle.width,puzzle.height,overview);
    if (pressed && dialog==Dialog::None && !overview) {
      Cell cell;
      if (view.hit({pressX,pressY},cell)) {
        // Start a new contact only on the playable grid.
        if (motion.active) finishMotion(layout);
        motion.begin({pressX,pressY},cell,view);
      }
    }
    if (motion.active && held) {
      int longX=0,longY=0;
      if (!motion.dragging && mode!=InputMode::Pan && mappedInput.wasScreenLongPress(longX,longY)) {
        selected=motion.cell;
        motion.reset();
        dialog=Dialog::Clue;
        redraw=true;
      } else {
        const bool start=motion.move({heldX,heldY});
        if (motion.dragging && mode!=InputMode::Pan) {
          if (start) {
            selected=motion.cell;
            previewPending=puzzle.beginStroke(motion.cell,mode);
          }
          Cell target;
          view.hit({heldX,heldY},target,true);
          previewPending=puzzle.extendStroke(target) || previewPending;
          // Keep the in-flight stroke visible without driving a refresh for
          // every input poll; its final commit always requests a redraw.
          const auto now=millis();
          if (previewPending && (start || now-lastPreview>=180)) {
            lastPreview=now;
            previewPending=false;
            redraw=true;
          }
        }
      }
    } else {
      if (motion.active && (released || tap)) {
        const bool dragged=motion.dragging;
        finishMotion(layout);
        if (!dragged && tap) onTap({tapX,tapY},layout);
        redraw=true;
      } else if (tap) {
        if (dialog!=Dialog::None) onDialogTap({tapX,tapY});
        else if (layout.hit({tapX,tapY})==Action::Home) { flush(); close=!progressDirty; }
        else onTap({tapX,tapY},layout);
        redraw=true;
      }
    }
  }
  if (close) finish();
  else if (redraw) requestUpdate();
}
Rect PuzzleActivity::boardArea(const PuzzleLayout& layout,bool inOverview) const {
  auto area=layout.board;
  if(inOverview || !puzzle.definition.nonogram()) return area;
  size_t longestRow=1,longestCol=1;
  for(const auto& runs:puzzle.definition.rowClues) longestRow=std::max(longestRow,runs.size());
  for(const auto& runs:puzzle.definition.columnClues) longestCol=std::max(longestCol,runs.size());
  const int left=std::min(area.w/3,static_cast<int>(longestRow)*25+8);
  const int top=std::min(area.h/3,static_cast<int>(longestCol)*20+8);
  area.x+=left;area.w-=left;area.y+=top;area.h-=top;
  return area;
}
void PuzzleActivity::renderNonogramClues(const GridView& v,const PuzzleLayout& layout) {
  const auto area=boardArea(layout);
  // Align last clues with the grid and show an ellipsis for overflow.
  const int leftSlots=std::max(1,(area.x-layout.board.x-5)/25);
  const int topSlots=std::max(1,(area.y-layout.board.y-5)/20);
  auto draw=[&](Rect r,int value) {
    auto number=std::to_string(value);
    if(renderer.getTextWidth(SMALL_FONT_ID,number.c_str())<=r.w-2 &&
       renderer.getLineHeight(SMALL_FONT_ID)<=r.h) text(renderer,r,number.c_str(),true,SMALL_FONT_ID);
    else if(value<10) clueDigit(renderer,r,value,true);
    else {
      auto a=r,b=r;a.w=r.w/2;b.x+=a.w;b.w-=a.w;
      clueDigit(renderer,a,value/10,true);clueDigit(renderer,b,value%10,true);
    }
  };
  for(int y=v.firstY;y<v.firstY+v.rows;++y) {
    const auto cell=v.cellRect({v.firstX,y});
    const auto& runs=puzzle.definition.rowClues[y];
    int count=static_cast<int>(runs.size());
    const bool overflow=count>leftSlots;
    int shown=std::min(count,leftSlots-(overflow?1:0));
    if(runs.empty()) draw({v.bounds.x-25,cell.y,25,v.cell},0);
    for(int i=0;i<shown;++i) draw({v.bounds.x-(shown-i)*25,cell.y,25,v.cell},runs[count-shown+i]);
    if(overflow) text(renderer,{v.bounds.x-(shown+1)*25,cell.y,25,v.cell},"...",true,SMALL_FONT_ID);
    const auto state=puzzle.lineState(true,y);
    if(state==FillAPix::ClueState::Conflict)
      renderer.drawRect(v.bounds.x-leftSlots*25,cell.y,leftSlots*25,v.cell,2);
    else if(state==FillAPix::ClueState::Satisfied)
      renderer.fillRectDither(v.bounds.x-leftSlots*25,cell.y+v.cell-2,leftSlots*25,1,Color::LightGray);
  }
  for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    const auto cell=v.cellRect({x,v.firstY});
    const auto& runs=puzzle.definition.columnClues[x];
    int count=static_cast<int>(runs.size());
    const bool overflow=count>topSlots;
    int shown=std::min(count,topSlots-(overflow?1:0));
    if(runs.empty()) draw({cell.x,v.bounds.y-20,v.cell,20},0);
    for(int i=0;i<shown;++i) draw({cell.x,v.bounds.y-(shown-i)*20,v.cell,20},runs[count-shown+i]);
    if(overflow) text(renderer,{cell.x,v.bounds.y-(shown+1)*20,v.cell,20},"...",true,SMALL_FONT_ID);
    const auto state=puzzle.lineState(false,x);
    if(state==FillAPix::ClueState::Conflict)
      renderer.drawRect(cell.x,v.bounds.y-topSlots*20,v.cell,topSlots*20,2);
    else if(state==FillAPix::ClueState::Satisfied)
      renderer.fillRectDither(cell.x+v.cell-2,v.bounds.y-topSlots*20,1,topSlots*20,Color::LightGray);
  }
}
void PuzzleActivity::renderGrid(const GridView& v) {
  for (int y=v.firstY;y<v.firstY+v.rows;++y) for (int x=v.firstX;x<v.firstX+v.columns;++x) {
    const auto r=v.cellRect({x,y});
    const auto mark=puzzle.at({x,y});
    const auto state=puzzle.clueState(x,y);
    const bool satisfied=state==FillAPix::ClueState::Satisfied || state==FillAPix::ClueState::Absent;
    if (mark==Mark::Black) renderer.fillRect(r.x+2,r.y+2,r.w-3,r.h-3);
    else if (mark==Mark::White && !satisfied)
      renderer.fillRectDither(r.x+2,r.y+2,r.w-3,r.h-3,Color::LightGray);
    if (mark==Mark::White && satisfied) {
      const auto center=r.center();
      const int radius=std::max(3,r.w/7);
      renderer.drawLine(center.x-radius,center.y-radius,center.x+radius,center.y+radius);
      renderer.drawLine(center.x-radius,center.y+radius,center.x+radius,center.y-radius);
    } else if (puzzle.clue(x,y)>=0 && (!satisfied || mark==Mark::Unknown)) {
      clueDigit(renderer,r,puzzle.clue(x,y),mark!=Mark::Black);
    }
    if (state==FillAPix::ClueState::Conflict) errorFrame(renderer,r,1);
    if (checkTarget==y*puzzle.width+x) errorFrame(renderer,r,std::max(2,r.w/12));
  }
  for (int i=0;i<=v.columns;++i) {
    const bool major=i==0 || i==v.columns || (v.firstX+i)%5==0;
    const int x=v.bounds.x+i*v.cell;
    if (major) renderer.fillRect(x,v.bounds.y,2,v.bounds.h+1);
    else renderer.fillRectDither(x,v.bounds.y,1,v.bounds.h+1,Color::DarkGray);
  }
  for (int i=0;i<=v.rows;++i) {
    const bool major=i==0 || i==v.rows || (v.firstY+i)%5==0;
    const int y=v.bounds.y+i*v.cell;
    if (major) renderer.fillRect(v.bounds.x,y,v.bounds.w+1,2);
    else renderer.fillRectDither(v.bounds.x,y,v.bounds.w+1,1,Color::DarkGray);
  }
}
void PuzzleActivity::renderOverview(const GridView& v,const GridView& detail) {
  const bool solved=puzzle.solved();
  for (int y=0;y<puzzle.height;++y) for (int x=0;x<puzzle.width;++x) {
    const auto r=v.cellRect({x,y});
    const auto mark=puzzle.at({x,y});
    if (mark==Mark::Black) renderer.fillRect(r.x,r.y,r.w,r.h);
    else if (mark==Mark::White && !solved) renderer.fillRectDither(r.x,r.y,r.w,r.h,Color::LightGray);
  }
  renderer.drawRect(v.bounds.x,v.bounds.y,v.bounds.w,v.bounds.h);
  const auto start=v.cellRect({detail.firstX,detail.firstY});
  const Rect visible={start.x,start.y,detail.columns*v.cell,detail.rows*v.cell};
  if (!solved && visible.w>=8 && visible.h>=8) {
    renderer.drawRect(visible.x,visible.y,visible.w,visible.h,4,false);
    renderer.drawRect(visible.x,visible.y,visible.w,visible.h,2,true);
  }
}
void PuzzleActivity::renderDialog() {
  const auto m=ModalLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);
  renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2,true);
  auto line=[&](int offset,const char* value,bool bold=false) {
    text(renderer,{m.box.x+12,m.box.y+offset,m.box.w-24,28},value,true,UI_10_FONT_ID,bold);
  };
  char buffer[96];
  switch (dialog) {
    case Dialog::Clue: {
      if(puzzle.definition.nonogram()) {
        int offset=10;
        auto show=[&](bool row,int index) {
          const auto& runs=(row?puzzle.definition.rowClues:puzzle.definition.columnClues)[index];
          auto title=std::string(row?"Row ":"Column ")+std::to_string(index+1);
          auto state=puzzle.lineState(row,index);
          if(state==FillAPix::ClueState::Conflict) title+=" - conflict";
          line(offset,title.c_str(),true);offset+=25;
          std::string chunk;
          if(runs.empty()) {line(offset,"0 (empty)");offset+=24;}
          for(size_t i=0;i<runs.size();++i) {
            if(!chunk.empty()) chunk+=' ';
            chunk+=std::to_string(runs[i]);
            if((i+1)%10==0 || i+1==runs.size()) {line(offset,chunk.c_str());offset+=24;chunk.clear();}
          }
        };
        show(true,selected.y);show(false,selected.x);
        button(renderer,m.buttons[2],"Close");
        break;
      }
      const auto c=puzzle.counts(selected.x,selected.y);
      if(puzzle.clue(selected.x,selected.y)<0)
        std::snprintf(buffer,sizeof(buffer),"No clue - row %d, column %d",selected.y+1,selected.x+1);
      else std::snprintf(buffer,sizeof(buffer),"Clue %d - row %d, column %d",puzzle.clue(selected.x,selected.y),
                    selected.y+1,selected.x+1);
      line(14,buffer,true);
      std::snprintf(buffer,sizeof(buffer),"%d filled, %d undecided",c.black,c.undecided); line(48,buffer);
      line(82,"Counts the surrounding cells");
      line(110,"including this cell and diagonals.");
      button(renderer,m.buttons[2],"Close");
      break;
    }
    case Dialog::Check: {
      const auto result=puzzle.check();
      line(14,"Check puzzle",true);
      if (puzzle.solved()) line(48,"All clues are satisfied.");
      else if(!puzzle.hasSolution()) {
        std::snprintf(buffer,sizeof(buffer),"%d conflicting, %d clues open",result.conflicts,result.unfinished);
        line(48,buffer); line(82,"No solution available to compare.");
      } else {
        std::snprintf(buffer,sizeof(buffer),"%d incorrect marks, %d clues open",result.errors,result.unfinished);
        line(48,buffer);
        line(82,result.errors ? "Show the first incorrect mark." : "No mistakes so far.");
        if (result.firstError!=-1) button(renderer,m.buttons[1],"Show error");
      }
      button(renderer,m.buttons[2],"Close");
      break;
    }
    case Dialog::Checkpoint:
      line(14,"Puzzle checkpoint",true);
      line(48,hasCheckpoint?"A checkpoint is saved.":"Save marks to return to later.");
      button(renderer,m.buttons[0],hasCheckpoint?"Replace checkpoint":"Save checkpoint");
      button(renderer,m.buttons[1],"Restore checkpoint",false,hasCheckpoint);
      button(renderer,m.buttons[2],"Cancel");
      break;
    case Dialog::Restart:
      line(14,"Restart puzzle",true);
      line(48,"Clear all marks on this board?");
      line(82,"You can undo this action.");
      button(renderer,m.buttons[1],"Restart");
      button(renderer,m.buttons[2],"Cancel");
      break;
    case Dialog::Notice:
      line(26,notice.c_str(),true);
      button(renderer,m.buttons[2],"Close");
      break;
    default: break;
  }
}
void PuzzleActivity::render(RenderLock&&) {
  const auto layout=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  const auto detail=viewport.view(boardArea(layout),puzzle.width,puzzle.height);
  const auto view=viewport.view(boardArea(layout,overview),puzzle.width,puzzle.height,overview);
  renderer.clearScreen();
  std::string title=std::string(gameName(puzzle.definition.game))+" - "+puzzle.definition.title;
  if(puzzle.solved()) title+=" - Solved";
  while(title.size()>10 && renderer.getTextWidth(SMALL_FONT_ID,title.c_str())>layout.title.w-12) {
    size_t n=title.size()-1;
    while(n>0 && (static_cast<unsigned char>(title[n])&0xc0)==0x80) --n;
    title.resize(n);
  }
  text(renderer,layout.title,title.c_str(),true,UI_12_FONT_ID,true);
  if (overview) renderOverview(view,detail);
  else {renderGrid(view);if(puzzle.definition.nonogram()) renderNonogramClues(view,layout);}
  char status[96];
  const auto check=puzzle.check();
  if (saveFailed) std::snprintf(status,sizeof(status),"Progress or view not saved");
  else if (puzzle.solved()) std::snprintf(status,sizeof(status),"Solved!");
  else if (checkTarget!=-1) std::snprintf(status,sizeof(status),"Error at row %d, column %d",checkTarget/puzzle.width+1,checkTarget%puzzle.width+1);
  else if (overview) std::snprintf(status,sizeof(status),"Tap overview to jump to a location");
  else if (check.conflicts) std::snprintf(status,sizeof(status),"%d conflicting clues - Check",check.conflicts);
  else std::snprintf(status,sizeof(status),"Rows %d-%d of %d | Columns %d-%d of %d",
        detail.firstY+1,detail.firstY+detail.rows,puzzle.height,
        detail.firstX+1,detail.firstX+detail.columns,puzzle.width);
  text(renderer,layout.status,status,true,SMALL_FONT_ID);
  for (const auto& b:layout.buttons) {
    const bool active=isMode(b.action,mode) || (b.action==Action::Overview && overview);
    button(renderer,b.box,label(b.action,overview),active,buttonEnabled(b.action));
  }
  if (dialog!=Dialog::None) renderDialog();
  renderer.displayBuffer(fullRefresh?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
#ifdef SIMULATOR
  unsigned marked=0;
  for (const auto mark:puzzle.marks) if (mark!=Mark::Unknown) ++marked;
  LOG_INF("KLP","KLP_SIM_BOARD %u%u %u %u",static_cast<unsigned>(puzzle.marks[0]),
          static_cast<unsigned>(puzzle.marks[1]),marked,static_cast<unsigned>(puzzle.strokeActive()));
  LOG_INF("KLP","KLP_SIM_VIEW %d %d %d %d %d %d %d %d",viewport.zoom,detail.firstX,detail.firstY,
          detail.columns,detail.rows,detail.cell,detail.bounds.x,detail.bounds.y);
  LOG_INF("KLP","KLP_SIM_UI %u %u %u %d",static_cast<unsigned>(mode),static_cast<unsigned>(overview),
          static_cast<unsigned>(dialog),checkTarget);
#endif
  fullRefresh=false;
}
}
