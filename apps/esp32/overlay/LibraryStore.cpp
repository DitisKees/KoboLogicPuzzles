#include "LibraryStore.h"
#include "PuzzleProgress.h"
#include "PuzzleJson.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HalStorage.h>
#include <algorithm>

namespace klp {
namespace {
constexpr char indexPath[]="/.crosspoint/klp/library-index.txt";
constexpr char preferencesPath[]="/.crosspoint/klp/preferences.json";
constexpr char configPath[]="/.crosspoint/klp/server.json";
bool read(const std::string& path,size_t cap,std::string& data) {
  return Storage.readFileToString("KLP",path,cap,data);
}
bool ids(std::vector<std::string>& out) {
  out.clear();
  if(!Storage.exists(indexPath)) return true;
  std::string raw;
  if(!read(indexPath,4600,raw) || raw.substr(0,12)!="KLP-INDEX-1\n") return false;
  size_t start=12;
  while(start<raw.size()) {
    auto end=raw.find('\n',start);
    if(end==std::string::npos) return false;
    auto id=raw.substr(start,end-start);
    if(!safeId(id) || out.size()>=maxLibrary || std::find(out.begin(),out.end(),id)!=out.end()) return false;
    out.push_back(std::move(id)); start=end+1;
  }
  return true;
}
bool writeIndex(const std::vector<std::string>& list) {
  std::string data="KLP-INDEX-1\n";
  for(const auto& id:list) data+=id+"\n";
  return atomicWrite(indexPath,data);
}
std::string str(JsonVariantConst v) {
  const char* s=v.as<const char*>(); return s?s:"";
}
}

std::string boardPath(const std::string& id) { return std::string(libraryDir)+"/"+id; }
bool atomicWrite(const std::string& path,const std::string& data) {
  const auto tmp=path+".tmp";
  return Storage.ensureDirectoryExists(libraryDir) &&
      Storage.writeFile(tmp.c_str(), String(data.c_str())) && Storage.replaceFile(tmp.c_str(),path.c_str());
}
bool loadConfig(ServerConfig& out) {
  if(!Storage.exists(configPath)) {out={};return true;}
  std::string raw; JsonDocument doc;
  if(!read(configPath,1024,raw) || deserializeJson(doc,raw) || doc["version"]!=1) return false;
  ServerConfig c{str(doc["origin"]),str(doc["token"])};
  if(!c.valid()) return false;
  out=std::move(c); return true;
}
bool saveConfig(const ServerConfig& c) {
  if(!c.valid()) return false;
  JsonDocument doc;
  doc["version"]=1; doc["origin"]=c.origin; doc["token"]=c.token;
  std::string raw; serializeJson(doc,raw); return atomicWrite(configPath,raw);
}
// Separate from catalog filters: a board's settings must not be overwritten
// by the library screen's cached filter preferences.
bool loadGridAssists(GridAssists& out) {
  const std::string path=std::string(libraryDir)+"/assists.json";
  if(!Storage.exists(path.c_str())) {out={};return true;}
  std::string raw;JsonDocument doc;
  if(!read(path,1024,raw) || deserializeJson(doc,raw) || doc["version"]!=1) return false;
  const JsonVariantConst mode=doc["nonogramAutoTrivial"];
  // Older releases stored a boolean; true meant continuous assistance.
  const auto nonogram=mode.is<bool>() && mode.as<bool>()?NonogramAssistMode::EveryMove:
      parseNonogramAssistMode(str(mode));
  out={nonogram,doc["fillAutoZeros"].as<bool>(),
       doc["fillAutoMax"].as<bool>(),doc["fillAutoMatched"].as<bool>(),doc["nonogramNumbers"].as<bool>(),
       {doc["logicgridAutoExclude"].as<bool>(),doc["logicgridAutoLast"].as<bool>(),doc["logicgridAutoPropagate"].as<bool>()}};
  return true;
}
bool saveGridAssists(const GridAssists& options) {
  JsonDocument doc;doc["version"]=1;
  doc["nonogramAutoTrivial"]=nonogramAssistModeName(options.nonogramAutoTrivial);
  doc["fillAutoZeros"]=options.fillAutoZeros;
  doc["fillAutoMax"]=options.fillAutoMax;
  doc["fillAutoMatched"]=options.fillAutoMatched;doc["nonogramNumbers"]=options.nonogramNumbers;
  doc["logicgridAutoExclude"]=options.logigram.exclude;doc["logicgridAutoLast"]=options.logigram.last;
  doc["logicgridAutoPropagate"]=options.logigram.propagate;
  std::string raw;serializeJson(doc,raw);
  return atomicWrite(std::string(libraryDir)+"/assists.json",raw);
}
bool loadPreferences(Preferences& out) {
  if(!Storage.exists(preferencesPath)) {out={};return true;}
  std::string raw;JsonDocument doc;
  if(!read(preferencesPath,65536,raw) || deserializeJson(doc,raw) || doc["version"]!=1 ||
      !doc["hideSolved"].is<bool>()) return false;
  Preferences next;next.hideSolved=doc["hideSolved"].as<bool>();
  // Opt-in only; an older preferences file retains all solved downloads.
  if(!doc["removeSyncedSolved"].isNull()) {
    if(!doc["removeSyncedSolved"].is<bool>()) return false;
    next.removeSyncedSolved=doc["removeSyncedSolved"].as<bool>();
  }
  // Older files default to five display updates. Ignore malformed values
  // without throwing away other preferences.
  if(doc["fullRefreshInterval"].is<int>()&&validFullRefreshInterval(doc["fullRefreshInterval"].as<int>()))
    next.fullRefreshInterval=doc["fullRefreshInterval"].as<int>();
  if(doc["edgeGesturesInPuzzles"].is<bool>())next.edgeGesturesInPuzzles=doc["edgeGesturesInPuzzles"].as<bool>();
  if(!doc["titleLanguage"].isNull())next.titleLanguage=str(doc["titleLanguage"]);
  next.lastPlayed=str(doc["lastPlayed"]);
  if(!doc["hiddenGames"].isNull()){
    if(!doc["hiddenGames"].is<JsonArrayConst>())return false;
    for(auto item:doc["hiddenGames"].as<JsonArrayConst>())
      if(!item.is<const char*>()||!next.setHidden(str(item),true))return false;
  }
  if(!validTitleLanguage(next.titleLanguage)||(!next.lastPlayed.empty()&&!safeId(next.lastPlayed)))return false;
  for(const std::string game:games) {
    auto entry=doc[game];auto& filters=next.forGame(game);
    if((game=="hashi" || game=="slitherlink" || game=="galaxies" || game=="link-a-pix" || shadingGame(game) || objectGame(game) || cellLoopGame(game) || regionGame(game) || triangleGame(game)) && entry.isNull()) continue; // phase 4 migration
    if(!entry.is<JsonObjectConst>() || !entry["queue"].is<int>()) return false;
    filters.order=str(entry["order"]);filters.queue=entry["queue"].as<int>();if(game=="galaxies"||game=="logicgrid") filters.variant=str(entry["variant"]);
    for(size_t i=0;i<filterNames.size();++i) filters.values[i]=str(entry[filterName(game,i)]);
    if(!filters.valid(game)) return false;
  }
  out=std::move(next);return true;
}
bool savePreferences(const Preferences& prefs) {
  if(!validFullRefreshInterval(prefs.fullRefreshInterval)||!prefs.visibilityValid()||!validTitleLanguage(prefs.titleLanguage)||(!prefs.lastPlayed.empty()&&!safeId(prefs.lastPlayed)))return false;
  JsonDocument doc;doc["version"]=1;doc["hideSolved"]=prefs.hideSolved;
  doc["removeSyncedSolved"]=prefs.removeSyncedSolved;
  doc["fullRefreshInterval"]=prefs.fullRefreshInterval;
  doc["edgeGesturesInPuzzles"]=prefs.edgeGesturesInPuzzles;
  doc["titleLanguage"]=prefs.titleLanguage;doc["lastPlayed"]=prefs.lastPlayed;
  auto hidden=doc["hiddenGames"].to<JsonArray>();
  for(auto game:games)if(prefs.hidden(game))hidden.add(game);
  for(const std::string game:games) {
    const auto& f=prefs.forGame(game);
    if(!f.valid(game)) return false;
    auto entry=doc[game].to<JsonObject>();
    entry["order"]=f.order;entry["queue"]=f.queue;if(game=="galaxies"||game=="logicgrid") entry["variant"]=f.variant;
    for(size_t i=0;i<filterNames.size();++i) entry[filterName(game,i)]=f.values[i];
  }
  std::string raw;serializeJson(doc,raw);return atomicWrite(preferencesPath,raw);
}
bool decodeRuns(JsonVariantConst value,int count,int length,std::vector<Runs>& result) {
  if(!value.is<JsonArrayConst>() || value.size()!=static_cast<size_t>(count)) return false;
  result.clear();result.reserve(count);
  for(auto line:value.as<JsonArrayConst>()) {
    if(!line.is<JsonArrayConst>() || line.size()>static_cast<size_t>((length+1)/2)) return false;
    Runs runs;
    for(auto n:line.as<JsonArrayConst>()) {
      if(!n.is<int>() || n.as<int>()<1 || n.as<int>()>length) return false;
      runs.push_back(static_cast<uint8_t>(n.as<int>()));
    }
    if(!validRuns(runs,length)) return false;
    result.push_back(std::move(runs));
  }
  return true;
}
void encodeRuns(JsonArray array,const std::vector<Runs>& lines) {
  for(const auto& line:lines) {auto item=array.add<JsonArray>();for(auto n:line) item.add(n);}
}
bool loadBoard(const std::string& id,SavedBoard& out) {
  if(!safeId(id)) return false;
  std::string raw; JsonDocument doc;
  if(!read(boardPath(id)+".json",gameOfId(id)=="slitherlink"?maxLoopRecordBytes:gameOfId(id)=="galaxies"?maxGalaxyRecordBytes:gameOfId(id)=="link-a-pix"?maxLinkRecordBytes:gameOfId(id)=="shikaku"?maxRegionRecordBytes:gameOfId(id)=="logicgrid"?96000:20000,raw) || deserializeJson(doc,raw) || doc["version"]!=1) return false;
  SavedBoard b; auto& d=b.definition;
  d.id=str(doc["id"]); d.key=str(doc["key"]); d.title=str(doc["title"]); d.source=str(doc["source"]);
  d.width=doc["width"].as<int>(); d.height=doc["height"].as<int>();
  d.clues=str(doc["clues"]); d.solution=str(doc["solution"]);
  d.originalTitle=str(doc["originalTitle"]);d.metadataFingerprint=str(doc["metadataFingerprint"]);
  d.titlesCached=doc["titlesCached"].as<bool>();
  if(d.titlesCached) {
    auto translations=doc["titleTranslations"].as<JsonObjectConst>();
    if(translations.size()>8)return false;
    for(auto item:translations) {
      std::string lang=item.key().c_str(),value=str(item.value());
      if(!validTitleLanguage(lang)||lang=="original"||value.empty()||value.size()>240)return false;
      d.titleTranslations.emplace_back(std::move(lang),std::move(value));
    }
  }
  d.difficultyQuarter=doc["difficultyQuarter"].as<int>();d.solvability=doc["solvability"].as<int>();
  if(doc["qualityHundredths"].is<int>() && doc["complexityPercent"].is<int>()) {
    const int quality=doc["qualityHundredths"].as<int>(),complexity=doc["complexityPercent"].as<int>();
    d.qualityHundredths=quality>0&&quality<=500?quality:0;
    d.complexityPercent=complexity>=0&&complexity<=100?complexity:-1;
  }

  // Phase 3 records had no game tag. Preserve their original format.
  if(!doc["game"].isNull()) d.game=str(doc["game"]);
  // Older caches lack the optional quality/complexity fields; request fresh
  // metadata once on the next normal sync of an unfinished board.
  if((d.game=="nonogram" || d.game=="fill-a-pix") &&
     (!doc["qualityHundredths"].is<int>() || !doc["complexityPercent"].is<int>())) d.metadataFingerprint.clear();
  d.namedDifficulty=str(doc[(d.galaxies()||d.linkapix()||d.shading()||d.objects()||d.cellLoops()||d.regions()||d.shakashaka()||d.logicgrid())?"namedDifficulty":"hashiDifficulty"]);d.namedSolvability=str(doc[((d.game=="fill-a-pix")||d.slitherlink()||d.galaxies()||d.linkapix()||d.shading()||d.objects()||d.cellLoops()||d.regions()||d.shakashaka()||d.logicgrid())?"namedSolvability":"hashiSolvability"]);
  if(!validDimensions(d.width,d.height)) return false;
  if(d.logicgrid()&&!decodeLogigram(doc.as<JsonVariantConst>(),d.logigram))return false;
  if(d.shakashaka()) {
    auto& g=d.triangles;g.width=d.width;g.height=d.height;
    auto values=doc["triangleClues"].as<JsonArrayConst>();if(values.size()!=static_cast<size_t>(d.width*d.height))return false;
    for(auto c:values){if(!c.is<int>())return false;g.clues.push_back(c.as<int>());}
    if(!g.valid())return false;
  }
  if(d.regions()) {
    auto& g=d.region;g.width=d.width;g.height=d.height;g.fillomino=d.game=="fillomino";
    auto values=doc["regionClues"].as<JsonArrayConst>();if(values.size()!=static_cast<size_t>(d.width*d.height))return false;
    for(auto c:values){if(!c.is<int>())return false;g.clues.push_back(c.as<int>());}
    if(!g.valid())return false;
  }
  if(d.cellLoops()) {
    auto& g=d.cellLoop;g.width=d.width;g.height=d.height;g.yajilin=d.game=="yajilin";
    auto values=doc["cellLoopClues"].as<JsonArrayConst>();if(values.size()!=static_cast<size_t>(d.width*d.height))return false;
    for(auto c:values){if(!c.is<int>())return false;g.clues.push_back(c.as<int>());}
    if(!g.valid())return false;
  }
  if(d.objects()) {
    auto& g=d.object;g.width=d.width;g.height=d.height;g.kind=objectKind(d.game);g.givens=str(doc["objectGivens"]);
    auto values=[&](JsonVariantConst v,std::vector<int>& out) {
      if(!v.is<JsonArrayConst>()||v.size()>50)return false;
      for(auto c:v.as<JsonArrayConst>()){if(!c.is<int>())return false;out.push_back(c.as<int>());}return true;
    };
    if(!values(doc["objectRows"],g.rows)||!values(doc["objectColumns"],g.columns)||!values(doc["fleet"],g.fleet)||!g.valid())return false;
  }
  if(d.shading()) {
    auto values=doc["shadeClues"].as<JsonArrayConst>();auto& g=d.shade;
    g.width=d.width;g.height=d.height;g.kind=shadeKind(d.game);
    if(values.size()!=static_cast<size_t>(d.width*d.height))return false;
    g.clues.reserve(values.size());
    for(auto c:values){if(!c.is<int>())return false;g.clues.push_back(c.as<int>());}
    if(!g.valid())return false;
  }
  if(d.linkapix() && !d.link.restore(d.width,d.height,str(doc["linkClues"]))) return false;
  if(d.galaxies() && (!doc["galaxyPicture"].is<bool>() || !d.galaxy.restore(d.width,d.height,doc["galaxyPicture"].as<bool>(),str(doc["galaxyCenters"])))) return false;
  if(d.slitherlink()) {d.loopTiling=str(doc["loopTiling"]);d.loopDifficulty=str(doc["loopDifficulty"]);if(!d.loop.restore(str(doc["loopGraph"]))) return false;}
  if(d.nonogram() && (!decodeRuns(doc["rowClues"],d.height,d.width,d.rowClues) ||
      !decodeRuns(doc["columnClues"],d.width,d.height,d.columnClues))) return false;
  b.origin=str(doc["origin"]); b.marks=str(doc["marks"]); b.revision=str(doc["revision"]);
  b.conflictRevision=str(doc["conflictRevision"]);
  if(!doc["dirty"].is<bool>() || !doc["conflict"].is<bool>() || !doc["completed"].is<bool>()) return false;
  b.dirty=doc["dirty"].as<bool>(); b.conflict=doc["conflict"].as<bool>(); b.completed=doc["completed"].as<bool>();
  if(d.id!=id || !b.valid()) return false;
  out=std::move(b); return true;
}
bool saveBoard(const SavedBoard& b) {
  if(!b.valid()) return false;
  JsonDocument doc;
  const auto& d=b.definition;
  doc["version"]=1; doc["id"]=d.id; doc["key"]=d.key; doc["title"]=d.title; doc["source"]=d.source;
  doc["width"]=d.width; doc["height"]=d.height; doc["clues"]=d.clues; doc["solution"]=d.solution;
  doc["game"]=d.game;doc["originalTitle"]=d.originalTitle;doc["metadataFingerprint"]=d.metadataFingerprint;
  doc["titlesCached"]=d.titlesCached;
  if(d.titlesCached){auto translations=doc["titleTranslations"].to<JsonObject>();for(const auto& entry:d.titleTranslations)translations[entry.first]=entry.second;}
  doc["difficultyQuarter"]=d.difficultyQuarter;doc["solvability"]=d.solvability;
  if(d.nonogram() || d.game=="fill-a-pix") {
    doc["qualityHundredths"]=d.qualityHundredths;doc["complexityPercent"]=d.complexityPercent;
  }
  if(d.slitherlink()) {doc["loopTiling"]=d.loopTiling;doc["loopDifficulty"]=d.loopDifficulty;doc["loopGraph"]=d.loop.compact();}
  if(d.logicgrid())encodeLogigram(doc,d.logigram);
  if(d.shakashaka()){auto v=doc["triangleClues"].to<JsonArray>();for(int c:d.triangles.clues)v.add(c);}
  if(d.regions()){auto v=doc["regionClues"].to<JsonArray>();for(int c:d.region.clues)v.add(c);}
  if(d.cellLoops()){auto v=doc["cellLoopClues"].to<JsonArray>();for(int c:d.cellLoop.clues)v.add(c);}
  if(d.objects()) {
    const auto& g=d.object;doc["objectGivens"]=g.givens;
    auto values=[](JsonArray a,const std::vector<int>& v){for(int n:v)a.add(n);};
    values(doc["objectRows"].to<JsonArray>(),g.rows);values(doc["objectColumns"].to<JsonArray>(),g.columns);values(doc["fleet"].to<JsonArray>(),g.fleet);
  }
  if(d.shading()) {auto values=doc["shadeClues"].to<JsonArray>();for(int c:d.shade.clues)values.add(c);}
  if(d.linkapix()) doc["linkClues"]=d.link.compact();
  if(d.galaxies()) {doc["galaxyPicture"]=d.galaxy.picture;doc["galaxyCenters"]=d.galaxy.compact();}
  if((d.game=="fill-a-pix") || d.slitherlink()) doc["namedSolvability"]=d.namedSolvability;
  if(d.hashi() || d.galaxies() || d.linkapix() || d.shading() || d.objects() || d.cellLoops() || d.regions() || d.shakashaka() || d.logicgrid()) {doc[(d.galaxies()||d.linkapix()||d.shading()||d.objects()||d.cellLoops()||d.regions()||d.shakashaka()||d.logicgrid())?"namedDifficulty":"hashiDifficulty"]=d.namedDifficulty;doc[(d.galaxies()||d.linkapix()||d.shading()||d.objects()||d.cellLoops()||d.regions()||d.shakashaka()||d.logicgrid())?"namedSolvability":"hashiSolvability"]=d.namedSolvability;}
  if(d.nonogram()) {
    encodeRuns(doc["rowClues"].to<JsonArray>(),d.rowClues);
    encodeRuns(doc["columnClues"].to<JsonArray>(),d.columnClues);
  }
  doc["origin"]=b.origin; doc["marks"]=b.marks; doc["revision"]=b.revision;
  doc["conflictRevision"]=b.conflictRevision; doc["dirty"]=b.dirty; doc["conflict"]=b.conflict; doc["completed"]=b.completed;
  std::string raw; serializeJson(doc,raw);
  return raw.size()<=(d.slitherlink()?maxLoopRecordBytes:d.galaxies()?maxGalaxyRecordBytes:d.linkapix()?maxLinkRecordBytes:d.game=="shikaku"?maxRegionRecordBytes:20000) && atomicWrite(boardPath(d.id)+".json",raw);
}
bool listBoards(std::vector<LibrarySummary>& out,std::string_view language) {
  std::vector<std::string> list;
  if(!ids(list)) return false;
  out.clear();
  for(const auto& id:list) {
    SavedBoard b;
    if(!loadBoard(id,b)) { LibrarySummary s; s.id=id;s.title=id;s.readable=false;out.push_back(std::move(s));continue; }
    const auto& d=b.definition;
    out.push_back({id,d.key,d.titleFor(language),d.source,b.origin,d.width,d.height,b.dirty,b.conflict,b.completed,
        b.marks!=blankMarks(b.definition),true,d.game,b.revision,d.difficultyQuarter,d.solvability,d.namedDifficulty,d.namedSolvability,d.loopTiling,d.loopDifficulty,d.galaxy.picture});
    out.back().qualityHundredths=d.qualityHundredths;out.back().complexityPercent=d.complexityPercent;
    if(out.back().started&&!b.completed&&!b.conflict)
      out.back().progress=puzzleProgress(d,b.marks).label();
  }
  return true;
}
bool addBoard(const SavedBoard& b) {
  std::vector<std::string> list;
  if(!ids(list) || list.size()>=maxLibrary || !b.valid() ||
      std::find(list.begin(),list.end(),b.definition.id)!=list.end()) return false;
  // Recover a fully written orphan only when it is this same definition and
  // origin; never overwrite a local file after an interrupted index write.
  if(Storage.exists((boardPath(b.definition.id)+".json").c_str())) {
    SavedBoard old;
    if(!loadBoard(b.definition.id,old) || old.origin!=b.origin || old.definition.key!=b.definition.key) return false;
  } else if(!saveBoard(b)) return false;
  list.insert(list.begin(),b.definition.id);
  return writeIndex(list);
}
namespace {
bool removeDownload(const std::string& id,bool solvedOnly,std::string_view origin,std::string_view revision) {
  std::vector<std::string> list; SavedBoard b;
  if(!ids(list) || !loadBoard(id,b) || b.dirty || b.conflict) return false;
  if(solvedOnly && !b.matchesSyncedSolved(origin,revision)) return false;
  const auto it=std::find(list.begin(),list.end(),id);
  if(it==list.end()) return false;
  list.erase(it);
  if(!writeIndex(list)) return false;
  // Only clean, backed-up or unstarted data may be removed. Never send a
  // deletion to the server; only the local download and its extras go away.
  for(const auto* suffix:{".json",".view",".checkpoint"})
    Storage.remove((boardPath(id)+suffix).c_str());
  return true;
}
}
bool removeBoard(const std::string& id) {return removeDownload(id,false,{},{});}
bool removeSyncedSolvedBoard(const std::string& id,std::string_view origin,std::string_view revision) {
  return removeDownload(id,true,origin,revision);
}
}
