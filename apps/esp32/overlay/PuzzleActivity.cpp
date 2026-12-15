#include "PuzzleActivity.h"
#include <HalStorage.h>
#include "fontIds.h"

namespace klp {
namespace {
constexpr char directory[]="/.crosspoint/klp";
constexpr char statePath[]="/.crosspoint/klp/heart-v1.state";
constexpr char tempPath[]="/.crosspoint/klp/heart-v1.tmp";
}
bool PuzzleActivity::save() {
  if (!Storage.ensureDirectoryExists(directory)) return false;
  const auto data = puzzle.serialize();
  return Storage.writeFile(tempPath, String(data.c_str())) && Storage.replaceFile(tempPath,statePath);
}
void PuzzleActivity::onEnter() {
  Activity::onEnter();
  std::string data;
  if (Storage.readFileToString("KLP",statePath,128,data)) {
    saveFailed = !puzzle.restore(data);
  } else if (Storage.exists(statePath)) {
    saveFailed = true;
  }
  requestUpdate();
}
void PuzzleActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasBackGesture()) {
    onGoHome(HomeMenuItem::LOGIC_PUZZLES);
    return;
  }
  int px=0,py=0;
  if (!mappedInput.wasScreenTapped(px,py)) return;
  const int w=renderer.getScreenWidth(), h=renderer.getScreenHeight();
  if (py<60 && px< w/4) { onGoHome(HomeMenuItem::LOGIC_PUZZLES); return; }
  {
    RenderLock lock(*this);
    const auto layout=BoardLayout::fit(w,h);
    int x,y;
    bool changed=false;
    if (layout.hit(px,py,x,y)) {
      const auto current = puzzle.marks[y*FillAPix::side+x];
      changed = puzzle.set(x,y,current==brush ? FillAPix::Unknown : brush);
    } else if(py>=h-112 && py<h-48 && px>=BoardLayout::sideMargin && px<w-BoardLayout::sideMargin) {
      switch ((px-BoardLayout::sideMargin)*4/(w-2*BoardLayout::sideMargin)) {
        case 0: brush=FillAPix::Black; break;
        case 1: brush=FillAPix::White; break;
        case 2: brush=FillAPix::Unknown; break;
        case 3: changed=puzzle.undo(); break;
      }
    } else return;
    if(changed) {
      saveFailed=!save();
      if (++edits%12==0) fullRefresh=true;
    }
  }
  requestUpdate();
}
void PuzzleActivity::render(RenderLock&&) {
  const int w=renderer.getScreenWidth(), h=renderer.getScreenHeight();
  const auto b=BoardLayout::fit(w,h);
  renderer.clearScreen();
  renderer.drawText(UI_10_FONT_ID,BoardLayout::sideMargin,28,"Back");
  renderer.drawCenteredText(UI_10_FONT_ID,28,"Fill-a-Pix",true,EpdFontFamily::BOLD);
  for(int y=0;y<FillAPix::side;++y) for(int x=0;x<FillAPix::side;++x) {
    const int left=b.left+x*b.cell, top=b.top+y*b.cell;
    auto mark=puzzle.marks[y*FillAPix::side+x];
    if(mark==FillAPix::Black) renderer.fillRect(left+1,top+1,b.cell-1,b.cell-1);
    else if(mark==FillAPix::White) {
      // Small dot in the corner: keeps the clue legible.
      renderer.fillRect(left+4,top+4,5,5);
    }
    char clue[2]={static_cast<char>('0'+puzzle.clue(x,y)),0};
    const int tw=renderer.getTextWidth(UI_10_FONT_ID,clue);
    const int th=renderer.getLineHeight(UI_10_FONT_ID);
    renderer.drawText(UI_10_FONT_ID,left+(b.cell-tw)/2,top+(b.cell-th)/2,clue,mark!=FillAPix::Black);
  }
  for(int i=0;i<=FillAPix::side;++i) {
    const int dx=b.left+i*b.cell, dy=b.top+i*b.cell;
    renderer.drawLine(dx,b.top,dx,b.top+b.cell*FillAPix::side,true);
    renderer.drawLine(b.left,dy,b.left+b.cell*FillAPix::side,dy,true);
  }
  renderer.drawCenteredText(UI_10_FONT_ID,h-146,saveFailed?"Progress not saved":puzzle.solved()?"Solved!":"Tap cells to mark");
  const char* labels[]={"Black","White","Erase","Undo"};
  const FillAPix::Mark modes[]={FillAPix::Black,FillAPix::White,FillAPix::Unknown};
  for(int i=0;i<4;++i) {
    const int available=w-2*BoardLayout::sideMargin;
    const int left=BoardLayout::sideMargin+i*available/4+4, width=(i+1)*available/4-i*available/4-8;
    const bool active=i<3 && brush==modes[i];
    if(active) renderer.fillRect(left,h-112,width,64);
    else renderer.drawRect(left,h-112,width,64);
    renderer.drawText(UI_10_FONT_ID,left+(width-renderer.getTextWidth(UI_10_FONT_ID,labels[i]))/2,
                      h-112+(64-renderer.getLineHeight(UI_10_FONT_ID))/2,labels[i],!active);
  }
  renderer.displayBuffer(fullRefresh?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
#ifdef SIMULATOR
  unsigned marked = 0;
  for (const auto mark : puzzle.marks) if (mark != FillAPix::Unknown) ++marked;
  LOG_INF("KLP", "KLP_SIM_BOARD %u%u %u", static_cast<unsigned>(puzzle.marks[0]),
          static_cast<unsigned>(puzzle.marks[1]), marked);
#endif
  fullRefresh=false;
}
}
