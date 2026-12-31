#include "LibraryActivity.h"
#include "PuzzleActivity.h"
#include "HashiActivity.h"
#include "LoopActivity.h"
#include "GalaxiesActivity.h"
#include "LinkAPixActivity.h"
#include "CellLoopActivity.h"
#include "RegionActivity.h"
#include "LogigramActivity.h"
#include "TriangleActivity.h"
#include <Arduino.h>
#include <WiFi.h>
#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "fontIds.h"

namespace klp {
namespace {
std::string nextGame(const std::string& game,const Preferences& prefs) {
  for(size_t i=0;i<games.size();++i)if(game==games[i])
    for(size_t step=1;step<=games.size();++step)if(!prefs.hidden(games[(i+step)%games.size()]))return games[(i+step)%games.size()];
  return prefs.firstVisible();
}
constexpr int perPage=5;
// A direct picker avoids seventeen sequential server requests when moving
// between games. Keep the original cycle shortcut for existing users.
constexpr std::array<const char*,19> pickerGames={"","nonogram","fill-a-pix","nurikabe","tapa","heyawake","shakashaka","hashi","slitherlink","link-a-pix","masyu","yajilin","galaxies","shikaku","fillomino","tents","battleships","akari","logicgrid"};

std::vector<std::string> visibleGames(const Preferences& prefs,bool catalog) {
  std::vector<std::string> result;
  for(std::string code:pickerGames)
    if(code.empty()?!catalog:!prefs.hidden(code))result.push_back(code);
  return result;
}
struct Layout {
  int w,h;
  Rect top(int i) const {
    int width=(w-56-10)/3;
    return {28+i*(width+5),28,width,44};
  }
  Rect headline() const {return {28,81,w-56,36};}
  Rect headerHalf(int i) const {auto r=headline();r.w=(r.w-5)/2;r.x+=i*(r.w+5);r.h=40;return r;}
  Rect gameButton(int i)const {int width=(w-61)/2;return {28+(i%2)*(width+5),126+(i/2)*55,width,48};}
  Rect row(int i) const {return {28,169+i*((h-290)/perPage),w-56,(h-290)/perPage-6};}
  Rect libraryRow(int i,bool configured) const {
    if(!configured)return row(i);
    return {28,126+i*((h-247)/perPage),w-56,(h-247)/perPage-6};
  }
  Rect wide(int i) const {return {28,169+i*65,w-56,55};}
  Rect setting(int i) const {
    if(h>=760)return {28,126+i*55,w-56,48};
    const int width=(w-61)/2;
    return {28+(i%2)*(width+5),126+(i/2)*55,width,48};
  }
  Rect settingsHelp() const {return {28,126+(h>=760?9:5)*55,w-56,52};}
  Rect footer(int i) const {int width=(w-56-10)/3;return {28+i*(width+5),h-72,width,44};}
  Rect status() const {return {28,h-122,w-56,44};}
  Rect demo() const {return {28,121,w-56,42};}
  Rect half(int i) const {auto r=demo();r.w=(r.w-5)/2;r.x+=i*(r.w+5);return r;}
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
void entry(const GfxRenderer& g,Rect r,const LibrarySummary& p,bool showRatings=true) {
  g.drawRect(r.x,r.y,r.w,r.h);
  std::string metadata=p.readable?std::string(gameName(p.game))+(p.game=="galaxies"?(p.galaxyPicture?" (Picture)":" (Classic)"):"")+" | "+std::to_string(p.width)+"x"+std::to_string(p.height)+" | "+libraryStatus(p)+(p.source.empty()?"":" | "+p.source):libraryStatus(p);
  const auto ratings=p.readable&&showRatings?puzzleRatings(p):std::string{};
  if(!ratings.empty()) {
    // Separate rating row so title/source/status cannot crowd out the
    // difficulty or solvability on a narrow portrait display.
    const int h=(r.h-6)/3;
    line(g,{r.x+6,r.y+3,r.w-12,h},p.title,UI_10_FONT_ID,true);
    line(g,{r.x+6,r.y+3+h,r.w-12,h},metadata,SMALL_FONT_ID);
    line(g,{r.x+6,r.y+3+2*h,r.w-12,h},ratings,SMALL_FONT_ID);
  } else {
    line(g,{r.x+6,r.y+4,r.w-12,r.h/2-3},p.title,UI_10_FONT_ID,true);
    line(g,{r.x+6,r.y+r.h/2,r.w-12,r.h/2-3},metadata,SMALL_FONT_ID);
  }
}
}

void LibraryActivity::reload() {
  libraryOk=listBoards(library,preferences.titleLanguage);
  if(!libraryOk) {library.clear();message="Cannot read library index. Files kept.";}
  updateVisible();
}
void LibraryActivity::updateVisible() {
  visible=visibleLibrary(library,preferences,libraryGame);
  if(page*perPage>=visible.size()) page=visible.empty()?0:(visible.size()-1)/perPage;
}
std::string LibraryActivity::continueId()const {
  auto playable=[this](const LibrarySummary& b){return b.readable&&!preferences.hidden(b.game)&&!b.completed&&!b.conflict;};
  for(const auto& b:library)if(b.id==preferences.lastPlayed&&playable(b))return b.id;
  for(const auto& b:library)if(playable(b)&&b.started)return b.id;
  return {};
}
void LibraryActivity::editTitleLanguage() {
  startActivityForResult(std::make_unique<KeyboardEntryActivity>(renderer,mappedInput,
    "Title language (en, nl, original or code)",preferences.titleLanguage,16,InputType::Text),
    [this](const ActivityResult& r) {
      if(r.isCancelled)return;
      const auto* key=std::get_if<KeyboardResult>(&r.data);if(!key)return;
      RenderLock lock(*this);auto value=trim(key->text);
      for(char& c:value)if(c>='A'&&c<='Z')c=static_cast<char>(c+'a'-'A');
      if(!validTitleLanguage(value)){message="Enter a language code or original.";return;}
      auto next=preferences;next.titleLanguage=value;
      if(savePrefs(std::move(next)))reload();
    });
}
bool LibraryActivity::savePrefs(Preferences next) {
  if(!savePreferences(next)) {message="Filters not saved. Previous settings kept.";return false;}
  if(next.hiddenGames!=preferences.hiddenGames)restoreOffset=0;
  preferences=std::move(next);
  if(preferences.hidden(game))game=preferences.firstVisible();
  if(preferences.hidden(libraryGame))libraryGame.clear();
  catalog={};updateVisible();message="Settings saved.";return true;
}
void LibraryActivity::editFilter(int field) {
  const auto& f=preferences.forGame(game);
  const char* prompts[]={"Width 1-50 (e.g. 10,20-30; blank=any)","Height 1-50 (e.g. 10,20-30; blank=any)",
    "Difficulty 1-5 (e.g. 2.5,3-4.25)","Solvability 1-6 (e.g. 1,2,3)","Select sources by name",
    "Offline queue target 0-20 (0=off)"};
  const auto initial=field==5?std::to_string(f.queue):f.values[static_cast<size_t>(field)];
  startActivityForResult(std::make_unique<KeyboardEntryActivity>(renderer,mappedInput,
    game=="logicgrid"&&field<2?(field==0?"Values per category (2-8)":"Categories (2-8)"):(smallShading(game)||cellLoopGame(game)||game=="fillomino")&&field<2?(field==0?"Width 2-12 (blank=any)":"Height 2-12 (blank=any)"):prompts[field],initial,field==5?2:512,InputType::Text),
    [this,field](const ActivityResult& r) {
      if(r.isCancelled) return;
      const auto* key=std::get_if<KeyboardResult>(&r.data);
      if(!key) return;
      RenderLock lock(*this);
      auto next=preferences;auto& updated=next.forGame(game);
      if(field==5) {
        auto value=trim(key->text);
        if(value.empty() || value.size()>2 || value.find_first_not_of("0123456789")!=std::string::npos ||
           std::atoi(value.c_str())>20) {message="Enter a queue target from 0 to 20.";return;}
        updated.queue=std::atoi(value.c_str());
      } else {
        std::string normalized;
        if(!normalizeGameFilter(game,static_cast<FilterField>(field),key->text,normalized)) {message="Invalid filter; previous value kept.";return;}
        updated.values[field]=std::move(normalized);
      }
      savePrefs(std::move(next));
    });
}
namespace {
bool selectedSource(const std::string& list,const std::string& id) {
  return (","+list+",").find(","+id+",")!=std::string::npos;
}
std::string toggleSource(const std::string& list,const std::string& id) {
  std::string result;
  size_t start=0;
  while(start<list.size()) {
    auto end=list.find(',',start);auto value=list.substr(start,end==std::string::npos?end:end-start);
    if(value!=id) {if(!result.empty()) result+=",";result+=value;}
    if(end==std::string::npos) break;
    start=end+1;
  }
  if(!selectedSource(list,id)) {if(!result.empty()) result+=",";result+=id;}
  return result;
}
}
void LibraryActivity::onEnter() {
  Activity::onEnter();
  if(!loadConfig(config)) message="Server settings unreadable.";
  if(!loadPreferences(preferences)) message="Catalog settings unreadable; defaults in use.";
  if(preferences.hidden(game))game=preferences.firstVisible();
  reload();requestUpdate();
}
void LibraryActivity::onExit() {
  if(ownsWifi) {WiFi.disconnect(true);WiFi.mode(WIFI_OFF);}
  Activity::onExit();
}
void LibraryActivity::play(bool demo) {
  if(ownsWifi) {WiFi.disconnect(true);WiFi.mode(WIFI_OFF);ownsWifi=false;}
  std::unique_ptr<Activity> activity;
  if(demo) activity=std::make_unique<PuzzleActivity>(renderer,mappedInput,preferences.fullRefreshInterval);
  else {
    SavedBoard b;
    if(!loadBoard(selected,b)) {RenderLock lock(*this);message="Cannot read saved puzzle.";requestUpdate();return;}
    b.definition.displayLanguage=preferences.titleLanguage;
    if(!b.completed&&!b.conflict&&preferences.lastPlayed!=selected) {
      auto next=preferences;next.lastPlayed=selected;
      if(savePreferences(next))preferences=std::move(next);
    }
    if(b.definition.logicgrid())activity=std::make_unique<LogigramActivity>(renderer,mappedInput,std::move(b),preferences.fullRefreshInterval);
    else if(b.definition.shakashaka())activity=std::make_unique<TriangleActivity>(renderer,mappedInput,std::move(b),preferences.fullRefreshInterval);
    else if(b.definition.regions())activity=std::make_unique<RegionActivity>(renderer,mappedInput,std::move(b),preferences.fullRefreshInterval);
    else if(b.definition.cellLoops())activity=std::make_unique<CellLoopActivity>(renderer,mappedInput,std::move(b),preferences.fullRefreshInterval);
    else if(b.definition.linkapix()) activity=std::make_unique<LinkAPixActivity>(renderer,mappedInput,std::move(b),preferences.fullRefreshInterval);
    else if(b.definition.galaxies()) activity=std::make_unique<GalaxiesActivity>(renderer,mappedInput,std::move(b),preferences.fullRefreshInterval);
    else if(b.definition.slitherlink()) activity=std::make_unique<LoopActivity>(renderer,mappedInput,std::move(b),preferences.fullRefreshInterval);
    else if(b.definition.hashi()) activity=std::make_unique<HashiActivity>(renderer,mappedInput,std::move(b),preferences.fullRefreshInterval);
    else activity=std::make_unique<PuzzleActivity>(renderer,mappedInput,std::move(b),preferences.fullRefreshInterval);
  }
  activity->setPuzzleEdgeGestures(preferences.edgeGesturesInPuzzles);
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
      else {config=std::move(next);catalog={};sources.clear();restoreOffset=0;message="Settings saved.";}
    });
}
void LibraryActivity::openNetwork(Task next) {
  if(!config.valid()) {RenderLock lock(*this);screen=Screen::Settings;message="Enter server URL first.";requestUpdate();return;}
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
  task=next;
}
void LibraryActivity::syncAll(PuzzleServer& server) {
  if(!libraryOk) {server.message="Library unavailable; no changes made.";return;}
  const auto& snapshot=library;
  size_t synced=0,conflicts=0,failed=0,skipped=0,added=0,deferred=0,solvedSkipped=0,removed=0;
  unsigned consecutiveFailures=0;
  unsigned long lastPaint=millis();
  auto progress=[&](std::string msg) {
    // Preserve all per-board receipts and retries; only throttle the panel.
    // The start and final screens are always painted, long jobs at most once
    // every 12 seconds instead of blocking on a full refresh per API call.
    if(millis()-lastPaint<12000 || msg==message)return;
    {RenderLock lock(*this);message=std::move(msg);}
    requestUpdateAndWait();
    lastPaint=millis();
  };
  auto needsIndex=[&](const LibrarySummary& item) {
    return item.needsProgressIndex(config.origin,preferences.removeSyncedSolved);
  };
  std::vector<std::string> revisions(snapshot.size());
  bool indexOk=false;
  // Dirty boards always verify their own revision before upload. Already
  // backed-up solved boards are not checked again unless removal is enabled.
  if(std::any_of(snapshot.begin(),snapshot.end(),needsIndex)) {
    progress("Checking server progress index...");
    indexOk=server.progressIndex([&](const IndexEntry& e) {
      for(size_t i=0;i<snapshot.size();++i)
        if(needsIndex(snapshot[i]) && snapshot[i].key==e.key) revisions[i]=e.revision;
    });
  }
  auto removeSolved=[&](const std::string& id,const std::string& revision) {
    if(removeSyncedSolvedBoard(id,config.origin,revision)) ++removed;
    else ++failed;
  };
  // An incomplete index is not authoritative. Fall back to the existing
  // per-board verification instead of treating absent entries as deletions.
  // Each board is saved immediately after its own verified receipt.
  for(size_t i=0;i<snapshot.size();++i) {
    const auto& item=snapshot[i];
    if(!item.readable) {++failed;continue;}
    if(item.origin!=config.origin) {++skipped;continue;}
    if(item.conflict) {++conflicts;continue;}
    if(item.skipSolvedSync(preferences.removeSyncedSolved)) {++solvedSkipped;continue;}
    if(indexOk && !item.dirty && revisions[i]==item.revision) {
      ++synced;
      if(preferences.removeSyncedSolved && item.syncedSolved()) removeSolved(item.id,item.revision);
      continue;
    }
    progress("Sync "+std::to_string(i+1)+"/"+std::to_string(snapshot.size())+": "+item.title);
    SavedBoard b;
    if(!loadBoard(item.id,b)) {++failed;continue;}
    if(!server.sync(b)) {
      ++failed;
      if(++consecutiveFailures>=2) {deferred=snapshot.size()-i-1;break;}
      continue;
    }
    consecutiveFailures=0;
    if(!saveBoard(b)) {++failed;continue;}
    if(b.conflict) ++conflicts;
    else {
      ++synced;
      // Do not remove anything if the server response or local receipt failed.
      if(preferences.removeSyncedSolved && b.syncedSolved()) removeSolved(item.id,b.revision);
    }
  }
  size_t metadataFailed=0;
  // Read completion status after progress sync: a board may just have become solved.
  std::vector<LibrarySummary> stock;
  bool stockOk=listBoards(stock);
  std::vector<std::string> metadataIds;
  for(const auto& item:stock) {
    if(consecutiveFailures>=2) break;
    if(!item.readable || item.completed || item.origin!=config.origin) continue;
    metadataIds.push_back(item.id);
    if(metadataIds.size()==5) {
      progress("Updating puzzle metadata...");
      if(!server.refreshMetadata(metadataIds)) {++metadataFailed;metadataIds.clear();break;}
      metadataIds.clear();
    }
  }
  if(!metadataIds.empty()) {
    progress("Updating puzzle metadata...");
    if(!server.refreshMetadata(metadataIds)) ++metadataFailed;
  }
  // Do not refill when pending writes failed or the index is unreadable.
  // Unresolved conflicts are explicitly excluded from the queue.
  if(stockOk && std::any_of(stock.begin(),stock.end(),[&](const auto& item){return item.readable&&!item.completed&&item.origin==config.origin;}))stockOk=listBoards(stock);
  bool queueIncomplete=false;
  if(!stockOk) {++failed;queueIncomplete=true;}
  else if(failed==0) {
    for(const std::string type:games) {
      if(preferences.hidden(type))continue;
      const auto& f=preferences.forGame(type);
      // Ramp the target one at a time; each request normally returns at most
      // one definition, avoiding a large allocation on the ESP32.
      for(int target=1;target<=f.queue;++target) {
        progress(std::string("Refilling ")+gameName(type)+" "+std::to_string(target)+"/"+std::to_string(f.queue));
        std::vector<SavedBoard> boards;int remaining=0;
        if(!server.queue(type,f,target,stock,boards,remaining)) {++failed;queueIncomplete=true;break;}
        bool persisted=true;
        for(const auto& b:boards) {
          if(stock.size()>=maxLibrary) {queueIncomplete=true;persisted=false;break;}
          auto duplicate=std::find_if(stock.begin(),stock.end(),[&](const auto& p){
            return p.id==b.definition.id || (p.origin==b.origin && p.key==b.definition.key);
          });
          if(duplicate!=stock.end() || !addBoard(b)) {++failed;queueIncomplete=true;persisted=false;break;}
          const auto& d=b.definition;
          stock.push_back({d.id,d.key,d.title,d.source,b.origin,d.width,d.height,b.dirty,b.conflict,b.completed,
            b.marks!=blankMarks(b.definition),true,d.game,b.revision,d.difficultyQuarter,d.solvability,d.namedDifficulty,d.namedSolvability,d.loopTiling,d.loopDifficulty,d.galaxy.picture});
          stock.back().qualityHundredths=d.qualityHundredths;stock.back().complexityPercent=d.complexityPercent;
          ++added;
          if(b.completed || !b.revision.empty()) {queueIncomplete=true;persisted=false;break;}
        }
        if(!persisted || remaining>0) {queueIncomplete=true;break;}
      }
      if(failed) break;
    }
  } else queueIncomplete=true;
  server.message="Synced "+std::to_string(synced)+" | Added "+std::to_string(added)+" | Conflicts "+
    std::to_string(conflicts)+" | Failed "+std::to_string(failed);
  std::string details;
  if(deferred) details+="Pending "+std::to_string(deferred)+" | ";
  if(solvedSkipped) details+="Solved skipped "+std::to_string(solvedSkipped)+" | ";
  if(removed) details+="Removed "+std::to_string(removed)+" | ";
  if(metadataFailed) details+="Metadata retry | ";
  if(skipped) details+="Other server "+std::to_string(skipped)+" | ";
  if(queueIncomplete) details+="Queue incomplete | ";
  if(!details.empty()) {details.resize(details.size()-3);server.message+="\n"+details;}
}
void LibraryActivity::restoreStarted(PuzzleServer& server) {
  if(!libraryOk || library.size()>=maxLibrary) {server.message="No space to restore puzzles.";return;}
  std::vector<IndexEntry> candidates;
  size_t seen=0,endOffset=restoreOffset,total=0;
  constexpr size_t batch=10;
  if(!server.progressIndex([&](const IndexEntry& e) {
    ++total;
    if(seen++<restoreOffset || candidates.size()>=batch) return;
    endOffset=seen;
    if(preferences.hiddenId(e.id))return;
    if(std::any_of(library.begin(),library.end(),[&](const auto& p) {
      return p.id==e.id || (p.origin==config.origin && p.key==e.key);
    })) return;
    candidates.push_back(e);
  })) return;
  size_t restored=0,failed=0,checked=0;
  std::vector<std::string> restoredKeys;
  unsigned long lastPaint=millis();
  for(const auto& entry:candidates) {
    if(library.size()+restored>=maxLibrary) break;
    ++checked;
    if(millis()-lastPaint>=12000) {
      {RenderLock lock(*this);message="Checking remote puzzle "+std::to_string(checked)+"/"+std::to_string(candidates.size());}
      requestUpdateAndWait();lastPaint=millis();
    }
    if(std::find(restoredKeys.begin(),restoredKeys.end(),entry.key)!=restoredKeys.end()) continue;
    bool started=false;
    if(!server.hasStartedProgress(entry,started)) {++failed;continue;}
    if(!started) continue;
    SavedBoard b;
    if(!server.download(entry.id,b) || b.definition.key!=entry.key) {++failed;continue;}
    // Review the fresh revision again before writing. Never replace a board
    // or import a solved board that cannot help the offline player.
    if(b.completed || b.revision.empty() || b.marks==blankMarks(b.definition)) continue;
    if(addBoard(b)) {++restored;restoredKeys.push_back(entry.key);}else ++failed;
  }
  restoreOffset=endOffset<total?endOffset:0;
  server.message="Restored "+std::to_string(restored)+" | Failed "+std::to_string(failed)+
     (restoreOffset?"\nTap Restore started again for more.":"\nReached end of server progress.");
}
void LibraryActivity::runNetwork() {
  const Task current=task;task=Task::None;
  {
    RenderLock lock(*this);busy=true;message=current==Task::Download?"Downloading puzzle...":current==Task::Restore?"Restoring started puzzles...":
        current==Task::Sync||current==Task::SyncAll||current==Task::KeepLocal||current==Task::UseServer?"Syncing progress...":"Loading catalog...";
  }
  requestUpdateAndWait();
  PuzzleServer server(config,preferences.titleLanguage);
  CatalogPage next;
  SavedBoard board;
  std::string chosen=selected;
  bool ok=false,removedSolved=false;
  if(current==Task::Catalog || current==Task::Next)
    ok=server.catalog(game,preferences.forGame(game),preferences.hideSolved,current==Task::Next?catalog:CatalogPage{},next);
  else if(current==Task::SyncAll) {syncAll(server);ok=true;}
  else if(current==Task::Restore) {restoreStarted(server);ok=true;}
  else if(current==Task::Sources) {
    std::vector<std::pair<std::string,std::string>> found;
    ok=server.sources(game,found);
    if(ok) {RenderLock lock(*this);sources=std::move(found);sourcesGame=game;sourcePage=0;}
  }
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
      if(ok && preferences.removeSyncedSolved && board.syncedSolved()) {
        removedSolved=removeSyncedSolvedBoard(selected,config.origin,board.revision);
        server.message=removedSolved?"Solved progress synced; download removed.":"Progress synced; download could not be removed.";
      }
    } else server.message="Cannot read saved puzzle.";
  }
  {
    RenderLock lock(*this);
    busy=false;
    message=server.message;
    if(current==Task::Catalog || current==Task::Next) {
      if(ok) {catalog=std::move(next);screen=Screen::Catalog;}
    } else if(current==Task::Download) {
      reload();
      if(ok) {selected=chosen;screen=Screen::Detail;}
    } else if(current==Task::SyncAll) {reload();screen=Screen::Library;}
    else if(current==Task::Sources) {if(ok) screen=Screen::Sources;}
    else if(current==Task::Restore) {reload();screen=Screen::Settings;}
    else {reload();screen=removedSolved?Screen::Library:Screen::Detail;}
  }
  requestUpdate();
}
void LibraryActivity::goBack() {
  if(screen==Screen::Library) onGoHome(HomeMenuItem::LOGIC_PUZZLES);
  else {
    RenderLock lock(*this);
    screen=screen==Screen::Visibility?Screen::Settings:screen==Screen::Games?(chooseCatalog?Screen::Catalog:Screen::Library):screen==Screen::Confirm?Screen::Detail:screen==Screen::Filters?Screen::Catalog:(screen==Screen::Sources || screen==Screen::Solvability || screen==Screen::Difficulty)?Screen::Filters:Screen::Library;message.clear();requestUpdate();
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
      if(l.top(1).contains(p)) {if(!libraryGame.empty())game=libraryGame;openNetwork(Task::Catalog);return;}
      if(l.top(2).contains(p)) {RenderLock lock(*this);screen=Screen::Settings;message.clear();break;}
      if(l.headerHalf(0).contains(p)) {RenderLock lock(*this);chooseCatalog=false;screen=Screen::Games;message.clear();break;}
      if(l.headerHalf(1).contains(p)) {auto id=continueId();if(!id.empty()){selected=std::move(id);play(false);return;}}
      if(!config.valid() && !preferences.hidden("fill-a-pix") && l.demo().contains(p)) {play(true);return;}
      if(l.footer(0).contains(p) && page>0) {RenderLock lock(*this);--page;break;}
      if(l.footer(1).contains(p)) {openNetwork(Task::SyncAll);return;}
      if(l.footer(2).contains(p) && (page+1)*perPage<visible.size()) {RenderLock lock(*this);++page;break;}
      for(int i=0;i<perPage;++i)
        if(page*perPage+i<visible.size() && l.libraryRow(i,config.valid()).contains(p)) {
          RenderLock lock(*this);selected=library[visible[page*perPage+i]].id;screen=Screen::Detail;message.clear();break;
        }
      break;
    case Screen::Catalog:
      if(l.headline().contains(p)) {RenderLock lock(*this);chooseCatalog=true;screen=Screen::Games;message.clear();break;}
      if(l.half(0).contains(p)) {
        {RenderLock lock(*this);game=nextGame(game,preferences);catalog={};}
        openNetwork(Task::Catalog);return;
      }
      if(l.half(1).contains(p)) {RenderLock lock(*this);screen=Screen::Filters;message.clear();break;}
      if(l.top(1).contains(p)) {
        {RenderLock lock(*this);auto next=preferences;auto& order=next.forGame(game).order;
         order=order=="newest"?"oldest":order=="oldest"?"random":order=="random"?"balanced":"newest";
         if(!savePrefs(std::move(next))) break;}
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
      if(l.setting(0).contains(p)) {settings(false);return;}
      if(l.setting(1).contains(p)) {settings(true);return;}
      if(l.setting(2).contains(p)) {RenderLock lock(*this);auto next=preferences;next.hideSolved=!next.hideSolved;savePrefs(std::move(next));}
      if(l.setting(3).contains(p)) {openNetwork(Task::Restore);return;}
      if(l.setting(4).contains(p)) {editTitleLanguage();return;}
      if(l.setting(5).contains(p)) {RenderLock lock(*this);screen=Screen::Visibility;message.clear();}
      if(l.setting(6).contains(p)) {
        RenderLock lock(*this);auto next=preferences;next.removeSyncedSolved=!next.removeSyncedSolved;
        if(savePrefs(std::move(next)) && preferences.removeSyncedSolved)
          message="Only verified solved backups are removed locally.";
      }
      if(l.setting(7).contains(p)) {
        RenderLock lock(*this);auto next=preferences;
        next.fullRefreshInterval=nextFullRefreshInterval(next.fullRefreshInterval);savePrefs(std::move(next));
      }
      if(l.setting(8).contains(p)) {
        RenderLock lock(*this);auto next=preferences;next.edgeGesturesInPuzzles=!next.edgeGesturesInPuzzles;
        if(savePrefs(std::move(next))&&preferences.edgeGesturesInPuzzles)
          message="Side margins reserved for edge gestures.";
      }
      break;
    case Screen::Visibility:
      for(size_t i=0;i<games.size();++i)if(l.gameButton(static_cast<int>(i)).contains(p)){
        RenderLock lock(*this);auto next=preferences;
        if(!next.setHidden(games[i],!next.hidden(games[i])))message="Keep at least one game visible.";
        else savePrefs(std::move(next));
        break;
      }
      break;
    case Screen::Games: {
      const auto choices=visibleGames(preferences,chooseCatalog);
      for(size_t i=0;i<choices.size();++i)if(l.gameButton(static_cast<int>(i)).contains(p)) {
        if(chooseCatalog) {
          {RenderLock lock(*this);game=choices[i];catalog={};screen=Screen::Catalog;}
          openNetwork(Task::Catalog);return;
        }
        RenderLock lock(*this);libraryGame=choices[i];page=0;updateVisible();screen=Screen::Library;break;
      }
      break;
    }
    case Screen::Filters:
      if(l.top(1).contains(p)) {openNetwork(Task::Sources);return;}
      if(game=="logicgrid" && l.demo().contains(p)) {RenderLock lock(*this);auto next=preferences;auto& v=next.forGame(game).variant;v=v.empty()?"nl":v=="nl"?"en":"";savePrefs(std::move(next));break;}
      if(game=="galaxies" && l.demo().contains(p)) {RenderLock lock(*this);auto next=preferences;auto& v=next.forGame(game).variant;v=v.empty()?"picture":v=="picture"?"classic":"";savePrefs(std::move(next));break;}
      for(int i=0;i<5;++i) {
        if(!l.row(i).contains(p)) continue;
        if(i==4) {openNetwork(Task::Sources);return;}
        if(i==3&&game=="logicgrid")break;
        if((i==3 && game!="fill-a-pix") || (i==2 && (game=="logicgrid" || game=="hashi" || game=="slitherlink" || game=="galaxies" || game=="link-a-pix"||shadingGame(game)||objectGame(game)||cellLoopGame(game)||regionGame(game)||triangleGame(game)))) {RenderLock lock(*this);screen=i==2?Screen::Difficulty:Screen::Solvability;sourcePage=0;message.clear();break;}
        if(i<2 || game!="fill-a-pix") {editFilter(i);return;}
      }
      if(l.footer(0).contains(p)) {
        RenderLock lock(*this);auto next=preferences;next.forGame(game).values={};next.forGame(game).variant.clear();savePrefs(std::move(next));
      } else if(l.footer(1).contains(p)) {editFilter(5);return;}
      else if(l.footer(2).contains(p)) {openNetwork(Task::Catalog);return;}
      break;
    case Screen::Difficulty:case Screen::Solvability: {
      const bool difficulty=screen==Screen::Difficulty;
      const int field=difficulty?2:3;
      const auto& options=ratingOptions(game,difficulty);
      if(l.top(1).contains(p) && game=="nonogram" && difficulty) {editFilter(field);return;}
      if(l.top(2).contains(p)) {RenderLock lock(*this);auto next=preferences;next.forGame(game).values[field].clear();savePrefs(std::move(next));}
      else if(l.footer(0).contains(p) && sourcePage>0) {RenderLock lock(*this);--sourcePage;}
      else if(l.footer(2).contains(p) && (sourcePage+1)*perPage<options.size()) {RenderLock lock(*this);++sourcePage;}
      else for(int i=0;i<perPage;++i) if(sourcePage*perPage+i<options.size() && l.row(i).contains(p)) {
        RenderLock lock(*this);auto next=preferences;auto& value=next.forGame(game).values[field];
        value=toggleSource(value,options[sourcePage*perPage+i].first);savePrefs(std::move(next));break;
      }
      break;
    }
    case Screen::Sources:
      if(l.top(1).contains(p)) {openNetwork(Task::Sources);return;}
      if(l.top(2).contains(p)) {
        RenderLock lock(*this);auto next=preferences;next.forGame(game).values[4].clear();savePrefs(std::move(next));
      } else if(l.footer(0).contains(p) && sourcePage>0) {RenderLock lock(*this);--sourcePage;}
      else if(l.footer(2).contains(p) && (sourcePage+1)*perPage<sources.size()) {RenderLock lock(*this);++sourcePage;}
      else for(int i=0;i<perPage;++i) if(sourcePage*perPage+i<sources.size() && l.row(i).contains(p)) {
        RenderLock lock(*this);auto next=preferences;auto& value=next.forGame(game).values[4];
        value=toggleSource(value,sources[sourcePage*perPage+i].first);savePrefs(std::move(next));break;
      }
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
    button(renderer,l.headerHalf(0),(libraryGame.empty()?std::string("All games"):gameName(libraryGame))+" ("+std::to_string(visible.size())+")");
    button(renderer,l.headerHalf(1),"Continue",!continueId().empty()&&!busy);
    if(!config.valid()&&!preferences.hidden("fill-a-pix"))button(renderer,l.demo(),"Play demo: Heart");
    for(int i=0;i<perPage;++i) if(page*perPage+i<visible.size()) entry(renderer,l.libraryRow(i,config.valid()),library[visible[page*perPage+i]]);
    if(visible.empty()) line(renderer,l.libraryRow(0,config.valid()),library.empty()?"Download puzzles with Browse.":"No visible puzzles.");
    button(renderer,l.footer(0),"Previous",page>0);
    button(renderer,l.footer(1),"Sync all",!busy);
    button(renderer,l.footer(2),"Next",(page+1)*perPage<visible.size());
  } else if(screen==Screen::Catalog) {
    const auto& order=preferences.forGame(game).order;
    button(renderer,l.top(1),order=="newest"?"Newest first":order=="oldest"?"Oldest first":order=="balanced"?"Balanced random":"Random",!busy);button(renderer,l.top(2),"Refresh",!busy);
    button(renderer,l.headline(),std::string(gameName(game))+" catalog - choose game",!busy);
    button(renderer,l.half(0),std::string("Switch: ")+gameName(nextGame(game,preferences)),!busy);
    button(renderer,l.half(1),"Filters",!busy);
    for(size_t i=0;i<catalog.puzzles.size();++i) entry(renderer,l.row(static_cast<int>(i)),catalog.puzzles[i]);
    button(renderer,l.footer(2),"Next",!catalog.beforeId.empty()&&!busy);
  } else if(screen==Screen::Games) {
    line(renderer,l.headline(),chooseCatalog?"Choose catalog game":"Filter offline library",UI_12_FONT_ID,true);
    const auto choices=visibleGames(preferences,chooseCatalog);
    for(size_t i=0;i<choices.size();++i) {
      std::string code=choices[i],name=code.empty()?"All games":gameName(code);
      if(!chooseCatalog){int count=0;for(const auto& b:library)if(!preferences.hidden(b.game)&&(code.empty()||b.game==code)&&(!preferences.hideSolved||!b.completed||b.dirty||b.conflict))++count;name+=" ("+std::to_string(count)+")";}
      button(renderer,l.gameButton(static_cast<int>(i)),name);
    }
  } else if(screen==Screen::Visibility) {
    line(renderer,l.headline(),"Visible puzzle types",UI_12_FONT_ID,true);
    for(size_t i=0;i<games.size();++i)
      button(renderer,l.gameButton(static_cast<int>(i)),std::string(preferences.hidden(games[i])?"[ ] ":"[x] ")+gameName(games[i]));
  } else if(screen==Screen::Detail) {
    auto it=std::find_if(library.begin(),library.end(),[&](const auto& item){return item.id==selected;});
    if(it!=library.end()) {
      line(renderer,l.headline(),it->title,UI_12_FONT_ID,true);entry(renderer,l.wide(0),*it,false);
      if(it->readable) {
        button(renderer,l.wide(1),"Play offline",!busy);
        if(it->conflict) {button(renderer,l.wide(2),"Keep local copy",!busy);button(renderer,l.wide(3),"Use server copy",!busy);}
        else {button(renderer,l.wide(2),"Sync progress",!busy);button(renderer,l.wide(4),"Remove download",!it->dirty&&!busy);}
        const auto ratings=puzzleRatings(*it);
        line(renderer,l.demo(),ratings.empty()?it->origin:ratings,SMALL_FONT_ID);
      }
    }
  } else if(screen==Screen::Settings) {
    line(renderer,l.headline(),"Puzzle settings",UI_12_FONT_ID,true);
    button(renderer,l.setting(0),config.origin.empty()?"Set server URL":config.origin);
    button(renderer,l.setting(1),config.token.empty()?"Set optional device token":"Replace / clear device token");
    button(renderer,l.setting(2),preferences.hideSolved?"Show solved puzzles: Off":"Show solved puzzles: On");
    button(renderer,l.setting(3),"Restore started",!busy);
    button(renderer,l.setting(4),"Puzzle title language: "+preferences.titleLanguage);
    button(renderer,l.setting(5),"Visible puzzle types");
    button(renderer,l.setting(6),preferences.removeSyncedSolved?"Remove solved after sync: On":"Remove solved after sync: Off");
    button(renderer,l.setting(7),preferences.fullRefreshInterval==1?"Full refresh: Every update":
      "Full refresh: Every "+std::to_string(preferences.fullRefreshInterval)+" updates");
    button(renderer,l.setting(8),preferences.edgeGesturesInPuzzles?"Edge gestures in puzzles: On":"Edge gestures in puzzles: Off");
    // Keep connection help clear of the status footer on the A4.
    auto help=l.settingsHelp();help.h=std::max(0,std::min(help.h,l.status().y-help.y))/2;
    line(renderer,help,"HTTPS: built-in public CA roots (optional SD CA).",SMALL_FONT_ID);
    help.y+=help.h;
    line(renderer,help,"HTTP: trusted LAN only; tokens require HTTPS.",SMALL_FONT_ID);
  } else if(screen==Screen::Filters) {
    const auto& f=preferences.forGame(game);
    button(renderer,l.top(1),"Sources",!busy);
    line(renderer,l.headline(),std::string(gameName(game))+" filters",UI_12_FONT_ID,true);
    if(game=="logicgrid") button(renderer,l.demo(),"Language: "+(f.variant.empty()?std::string("Any"):f.variant=="nl"?"Dutch":"English"));
    if(game=="galaxies") button(renderer,l.demo(),"Variant: "+(f.variant.empty()?std::string("Any"):f.variant=="picture"?"Picture only":"Classic only"));
    const char* labels[]={game=="logicgrid"?"Values per category":"Width",game=="logicgrid"?"Categories":"Height",(game=="logicgrid" || game=="hashi" || game=="slitherlink" || game=="galaxies" || game=="link-a-pix"||shadingGame(game)||objectGame(game)||cellLoopGame(game)||regionGame(game)||triangleGame(game))?"Difficulty":"Difficulty (1-5)",game=="slitherlink"?"Tiling":"Solvability","Sources"};
    for(int i=0;i<5;++i) {
      const bool enabled=(i<2 || i==4 || game!="fill-a-pix")&&!(game=="logicgrid"&&i==3);
      const auto r=l.row(i);
      if(enabled) {
        renderer.drawRect(r.x,r.y,r.w,r.h);
        line(renderer,{r.x,r.y,r.w,r.h/2},labels[i],UI_10_FONT_ID,true);
        std::string summary=f.values[i];
        if(i==4)summary=namedSelection(summary,sourcesGame==game?sources:std::vector<std::pair<std::string,std::string>>{});
        else if(i==3||(i==2&&game!="nonogram"))summary=namedSelection(summary,ratingOptions(game,i==2));
        else if(summary.empty())summary=i<2?(game=="logicgrid"?"Any (2-8)":(smallShading(game)||cellLoopGame(game)||game=="fillomino")?"Any (2-12)":"Any (1-50)"):"Any";
        line(renderer,{r.x,r.y+r.h/2,r.w,r.h/2},summary,SMALL_FONT_ID);
      }
    }
    button(renderer,l.footer(0),"Reset");button(renderer,l.footer(1),"Queue: "+std::to_string(f.queue));
    button(renderer,l.footer(2),"Apply",!busy);
  } else if(screen==Screen::Difficulty || screen==Screen::Solvability) {
    const bool difficulty=screen==Screen::Difficulty;
    const auto& options=ratingOptions(game,difficulty);
    if(game=="nonogram"&&difficulty) button(renderer,l.top(1),"Enter difficulty");
    button(renderer,l.top(2),"All levels");
    line(renderer,l.headline(),difficulty?"Difficulty (multiple)":game=="slitherlink"?"Tiling (multiple)":"Solvability (multiple)",UI_12_FONT_ID,true);
    for(int i=0;i<perPage;++i) if(sourcePage*perPage+i<options.size()) {
      const auto& option=options[sourcePage*perPage+i];
      button(renderer,l.row(i),std::string(selectedSource(preferences.forGame(game).values[difficulty?2:3],option.first)?"[x] ":"[ ] ")+option.second);
    }
    button(renderer,l.footer(0),"Previous",sourcePage>0);button(renderer,l.footer(2),"Next",(sourcePage+1)*perPage<options.size());
  } else if(screen==Screen::Sources) {
    button(renderer,l.top(1),"Refresh");button(renderer,l.top(2),"All sources");
    line(renderer,l.headline(),"Select sources (multiple)",UI_12_FONT_ID,true);
    const auto& value=preferences.forGame(game).values[4];
    for(int i=0;i<perPage;++i) if(sourcePage*perPage+i<sources.size()) {
      const auto& source=sources[sourcePage*perPage+i];
      button(renderer,l.row(i),std::string(selectedSource(value,source.first)?"[x] ":"[ ] ")+source.second);
    }
    button(renderer,l.footer(0),"Previous",sourcePage>0);
    button(renderer,l.footer(2),"Next",(sourcePage+1)*perPage<sources.size());
  } else {
    line(renderer,l.headline(),"Confirm",UI_12_FONT_ID,true);
    line(renderer,l.wide(0),confirm==Confirm::Remove?"Remove the offline download?":
       confirm==Confirm::KeepLocal?"Replace server progress with local copy?":"Replace local progress with server copy?");
    line(renderer,l.wide(1),"This choice cannot be undone.");
    button(renderer,l.wide(2),"Confirm",!busy);button(renderer,l.wide(3),"Cancel",!busy);
  }
  if(!message.empty()) {
    const auto split=message.find('\n');
    auto r=l.status();
    if(split==std::string::npos) line(renderer,r,message,SMALL_FONT_ID);
    else {
      r.h/=2;line(renderer,r,message.substr(0,split),SMALL_FONT_ID);
      r.y+=r.h;line(renderer,r,message.substr(split+1),SMALL_FONT_ID);
    }
  }
  renderer.displayBuffer(busy?HalDisplay::FAST_REFRESH:HalDisplay::FULL_REFRESH);
}
}
