#include "LibraryStore.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HalStorage.h>
#include <algorithm>

namespace klp {
namespace {
constexpr char indexPath[]="/.crosspoint/klp/library-index.txt";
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
bool loadBoard(const std::string& id,SavedBoard& out) {
  if(!safeId(id)) return false;
  std::string raw; JsonDocument doc;
  if(!read(boardPath(id)+".json",16000,raw) || deserializeJson(doc,raw) || doc["version"]!=1) return false;
  SavedBoard b; auto& d=b.definition;
  d.id=str(doc["id"]); d.key=str(doc["key"]); d.title=str(doc["title"]); d.source=str(doc["source"]);
  d.width=doc["width"].as<int>(); d.height=doc["height"].as<int>();
  d.clues=str(doc["clues"]); d.solution=str(doc["solution"]);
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
  doc["origin"]=b.origin; doc["marks"]=b.marks; doc["revision"]=b.revision;
  doc["conflictRevision"]=b.conflictRevision; doc["dirty"]=b.dirty; doc["conflict"]=b.conflict; doc["completed"]=b.completed;
  std::string raw; serializeJson(doc,raw);
  return raw.size()<=16000 && atomicWrite(boardPath(d.id)+".json",raw);
}
bool listBoards(std::vector<LibrarySummary>& out) {
  std::vector<std::string> list;
  if(!ids(list)) return false;
  out.clear();
  for(const auto& id:list) {
    SavedBoard b;
    if(!loadBoard(id,b)) { LibrarySummary s; s.id=id;s.title=id;s.readable=false;out.push_back(std::move(s));continue; }
    const auto& d=b.definition;
    out.push_back({id,d.key,d.title,d.source,b.origin,d.width,d.height,b.dirty,b.conflict,b.completed,
        b.marks.find_first_not_of('.')!=std::string::npos,true});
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
bool removeBoard(const std::string& id) {
  std::vector<std::string> list; SavedBoard b;
  if(!ids(list) || !loadBoard(id,b) || b.dirty || b.conflict) return false;
  const auto it=std::find(list.begin(),list.end(),id);
  if(it==list.end()) return false;
  list.erase(it);
  if(!writeIndex(list)) return false;
  // Removal is explicit, and only clean, backed-up or unstarted data may be removed.
  for(const auto* suffix:{".json",".view",".checkpoint"})
    Storage.remove((boardPath(id)+suffix).c_str());
  return true;
}
}
