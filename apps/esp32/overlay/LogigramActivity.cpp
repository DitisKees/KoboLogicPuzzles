#include "LogigramActivity.h"
#include "fontIds.h"
#include <sstream>

namespace klp {
namespace {
void text(const GfxRenderer& g,Rect r,const char* value,bool center,int font) {
  const int width=g.getTextWidth(font,value),height=g.getLineHeight(font);
  if(width>r.w-2||height>r.h)return;
  g.drawText(font,r.x+(center?(r.w-width)/2:2),r.y+(r.h-height)/2,value,true,EpdFontFamily::REGULAR);
}
void button(const GfxRenderer& g,Rect r,const char* value,bool active,bool) {
  if(active)g.fillRect(r.x,r.y,r.w,r.h);else g.drawRect(r.x,r.y,r.w,r.h);
  const int width=g.getTextWidth(SMALL_FONT_ID,value),height=g.getLineHeight(SMALL_FONT_ID);
  if(width<=r.w-2&&height<=r.h)g.drawText(SMALL_FONT_ID,r.x+(r.w-width)/2,r.y+(r.h-height)/2,value,!active,EpdFontFamily::REGULAR);
}
constexpr int gridAction=10000,checkAction=10001,backAction=10002,prevAction=10003,nextAction=10004,
  cycleAction=10005,yesAction=10006,noAction=10007,clearAction=10008,undoAction=10009,redoAction=10010;
}
bool LogigramActivity::flush(){if(!saveFailed)return true;saveFailed=!saveBoard(saved);return !saveFailed;}
void LogigramActivity::commit(std::string next) {
  if(next==saved.marks)return;
  undo.push_back(saved.marks);if(undo.size()>60)undo.erase(undo.begin());
  redo.clear();error=-1;status.clear();
  const bool solved=saved.definition.logigram.validMarks(saved.definition.width,saved.definition.solution,next,true);
  saved.updateMarks(std::move(next),solved);saveFailed=!saveBoard(saved);
}
void LogigramActivity::tapped(int action) {
  const auto& d=saved.definition;const auto& g=d.logigram;const int n=d.width;
  if(action==gridAction){clues=!clues;return;}
  if(action==prevAction){if(clues)page=std::max(0,page-1);else pair=std::max(0,pair-1);return;}
  if(action==nextAction){if(clues)++page;else pair=std::min(static_cast<int>(pairs.size())-1,pair+1);return;}
  if(action==checkAction) {
    error=-1;status="No incorrect marks";
    for(int i=0;i<g.cells(n);++i)if(saved.marks[i]!='.'&&saved.marks[i]!=d.solution[i]) {
      error=i;pair=i/(n*n);clues=false;status="Incorrect mark highlighted";break;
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
  else next[action]=mode=='c'?(next[action]=='.'?'+':next[action]=='+'?'x':'.'):mode;
  commit(std::move(next));
}
void LogigramActivity::loop() {
  if(mappedInput.wasReleased(MappedInputManager::Button::Back)||mappedInput.wasBackGesture()) {
    if(flush())finish();else requestUpdate();return;
  }
  int x=0,y=0;
  if(!mappedInput.wasScreenTapped(x,y))return;
  bool close=false;
  {RenderLock lock(*this);
    for(const auto& t:targets)if(t.first.contains({x,y})) {
      if(t.second==backAction)close=flush();else tapped(t.second);
      break;
    }
  }
  if(close)finish();else requestUpdate();
}
void LogigramActivity::render(RenderLock&&) {
  renderer.clearScreen();targets.clear();
  const auto& d=saved.definition;const auto& g=d.logigram;const int n=d.width;
  const int w=renderer.getScreenWidth(),h=renderer.getScreenHeight(),margin=10,bar=44,top=bar+margin,bottom=h-2*bar-margin;
  auto control=[&](Rect r,const char* caption,int action,bool active=false){button(renderer,r,caption,active,true);targets.emplace_back(r,action);};
  auto label=[&](Rect r,const std::string& value,bool center=true){text(renderer,r,value.c_str(),center,SMALL_FONT_ID);};
  control({margin,margin,(w-2*margin)/3,bar},clues?"Grid":"Clues",gridAction);
  control({w/3,margin,w/3,bar},"Check",checkAction);
  control({2*w/3,margin,w/3-margin,bar},"Library",backAction);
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
    page=std::clamp(page,0,pages-1);
    for(int i=0;i<capacity&&page*capacity+i<static_cast<int>(lines.size());++i) {
      const auto& line=lines[page*capacity+i];Rect r={margin,top+8+i*lineHeight,w-2*margin,lineHeight};
      const bool checked=line.second>=0&&saved.marks[line.second]=='1';
      label(r,(checked?"[x] ":"")+line.first,false);
      if(line.second>=0)targets.emplace_back(r,line.second);
    }
    control({margin,bottom,w/3-margin,bar},"Prev",prevAction);
    label({w/3,bottom,w/3,bar},std::to_string(page+1)+" / "+std::to_string(pages));
    control({2*w/3,bottom,w/3-margin,bar},"Next",nextAction);
  } else {
    const auto& a=g.categories[pairs[pair].first];const auto& b=g.categories[pairs[pair].second];
    label({margin,top,w-2*margin,bar},a.label+" / "+b.label+" ("+std::to_string(pair+1)+"/"+std::to_string(pairs.size())+")");
    const int lineHeight=std::min(30,(bottom-top-bar)/(2*n+2)),legendY=top+bar;
    for(int c=0;c<n;++c)label({margin,legendY+c*lineHeight,w-2*margin,lineHeight},std::to_string(c+1)+": "+b.values[c],false);
    const int yy=legendY+n*lineHeight+5,labelWidth=w*36/100,
      cell=std::max(1,std::min((w-labelWidth-margin)/n,(bottom-yy)/(n+1)));
    for(int c=0;c<n;++c)label({labelWidth+c*cell,yy,cell,cell},std::to_string(c+1));
    for(int r=0;r<n;++r) {
      label({margin,yy+(r+1)*cell,labelWidth-margin,cell},a.values[r],false);
      for(int c=0;c<n;++c) {
        const int index=pair*n*n+r*n+c;Rect region={labelWidth+c*cell,yy+(r+1)*cell,cell,cell};
        renderer.drawRect(region.x,region.y,region.w,region.h,error==index?4:1);
        label(region,saved.marks[index]=='+'?"+":saved.marks[index]=='x'?"X":"");
        targets.emplace_back(region,index);
      }
    }
    const char* names[]={"Cycle","Yes","No","Clear","Undo","Redo"};
    const char modes[]={'c','+','x','.','u','r'};
    for(int i=0;i<6;++i)control({margin+i*(w-2*margin)/6,bottom,(w-2*margin)/6,bar},names[i],cycleAction+i,mode==modes[i]);
    control({margin,bottom+bar,w/3-margin,bar},"Prev pair",prevAction);
    label({w/3,bottom+bar,w/3,bar},saveFailed?"Save failed":saved.completed?"Solved!":status);
    control({2*w/3,bottom+bar,w/3-margin,bar},"Next pair",nextAction);
  }
  renderer.displayBuffer(refresh.next(false)?HalDisplay::FULL_REFRESH:HalDisplay::FAST_REFRESH);
}
}
