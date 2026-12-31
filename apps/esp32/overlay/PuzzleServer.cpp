#include "PuzzleServer.h"
#include "PuzzleJson.h"
#include "ResponseBuffer.h"
#include "TrustRoots.h"
#include "TlsPolicy.h"
#include <TrustedTime.h>
#include <Arduino.h>
#include <cmath>
#include <ArduinoJson.h>
#include <esp_heap_caps.h>
#include <HalStorage.h>
#include <SecureHttpClient.h>
#include "network/WifiPowerSaveGuard.h"
#include "util/TaskWatchdog.h"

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
std::string title(JsonVariantConst v,std::string_view language="en") {
  auto original=str(v["title"]);
  if(language!="original"&&str(v["titleTranslations"]["original"])==original) {
    auto translation=str(v["titleTranslations"]["values"][std::string(language)]);
    if(!translation.empty()) return displayText(std::move(translation));
  }
  return displayText(original.empty()?str(v["id"]):original);
}
void cacheTitles(JsonVariantConst translations,FillDefinition& d) {
  d.titleTranslations.clear();
  // The original text is the identity guard. Never attach a translation
  // for a different title to this puzzle.
  if(d.originalTitle.empty())return;
  d.titlesCached=true;
  if(str(translations["original"])!=d.originalTitle)return;
  auto values=translations["values"].as<JsonObjectConst>();
  auto add=[&](std::string key,std::string value){
    if(d.titleTranslations.size()>=8||key=="original"||!validTitleLanguage(key)||value.empty())return;
    for(const auto& item:d.titleTranslations)if(item.first==key)return;
    d.titleTranslations.emplace_back(std::move(key),displayText(std::move(value)));
  };
  for(const char* key:{"en","nl"})add(key,str(values[key]));
  for(auto item:values)add(item.key().c_str(),str(item.value()));
}
std::string source(JsonVariantConst v) {
  auto name=str(v["metadata"]["sourceName"]);
  if(name.empty()) name=str(v["metadata"]["source"]);
  if(name.empty()) name=str(v["metadata"]["attributions"][0]["sourceName"]);
  if(name.empty()) name=str(v["metadata"]["attributions"][0]["source"]);
  if(name.empty() && v["game"]=="nonogram") name="WebPBN";
  if(name.empty() && v["game"]=="hashi") name="Bridges";
  return displayText(name,100);
}
constexpr size_t hashiDefinitionCap=100000,hashiProgressCap=80000;
size_t definitionCap(std::string_view game) {
  return game=="slitherlink"?maxLoopDefinitionBytes:game=="galaxies"?maxGalaxyDefinitionBytes:
      game=="link-a-pix"?maxLinkDefinitionBytes:game=="hashi"?hashiDefinitionCap:
      game=="shikaku"?maxRegionDefinitionBytes:game=="logicgrid"?96000:32000;
}
class PsramAllocator final:public ArduinoJson::Allocator {
 public:
  void* allocate(size_t size) override {return heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);}
  void* reallocate(void* ptr,size_t size) override {return heap_caps_realloc(ptr,size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);}
  void deallocate(void* ptr) override {heap_caps_free(ptr);}
};
PsramAllocator psramAllocator;
JsonDocument responseDocument(size_t cap) {
  // The A4 has external RAM. ArduinoJson otherwise allocates many small
  // blocks in internal RAM, exactly where Wi-Fi and TLS need headroom.
  return cap>=hashiProgressCap && heap_caps_get_total_size(MALLOC_CAP_SPIRAM)>0
      ?JsonDocument(&psramAllocator):JsonDocument();
}
bool decodeHashiMarks(JsonVariantConst value,size_t count,std::string& result) {
  if(!value.is<JsonArrayConst>() || value.size()>count) return false;
  result.assign(count,'.');
  for(auto item:value.as<JsonArrayConst>()) {
    if(!item["edge"].is<int>() || !item["count"].is<int>() || !item["noBridge"].is<bool>()) return false;
    int edge=item["edge"].as<int>(),n=item["count"].as<int>();bool no=item["noBridge"].as<bool>();
    if(edge<0 || static_cast<size_t>(edge)>=count || result[edge]!='.' || (no?n!=0:(n<1 || n>2))) return false;
    result[edge]=no?'x':static_cast<char>('0'+n);
  }
  return true;
}
bool decodeDefinition(JsonVariantConst v,FillDefinition& d,bool& lowMemory) {
  d.game=str(v["game"]);
  if(!supportedGame(d.game) || v["schemaVersion"]!=1 || !v["width"].is<int>() || !v["height"].is<int>()) return false;
  d.id=str(v["id"]); d.key=str(v["progressKey"]); d.width=v["width"].as<int>(); d.height=v["height"].as<int>();
  if(!identityMatches(d.id,d.key,d.game) || !validDimensions(d.width,d.height)) return false;
  if(d.logicgrid()) {if(!decodeLogigram(v,d.logigram)||!v["solution"].is<const char*>())return false;}
  else if(d.shakashaka()) {
    auto& g=d.triangles;g.width=d.width;g.height=d.height;
    auto values=v["clues"].as<JsonArrayConst>();if(values.size()!=static_cast<size_t>(d.width*d.height))return false;
    for(auto c:values){if(!c.is<int>())return false;g.clues.push_back(c.as<int>());}
    if(!g.valid()||(!v["solution"].isNull()&&!v["solution"].is<const char*>()))return false;
  } else if(d.regions()) {
    auto& g=d.region;g.width=d.width;g.height=d.height;g.fillomino=d.game=="fillomino";
    auto values=v["clues"].as<JsonArrayConst>();if(values.size()!=static_cast<size_t>(d.width*d.height))return false;
    for(auto c:values){if(!c.is<int>())return false;g.clues.push_back(c.as<int>());}
    if(!g.valid()||(!v["solution"].isNull()&&!v["solution"].is<const char*>()))return false;
  } else if(d.cellLoops()) {
    auto& g=d.cellLoop;g.width=d.width;g.height=d.height;g.yajilin=d.game=="yajilin";
    auto values=v["clues"].as<JsonArrayConst>();if(values.size()!=static_cast<size_t>(d.width*d.height))return false;
    for(auto c:values){if(!c.is<int>())return false;g.clues.push_back(c.as<int>());}
    if(!g.valid()||(!v["solution"].isNull()&&!v["solution"].is<const char*>()))return false;
  } else if(d.objects()) {
    auto& g=d.object;g.width=d.width;g.height=d.height;g.kind=objectKind(d.game);
    if(g.kind==ObjectKind::Akari) {
      auto values=v["clues"].as<JsonArrayConst>();if(values.size()!=static_cast<size_t>(d.width*d.height))return false;
      g.givens.reserve(values.size());
      for(auto n:values){if(!n.is<int>()||n.as<int>()< -2||n.as<int>()>4)return false;int c=n.as<int>();g.givens+=c==-2?'.':c==-1?'#':static_cast<char>('0'+c);}
    } else {
      auto totals=[](JsonVariantConst v,int count,int maximum,std::vector<int>& out) {
        if(!v.is<JsonArrayConst>()||v.size()!=static_cast<size_t>(count))return false;
        for(auto line:v.as<JsonArrayConst>()) {
          if(!line.is<JsonArrayConst>()||line.size()>1)return false;
          if(line.size()==0)out.push_back(-1);
          else {if(!line[0].is<int>()||line[0].as<int>()<0||line[0].as<int>()>maximum)return false;out.push_back(line[0].as<int>());}
        }return true;
      };
      g.givens=str(v["givens"]);
      if(!totals(v["rowClues"],d.height,d.width,g.rows)||!totals(v["columnClues"],d.width,d.height,g.columns))return false;
      if(g.kind==ObjectKind::Battleships) {
        auto fleet=v["fleet"].as<JsonArrayConst>();if(fleet.size()>static_cast<size_t>(std::max(d.width,d.height)))return false;
        for(auto n:fleet){if(!n.is<int>())return false;g.fleet.push_back(n.as<int>());}
      }
    }
    if(!g.valid()||(!v["solution"].isNull()&&!v["solution"].is<const char*>()))return false;
  } else if(d.shading()) {
    auto clues=v["clues"].as<JsonArrayConst>();auto& g=d.shade;
    g.width=d.width;g.height=d.height;g.kind=shadeKind(d.game);
    if(clues.size()!=static_cast<size_t>(d.width*d.height))return false;
    g.clues.reserve(clues.size());
    for(auto c:clues){if(!c.is<int>())return false;g.clues.push_back(c.as<int>());}
    if(!g.valid())return false;
    if(!v["solution"].isNull()&&!v["solution"].is<const char*>())return false;
  } else if(d.linkapix()) {
    auto clues=v["clues"].as<JsonArrayConst>();
    const int cells=d.width*d.height;
    if(clues.size()==0||clues.size()>static_cast<size_t>(cells)) return false;
    auto& g=d.link;g.width=d.width;g.height=d.height;g.clues.assign(cells,0);
    int previous=-1;
    for(auto c:clues) {
      if(!c["cell"].is<int>()||!c["length"].is<int>()||!c["color"].isNull())return false;
      int i=c["cell"].as<int>(),n=c["length"].as<int>();
      if(i<=previous||i>=cells||n<1||n>cells)return false;
      g.clues[i]=static_cast<uint16_t>(n);previous=i;
    }
    if(!g.valid())return false;
    if(!v["solution"].isNull()) {
      if(!v["solution"].is<JsonArrayConst>()||v["solution"].size()>static_cast<size_t>(cells/2))return false;
      d.solution=g.blank();
      for(auto value:v["solution"].as<JsonArrayConst>()) {
        auto array=value.as<JsonArrayConst>();if(array.size()<2||array.size()>static_cast<size_t>(cells))return false;
        LinkGraph::Path path;path.reserve(array.size());
        for(auto c:array) {
          if(!c.is<int>()||c.as<int>()<0||c.as<int>()>=cells)return false;
          path.push_back(static_cast<uint16_t>(c.as<int>()));
        }
        if(!g.appendPath(d.solution,path))return false;
      }
      if(!g.validSolution(d.solution))return false;
      if(!v["picture"].isNull()) {
        auto picture=str(v["picture"]);
        if(picture.size()!=static_cast<size_t>(cells))return false;
        for(int i=0;i<cells;++i)if(picture[i]!=(g.clues[i]==1||d.solution[i]!='.'?'#':'.'))return false;
      }
    }
  } else if(d.galaxies()) {
    auto centers=v["centers"].as<JsonArrayConst>();auto metadata=v["metadata"];
    if(centers.size()==0||centers.size()>static_cast<size_t>(d.width*d.height)||!metadata["picture"].is<bool>()) return false;
    d.galaxy.width=d.width;d.galaxy.height=d.height;d.galaxy.picture=metadata["picture"].as<bool>();d.galaxy.centers.reserve(centers.size());
    for(auto c:centers) {
      if(!c["x"].is<int>()||!c["y"].is<int>()||!c["black"].is<bool>())return false;
      d.galaxy.centers.push_back({c["x"].as<int>(),c["y"].as<int>(),c["black"].as<bool>()});
    }
  } else if(d.slitherlink()) {
    auto vertices=v["vertices"].as<JsonArrayConst>(),edges=v["edges"].as<JsonArrayConst>(),faces=v["faces"].as<JsonArrayConst>();
    if(vertices.size()<3 || vertices.size()>maxLoopVertices || edges.size()<3 || edges.size()>maxLoopEdges ||
       faces.size()==0 || faces.size()>maxLoopFaces || !v["metadata"]["faceCount"].is<int>() ||
       v["metadata"]["faceCount"].as<int>()!=static_cast<int>(faces.size())) return false;
    // PSRAM stores the wire data and JSON tree, but each face's small
    // boundary vector still uses ordinary heap. Budget the actual graph only,
    // after HTTPS has released its buffers, and keep a reserve for validation,
    // saving and the reader. Do not equate protocol cap/JSON size with RAM.
    size_t graphBytes=vertices.size()*sizeof(LoopPoint)+edges.size()*sizeof(LoopEdge)+
        faces.size()*(sizeof(LoopFace)+16);
    for(auto f:faces) {
      const auto count=f["edges"].as<JsonArrayConst>().size();
      if(count<3 || count>64)return false;
      graphBytes+=count*sizeof(uint16_t);
    }
    if(ESP.getFreeHeap()<24000+graphBytes) {lowMemory=true;return false;}
    auto& g=d.loop;g.vertices.reserve(vertices.size());g.edges.reserve(edges.size());g.faces.reserve(faces.size());
    auto coordinate=[](JsonVariantConst n){return n.is<int>() && n.as<int>()>=0 && n.as<int>()<=maxLoopCoordinate;};
    for(auto p:vertices) {
      if(!coordinate(p["x"]) || !coordinate(p["y"])) return false;
      g.vertices.push_back({p["x"].as<int>(),p["y"].as<int>()});
    }
    for(auto e:edges) {
      if(!e["first"].is<int>() || !e["second"].is<int>()) return false;
      int a=e["first"].as<int>(),b=e["second"].as<int>();
      if(a<0 || b<=a || b>=static_cast<int>(vertices.size())) return false;
      g.edges.push_back({static_cast<uint16_t>(a),static_cast<uint16_t>(b)});
    }
    for(auto f:faces) {
      if(!coordinate(f["x"]) || !coordinate(f["y"]) || (!f["clue"].isNull() && !f["clue"].is<int>())) return false;
      LoopFace face;face.x=f["x"].as<int>();face.y=f["y"].as<int>();face.clue=f["clue"].isNull()?-1:f["clue"].as<int>();
      if(!f["clue"].isNull() && face.clue<0) return false;
      auto boundary=f["edges"].as<JsonArrayConst>();if(boundary.size()<3 || boundary.size()>64) return false;
      face.edges.reserve(boundary.size());
      for(auto e:boundary) {
        if(!e.is<int>() || e.as<int>()<0 || e.as<int>()>=static_cast<int>(edges.size())) return false;
        face.edges.push_back(static_cast<uint16_t>(e.as<int>()));
      }
      g.faces.push_back(std::move(face));
    }
    d.loopTiling=str(v["metadata"]["tiling"]);
  } else if(d.hashi()) {
    auto islands=v["islands"].as<JsonArrayConst>();auto edges=v["edges"].as<JsonArrayConst>();
    if(islands.size()<2 || islands.size()>maxHashiIslands || edges.size()>maxHashiEdges) return false;
    d.clues.assign(d.width*d.height,'.');int previous=-1;
    for(auto island:islands) {
      if(!island["x"].is<int>() || !island["y"].is<int>() || !island["clue"].is<int>()) return false;
      int x=island["x"].as<int>(),y=island["y"].as<int>(),n=island["clue"].as<int>();
      if(x<0 || x>=d.width || y<0 || y>=d.height || n<1 || n>8 || x*d.height+y<=previous) return false;
      previous=x*d.height+y;d.clues[y*d.width+x]=static_cast<char>('0'+n);
    }
    auto graph=d.hashiGraph();if(graph.edges.size()!=edges.size()) return false;
    size_t i=0;
    for(auto edge:edges) {
      if(!edge["first"].is<int>() || !edge["second"].is<int>() || edge["first"].as<int>()!=graph.edges[i].first ||
          edge["second"].as<int>()!=graph.edges[i].second) return false;
      ++i;
    }
    auto solution=v["solution"].as<JsonArrayConst>();
    if(solution.size()!=edges.size()) return false;
    for(auto n:solution) {
      if(!n.is<int>() || n.as<int>()<0 || n.as<int>()>2) return false;
      d.solution+=static_cast<char>('0'+n.as<int>());
    }
  } else if(d.nonogram()) {
    if(!decodeRuns(v["rowClues"],d.height,d.width,d.rowClues) ||
       !decodeRuns(v["columnClues"],d.width,d.height,d.columnClues)) return false;
  } else {
  auto clues=v["clues"].as<JsonArrayConst>();
  if(clues.size()!=static_cast<size_t>(d.width*d.height)) return false;
  d.clues.clear(); d.clues.reserve(clues.size());
  for(JsonVariantConst c:clues) {
    if(c.isNull()) d.clues+='.';
    else if(c.is<int>() && c.as<int>()>=0 && c.as<int>()<=9) d.clues+=static_cast<char>('0'+c.as<int>());
    else return false;
  }
  }
  d.title=title(v);d.source=source(v);if(!d.hashi()&&!d.linkapix()) d.solution=str(v["solution"]);
  d.originalTitle=str(v["title"]);
  if(d.originalTitle.size()>1024) d.originalTitle.clear();
  cacheTitles(v["titleTranslations"],d);
  decodeRatings(v["metadata"],d);
  return d.valid();
}
std::string encode(JsonDocument& doc) { std::string body; serializeJson(doc,body);return body; }
}

bool PuzzleServer::request(const std::string& path,const std::string& body,size_t cap,std::string& response,
    const std::function<bool(const uint8_t*,size_t)>& consume) {
  response.clear();
  if(!config.valid()) {message="Configure the server first.";return false;}
  std::string ca;
  const char* roots=nullptr;
  if(config.origin.substr(0,8)=="https://") {
    roots=publicRoots;
    const auto caPath=std::string(libraryDir)+"/server-ca.pem";
    if(Storage.exists(caPath.c_str())) {
      if(!Storage.readFileToString("KLP",caPath,8192,ca) || !validCustomCa(ca)) {
        message="Invalid server-ca.pem on SD.";return false;
      }
      roots=ca.c_str();
    }
    if(trustedtime::trustedNow()==0) {
      trustedtime::syncNow(5000);
      if(trustedtime::trustedNow()==0) {
        message="Set the clock before HTTPS.";return false;
      }
    }
    if(ESP.getFreeHeap()<40000 || ESP.getMaxAllocHeap()<20000) {
      message="Not enough memory for HTTPS.";return false;
    }
  }
  WifiPowerSaveGuard guard;
  freeink::SecureHttpClient http;
  if(roots) http.setCACert(roots);
  // TLS uses public roots or
  // an explicit SD override. Never fall back to insecure HTTPS or redirects.
  http.setTimeout(12000);
  http.setReuse(false);
  http.setUserAgent("KoboLogicPuzzles-A4");
  if(!http.begin(config.origin+"/api/v2"+path)) {message="Invalid server address.";return false;}
  http.addHeader("Accept","application/json");
  if(!config.token.empty()) http.addHeader("Authorization","Bearer "+config.token);
  if(!body.empty()) http.addHeader("Content-Type","application/json");
  bool oversized=false,invalidStream=false,lowMemory=false;size_t received=0;
  const auto start=millis();
  const int status=http.sendRequest(body.empty()?"GET":"POST",
        reinterpret_cast<const uint8_t*>(body.data()),body.size(),
        [&](const uint8_t* bytes,size_t len) {
          if(http.getStatus()<200 || http.getStatus()>=300) return false;
          if(len>cap-received) {oversized=true;return false;}
          // Without PSRAM, retain the conservative internal-heap guard.
          // The PSRAM-backed response path uses consume and never grows this
          // ordinary string while TLS is active.
          if(cap>=hashiProgressCap && !consume &&
             ESP.getFreeHeap()<40000+3*(received+len)) {lowMemory=true;return false;}
          received+=len;
          if(consume) {if(!consume(bytes,len)) {invalidStream=true;return false;}return true;}
          response.append(reinterpret_cast<const char*>(bytes),len);return true;
        },[&]{resetTaskWatchdogIfSubscribed();return millis()-start>30000;});
  if(status==401 || status==403) message="Server rejected credentials.";
  else if(status==429) message="Rate limited. Retry later.";
  else if(status>=300 && status<400) message="Redirect refused. Use final URL.";
  else if(lowMemory) message="Not enough memory for this puzzle response.";
  else if(oversized) message="Server response too large.";
  else if(invalidStream) message="Invalid streamed response.";
  else if(status<200 || status>=300 || !http.responseComplete()) message="Request failed ("+std::to_string(status)+").";
  else return true;
  response.clear();return false;
}

bool PuzzleServer::requestJson(const std::string& path,const std::string& body,size_t cap,JsonDocument& doc,
    const char* invalidMessage) {
  DeserializationError error;
  if(doc.allocator()==&psramAllocator) {
    ResponseBuffer<PsramAllocator> buffer(psramAllocator,cap);
    bool allocationFailed=false;
    std::string unused;
    if(!request(path,body,cap,unused,[&](const uint8_t* bytes,size_t length) {
      if(buffer.append(bytes,length))return true;
      allocationFailed=true;return false;
    })) {
      if(allocationFailed)message="Not enough PSRAM for this puzzle response.";
      return false;
    }
    // request() has already destroyed the HTTP/TLS client. ArduinoJson also
    // uses the dedicated allocator, and the raw bytes are freed on return.
    error=deserializeJson(doc,buffer.data(),buffer.size());
  } else {
    std::string raw;
    if(!request(path,body,cap,raw))return false;
    error=deserializeJson(doc,raw);
  }
  if(error) {
    message=error==DeserializationError::NoMemory?"Not enough memory to decode puzzle response.":invalidMessage;
    return false;
  }
  return true;
}

bool PuzzleServer::catalog(const std::string& game,const CatalogFilters& filters,bool hideSolved,const CatalogPage& cursor,CatalogPage& result) {
  if(!filters.valid(game)) {message="Invalid catalog filters.";return false;}
  std::string path="/puzzles?game="+game+"&limit=5&unsolvedFirst=true&order="+filters.order;
  if(game=="nonogram" || game=="hashi") path+="&includeCollections=true";
  for(size_t i=0;i<filterNames.size();++i) if(!filters.value(i,game).empty())
    path+="&"+std::string(filterName(game,i))+"="+urlEncode(filters.value(i,game));
  if((game=="galaxies"||game=="logicgrid") && !filters.variant.empty()) path+="&variant="+filters.variant;
  if(!cursor.beforeId.empty())
    path+="&beforeId="+urlEncode(cursor.beforeId)+"&orderCursor="+urlEncode(cursor.orderCursor)+
          (cursor.beforeSolved?"&beforeSolved=true":"");
  std::string raw;
  if(!request(path,"",32000,raw)) return false;
  JsonDocument doc;
  message="Invalid catalog response.";
  if(deserializeJson(doc,raw) || !doc["puzzles"].is<JsonArrayConst>()) return false;
  CatalogPage next;
  bool reachedSolved=false;size_t received=0;
  std::string lastId;
  for(JsonVariantConst v:doc["puzzles"].as<JsonArrayConst>()) {
    LibrarySummary p;p.game=game;
    p.id=str(v["id"]);p.title=title(v,language);p.source=source(v);p.origin=config.origin;
    p.width=v["width"].as<int>();p.height=v["height"].as<int>();
    const auto status=str(v["status"]);p.completed=status=="solved";p.started=status=="started";
    if(str(v["game"])!=game || gameOfId(p.id)!=game || !validDimensions(p.width,p.height) || ((smallShading(game)||cellLoopGame(game)||game=="fillomino")&&(p.width<2||p.height<2||p.width>12||p.height>12)) || (game=="fillomino"&&p.width*p.height>=static_cast<int>(regionAlphabet.size())) ||
       (status!="solved" && status!="started" && status!="unstarted") || ++received>5) return false;
    if(game=="galaxies") {
      auto picture=v["metadata"]["picture"];
      if(!picture.is<bool>()) return false;
      p.galaxyPicture=picture.as<bool>();
      if(!filters.variant.empty() && p.galaxyPicture!=(filters.variant=="picture")) {message="Unexpected Galaxies variant.";return false;}
    }
    decodeRatings(v["metadata"],p);
    if(game=="slitherlink") p.loopTiling=singleRatingId(game,false,str(v["metadata"]["tiling"]));
    lastId=p.id;
    if(hideSolved && p.completed) {reachedSolved=true;continue;}
    if(reachedSolved) return false;
    next.puzzles.push_back(std::move(p));
  }
  next.beforeId=str(doc["nextBeforeId"]);next.orderCursor=str(doc["nextOrderCursor"]);
  next.beforeSolved=doc["nextBeforeSolved"].as<bool>();
  if(!next.beforeId.empty() && (!safeId(next.beforeId) || next.orderCursor.empty() ||
      next.orderCursor.size()>1024 || lastId.empty() || lastId!=next.beforeId)) return false;
  if(reachedSolved || (hideSolved && next.beforeSolved)) {next.beforeId.clear();next.orderCursor.clear();next.beforeSolved=false;}
  result=std::move(next);message=result.puzzles.empty()?"No matching puzzles.":"Select a puzzle to download.";
  return true;
}

bool PuzzleServer::sources(const std::string& game,std::vector<std::pair<std::string,std::string>>& result) {
  std::string raw;
  if(!request("/capabilities","",32000,raw)) return false;
  JsonDocument doc;
  if(deserializeJson(doc,raw) || !doc["puzzleSources"][game].is<JsonObjectConst>()) {
    message="Source list not available.";return false;
  }
  std::vector<std::pair<std::string,std::string>> next;
  JsonObjectConst advertised=doc["puzzleSources"][game].as<JsonObjectConst>();
  for(auto item:advertised) {
    std::string id=item.key().c_str(),normalized;
    if(next.size()>=100 || !normalizeFilter(FilterField::Source,id,normalized) ||
       id!=normalized || id.find(',')!=std::string::npos) continue;
    auto name=displayText(str(item.value()["name"]),100);
    next.emplace_back(id,name.empty()?id:name);
  }
  std::sort(next.begin(),next.end(),[](const auto& a,const auto& b){return a.second<b.second;});
  result=std::move(next);message=result.empty()?"No sources advertised.":"Tap sources to select.";
  return true;
}

bool PuzzleServer::queue(const std::string& game,const CatalogFilters& filters,int target,
    const std::vector<LibrarySummary>& library,std::vector<SavedBoard>& result,int& remaining) {
  if(!filters.valid(game) || target<1 || target>filters.queue) {message="Invalid queue target.";return false;}
  JsonDocument req;req["game"]=game;req["targetCount"]=target;req["order"]=filters.order;
  if(game=="nonogram" || game=="hashi") req["includeCollections"]=true;
  for(size_t i=0;i<filterNames.size();++i) if(!filters.value(i,game).empty()) req[filterName(game,i)]=filters.value(i,game);
  if((game=="galaxies"||game=="logicgrid") && !filters.variant.empty()) req["variant"]=filters.variant;
  auto cached=req["cachedUnstartedPuzzleIds"].to<JsonArray>();
  auto excluded=req["excludedPuzzleIds"].to<JsonArray>();
  for(const auto& item:library) {
    if(gameOfId(item.id)!=game) continue;
    if(item.readable && item.origin==config.origin && !item.started && !item.completed && !item.dirty && !item.conflict) cached.add(item.id);
    else excluded.add(item.id);
  }
  std::vector<SavedBoard> next;
  {
    const size_t cap=definitionCap(game);
    auto doc=responseDocument(cap);
    if(!requestJson("/offline-queue",encode(req),cap,doc,"Invalid offline queue response."))return false;
    if(!doc["puzzles"].is<JsonArrayConst>() ||
       !doc["remaining"].is<int>() || doc["remaining"].as<int>()<0 ||
       doc["remaining"].as<int>()>target || doc["puzzles"].size()>static_cast<size_t>(target)) {
      message="Invalid offline queue response.";return false;
    }
    remaining=doc["remaining"].as<int>();
    for(auto v:doc["puzzles"].as<JsonArrayConst>()) {
      SavedBoard b;b.origin=config.origin;
      bool lowMemory=false;
      if(!decodeDefinition(v,b.definition,lowMemory) || b.definition.game!=game ||
         (game=="galaxies"&&!filters.variant.empty()&&b.definition.galaxy.picture!=(filters.variant=="picture")) || (game=="logicgrid"&&!filters.variant.empty()&&b.definition.logigram.language!=filters.variant)) {
        message=lowMemory?"Not enough memory for puzzle geometry.":"Invalid queue puzzle.";return false;
      }
      b.marks=blankMarks(b.definition);
      next.push_back(std::move(b));
    }
  }
  // Another device may have started a board since the queue request.
  for(auto& b:next) {
    RemoteProgress remote;
    if(!readProgress(b,remote) || !applyPull(b,remote) || !b.valid()) return false;
  }
  result=std::move(next);return true;
}

bool PuzzleServer::refreshMetadata(const std::vector<std::string>& ids) {
  if(ids.empty() || ids.size()>5) return false;
  JsonDocument req;
  for(const auto& id:ids) {
    SavedBoard b;
    if(!loadBoard(id,b) || b.origin!=config.origin) return false;
    const auto& fingerprint=b.definition.metadataFingerprint;
    req["versions"][id]=b.definition.titlesCached && fingerprint.size()==64 && fingerprint.find_first_not_of("0123456789abcdef")==std::string::npos?fingerprint:"";
  }
  std::string raw;
  if(!request("/puzzles/metadata",encode(req),24000,raw)) return false;
  JsonDocument doc;
  if(deserializeJson(doc,raw) || !doc["records"].is<JsonObjectConst>() || doc["records"].size()!=ids.size()) return false;
  for(const auto& id:ids) {
    SavedBoard b;
    if(!loadBoard(id,b) || b.origin!=config.origin) return false;
    auto& d=b.definition;
    JsonVariantConst record=doc["records"][id];
    auto status=str(record["status"]),fingerprint=str(record["fingerprint"]);
    if(status=="missing") continue; // Removed upstream; leave local copy intact.
    if(status=="unchanged") {
      if(fingerprint.empty() || fingerprint!=d.metadataFingerprint) return false;
      continue;
    }
    if(status!="changed" || fingerprint.size()!=64 ||
       fingerprint.find_first_not_of("0123456789abcdef")!=std::string::npos ||
       !record["metadata"].is<JsonObjectConst>()) return false;
    auto metadata=record["metadata"];
    auto original=str(metadata["titleTranslations"]["original"]);
    // Legacy phase 3 stored only the displayed title. Match it only if it
    // really is the original; don't guess the original of a translated title.
    if(d.originalTitle.empty() && original==d.title && original.size()<=1024) d.originalTitle=original;
    if(!d.originalTitle.empty()) {
      auto translated=original==d.originalTitle?displayText(str(metadata["titleTranslations"]["values"]["en"])):"";
      d.title=translated.empty()?displayText(d.originalTitle):translated;
      cacheTitles(metadata["titleTranslations"],d);
    }
    decodeRatings(metadata,d);
    d.titlesCached=true;
    d.metadataFingerprint=fingerprint;
    if(!saveBoard(b)) return false;
  }
  return true;
}

// Stream the small index entries, not the whole JSON response. A large
// server catalog/history cannot exhaust the device's heap.
bool PuzzleServer::progressIndex(const std::function<void(const IndexEntry&)>& visit) {
  constexpr std::string_view prefix=R"({"boards":[)";
  size_t matched=0;
  enum class State { Prefix, First, Object, Separator, Next, Close, Done };
  State state=State::Prefix;
  bool quoted=false,escaped=false;
  std::string row;row.reserve(512);
  auto consume=[&](const uint8_t* bytes,size_t length) {
    for(size_t i=0;i<length;++i) {
      char c=static_cast<char>(bytes[i]);
      const bool space=c==' ' || c=='\r' || c=='\n' || c=='\t';
      if(state==State::Object) {
        if(row.size()>=512) return false;
        row+=c;
        if(quoted) {
          if(escaped) escaped=false;
          else if(c=='\\') escaped=true;
          else if(c=='"') quoted=false;
        } else if(c=='"') quoted=true;
        else if(c=='{' || c=='[') return false;
        else if(c=='}') {
          JsonDocument doc;
          if(deserializeJson(doc,row) || !doc.is<JsonObjectConst>()) return false;
          IndexEntry entry{str(doc["puzzleId"]),str(doc["progressKey"]),str(doc["revision"])};
          if(entry.id.empty() || entry.key.empty() || entry.revision.empty() || !validRevision(entry.revision)) return false;
          if(safeId(entry.id)) {
            if(!identityMatches(entry.id,entry.key,gameOfId(entry.id))) return false;
            visit(entry);
          }
          state=State::Separator;row.clear();
        }
      } else if(!space) {
        switch(state) {
          case State::Prefix:
            if(c!=prefix[matched++]) return false;
            if(matched==prefix.size()) state=State::First;
            break;
          case State::First:case State::Next:
            if(c=='{' ) {row="{";state=State::Object;}
            else if(c==']' && state==State::First) state=State::Close;
            else return false;
            break;
          case State::Separator:
            if(c==',') state=State::Next;
            else if(c==']') state=State::Close;
            else return false;
            break;
          case State::Close:
            if(c!='}') return false;
            state=State::Done;break;
          default:return false;
        }
      }
    }
    return true;
  };
  std::string unused;
  if(!request("/progress","",4*1024*1024,unused,consume)) return false;
  if(state!=State::Done) {message="Incomplete progress index.";return false;}
  return true;
}

bool PuzzleServer::hasStartedProgress(const IndexEntry& entry,bool& started) {
  started=false;
  JsonDocument req;req["boards"][0]["puzzleId"]=entry.id;
  const size_t cap=gameOfId(entry.id)=="hashi"?hashiProgressCap:gameOfId(entry.id)=="shikaku"?maxRegionMarks+2000:16000;
  auto doc=responseDocument(cap);
  if(!requestJson("/progress/read",encode(req),cap,doc,"Invalid restore response."))return false;
  if(!doc["boards"].is<JsonArrayConst>() || doc["boards"].size()!=1) {
    message="Invalid restore response.";return false;
  }
  auto row=doc["boards"][0];auto p=row["progress"];
  if(str(row["puzzleId"])!=entry.id || str(row["progressKey"])!=entry.key) return false;
  if(p.isNull()) return true;
  if(str(p["puzzleId"])!=entry.id || p["schemaVersion"]!=1 || !p["completed"].is<bool>() ||
     str(p["revision"]).empty() || !validRevision(str(p["revision"]))) return false;
  if(gameOfId(entry.id)=="hashi") {
    std::string marks;
    if(!decodeHashiMarks(p["marks"],maxHashiEdges,marks)) return false;
    started=!p["completed"].as<bool>() && marks.find_first_not_of('.')!=std::string::npos;
    return true;
  }
  if(!p["marks"].is<const char*>()) return false;
  auto marks=str(p["marks"]);
  if(gameOfId(entry.id)=="logicgrid") {
    if(marks.empty()||marks.size()>1992||marks.find_first_not_of(".+x01")!=std::string::npos)return false;
    started=!p["completed"].as<bool>()&&marks.find_first_of("+x1")!=std::string::npos;return true;
  }
  if(gameOfId(entry.id)=="shakashaka") {
    if(marks.empty()||marks.size()>maxGridSide*maxGridSide||marks.find_first_not_of(triangleMarks)!=std::string::npos)return false;
    started=!p["completed"].as<bool>()&&marks.find_first_not_of('.')!=std::string::npos;return true;
  }
  if(gameOfId(entry.id)=="shikaku") {
    if(marks.size()>maxRegionMarks||marks.find_first_not_of("0123456789,;")!=std::string::npos)return false;
    started=!p["completed"].as<bool>()&&!marks.empty();return true;
  }
  // Fillomino includes givens in its blank marks. Download the definition
  // to distinguish actual started progress from the initial givens.
  if(gameOfId(entry.id)=="fillomino") {
    if(marks.empty()||marks.size()>=regionAlphabet.size()||marks.find_first_not_of(regionAlphabet)!=std::string::npos)return false;
    started=!p["completed"].as<bool>()&&marks.find_first_not_of('.')!=std::string::npos;return true;
  }
  if(marks.empty() && gameOfId(entry.id)=="galaxies") return true;
  if(marks.empty() || marks.find_first_not_of(gameOfId(entry.id)=="yajilin"?"123456789abcdefx.#":(gameOfId(entry.id)=="link-a-pix"||gameOfId(entry.id)=="masyu")?"123456789abcdefx.":"#x.")!=std::string::npos) return false;
  started=!p["completed"].as<bool>() && marks.size()<=(gameOfId(entry.id)=="slitherlink"?maxLoopEdges:gameOfId(entry.id)=="galaxies"?maxGalaxyEdges:static_cast<size_t>(maxGridSide*maxGridSide)) &&
    marks.find_first_not_of('.')!=std::string::npos;
  return true;
}

bool PuzzleServer::readProgress(const SavedBoard& b,RemoteProgress& result) {
  JsonDocument req; req["boards"][0]["puzzleId"]=b.definition.id;
  const size_t cap=b.definition.hashi()?hashiProgressCap:b.definition.game=="shikaku"?maxRegionMarks+2000:12000;
  auto doc=responseDocument(cap);
  if(!requestJson("/progress/read",encode(req),cap,doc,"Invalid progress response."))return false;
  message="Invalid progress response.";
  if(!doc["boards"].is<JsonArrayConst>() || doc["boards"].size()!=1) return false;
  auto row=doc["boards"][0];
  if(str(row["puzzleId"])!=b.definition.id || str(row["progressKey"])!=b.definition.key) {
    message="Puzzle layout changed. Local copy kept.";return false;
  }
  RemoteProgress r;
  auto p=row["progress"];
  if(!p.isNull()) {
    r.exists=true;r.marks=str(p["marks"]);r.revision=str(p["revision"]);
    if(!b.definition.hashi() && !p["marks"].is<const char*>()) return false;
    if(b.definition.hashi() && !decodeHashiMarks(p["marks"],b.definition.hashiGraph().edges.size(),r.marks)) return false;
    if(str(p["puzzleId"])!=b.definition.id || p["schemaVersion"]!=1 || !p["completed"].is<bool>() ||
        r.revision.empty() || !validRevision(r.revision) ||
        !validBoardMarks(b.definition,r.marks,p["completed"].as<bool>())) return false;
    r.completed=p["completed"].as<bool>();

  }
  result=std::move(r);return true;
}

bool PuzzleServer::download(const std::string& id,SavedBoard& result) {
  if(!safeId(id)) {message="Invalid puzzle ID.";return false;}
  SavedBoard next; next.origin=config.origin;
  {
    const size_t cap=definitionCap(gameOfId(id));
    auto doc=responseDocument(cap);
    if(!requestJson("/puzzles/"+id+"?includeSolution=true","",cap,doc,"Unsupported or invalid puzzle."))return false;
    bool lowMemory=false;
    if(!decodeDefinition(doc.as<JsonVariantConst>(),next.definition,lowMemory) || next.definition.id!=id) {
      message=lowMemory?"Not enough memory for puzzle geometry.":"Unsupported or invalid puzzle.";return false;
    }
  }
  next.marks=blankMarks(next.definition);
  RemoteProgress remote;
  if(!readProgress(next,remote) || !applyPull(next,remote) || !next.valid()) return false;
  result=std::move(next); message="Downloaded for offline play.";return true;
}

bool PuzzleServer::upload(SavedBoard& b,const std::string& baseRevision) {
  if(b.definition.hashi()) {
    size_t decided=0;for(char m:b.marks) decided+=m!='.';
    if(ESP.getFreeHeap()<40000+120*decided) {message="Not enough memory for progress upload. Local copy kept.";return false;}
  }
  JsonDocument req;req["schemaVersion"]=1;
  auto row=req["boards"].to<JsonArray>().add<JsonObject>();
  row["puzzleId"]=b.definition.id;row["completed"]=b.completed;
  if(b.definition.hashi()) {
    auto marks=row["marks"].to<JsonArray>();
    for(size_t i=0;i<b.marks.size();++i) if(b.marks[i]!='.') {
      auto m=marks.add<JsonObject>();m["edge"]=i;m["count"]=bridges(b.marks[i]);m["noBridge"]=b.marks[i]=='x';
    }
  } else row["marks"]=b.marks;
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
