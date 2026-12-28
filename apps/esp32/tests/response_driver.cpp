// Exercise the real PuzzleServer implementation and pinned ArduinoJson with
// a scripted HTTPS transport and separately budgeted internal/external RAM.
#include "../overlay/PuzzleServer.h"
#include "../overlay/ResponseBuffer.h"
#include "response_stubs/esp_heap_caps.h"
#include "response_stubs/SecureHttpClient.h"
#include <cassert>
#include <iostream>
#include <set>

namespace klp {
// This test never touches the SD library or Nonogram decoder.
bool loadBoard(const std::string&,SavedBoard&){return false;}
bool saveBoard(const SavedBoard&){return false;}
bool decodeRuns(JsonVariantConst,int,int,std::vector<Runs>&){return false;}
}
namespace {
using namespace klp;
const std::string id="slitherlink-"+std::string(64,'a'),key="slitherlink:"+std::string(64,'b');
// Synthetic 8x8 irregular pentagon grid: alternate split vertical sides,
// sharing every interior edge. This tests the same geometry-heavy wire format
// as Cairo, without relying on a particular publisher puzzle or live server.
std::string pentagonResponse(int side=8){
  using P=std::pair<int,int>;
  using E=std::pair<int,int>;
  std::set<P> points;
  std::vector<std::vector<P>> polygons;
  for(int x=0;x<side;++x)for(int y=0;y<side;++y){
    std::vector<P> f={{2*x,2*y},{2*x+2,2*y}};
    if(x%2==0)f.emplace_back(2*x+2,2*y+1);
    f.emplace_back(2*x+2,2*y+2);f.emplace_back(2*x,2*y+2);
    if(x%2!=0)f.emplace_back(2*x,2*y+1);
    points.insert(f.begin(),f.end());polygons.push_back(std::move(f));
  }
  std::map<P,int> vertices;std::set<E> edges;std::vector<std::vector<E>> boundaries;
  JsonDocument doc;
  doc["game"]="slitherlink";doc["schemaVersion"]=1;doc["id"]=id;doc["progressKey"]=key;
  doc["title"]="Pentagon fixture";doc["width"]=side;doc["height"]=side;
  doc["metadata"]["sourceName"]="Fixture";doc["metadata"]["tiling"]="cairo";
  doc["metadata"]["faceCount"]=side*side;doc["metadata"]["difficulty"]="easy";
  doc["metadata"]["solvability"]="basic_logic";
  auto vv=doc["vertices"].to<JsonArray>();
  for(const auto& p:points){vertices[p]=static_cast<int>(vertices.size());auto v=vv.add<JsonObject>();v["x"]=p.first;v["y"]=p.second;}
  for(const auto& f:polygons){
    std::vector<E> boundary;
    for(size_t i=0;i<f.size();++i){int a=vertices.at(f[i]),b=vertices.at(f[(i+1)%f.size()]);if(a>b)std::swap(a,b);boundary.emplace_back(a,b);edges.emplace(a,b);}
    boundaries.push_back(std::move(boundary));
  }
  std::map<E,int> indices;auto ee=doc["edges"].to<JsonArray>();
  for(const auto& e:edges){indices[e]=static_cast<int>(indices.size());auto v=ee.add<JsonObject>();v["first"]=e.first;v["second"]=e.second;}
  auto ff=doc["faces"].to<JsonArray>();
  for(size_t i=0;i<boundaries.size();++i){
    auto f=ff.add<JsonObject>();f["x"]=2*static_cast<int>(i/side)+1;f["y"]=2*static_cast<int>(i%side)+1;
    f["clue"]=nullptr;std::vector<int> numbers;
    for(const auto& e:boundaries[i])numbers.push_back(indices.at(e));
    std::sort(numbers.begin(),numbers.end());auto b=f["edges"].to<JsonArray>();for(auto n:numbers)b.add(n);
  }
  std::string raw;serializeJson(doc,raw);return raw;
}
std::string progressResponse(){return "{\"boards\":[{\"puzzleId\":\""+id+"\",\"progressKey\":\""+key+"\",\"progress\":null}]}";}
void clean(){assert(mock::allocations.empty()&&mock::psramUsed==0&&!mock::tlsActive&&mock::replies.empty());}
}
int main(){
  using namespace klp;
  PuzzleServer server({"https://puzzles.example.test",std::string(64,'a')});
  const auto raw=pentagonResponse();assert(raw.size()>8000&&raw.size()<maxLoopDefinitionBytes);
  // 26 KB free during TLS: the old 40 KB + 3*received guard rejected even
  // the first chunk. On close the internal heap recovers; PSRAM owns both
  // the full response and the parser allocations.
  SavedBoard board;
  mock::replies={{raw},{progressResponse()}};
  assert(server.download(id,board));assert(board.valid()&&board.definition.loop.faces.size()==64);
  assert(board.definition.loop.faces.front().edges.size()==5&&board.definition.namedSolvability=="basic_logic");clean();
  CatalogFilters filters;filters.queue=1;std::vector<SavedBoard> queue;int remaining=-1;
  mock::replies={{"{\"remaining\":0,\"puzzles\":["+raw+"]}"},{progressResponse()}};
  assert(server.queue("slitherlink",filters,1,{},queue,remaining)&&queue.size()==1&&remaining==0);clean();
  // PSRAM missing: the former bounded fallback stays active.
  mock::psramPresent=false;mock::replies={{raw}};
  assert(!server.download(id,board)&&server.message=="Not enough memory for this puzzle response.");clean();
  mock::psramPresent=true;
  // Initial and subsequent allocation failures must not abort or leak.
  for(size_t limit:{size_t(0),size_t(4096),size_t(16384)}){
    mock::psramLimit=limit;mock::replies={{raw}};
    assert(!server.download(id,board));
    assert(server.message.find("memory")!=std::string::npos||server.message.find("PSRAM")!=std::string::npos);clean();
    assert(board.valid()&&board.definition.id==id);
  }
  mock::psramLimit=8*1024*1024;
  // Protocol limits and truncated/invalid replies remain enforced.
  mock::replies={{std::string(maxLoopDefinitionBytes+1,'x')}};
  assert(!server.download(id,board)&&server.message=="Server response too large.");clean();
  mock::replies={{raw,200,false}};assert(!server.download(id,board));clean();
  mock::replies={{"{invalid"}};assert(!server.download(id,board));clean();
  mock::replies={{"unauthorized",401}};assert(!server.download(id,board)&&server.message=="Server rejected credentials.");clean();
  // Still protect the real geometry allocations after TLS closes: a large
  // graph can exceed the remaining internal heap even with ample PSRAM.
  mock::internalFree=41000;
  mock::replies={{pentagonResponse(24)}};
  assert(!server.download(id,board)&&server.message=="Not enough memory for puzzle geometry.");clean();
  mock::replies={{raw},{progressResponse()}};assert(server.download(id,board));clean();
  mock::internalFree=39000;
  assert(!server.download(id,board)&&server.message=="Not enough memory for HTTPS.");clean();
  std::cout<<"PSRAM puzzle HTTPS download/queue and memory failure tests passed\n";
}
