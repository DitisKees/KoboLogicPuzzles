#include "PuzzleActivity.h"
#include <Arduino.h>
#include <HalStorage.h>
#include <cstdio>
#include "fontIds.h"

namespace klp {
namespace {
const char* label(Action action, bool overview,const FillDefinition* definition=nullptr) {
  if(definition&&definition->objects()) {
    const auto kind=definition->object.kind;
    if(action==Action::Fill)return kind==ObjectKind::Tents?"Tent":kind==ObjectKind::Battleships?"Ship":"Lamp";
    if(action==Action::Cross)return kind==ObjectKind::Tents?"Grass":kind==ObjectKind::Battleships?"Water":"No lamp";
    if(action==Action::Clue)return kind==ObjectKind::Battleships?"Fleet":"Rules";
  }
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
    case Action::Tools: return "Tools";
    case Action::Fit: return "Fit grid";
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
void clueDigit(const GfxRenderer& g, Rect r, int value, bool black) {
  const auto number=std::to_string(value);
  const int font=r.w>=30 ? UI_10_FONT_ID : SMALL_FONT_ID;
  if (g.getLineHeight(font)<=r.h-2 && g.getTextWidth(font,number.c_str())<=r.w-2) {
    text(g,r,number.c_str(),black,font);
    return;
  }
  constexpr uint16_t patterns[]={0x7b6f,0x2492,0x73e7,0x73cf,0x5bc9,0x79cf,0x79ef,0x7249,0x7bef,0x7bcf};
  const int digits=static_cast<int>(number.size()), units=4*digits-1;
  const int scale=std::max(1,std::min((r.w-2)/units,(r.h-2)/5));
  const int left=r.x+(r.w-units*scale)/2, top=r.y+(r.h-5*scale)/2;
  for (int i=0;i<digits;++i) for (int y=0;y<5;++y) for (int x=0;x<3;++x)
    if (patterns[number[i]-'0'] & (1u<<(14-y*3-x)))
      g.fillRect(left+(i*4+x)*scale,top+y*scale,scale,scale,black);
}
// Use the reader's Ubuntu Sans digits at a common scale, not a 3x5
// fallback whose stroke weight/height changes between 1- and 2-digit clues.
// All digits in this built-in face have the same baseline and advance.
ClueTypography clueTypography(const GfxRenderer& g,int width,int height,int digits) {
  int32_t advance=150;int top=12;
  for(uint32_t c='0';c<='9';++c) {
    int32_t a=0;int t=0;
    if(g.getCodepointMetrics(SMALL_FONT_ID,c,EpdFontFamily::REGULAR,a,t)) {
      advance=std::max(advance,a);top=std::max(top,t);
    }
  }
  return ClueTypography::fit(advance,top,width,height,digits);
}
void nonogramNumber(const GfxRenderer& g,Rect r,int value,bool done,const ClueTypography& type) {
  const auto number=std::to_string(value);
  const int digits=static_cast<int>(number.size());
  const int width=digits*type.advance+(digits-1)*type.gap;
  const int left=r.x+(r.w-width)/2, top=r.y+(r.h-type.height)/2;
  int x=left;
  for(char digit:number)
    x+=g.drawScaledCodepoint(SMALL_FONT_ID,static_cast<uint32_t>(digit),EpdFontFamily::REGULAR,
                            x,top+type.height,type.scale)+type.gap;
  if(done) {
    // The regular 1-bit/fast-refresh surface can approximate gray without
    // switching the whole screen into a slow grayscale refresh. Preserve
    // miniature glyphs and always draw a clearly visible strike-through.
    if(type.height>=10)
      for(int y=top;y<top+type.height;++y) for(int px=left;px<left+width;++px)
        if((px&1)==0 && (y&1)==0) g.drawPixel(px,y,false);
    g.fillRect(left-1,top+type.height/2,width+2,1);
  }
}
template<class Lines>
int largestClue(const Lines& lines) {
  int largest=0;
  for(const auto& runs:lines) for(int n:runs) largest=std::max(largest,n);
  return largest;
}
void ellipsis(const GfxRenderer& g,Rect r) {
  for (int x=-3;x<=3;x+=3) g.fillRect(r.center().x+x,r.center().y,2,2);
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
  bool restoredView=false;
  if (Storage.readFileToString("KLP",basePath+".view",64,data)) {
    int z,x,y;
    char extra;
    if (std::sscanf(data.c_str(),"KLP-VIEW-1\n%3d %3d %3d %c",&z,&x,&y,&extra)==3 &&
        z>=GridViewport::minZoom && z<=GridViewport::maxZoom &&
        puzzle.inBounds(x,y)) {
      viewport.zoom=z; viewport.firstX=x; viewport.firstY=y; restoredView=true;
    }
  }
  const auto layout=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());
  if(!loadGridAssists(assists)) {
    notice="Game settings unreadable; defaults in use.";
    dialog=Dialog::Notice;
  }
  if (!restoredView) viewport.zoom=fitZoom(layout,true);
  viewport.clamp(boardArea(layout),puzzle.width,puzzle.height);
  if(!saveFailed) {
    if(downloaded&&puzzle.definition.objects()&&puzzle.solved()&&!saved.completed)changed(true);
    if(!puzzle.definition.nonogram()) changed(puzzle.applyAssists(assists));
    else if(isNewNonogram()) changed(puzzle.applyAssists(assists,true));
  }
  requestUpdate();
}
void PuzzleActivity::onExit() {
  // ActivityManager holds the render lock. An interrupted drag is one move.
  commitStroke();
  flush();
  Activity::onExit();
}
void PuzzleActivity::prepareForSleep() {
  commitStroke();
  motion.reset();
  flush();
}
bool PuzzleActivity::isNewNonogram() const {
  // A downloaded blank board with a saved revision or unsynced edits is
  // resumed progress, even if the player has cleared every cell.
  return puzzle.definition.nonogram() && downloaded && !saved.dirty && !saved.completed &&
      saved.revision.empty() && saved.marks.find_first_not_of('.')==std::string::npos;
}
void PuzzleActivity::commitStroke() {
  if(!puzzle.finishStroke()) return;
  puzzle.applyAssists(assists);
  changed(true);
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
      commitStroke();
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
int PuzzleActivity::fitZoom(const PuzzleLayout& layout,bool preferReadable) const {
  for (int z=0;z>=GridViewport::minZoom;--z) {
    auto candidate=viewport;candidate.zoom=z;
    const auto area=boardArea(layout,false,z);
    const auto v=candidate.view(area,puzzle.width,puzzle.height);
    if (v.columns==puzzle.width && v.rows==puzzle.height) return z;
  }
  // For a large board that cannot fit even at minimum detail zoom, start
  // at normal readable zoom. Explicit Fit instead shows maximum detail area.
  return preferReadable?0:GridViewport::minZoom;
}
void PuzzleActivity::setZoom(int next,const PuzzleLayout& layout) {
  const auto before=viewport.view(boardArea(layout),puzzle.width,puzzle.height);
  if (next!=viewport.zoom) {
    const auto area=boardArea(layout,false,next);
    viewport.zoomTo(next,before,area,puzzle.width,puzzle.height,selected);
    viewDirty=true;
  }
  overview=false;
  flush();
}
void PuzzleActivity::onAction(Action action,const PuzzleLayout& layout) {
  if (!buttonEnabled(action)) return;
  if(action==Action::Fill||action==Action::Cross||action==Action::Clear||action==Action::Cycle||action==Action::Pan){groupInspect=false;inspected=-1;}
  switch (action) {
    case Action::Fill: mode=InputMode::Fill; break;
    case Action::Cross: mode=InputMode::Cross; break;
    case Action::Clear: mode=InputMode::Clear; break;
    case Action::Cycle: mode=InputMode::Cycle; break;
    case Action::Pan: mode=InputMode::Pan; break;
    case Action::Checkpoint: dialog=Dialog::Checkpoint; break;
    case Action::Restart: dialog=Dialog::Restart; break;
    case Action::Clue: fleetPage=0;dialog=Dialog::Clue; break;
    case Action::Check: dialog=Dialog::Check; break;
    case Action::Overview: overview=!overview; break;
    case Action::Tools: dialog=Dialog::Tools; break;
    case Action::Fit: setZoom(fitZoom(layout,false),layout); break;
    case Action::Minus: case Action::Plus:
      setZoom(viewport.zoom+(action==Action::Plus?1:-1),layout);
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
    if(puzzle.definition.placement()&&!overview) {
      if(p.x<v.bounds.x&&p.x>=v.bounds.x-36&&p.y>=v.bounds.y&&p.y<v.bounds.y+v.bounds.h){selected={v.firstX,v.firstY+(p.y-v.bounds.y)/v.cell};fleetPage=0;dialog=Dialog::Clue;}
      else if(p.y<v.bounds.y&&p.y>=v.bounds.y-28&&p.x>=v.bounds.x&&p.x<v.bounds.x+v.bounds.w){selected={v.firstX+(p.x-v.bounds.x)/v.cell,v.firstY};fleetPage=0;dialog=Dialog::Clue;}
    } else if(puzzle.definition.nonogram() && !overview) {
      // The visible clue gutters remain attached to their visible grid lines.
      if(p.x>=v.bounds.x-gutters(layout,viewport.zoom).left && p.x<v.bounds.x && p.y>=v.bounds.y && p.y<v.bounds.y+v.bounds.h) {
        selected={v.firstX,v.firstY+(p.y-v.bounds.y)/v.cell};dialog=Dialog::Clue;
      } else if(p.y>=v.bounds.y-gutters(layout,viewport.zoom).top && p.y<v.bounds.y && p.x>=v.bounds.x && p.x<v.bounds.x+v.bounds.w) {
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
  } else if(groupInspect) {
    inspected=cell.y*puzzle.width+cell.x;
  } else if (mode!=InputMode::Pan) {
    puzzle.beginStroke(cell,mode);
    commitStroke();
  }
}
void PuzzleActivity::onDialogTap(Point p) {
  if (dialog==Dialog::Tools) {
    const auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),puzzle.definition.basicGrid());
    if (m.close.contains(p)) dialog=Dialog::None;
    if (puzzle.definition.basicGrid() && m.settings.contains(p)) {dialog=Dialog::Settings;return;}
    for (const auto& b:m.buttons) if (b.box.contains(p) && buttonEnabled(b.action)) {
      dialog=Dialog::None;
      onAction(b.action,PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight()));
      break;
    }
    return;
  }
  if(dialog==Dialog::Settings) {
    const auto m=AssistLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),puzzle.definition.nonogram());
    if(m.close.contains(p)) {dialog=Dialog::None;return;}
    for(int i=0;i<m.count;++i) if(m.toggles[i].contains(p)) {
      auto next=assists;
      const bool nonogram=puzzle.definition.nonogram();
      bool apply=false;
      if(nonogram&&i==3)next.nonogramNumbers=!next.nonogramNumbers;
      else if(nonogram) {
        next.nonogramAutoTrivial=static_cast<NonogramAssistMode>(i);
        // The ESP32 settings are accessible from the board itself. Allow
        // choosing a start mode before the first move on a fresh board.
        apply=isNewNonogram() && next.nonogramAutoTrivial!=NonogramAssistMode::Off;
      } else {
        bool& option=i==0?next.fillAutoZeros:i==1?next.fillAutoMax:next.fillAutoMatched;
        option=!option;
        apply=option;
      }
      if(saveGridAssists(next)) {
        assists=next;
        if(nonogram&&i==3){auto layout=PuzzleLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight());viewport.clamp(boardArea(layout),puzzle.width,puzzle.height);viewDirty=true;flush();}
        if(apply) changed(puzzle.applyAssists(assists,nonogram));
      } else {
        notice="Game settings could not be saved.";
        dialog=Dialog::Notice;
      }
      break;
    }
    return;
  }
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
        const bool reset=puzzle.replace(puzzle.blank());
        const bool automatic=puzzle.applyAssists(assists,true);
        changed(reset || automatic);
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
    case Dialog::Clue:
      if(puzzle.definition.shading()&&which==1){groupInspect=!groupInspect;inspected=-1;dialog=Dialog::None;break;}
      if(puzzle.definition.objects()&&puzzle.definition.object.kind==ObjectKind::Battleships) {
        size_t types=0;for(int n:puzzle.definition.object.fleet)types+=n>0;
        if(which==0&&fleetPage>0)--fleetPage;
        if(which==1&&(fleetPage+1)*8<types)++fleetPage;
      }
      if(which==2)dialog=Dialog::None;
      break;
    case Dialog::Notice:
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
      if (!groupInspect && !motion.dragging && mode!=InputMode::Pan && mappedInput.wasScreenLongPress(longX,longY)) {
        selected=motion.cell;
        motion.reset();
        fleetPage=0;dialog=Dialog::Clue;
        redraw=true;
      } else {
        const bool start=motion.move({heldX,heldY});
        if (!groupInspect && motion.dragging && mode!=InputMode::Pan) {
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
NonogramGutters PuzzleActivity::gutters(const PuzzleLayout& layout,int zoom) const {
  return NonogramGutters::make(layout.board,zoom,puzzle.definition.rowClues,puzzle.definition.columnClues);
}
Rect PuzzleActivity::placementArea(Rect r,int zoom) const {
  // A single total per line; reserve only enough room for two digits at
  // detail zoom, keeping the maximum number of playable cells visible.
  int gutter=zoom<=-1?22:30;
  return {r.x+gutter,r.y+gutter,r.w-gutter,r.h-gutter};
}
Rect PuzzleActivity::boardArea(const PuzzleLayout& layout,bool inOverview,int zoom) const {
  if(inOverview)return layout.board;
  if(zoom==99)zoom=viewport.zoom;
  if(puzzle.definition.placement())return placementArea(layout.board,zoom);
  if(!puzzle.definition.nonogram())return layout.board;
  auto area=gutters(layout,zoom).grid(layout.board);
  if(assists.nonogramNumbers) {
    if(puzzle.height>=20)area.w-=22;
    if(puzzle.width>=20)area.h-=20;
  }
  return area;
}
void PuzzleActivity::renderNonogramClues(const GridView& v,const PuzzleLayout& layout) {
  const auto g=gutters(layout,viewport.zoom);
  const int largestRow=largestClue(puzzle.definition.rowClues);
  const int largestCol=largestClue(puzzle.definition.columnClues);
  const auto rowFit=clueTypography(renderer,g.rowWidth(largestRow),v.cell,largestRow>=10?2:1);
  const auto colFit=clueTypography(renderer,v.cell,g.pitch,largestCol>=10?2:1);
  const auto type=(rowFit.scale<colFit.scale ||
                   (rowFit.scale==colFit.scale && rowFit.gap<=colFit.gap))?rowFit:colFit;
  // Clues retain their order and alignment while panning. A clipped list
  // has an ellipsis and tapping any gutter opens the complete clue list.
  for(int y=v.firstY;y<v.firstY+v.rows;++y) {
    const auto cell=v.cellRect({v.firstX,y});
    const auto& runs=puzzle.definition.rowClues[y];
    const auto state=puzzle.lineClues(true,y);
    const auto window=NonogramGutters::window(runs,g.left-3,g.pitch,[&](int n){return g.rowWidth(n);});
    int x=v.bounds.x-3-window.used;
    if(runs.empty()) nonogramNumber(renderer,{v.bounds.x-3-g.rowWidth(0),cell.y,g.rowWidth(0),v.cell},0,state.complete,type);
    if(window.overflow) {ellipsis(renderer,{x,cell.y,g.pitch,v.cell});x+=g.pitch;}
    for(int i=window.first;i<static_cast<int>(runs.size());++i) {
      const int w=g.rowWidth(runs[i]);
      nonogramNumber(renderer,{x,cell.y,w,v.cell},runs[i],state.done(i),type);x+=w;
    }
    // A compact edge marker shows an impossible line without boxing or
    // drawing horizontal/vertical rules through the clue numbers.
    if(state.impossible) renderer.fillRect(v.bounds.x-3,cell.y+2,2,v.cell-4);
  }
  for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    const auto cell=v.cellRect({x,v.firstY});
    const auto& runs=puzzle.definition.columnClues[x];
    const auto state=puzzle.lineClues(false,x);
    const auto window=NonogramGutters::window(runs,g.top-3,g.pitch,[&](int){return g.pitch;});
    int y=v.bounds.y-3-window.used;
    if(runs.empty()) nonogramNumber(renderer,{cell.x,v.bounds.y-3-g.pitch,v.cell,g.pitch},0,state.complete,type);
    if(window.overflow) {ellipsis(renderer,{cell.x,y,v.cell,g.pitch});y+=g.pitch;}
    for(int i=window.first;i<static_cast<int>(runs.size());++i) {
      nonogramNumber(renderer,{cell.x,y,v.cell,g.pitch},runs[i],state.done(i),type);y+=g.pitch;
    }
    if(state.impossible) renderer.fillRect(cell.x+2,v.bounds.y-3,v.cell-4,2);
  }
  if(assists.nonogramNumbers) {
    if(puzzle.height>=20)for(int y=v.firstY;y<v.firstY+v.rows;++y)if((y+1)%5==0) {
      auto r=v.cellRect({v.firstX,y});auto n=std::to_string(y+1);
      text(renderer,{v.bounds.x+v.bounds.w+2,r.y,20,r.h},n.c_str(),true,SMALL_FONT_ID);
    }
    if(puzzle.width>=20)for(int x=v.firstX;x<v.firstX+v.columns;++x)if((x+1)%5==0) {
      auto r=v.cellRect({x,v.firstY});int w=std::min(20,r.w+8);auto n=std::to_string(x+1);
      text(renderer,{r.center().x-w/2,v.bounds.y+v.bounds.h+2,w,18},n.c_str(),true,SMALL_FONT_ID);
    }
  }

}
void PuzzleActivity::renderPlacementClues(const GridView& v) {
  const auto& g=puzzle.definition.object;const auto a=g.analyze(FillAPix::apiMarks(puzzle.marks));
  const int slot=viewport.zoom<=-1?22:30;
  const auto type=clueTypography(renderer,std::min(slot,v.cell)-4,std::min(slot,v.cell)-4,2);
  for(int y=v.firstY;y<v.firstY+v.rows;++y) {
    if(g.rows[y]<0)continue; // unspecified is blank, not zero
    auto r=v.cellRect({v.firstX,y});
    nonogramNumber(renderer,{v.bounds.x-slot,r.y,slot-2,v.cell},g.rows[y],a.rows[y]==ObjectState::Matched,type);
    if(a.rows[y]==ObjectState::Conflict)renderer.fillRect(v.bounds.x-3,r.y+2,2,r.h-4);
  }
  for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    if(g.columns[x]<0)continue;
    auto r=v.cellRect({x,v.firstY});
    nonogramNumber(renderer,{r.x,v.bounds.y-slot,v.cell,slot-2},g.columns[x],a.columns[x]==ObjectState::Matched,type);
    if(a.columns[x]==ObjectState::Conflict)renderer.fillRect(r.x+2,v.bounds.y-3,r.w-4,2);
  }
}
void PuzzleActivity::renderObjects(const GridView& v,bool inOverview) {
  const auto& g=puzzle.definition.object;const auto marks=FillAPix::apiMarks(puzzle.marks);const auto a=g.analyze(marks);
  for(int y=v.firstY;y<v.firstY+v.rows;++y)for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    int i=y*g.width+x;auto r=v.cellRect({x,y});auto c=r.center();char mark=marks[i],given=g.givens[i];
    if(r.w<8) {
      if(mark=='#'||given=='t'||(g.kind==ObjectKind::Akari&&given!='.'))renderer.fillRect(r.x,r.y,r.w,r.h);
      else if(g.kind==ObjectKind::Akari&&a.lit[i])renderer.fillRectDither(r.x,r.y,r.w,r.h,Color::LightGray);
      continue;
    }
    const int radius=std::max(2,r.w/3);
    auto circle=[&](int rad,bool black) {
      for(int dy=-rad;dy<=rad;++dy){
        int dx=rad;while(dx*dx+dy*dy>rad*rad)--dx;
        renderer.fillRect(c.x-dx,c.y+dy,dx*2+1,1,black);
      }
    };
    if(g.kind==ObjectKind::Akari) {
      if(given!='.') {
        renderer.fillRect(r.x+1,r.y+1,r.w-2,r.h-2);
        if(given!='#'&&r.w>=10) {
          clueDigit(renderer,r,given-'0',false);
          if(a.cells[i]==ObjectState::Matched)renderer.fillRect(r.x+3,r.y+r.h-4,r.w-6,1,false);
        }
      } else {
        if(a.lit[i])renderer.fillRectDither(r.x+2,r.y+2,r.w-3,r.h-3,Color::LightGray);
        if(mark=='#'){circle(radius,true);circle(std::max(1,radius-2),false);}
        else if(mark=='x')circle(std::max(1,r.w/12),true);
      }
    } else if(g.kind==ObjectKind::Tents) {
      if(given=='t') {
        int trunk=std::max(1,r.w/12);
        renderer.fillRect(c.x-trunk,c.y,2*trunk+1,radius);
        c.y-=radius/3;circle(radius,true);c.y+=radius/3;
      } else if(mark=='#') {
        // Filled triangular tent with a contrasting doorway.
        for(int dy=0;dy<2*radius;++dy){
          int half=dy/2;renderer.fillRect(c.x-half,c.y-radius+dy,2*half+1,1);
        }
        int door=std::max(1,r.w/14);renderer.fillRect(c.x-door,c.y,2*door+1,radius,false);
      } else if(mark=='x') {
        int z=std::max(1,r.w/10);renderer.drawLine(c.x-z,c.y-z,c.x,c.y+z);renderer.drawLine(c.x,c.y+z,c.x+z,c.y-z);
      }
    } else {
      if(mark=='#') {
        char shape=g.shipShape(i,marks);
        // Hull has a rounded cap (raster circle) joined to the edge of
        // its cell, so connected segments remain unmistakably one ship.
        if(shape=='o')circle(radius,true);
        else if(shape=='#'||shape=='m')renderer.fillRect(c.x-radius,c.y-radius,2*radius+1,2*radius+1);
        else if(shape=='='||shape=='|') {
          if(shape=='=')renderer.fillRect(r.x,c.y-radius,r.w,2*radius+1);
          else renderer.fillRect(c.x-radius,r.y,2*radius+1,r.h);
        } else {
          circle(radius,true);
          if(shape=='w')renderer.fillRect(c.x,c.y-radius,r.x+r.w-c.x,2*radius+1);
          else if(shape=='e')renderer.fillRect(r.x,c.y-radius,c.x-r.x+1,2*radius+1);
          else if(shape=='n')renderer.fillRect(c.x-radius,c.y,2*radius+1,r.y+r.h-c.y);
          else if(shape=='s')renderer.fillRect(c.x-radius,r.y,2*radius+1,c.y-r.y+1);
        }
        if(given!='.')circle(std::max(1,r.w/13),false);
      } else if(mark=='x') {
        int z=std::max(2,r.w/5);renderer.drawLine(c.x-z,c.y,c.x+z,c.y);
        if(r.h>=16)renderer.drawLine(c.x-z,c.y+3,c.x+z,c.y+3);
      }
    }
    if(!inOverview&&g.kind!=ObjectKind::Akari&&g.locked(i))renderer.fillRect(r.x+2,r.y+2,2,2);
    if(!inOverview&&(a.cells[i]==ObjectState::Conflict||checkTarget==i))errorFrame(renderer,r,1);
  }
  if(inOverview)return;
  // Thin grid separators are rendered before the hull would otherwise be
  // broken visually; skip a separator between connected black segments.
  for(int y=v.firstY;y<v.firstY+v.rows;++y)for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    int i=y*g.width+x;auto r=v.cellRect({x,y});
    bool ship=g.kind==ObjectKind::Battleships&&marks[i]=='#';
    if(x==v.firstX||!ship||marks[i-1]!='#')renderer.fillRectDither(r.x,r.y,1,r.h+1,Color::DarkGray);
    if(y==v.firstY||!ship||marks[i-g.width]!='#')renderer.fillRectDither(r.x,r.y,r.w+1,1,Color::DarkGray);
    if(x==v.firstX+v.columns-1)renderer.fillRect(r.x+r.w-1,r.y,1,r.h);
    if(y==v.firstY+v.rows-1)renderer.fillRect(r.x,r.y+r.h-1,r.w,1);
  }
}
std::vector<uint8_t> PuzzleActivity::inspectedGroup()const {
  const auto& g=puzzle.definition.shade;
  std::vector<uint8_t> seen(g.size());
  if(!groupInspect||inspected<0||inspected>=g.size()||puzzle.marks[inspected]==Mark::Unknown)return seen;
  auto mark=puzzle.marks[inspected];
  if(g.kind==ShadeKind::Tapa&&mark!=Mark::Black)return seen;
  if(g.kind==ShadeKind::Heyawake&&mark!=Mark::White)return seen;
  g.flood(inspected,seen,[&](int i){return puzzle.marks[i]==mark;});
  return seen;
}
void PuzzleActivity::renderShading(const GridView& v) {
  const auto& g=puzzle.definition.shade;
  const auto a=g.analyze(FillAPix::apiMarks(puzzle.marks));
  auto group=inspectedGroup();bool focused=std::find(group.begin(),group.end(),1)!=group.end();
  for(int y=v.firstY;y<v.firstY+v.rows;++y)for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    int i=y*g.width+x;auto r=v.cellRect({x,y});const auto mark=puzzle.marks[i];
    const bool black=mark==Mark::Black;
    if(black) {
      if(focused&&!group[i])renderer.fillRectDither(r.x+2,r.y+2,r.w-3,r.h-3,Color::LightGray);
      else renderer.fillRect(r.x+2,r.y+2,r.w-3,r.h-3);
    }
    if(focused&&group[i]&&!black)renderer.fillRectDither(r.x+2,r.y+2,r.w-3,r.h-3,Color::LightGray);
    const bool label=g.kind==ShadeKind::Nurikabe?g.clues[i]>0:g.kind==ShadeKind::Tapa?g.clues[i]>=0:g.roomLabel(i)&&g.roomClue(i)>=0;
    if(label) {
      int n=g.kind==ShadeKind::Heyawake?g.roomClue(i):g.clues[i];
      if(g.kind==ShadeKind::Tapa&&n>=10) {
        const auto digits=std::to_string(n);
        const int rows=digits.size()>2?2:1,columns=2;
        const int w=(r.w-4)/columns,h=(r.h-4)/rows;
        for(size_t k=0;k<digits.size();++k) {
          const int offset=(digits.size()==3&&k==2)?w/2:0;
          nonogramNumber(renderer,{r.x+2+static_cast<int>(k%2)*w+offset,r.y+2+static_cast<int>(k/2)*h,w,h},digits[k]-'0',false,clueTypography(renderer,w-2,h-2,1));
        }
      } else {
        const int digits=static_cast<int>(std::to_string(n).size());
        // At tiny zoom, use the same scaled reader font as Nonogram clues.
        if(!black)nonogramNumber(renderer,r,n,a.state[i]==ShadeState::Matched,clueTypography(renderer,r.w-4,r.h-4,digits));
        else if(r.w>=4*digits+3)clueDigit(renderer,r,n,false);
      }
      if(g.kind==ShadeKind::Tapa&&n>=10&&a.state[i]==ShadeState::Matched)renderer.fillRect(r.x+3,r.y+r.h-4,r.w-6,1);
      if(g.kind==ShadeKind::Heyawake&&mark==Mark::White)renderer.fillRect(r.x+4,r.y+4,2,2);
      if(g.kind==ShadeKind::Heyawake&&black&&a.state[i]==ShadeState::Matched)renderer.fillRect(r.x+3,r.y+r.h-4,r.w-6,1,false);
    } else if(mark==Mark::White) {
      auto c=r.center();int radius=std::max(2,r.w/9);
      renderer.fillRect(c.x-radius/2,c.y-radius/2,radius,radius);
    }
    if(focused&&group[i])renderer.drawRect(r.x+1,r.y+1,r.w-2,r.h-2,2,true);
    if(a.state[i]==ShadeState::Conflict||checkTarget==i)errorFrame(renderer,r,1);
  }
  // Draw rectangular room boundaries independently of normal grid lines,
  // including when a room continues outside the visible viewport.
  for(int y=v.firstY;y<v.firstY+v.rows;++y)for(int x=v.firstX;x<v.firstX+v.columns;++x) {
    int i=y*g.width+x;auto r=v.cellRect({x,y});
    bool hey=g.kind==ShadeKind::Heyawake;
    bool left=hey&&(x==0||g.room(i)!=g.room(i-1));
    bool top=hey&&(y==0||g.room(i)!=g.room(i-g.width));
    if(left||x==v.firstX)renderer.fillRect(r.x,r.y,left?3:1,r.h+1);
    else renderer.fillRectDither(r.x,r.y,1,r.h+1,Color::DarkGray);
    if(top||y==v.firstY)renderer.fillRect(r.x,r.y,r.w+1,top?3:1);
    else renderer.fillRectDither(r.x,r.y,r.w+1,1,Color::DarkGray);
    if(x==v.firstX+v.columns-1)renderer.fillRect(r.x+r.w-1,r.y,hey&&(x+1==g.width||g.room(i)!=g.room(i+1))?3:1,r.h+1);
    if(y==v.firstY+v.rows-1)renderer.fillRect(r.x,r.y+r.h-1,r.w+1,hey&&(y+1==g.height||g.room(i)!=g.room(i+g.width))?3:1);
  }
}
void PuzzleActivity::renderGrid(const GridView& v) {
  if(puzzle.definition.objects()){renderObjects(v);return;}
  if(puzzle.definition.shading()){renderShading(v);return;}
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
  if(puzzle.definition.objects())renderObjects(v,true);
  else for (int y=0;y<puzzle.height;++y) for (int x=0;x<puzzle.width;++x) {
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
  if (dialog==Dialog::Tools) {
    const auto m=ToolsLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),puzzle.definition.basicGrid());
    renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);
    renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
    text(renderer,{m.box.x+12,m.box.y+4,m.box.w-24,30},"Puzzle tools",true,UI_10_FONT_ID,true);
    for (const auto& b:m.buttons) button(renderer,b.box,label(b.action,overview,&puzzle.definition),false,buttonEnabled(b.action));
    if(puzzle.definition.basicGrid())button(renderer,m.settings,"Game settings");
    button(renderer,m.close,"Close");
#ifdef SIMULATOR
    LOG_INF("KLP","KLP_SIM_TOOLS");
#endif
    return;
  }
  if(dialog==Dialog::Settings) {
    const bool nonogram=puzzle.definition.nonogram();
    const auto m=AssistLayout::make(renderer.getScreenWidth(),renderer.getScreenHeight(),puzzle.definition.nonogram());
    renderer.fillRect(m.box.x,m.box.y,m.box.w,m.box.h,false);
    renderer.drawRect(m.box.x,m.box.y,m.box.w,m.box.h,2);
    text(renderer,{m.box.x+12,m.box.y+4,m.box.w-24,30},nonogram?"Auto fill trivial lines":"Game settings",true,UI_10_FONT_ID,true);
    const char* modes[]={"Off","At puzzle start","After every move"};
    const char* labels[]={"Auto cross zeros","Auto fill full neighborhoods","Auto cross matched clues"};
    const bool values[]={assists.fillAutoZeros,assists.fillAutoMax,assists.fillAutoMatched};
    for(int i=0;i<m.count;++i) {
      if(nonogram&&i==3)button(renderer,m.toggles[i],assists.nonogramNumbers?"Row and column numbers: On":"Row and column numbers: Off");
      else if(nonogram) button(renderer,m.toggles[i],modes[i],static_cast<NonogramAssistMode>(i)==assists.nonogramAutoTrivial);
      else {
        const std::string label=std::string(labels[i])+(values[i]?"  - On":"  - Off");
        button(renderer,m.toggles[i],label.c_str());
      }
    }
    button(renderer,m.close,"Close");
    return;
  }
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
          const auto state=puzzle.lineClues(row,index);
          if(state.impossible) title+=" - conflict";
          line(offset,title.c_str(),true);offset+=25;
          const int slot=(m.box.w-24)/10;
          const auto type=clueTypography(renderer,slot,24,2);
          const int count=std::max(1,static_cast<int>(runs.size()));
          for(int i=0;i<count;++i)
            nonogramNumber(renderer,{m.box.x+12+(i%10)*slot,m.box.y+offset+(i/10)*24,slot,24},
                            runs.empty()?0:runs[i],state.done(i),type);
          offset+=((count+9)/10)*24;
        };
        show(true,selected.y);show(false,selected.x);
        button(renderer,m.buttons[2],"Close");
        break;
      }
      if(puzzle.definition.objects()) {
        const auto& g=puzzle.definition.object;const auto a=g.analyze(FillAPix::apiMarks(puzzle.marks));
        if(g.kind==ObjectKind::Akari) {
          line(12,"Akari (Light Up)",true);
          line(46,"Light every white cell using lamps.");
          line(74,"Walls stop light; lamps cannot see");
          line(102,"one another along rows or columns.");
          line(130,"Numbers count adjacent lamps.");
          line(158,"No lamp marks excluded cells.");
        } else if(g.kind==ObjectKind::Tents) {
          line(12,"Tents and Trees",true);
          line(46,"Each tree pairs with one tent");
          line(74,"on a shared side. Tents cannot");
          line(102,"touch, even diagonally.");
          line(130,"Match the printed row/column totals.");
          line(158,"Blank totals are unspecified.");
        } else {
          line(4,"Fleet - remaining / total",true);
          std::vector<size_t> types;for(size_t i=0;i<g.fleet.size();++i)if(g.fleet[i]>0)types.push_back(i);
          for(size_t p=0;p<8&&fleetPage*8+p<types.size();++p) {
            size_t i=types[fleetPage*8+p];
            auto value=std::to_string(i+1)+": "+std::to_string(a.fleetRemaining[i])+"/"+std::to_string(g.fleet[i]);
            text(renderer,{m.box.x+12+static_cast<int>(p%2)*(m.box.w-24)/2,m.box.y+30+static_cast<int>(p/2)*24,(m.box.w-24)/2,24},value.c_str());
          }
          line(126,"Close ship ends with water to count.");
          if(fleetPage>0)button(renderer,m.buttons[0],"Previous lengths");
          if((fleetPage+1)*8<types.size())button(renderer,m.buttons[1],"Next lengths");
        }
        button(renderer,m.buttons[2],"Close");
        break;
      }
      if(puzzle.definition.shading()) {
        const auto& g=puzzle.definition.shade;
        int i=selected.y*g.width+selected.x;
        line(12,gameName(puzzle.definition.game),true);
        if(g.kind==ShadeKind::Nurikabe) {
          line(46,"Number = island area.");
          line(74,"Each white island has one clue.");
          line(102,"Black sea: connected, no 2x2.");
        } else if(g.kind==ShadeKind::Tapa) {
          line(46,"Numbers are runs of black neighbours.");
          line(74,"Runs must be separated by white.");
          line(102,"One connected black area, no 2x2.");
        } else {
          line(46,"Room number = black cell count.");
          line(74,"Black cells cannot touch by an edge.");
          line(102,"White cells connect; no straight");
          line(130,"white run through three rooms.");
        }
        if(g.kind==ShadeKind::Tapa&&g.locked(i)) {auto value=std::to_string(g.clues[i]);std::string runs="Clue: ";for(char c:value){runs+=c;runs+=' ';}line(148,runs.c_str());}
        else if(g.kind==ShadeKind::Heyawake) {
          int count=0;for(int j=0;j<g.size();++j)if(g.room(j)==g.room(i)&&puzzle.marks[j]==Mark::Black)++count;
          auto value="Room: "+std::to_string(count)+" filled"+(g.roomClue(i)<0?std::string(" (no clue)"):" / "+std::to_string(g.roomClue(i)));
          line(170,value.c_str());
        } else if(g.kind==ShadeKind::Nurikabe&&g.locked(i)) {
          auto value="Island clue: "+std::to_string(g.clues[i]);line(148,value.c_str());
        }
        button(renderer,m.buttons[1],groupInspect?"Exit group inspection":"Inspect groups");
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
      if (puzzle.solved()) line(48,"All rules are satisfied.");
      else if(!puzzle.hasSolution()) {
        std::snprintf(buffer,sizeof(buffer),!puzzle.definition.basicGrid()?"%d conflicts, %d open":"%d conflicting, %d clues open",result.conflicts,result.unfinished);
        line(48,buffer); line(82,"No solution available to compare.");
      } else {
        std::snprintf(buffer,sizeof(buffer),!puzzle.definition.basicGrid()?"%d incorrect marks, %d open":"%d incorrect marks, %d clues open",result.errors,result.unfinished);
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
  std::string title=puzzle.definition.displayTitle().empty()?gameName(puzzle.definition.game):puzzle.definition.displayTitle();
  const bool truncated=renderer.getTextWidth(SMALL_FONT_ID,title.c_str())>layout.title.w-4;
  while(!title.empty() && renderer.getTextWidth(SMALL_FONT_ID,(title+(truncated?"...":"")).c_str())>layout.title.w-4) {
    size_t n=title.size()-1;
    while(n>0 && (static_cast<unsigned char>(title[n])&0xc0)==0x80) --n;
    title.resize(n);
  }
  if(truncated) title+="...";
  text(renderer,layout.title,title.c_str(),true,SMALL_FONT_ID);
  if (overview) renderOverview(view,detail);
  else {renderGrid(view);if(puzzle.definition.nonogram()) renderNonogramClues(view,layout);else if(puzzle.definition.placement())renderPlacementClues(view);}
  char status[96];
  const auto check=puzzle.check();
  if (saveFailed) std::snprintf(status,sizeof(status),"Progress or view not saved");
  else if (puzzle.solved()) std::snprintf(status,sizeof(status),"Solved!");
  else if (checkTarget!=-1) std::snprintf(status,sizeof(status),"Error at row %d, column %d",checkTarget/puzzle.width+1,checkTarget%puzzle.width+1);
  else if (overview) std::snprintf(status,sizeof(status),"Tap overview to jump to a location");
  else if(groupInspect) {
    auto group=inspectedGroup();int n=static_cast<int>(std::count(group.begin(),group.end(),1));
    if(n)std::snprintf(status,sizeof(status),"Group: %d cells | Choose a mode to edit",n);
    else std::snprintf(status,sizeof(status),"Groups: tap a marked cell to inspect");
  }
  else if(puzzle.definition.objects()&&puzzle.definition.object.kind==ObjectKind::Akari) {
    auto a=puzzle.definition.object.analyze(FillAPix::apiMarks(puzzle.marks));
    std::snprintf(status,sizeof(status),"%d unlit | %d clues left | %d conflicts",a.unlit,a.numbered-a.satisfied,a.conflicts);
  }
  else if (check.conflicts) std::snprintf(status,sizeof(status),puzzle.definition.basicGrid()?"%d conflicting clues - Check":"%d conflicts - Check",check.conflicts);
  else if(puzzle.definition.objects()) {
    const auto& g=puzzle.definition.object;auto a=g.analyze(FillAPix::apiMarks(puzzle.marks));
    if(g.kind==ObjectKind::Tents)std::snprintf(status,sizeof(status),"%d / %d tents",a.placed,a.target);
    else {
      std::string fleet="Fleet left:";int shown=0;for(size_t i=0;i<g.fleet.size();++i)if(g.fleet[i]>0) {
        if(++shown>4){fleet+=" ...";break;}fleet+=" "+std::to_string(i+1)+":"+std::to_string(a.fleetRemaining[i])+"/"+std::to_string(g.fleet[i]);
      }
      std::snprintf(status,sizeof(status),"%s",fleet.c_str());
    }
  }
  else std::snprintf(status,sizeof(status),"Rows %d-%d of %d | Columns %d-%d of %d",
        detail.firstY+1,detail.firstY+detail.rows,puzzle.height,
        detail.firstX+1,detail.firstX+detail.columns,puzzle.width);
  text(renderer,layout.status,status,true,SMALL_FONT_ID);
  for (const auto& b:layout.buttons) {
    const bool active=(!groupInspect&&isMode(b.action,mode)) || (b.action==Action::Overview && overview);
    button(renderer,b.box,label(b.action,overview,&puzzle.definition),active,buttonEnabled(b.action));
  }
  if (dialog!=Dialog::None) renderDialog();
  renderer.displayBuffer(fullRefresh?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
#ifdef SIMULATOR
  unsigned marked=0;
  for (const auto mark:puzzle.marks) if (mark!=Mark::Unknown) ++marked;
  LOG_INF("KLP","KLP_SIM_BOARD %u%u %u %u",static_cast<unsigned>(puzzle.marks[0]),
          static_cast<unsigned>(puzzle.cells>1?puzzle.marks[1]:Mark::Unknown),marked,static_cast<unsigned>(puzzle.strokeActive()));
  LOG_INF("KLP","KLP_SIM_VIEW %d %d %d %d %d %d %d %d",viewport.zoom,detail.firstX,detail.firstY,
          detail.columns,detail.rows,detail.cell,detail.bounds.x,detail.bounds.y);
  LOG_INF("KLP","KLP_SIM_UI %u %u %u %d",static_cast<unsigned>(mode),static_cast<unsigned>(overview),
          static_cast<unsigned>(dialog),checkTarget);
  if(puzzle.definition.objects()) LOG_INF("KLP","KLP_SIM_OBJECT %s %s %u",puzzle.definition.game.c_str(),FillAPix::apiMarks(puzzle.marks).c_str(),static_cast<unsigned>(puzzle.solved()));
  if(puzzle.definition.objects()&&puzzle.definition.object.kind==ObjectKind::Akari)
    LOG_INF("KLP","KLP_SIM_AKARI_STATUS %s",status);
  if(groupInspect)LOG_INF("KLP","KLP_SIM_INSPECT %d",inspected);
  if(puzzle.definition.shading()) LOG_INF("KLP","KLP_SIM_SHADE %s %s %u",puzzle.definition.game.c_str(),FillAPix::apiMarks(puzzle.marks).c_str(),static_cast<unsigned>(puzzle.solved()));
  if(puzzle.definition.nonogram()) {
    const auto r=puzzle.lineClues(true,selected.y),c=puzzle.lineClues(false,selected.x);
    LOG_INF("KLP","KLP_SIM_CLUES %d %u %u %u %d %u %u %u",selected.y,
      static_cast<unsigned>(r.fulfilled),static_cast<unsigned>(r.complete),static_cast<unsigned>(r.impossible),
      selected.x,static_cast<unsigned>(c.fulfilled),static_cast<unsigned>(c.complete),static_cast<unsigned>(c.impossible));
  }
#endif
  fullRefresh=false;
}
}
