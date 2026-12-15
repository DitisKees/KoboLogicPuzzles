#include "LibraryActivity.h"
#include "PuzzleActivity.h"
#include <Arduino.h>
#include <WiFi.h>
#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "fontIds.h"

namespace klp {
namespace {
constexpr int perPage=5;
struct Layout {
  int w,h;
  Rect top(int i) const {
    int width=(w-56-10)/3;
    return {28+i*(width+5),28,width,44};
  }
  Rect headline() const {return {28,81,w-56,36};}
  Rect row(int i) const {return {28,169+i*((h-290)/perPage),w-56,(h-290)/perPage-6};}
  Rect wide(int i) const {return {28,169+i*65,w-56,55};}
  Rect footer(int i) const {int width=(w-56-10)/3;return {28+i*(width+5),h-72,width,44};}
  Rect status() const {return {28,h-122,w-56,44};}
  Rect demo() const {return {28,121,w-56,42};}
};
void line(const GfxRenderer& g,Rect r,std::string value,int font=UI_10_FONT_ID,bool bold=false) {
  auto style=bold?EpdFontFamily::BOLD:EpdFontFamily::REGULAR;
  if(g.getTextWidth(font,value.c_str(),style)>r.w-8) font=SMALL_FONT_ID;
  if(g.getTextWidth(font,value.c_str(),style)>r.w-8) {
    while(!value.empty() && g.getTextWidth(font,(value+"...").c_str(),style)>r.w-8) {
      // Remove one complete UTF-8 codepoint.
      size_t n=value.size()-1;
      while(n>0 && (static_cast<unsigned char>(value[n])&0xc0)==0x80) --n;
      value.resize(n);
    }
    value+="...";
  }
  if(g.getLineHeight(font)<=r.h && g.getTextWidth(font,value.c_str(),style)<=r.w-4)
    g.drawText(font,r.x+(r.w-g.getTextWidth(font,value.c_str(),style))/2,
      r.y+(r.h-g.getLineHeight(font))/2,value.c_str(),true,style);
}
void button(const GfxRenderer& g,Rect r,const std::string& value,bool enabled=true) {
  if(enabled) g.drawRect(r.x,r.y,r.w,r.h);
  else g.fillRectDither(r.x,r.y,r.w,1,Color::LightGray);
  line(g,r,value);
}
std::string status(const LibrarySummary& p) {
  if(!p.readable) return "Unreadable - retained on SD";
  if(p.conflict) return "Sync conflict";
  if(p.dirty) return p.completed?"Solved - sync pending":"Sync pending";
  return p.completed?"Solved":p.started?"Started":"Unstarted";
}
void entry(const GfxRenderer& g,Rect r,const LibrarySummary& p) {
  g.drawRect(r.x,r.y,r.w,r.h);
  line(g,{r.x+6,r.y+4,r.w-12,r.h/2-3},p.title,UI_10_FONT_ID,true);
  std::string metadata=p.readable?std::to_string(p.width)+"x"+std::to_string(p.height)+" | "+p.source+" | "+status(p):status(p);
  line(g,{r.x+6,r.y+r.h/2,r.w-12,r.h/2-3},metadata,SMALL_FONT_ID);
}
}

void LibraryActivity::reload() {
  libraryOk=listBoards(library);
  if(!libraryOk) {library.clear();message="Cannot read library index. Files kept.";}
  if(page*perPage>=library.size()) page=library.empty()?0:(library.size()-1)/perPage;
}
void LibraryActivity::onEnter() {
  Activity::onEnter();
  if(!loadConfig(config)) message="Server settings unreadable.";
  reload();requestUpdate();
}
void LibraryActivity::onExit() {
#ifndef SIMULATOR
  if(ownsWifi) {WiFi.disconnect(true);WiFi.mode(WIFI_OFF);}
#endif
  Activity::onExit();
}
void LibraryActivity::play(bool demo) {
#ifndef SIMULATOR
  if(ownsWifi) {WiFi.disconnect(true);WiFi.mode(WIFI_OFF);ownsWifi=false;}
#endif
  std::unique_ptr<Activity> activity;
  if(demo) activity=std::make_unique<PuzzleActivity>(renderer,mappedInput);
  else {
    SavedBoard b;
    if(!loadBoard(selected,b)) {RenderLock lock(*this);message="Cannot read saved puzzle.";requestUpdate();return;}
    activity=std::make_unique<PuzzleActivity>(renderer,mappedInput,std::move(b));
  }
  startActivityForResult(std::move(activity),[this](const ActivityResult&) {
    RenderLock lock(*this);reload(); screen=Screen::Library;message.clear();
  });
}
void LibraryActivity::settings(bool token) {
  if(token && config.origin.substr(0,8)!="https://") {
    RenderLock lock(*this);message="Tokens require HTTPS.";requestUpdate();return;
  }
  startActivityForResult(std::make_unique<KeyboardEntryActivity>(renderer,mappedInput,
    token?"Device token (empty = none)":"Server URL (http:// or https://)",
    token?std::string{}:config.origin,token?64:200,token?InputType::Password:InputType::Url),
    [this,token](const ActivityResult& r) {
      if(r.isCancelled) return;
      const auto* key=std::get_if<KeyboardResult>(&r.data);
      if(!key) return;
      RenderLock lock(*this);
      ServerConfig next=config;
      if(token) next.token=key->text;
      else {
        next.origin=key->text;
        while(!next.origin.empty() && next.origin.back()=='/') next.origin.pop_back();
        if(next.origin!=config.origin) next.token.clear();
      }
      if(!next.valid()) message="Invalid URL or token.";
      else if(!saveConfig(next)) message="Settings not saved.";
      else {config=std::move(next);catalog={};message="Settings saved.";}
    });
}
void LibraryActivity::openNetwork(Task next) {
  if(!config.valid()) {RenderLock lock(*this);screen=Screen::Settings;message="Enter server URL first.";requestUpdate();return;}
#ifndef SIMULATOR
  if(WiFi.status()!=WL_CONNECTED) {
    ownsWifi=true;WiFi.mode(WIFI_STA);
    startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer,mappedInput),
      [this,next](const ActivityResult& r) {
        RenderLock lock(*this);
        if(!r.isCancelled && WiFi.status()==WL_CONNECTED) task=next;
        else message="Wi-Fi not connected.";
      });
    return;
  }
#endif
  task=next;
}
void LibraryActivity::runNetwork() {
  const Task current=task;task=Task::None;
  {
    RenderLock lock(*this);busy=true;message=current==Task::Download?"Downloading puzzle...":
        current==Task::Sync||current==Task::KeepLocal||current==Task::UseServer?"Syncing progress...":"Loading catalog...";
  }
  requestUpdateAndWait();
  PuzzleServer server(config);
  CatalogPage next;
  SavedBoard board;
  std::string chosen=selected;
  bool ok=false;
  if(current==Task::Catalog || current==Task::Next)
    ok=server.catalog(order,current==Task::Next?catalog:CatalogPage{},next);
  else if(current==Task::Download) {
    if(!libraryOk) server.message="Library unavailable.";
    else {
      auto existing=std::find_if(library.begin(),library.end(),[&](const auto& p){return p.id==selected;});
      if(existing!=library.end()) {
        ok=existing->readable && existing->origin==config.origin;
        server.message=ok?"Already downloaded.":"Local ID belongs to another copy.";
      } else if(library.size()>=maxLibrary) server.message="Library full (40 downloads).";
      else if(server.download(selected,board)) {
        auto alias=std::find_if(library.begin(),library.end(),[&](const auto& p) {
          return p.origin==board.origin && p.key==board.definition.key;
        });
        if(alias!=library.end()) {chosen=alias->id;ok=true;server.message="Equivalent puzzle already downloaded.";}
        else if(addBoard(board)) ok=true;
        else server.message="Download could not be saved.";
      }
    }
  } else {
    if(loadBoard(selected,board)) {
      ok=server.sync(board,current==Task::KeepLocal?SyncChoice::KeepLocal:
        current==Task::UseServer?SyncChoice::UseServer:SyncChoice::Normal);
      if(ok && !saveBoard(board)) {ok=false;server.message="Sync receipt not saved. Retry safely.";}
    } else server.message="Cannot read saved puzzle.";
  }
  {
    RenderLock lock(*this);
    busy=false;
    message=server.message;
#ifdef SIMULATOR
    LOG_INF("KLP","KLP_SIM_NET %s",message.c_str());
#endif
    if(current==Task::Catalog || current==Task::Next) {
      if(ok) {catalog=std::move(next);screen=Screen::Catalog;}
    } else if(current==Task::Download) {
      reload();
      if(ok) {selected=chosen;screen=Screen::Detail;}
    } else {reload();screen=Screen::Detail;}
  }
  requestUpdate();
}
void LibraryActivity::goBack() {
  if(screen==Screen::Library) onGoHome(HomeMenuItem::LOGIC_PUZZLES);
  else {
    RenderLock lock(*this);
    screen=screen==Screen::Confirm?Screen::Detail:Screen::Library;message.clear();requestUpdate();
  }
}
void LibraryActivity::loop() {
  if(task!=Task::None) {runNetwork();return;}
  if(mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasBackGesture()) {goBack();return;}
  int x=0,y=0;
  if(!mappedInput.wasScreenTapped(x,y)) return;
  const Point p{x,y};
  const Layout l{renderer.getScreenWidth(),renderer.getScreenHeight()};
  if(l.top(0).contains(p)) {goBack();return;}
  switch(screen) {
    case Screen::Library:
      if(l.top(1).contains(p)) {openNetwork(Task::Catalog);return;}
      if(l.top(2).contains(p)) {RenderLock lock(*this);screen=Screen::Settings;message.clear();break;}
      if(l.demo().contains(p)) {play(true);return;}
      if(l.footer(0).contains(p) && page>0) {RenderLock lock(*this);--page;break;}
      if(l.footer(2).contains(p) && (page+1)*perPage<library.size()) {RenderLock lock(*this);++page;break;}
      for(int i=0;i<perPage;++i)
        if(page*perPage+i<library.size() && l.row(i).contains(p)) {
          RenderLock lock(*this);selected=library[page*perPage+i].id;screen=Screen::Detail;message.clear();break;
        }
      break;
    case Screen::Catalog:
      if(l.top(1).contains(p)) {
        {RenderLock lock(*this);order=order=="newest"?"oldest":order=="oldest"?"random":order=="random"?"balanced":"newest";catalog={};}
        openNetwork(Task::Catalog);return;
      }
      if(l.top(2).contains(p) || (l.footer(2).contains(p) && !catalog.beforeId.empty())) {
        openNetwork(l.top(2).contains(p)?Task::Catalog:Task::Next);return;
      }
      for(size_t i=0;i<catalog.puzzles.size();++i)
        if(l.row(static_cast<int>(i)).contains(p)) {
          {RenderLock lock(*this);selected=catalog.puzzles[i].id;}
          openNetwork(Task::Download);return;
        }
      break;
    case Screen::Detail: {
      auto it=std::find_if(library.begin(),library.end(),[&](const auto& item){return item.id==selected;});
      if(it==library.end() || !it->readable) break;
      if(l.wide(1).contains(p)) {play(false);return;}
      if(it->conflict) {
        if(l.wide(2).contains(p) || l.wide(3).contains(p)) {
          RenderLock lock(*this);confirm=l.wide(2).contains(p)?Confirm::KeepLocal:Confirm::UseServer;screen=Screen::Confirm;
        }
      } else if(l.wide(2).contains(p)) {openNetwork(Task::Sync);return;}
      else if(l.wide(4).contains(p) && !it->dirty) {RenderLock lock(*this);confirm=Confirm::Remove;screen=Screen::Confirm;}
      break;
    }
    case Screen::Settings:
      if(l.wide(0).contains(p)) {settings(false);return;}
      if(l.wide(1).contains(p)) {settings(true);return;}
      break;
    case Screen::Confirm:
      if(l.wide(2).contains(p)) {
        if(confirm==Confirm::Remove) {
          RenderLock lock(*this);bool ok=removeBoard(selected);reload();screen=Screen::Library;
          message=ok?"Local download removed.":"Not removed; local copy kept.";
        } else {openNetwork(confirm==Confirm::KeepLocal?Task::KeepLocal:Task::UseServer);return;}
      } else if(l.wide(3).contains(p)) {RenderLock lock(*this);screen=Screen::Detail;}
      break;
  }
  requestUpdate();
}
void LibraryActivity::render(RenderLock&&) {
  const Layout l{renderer.getScreenWidth(),renderer.getScreenHeight()};
  renderer.clearScreen();
  button(renderer,l.top(0),screen==Screen::Library?"Home":"Back",!busy);
  if(screen==Screen::Library) {
    button(renderer,l.top(1),"Browse",!busy);button(renderer,l.top(2),"Settings",!busy);
    line(renderer,l.headline(),"Puzzle library",UI_12_FONT_ID,true);
    button(renderer,l.demo(),"Play demo: Heart");
    for(int i=0;i<perPage;++i) if(page*perPage+i<library.size()) entry(renderer,l.row(i),library[page*perPage+i]);
    if(library.empty()) line(renderer,l.row(0),"Download puzzles with Browse.");
    button(renderer,l.footer(0),"Previous",page>0);
    line(renderer,l.footer(1),std::to_string(library.size())+"/"+std::to_string(maxLibrary)+" saved");
    button(renderer,l.footer(2),"Next",(page+1)*perPage<library.size());
  } else if(screen==Screen::Catalog) {
    button(renderer,l.top(1),order,!busy);button(renderer,l.top(2),"Refresh",!busy);
    line(renderer,l.headline(),"Fill-a-Pix catalog",UI_12_FONT_ID,true);
    for(size_t i=0;i<catalog.puzzles.size();++i) entry(renderer,l.row(static_cast<int>(i)),catalog.puzzles[i]);
    button(renderer,l.footer(2),"Next",!catalog.beforeId.empty()&&!busy);
  } else if(screen==Screen::Detail) {
    auto it=std::find_if(library.begin(),library.end(),[&](const auto& item){return item.id==selected;});
    if(it!=library.end()) {
      line(renderer,l.headline(),it->title,UI_12_FONT_ID,true);entry(renderer,l.wide(0),*it);
      if(it->readable) {
        button(renderer,l.wide(1),"Play offline",!busy);
        if(it->conflict) {button(renderer,l.wide(2),"Keep local copy",!busy);button(renderer,l.wide(3),"Use server copy",!busy);}
        else {button(renderer,l.wide(2),"Sync progress",!busy);button(renderer,l.wide(4),"Remove download",!it->dirty&&!busy);}
        line(renderer,l.demo(),it->origin,SMALL_FONT_ID);
      }
    }
  } else if(screen==Screen::Settings) {
    line(renderer,l.headline(),"Puzzle server",UI_12_FONT_ID,true);
    button(renderer,l.wide(0),config.origin.empty()?"Set server URL":config.origin);
    button(renderer,l.wide(1),config.token.empty()?"Set optional device token":"Replace / clear device token");
    line(renderer,l.wide(2),"HTTP: trusted LAN only.");
    line(renderer,l.wide(3),"HTTPS: SD root CA certificate required.");
    line(renderer,l.wide(4),"Downloads remain available offline.");
  } else {
    line(renderer,l.headline(),"Confirm",UI_12_FONT_ID,true);
    line(renderer,l.wide(0),confirm==Confirm::Remove?"Remove the offline download?":
       confirm==Confirm::KeepLocal?"Replace server progress with local copy?":"Replace local progress with server copy?");
    line(renderer,l.wide(1),"This choice cannot be undone.");
    button(renderer,l.wide(2),"Confirm",!busy);button(renderer,l.wide(3),"Cancel",!busy);
  }
  if(!message.empty()) line(renderer,l.status(),message,SMALL_FONT_ID);
  renderer.displayBuffer(HalDisplay::FULL_REFRESH);
#ifdef SIMULATOR
  if(screen==Screen::Detail) {
    auto item=std::find_if(library.begin(),library.end(),[&](const auto& p){return p.id==selected;});
    if(item!=library.end()) LOG_INF("KLP","KLP_SIM_DETAIL %u %u %u",
        static_cast<unsigned>(item->dirty),static_cast<unsigned>(item->conflict),static_cast<unsigned>(item->completed));
  }
  LOG_INF("KLP","KLP_SIM_LIBRARY %u %u %u %u",static_cast<unsigned>(screen),
    static_cast<unsigned>(library.size()),static_cast<unsigned>(catalog.puzzles.size()),static_cast<unsigned>(busy));
#endif
}
}
