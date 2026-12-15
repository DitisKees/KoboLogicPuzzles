#include "PuzzleServer.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HalStorage.h>
#include <SecureHttpClient.h>
#include "network/WifiPowerSaveGuard.h"

namespace klp {
namespace {
std::string str(JsonVariantConst v) {
  const char* s=v.as<const char*>(); return s?s:"";
}
std::string displayText(std::string s,size_t cap=240) {
  for(char& c:s) if(static_cast<unsigned char>(c)<32) c=' ';
  if(s.size()>cap) {
    while(cap>0 && (static_cast<unsigned char>(s[cap])&0xc0)==0x80) --cap;
    s.resize(cap);
  }
  return s;
}
std::string title(JsonVariantConst v) {
  auto original=str(v["title"]);
  if(str(v["titleTranslations"]["original"])==original) {
    auto translation=str(v["titleTranslations"]["values"]["en"]);
    if(!translation.empty()) return displayText(std::move(translation));
  }
  return displayText(original.empty()?str(v["id"]):original);
}
std::string source(JsonVariantConst v) {
  auto name=str(v["metadata"]["sourceName"]);
  return displayText(name.empty()?str(v["metadata"]["source"]):name,100);
}
bool decodeDefinition(JsonVariantConst v,FillDefinition& d) {
  if(v["game"]!="fill-a-pix" || v["schemaVersion"]!=1 || !v["width"].is<int>() || !v["height"].is<int>()) return false;
  d.id=str(v["id"]); d.key=str(v["progressKey"]); d.width=v["width"].as<int>(); d.height=v["height"].as<int>();
  if(!safeId(d.id) || !validKey(d.key) || !validDimensions(d.width,d.height)) return false;
  auto clues=v["clues"].as<JsonArrayConst>();
  if(clues.size()!=static_cast<size_t>(d.width*d.height)) return false;
  d.clues.clear(); d.clues.reserve(clues.size());
  for(JsonVariantConst c:clues) {
    if(c.isNull()) d.clues+='.';
    else if(c.is<int>() && c.as<int>()>=0 && c.as<int>()<=9) d.clues+=static_cast<char>('0'+c.as<int>());
    else return false;
  }
  d.title=title(v);d.source=source(v);d.solution=str(v["solution"]);
  return d.valid();
}
std::string encode(JsonDocument& doc) { std::string body; serializeJson(doc,body);return body; }
}

bool PuzzleServer::request(const std::string& path,const std::string& body,size_t cap,std::string& response) {
  response.clear();
  if(!config.valid()) {message="Configure the server first.";return false;}
  std::string ca;
  if(config.origin.substr(0,8)=="https://") {
#ifndef SIMULATOR
    if(!Storage.readFileToString("KLP",std::string(libraryDir)+"/server-ca.pem",8192,ca) ||
        ca.find("-----BEGIN CERTIFICATE-----")==std::string::npos) {
      message="HTTPS needs server-ca.pem on SD.";return false;
    }
    if(ESP.getFreeHeap()<40000 || ESP.getMaxAllocHeap()<20000) {
      message="Not enough memory for HTTPS.";return false;
    }
#endif
  }
  WifiPowerSaveGuard guard;
  freeink::SecureHttpClient http;
  if(!ca.empty()) http.setCACert(ca.c_str());
  // Native curl uses the host trust store. Hardware uses the explicit root,
  // never setInsecure(). Redirects are disabled: credentials go only to this origin.
  http.setTimeout(12000);
  http.setReuse(false);
  http.setUserAgent("KoboLogicPuzzles-A4");
  if(!http.begin(config.origin+"/api/v2"+path)) {message="Invalid server address.";return false;}
  http.addHeader("Accept","application/json");
  if(!config.token.empty()) http.addHeader("Authorization","Bearer "+config.token);
  if(!body.empty()) http.addHeader("Content-Type","application/json");
  bool oversized=false;
  const auto start=millis();
  const int status=http.sendRequest(body.empty()?"GET":"POST",
        reinterpret_cast<const uint8_t*>(body.data()),body.size(),
        [&](const uint8_t* bytes,size_t len) {
          if(http.getStatus()<200 || http.getStatus()>=300) return false;
          if(len>cap-response.size()) {oversized=true;return false;}
          response.append(reinterpret_cast<const char*>(bytes),len);return true;
        },[&]{return millis()-start>30000;});
  if(status==401 || status==403) message="Server rejected credentials.";
  else if(status==429) message="Rate limited. Retry later.";
  else if(status>=300 && status<400) message="Redirect refused. Use final URL.";
  else if(oversized) message="Server response too large.";
  else if(status<200 || status>=300 || !http.responseComplete()) message="Request failed ("+std::to_string(status)+").";
  else return true;
  response.clear();return false;
}

bool PuzzleServer::catalog(const std::string& order,const CatalogPage& cursor,CatalogPage& result) {
  std::string path="/puzzles?game=fill-a-pix&widthFilter=1-50&heightFilter=1-50&limit=5&unsolvedFirst=true&order="+order;
  if(!cursor.beforeId.empty())
    path+="&beforeId="+urlEncode(cursor.beforeId)+"&orderCursor="+urlEncode(cursor.orderCursor)+
          (cursor.beforeSolved?"&beforeSolved=true":"");
  std::string raw;
  if(!request(path,"",32000,raw)) return false;
  JsonDocument doc;
  message="Invalid catalog response.";
  if(deserializeJson(doc,raw) || !doc["puzzles"].is<JsonArrayConst>()) return false;
  CatalogPage next;
  for(JsonVariantConst v:doc["puzzles"].as<JsonArrayConst>()) {
    LibrarySummary p;
    p.id=str(v["id"]);p.title=title(v);p.source=source(v);p.origin=config.origin;
    p.width=v["width"].as<int>();p.height=v["height"].as<int>();
    const auto status=str(v["status"]);p.completed=status=="solved";p.started=status=="started";
    if(v["game"]!="fill-a-pix" || !safeId(p.id) || !validDimensions(p.width,p.height) ||
       (status!="solved" && status!="started" && status!="unstarted") || next.puzzles.size()>=5) return false;
    next.puzzles.push_back(std::move(p));
  }
  next.beforeId=str(doc["nextBeforeId"]);next.orderCursor=str(doc["nextOrderCursor"]);
  next.beforeSolved=doc["nextBeforeSolved"].as<bool>();
  if(!next.beforeId.empty() && (!safeId(next.beforeId) || next.orderCursor.empty() ||
      next.orderCursor.size()>1024 || next.puzzles.empty() || next.puzzles.back().id!=next.beforeId)) return false;
  result=std::move(next);message=result.puzzles.empty()?"No matching puzzles.":"Select a puzzle to download.";
  return true;
}

bool PuzzleServer::readProgress(const SavedBoard& b,RemoteProgress& result) {
  JsonDocument req; req["boards"][0]["puzzleId"]=b.definition.id;
  std::string raw;
  if(!request("/progress/read",encode(req),12000,raw)) return false;
  JsonDocument doc;
  message="Invalid progress response.";
  if(deserializeJson(doc,raw) || !doc["boards"].is<JsonArrayConst>() || doc["boards"].size()!=1) return false;
  auto row=doc["boards"][0];
  if(str(row["puzzleId"])!=b.definition.id || str(row["progressKey"])!=b.definition.key) {
    message="Puzzle layout changed. Local copy kept.";return false;
  }
  RemoteProgress r;
  auto p=row["progress"];
  if(!p.isNull()) {
    r.exists=true;r.marks=str(p["marks"]);r.revision=str(p["revision"]);
    FillAPix::Board marks;
    if(str(p["puzzleId"])!=b.definition.id || p["schemaVersion"]!=1 || !p["completed"].is<bool>() ||
        r.revision.empty() || !validRevision(r.revision) ||
        !FillAPix::parseApiMarks(r.marks,b.definition.width*b.definition.height,marks)) return false;
    r.completed=p["completed"].as<bool>();
    if(r.completed) {
      FillAPix puzzle(b.definition); puzzle.load(marks);
      if(!puzzle.solved()) return false;
    }
  }
  result=std::move(r);return true;
}

bool PuzzleServer::download(const std::string& id,SavedBoard& result) {
  if(!safeId(id)) {message="Invalid puzzle ID.";return false;}
  SavedBoard next; next.origin=config.origin;
  {
    std::string raw;
    if(!request("/puzzles/"+id+"?includeSolution=true","",32000,raw)) return false;
    JsonDocument doc;
    if(deserializeJson(doc,raw) || !decodeDefinition(doc.as<JsonVariantConst>(),next.definition) || next.definition.id!=id) {
      message="Unsupported or invalid puzzle.";return false;
    }
  }
  next.marks.assign(next.definition.width*next.definition.height,'.');
  RemoteProgress remote;
  if(!readProgress(next,remote) || !applyPull(next,remote) || !next.valid()) return false;
  result=std::move(next); message="Downloaded for offline play.";return true;
}

bool PuzzleServer::upload(SavedBoard& b,const std::string& baseRevision) {
  JsonDocument req;req["schemaVersion"]=1;
  auto row=req["boards"].to<JsonArray>().add<JsonObject>();
  row["puzzleId"]=b.definition.id;row["marks"]=b.marks;row["completed"]=b.completed;
  if(baseRevision.empty()) row["baseRevision"]=nullptr;
  else row["baseRevision"]=baseRevision;
  std::string raw;
  if(!request("/progress",encode(req),8000,raw)) return false;
  JsonDocument doc;message="Invalid sync receipt.";
  if(deserializeJson(doc,raw) || doc["boards"].size()!=1) return false;
  auto receipt=doc["boards"][0];
  if(str(receipt["puzzleId"])!=b.definition.id || str(receipt["progressKey"])!=b.definition.key) return false;
  auto status=str(receipt["status"]);auto revision=str(receipt["revision"]);
  if(!validRevision(revision)) return false;
  if(status=="conflict") {b.markConflict(std::move(revision));message="Conflict: choose which copy to keep.";return true;}
  if((status!="saved" && status!="unchanged") || revision.empty()) return false;
  b.acknowledge(std::move(revision));message="Progress synced.";return true;
}

bool PuzzleServer::sync(SavedBoard& b,SyncChoice choice) {
  if(b.origin!=config.origin) {message="Switch to this puzzle's server.";return false;}
  if(!b.valid()) {message="Local board is invalid.";return false;}
  if(b.conflict && choice==SyncChoice::Normal) {message="Conflict: choose which copy to keep.";return false;}
  if(choice!=SyncChoice::Normal && !b.conflict) {message="No conflict to resolve.";return false;}
  // Obtain the current key before any write so a changed source layout cannot
  // receive marks from an older local definition of identical dimensions.
  RemoteProgress remote;
  if(!readProgress(b,remote)) return false;
  if(choice!=SyncChoice::Normal && remote.revision!=b.conflictRevision) {
    b.markConflict(remote.revision);message="Server changed. Choose again.";return true;
  }
  if(choice==SyncChoice::UseServer) {
    if(!applyPull(b,remote,true)) return false;
    message="Server copy restored.";return true;
  }
  if(b.dirty) return upload(b,choice==SyncChoice::KeepLocal?b.conflictRevision:b.revision);
  if(!applyPull(b,remote)) {
    // Deletion on the server is also a conflict; never discard an existing local board.
    b.markConflict(remote.revision);message="Server backup missing. Choose a copy.";return true;
  }
  message="Progress up to date.";return true;
}
}
