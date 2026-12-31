#include "KlpWebSettings.h"
#include "LibraryStore.h"
#include "FtpConfig.h"
#include "PuzzleServer.h"
#include <ArduinoJson.h>
#include <HalStorage.h>

namespace klp {
namespace {
constexpr char page[] PROGMEM=R"KLP(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Logic Puzzles settings</title><link rel="stylesheet" href="/assets/web.css">
<style>[hidden]{display:none!important}main{max-width:760px;margin:auto;padding:16px}label{display:block;margin:12px 0}input:not([type=checkbox]),select{display:block;width:100%;box-sizing:border-box;padding:9px;margin-top:4px}button{padding:10px 16px;margin:6px 0}fieldset{border:0;padding:0}small{display:block;margin:4px 0 12px}.card{margin:12px 0}#status{position:sticky;bottom:0;background:var(--card-bg,#fff);padding:10px}a{margin-right:12px}</style>
</head><body class="web-ui"><main>
<nav><a href="/">Device</a><a href="/settings">Reader settings</a></nav><h1>Logic Puzzles</h1>
<small>Use only on a trusted joined Wi-Fi network. Anyone on that network with access to this page can change settings; this connection is not encrypted.</small>
<div id="forms" hidden>
<section class="card"><h2>Puzzle server</h2><form id="server">
<label>Server URL<input name="origin" type="url" required maxlength="200" placeholder="https://puzzles.example.net"></label>
<p id="token-state"></p><label>New device token (leave blank to retain)<input name="token" type="password" maxlength="64" autocomplete="new-password"></label>
<label><input name="clearToken" type="checkbox"> Clear stored token</label>
<small>Changing the URL removes the old token unless you enter a replacement. Tokens require HTTPS.</small><button>Save server</button></form></section>
<section class="card"><h2>FTP browser</h2><form id="ftp">
<label>FTP host<input name="host" maxlength="200" placeholder="192.168.1.4"></label>
<label>Port<input name="port" type="number" min="1" max="65535" required></label>
<label>Username<input name="user" maxlength="128" required></label>
<p id="ftp-password-state"></p>
<label>New FTP password (leave blank to retain)<input name="password" maxlength="256" type="password" autocomplete="new-password"></label>
<label><input name="clearPassword" type="checkbox"> Clear stored password</label>
<small>Plain FTP, trusted Wi-Fi only. The A4 connects to this server to browse and download books.</small>
<button>Save FTP settings</button></form></section>
<section class="card"><h2>Library</h2><form id="library">
<label><input name="hideSolved" type="checkbox"> Hide solved puzzles</label>
<label><input name="removeSyncedSolved" type="checkbox"> Remove solved downloads after sync</label>
<small>Only removes puzzles with confirmed solved progress on the configured server. Local checkpoints and views are also removed; server progress is retained.</small>
<label><input name="edgeGesturesInPuzzles" type="checkbox"> Enable edge gestures in puzzles (reserve side margins)</label>
<fieldset><legend>Visible puzzle types</legend><div id="visible-games"></div><small>Hidden puzzles remain on the device and continue to sync progress.</small></fieldset>
<label>Puzzle title language<input name="titleLanguage" maxlength="16" required placeholder="en, nl, original"></label><button>Save library settings</button></form></section>
<section class="card"><h2>Game options</h2><form id="assists">
<label>Nonogram auto fill trivial lines<select name="nonogramAutoTrivial"><option value="off">Off</option><option value="start">At puzzle start</option><option value="every_move">After every move</option></select></label>
<label><input name="nonogramNumbers" type="checkbox"> Nonogram row and column numbers</label>
<label><input name="fillAutoZeros" type="checkbox"> Fill-a-Pix cross zeros</label>
<label><input name="fillAutoMax" type="checkbox"> Fill-a-Pix fill maximum clues</label>
<label><input name="fillAutoMatched" type="checkbox"> Fill-a-Pix cross satisfied clues</label>
<label><input name="logicgridAutoExclude" type="checkbox"> Logic Grid: exclude alternatives after a match</label>
<label><input name="logicgridAutoLast" type="checkbox"> Logic Grid: confirm last possibility</label>
<label><input name="logicgridAutoPropagate" type="checkbox"> Logic Grid: propagate known relations</label>
<button>Save grid options</button></form><form id="guides"><label><input name="hashiGuides" type="checkbox"> Hashi candidate guides</label><button>Save Hashi options</button></form></section>
<section class="card"><h2>Catalog filters and offline queue</h2>
<label>Game<select id="game"></select></label><p id="filter-help"></p><form id="filters">
<label>Width<input name="width" maxlength="512" placeholder="Any, e.g. 10,20-30"></label>
<label>Height<input name="height" maxlength="512" placeholder="Any"></label>
<label id="difficulty-label">Difficulty<input name="difficulty" maxlength="512" placeholder="Any"></label>
<div id="difficulty-options"></div>
<label id="solvability-label"><span id="solvability-title">Solvability</span><input name="solvability" type="hidden"></label>
<div id="solvability-options"></div>
<label>Sources<input name="sources" type="hidden"></label>
<div id="source-options"></div><small id="source-status"></small><button type="button" id="refresh-sources">Refresh sources</button>
<label>Order<select name="order"><option value="newest">Newest first</option><option value="oldest">Oldest first</option><option value="random">Random</option><option value="balanced">Balanced random</option></select></label>
<label id="variant-label" hidden>Galaxies variant<select name="variant"><option value="">Any</option><option value="picture">Picture only</option><option value="classic">Classic only</option></select></label>
<label>Offline queue (0–20)<input name="queue" type="number" min="0" max="20" required></label>
<button>Save filters for this game</button></form></section></div>
<p id="status" role="status" aria-live="polite"></p></main>
<script>
const $=id=>document.getElementById(id), games={'fill-a-pix':'Fill-a-Pix',nonogram:'Nonogram',hashi:'Hashi',slitherlink:'Slitherlink',galaxies:'Galaxies','link-a-pix':'Link-a-Pix',nurikabe:'Nurikabe',tapa:'Tapa',heyawake:'Heyawake',tents:'Tents',battleships:'Battleships',akari:'Akari',masyu:'Masyu',yajilin:'Yajilin',shikaku:'Shikaku',fillomino:'Fillomino',shakashaka:'Shakashaka',logicgrid:'Logic Grid'};
for(const [id,name] of Object.entries(games)) {
 $('game').add(new Option(name,id));
 const label=document.createElement('label'), box=document.createElement('input');box.type='checkbox';box.value=id;
 label.append(box,' '+name);$('visible-games').append(label);
}
let busy=false;
function status(s){$('status').textContent=s;}
async function call(section,data,game=''){
 const query=new URLSearchParams({section,game});
 const res=await fetch('/api/klp?'+query,{method:data?'POST':'GET',cache:'no-store',headers:{'X-KLP-Request':'1','Content-Type':'application/json'},body:data?JSON.stringify(data):undefined});
 if(!res.ok)throw Error(await res.text());return res.json();
}
function fill(id,data){const f=$(id);for(const [key,value] of Object.entries(data)){const el=f.elements.namedItem(key);if(!el)continue;if(el.type==='checkbox')el.checked=!!value;else el.value=value;}if(id==='library'){for(const box of $('visible-games').querySelectorAll('input'))box.checked=!(data.hiddenGames||[]).includes(box.value);}if(id==='server'){$('token-state').textContent=data.hasToken?'A device token is configured.':'No device token configured.';f.elements.token.value='';f.elements.clearToken.checked=false;}if(id==='ftp'){$('ftp-password-state').textContent=data.hasPassword?'An FTP password is configured.':'No FTP password configured.';f.elements.password.value='';f.elements.clearPassword.checked=false;}}
function read(id){const data={};for(const e of $(id).elements){if(e.name){data[e.name]=e.type==='checkbox'?e.checked:e.type==='number'?Number(e.value):e.value;}}if(id==='library')data.hiddenGames=[...$('visible-games').querySelectorAll('input:not(:checked)')].map(e=>e.value);return data;}
function namedChoices(container, field, options, enabled=true){
 const root=$(container), input=$('filters').elements[field];root.replaceChildren();
 const selected=new Set(input.value.split(',').filter(Boolean));
 const listed=new Set(options.map(o=>o.id));
 for(const id of selected)if(!listed.has(id))options.push({id,label:'Previously selected (unavailable)'});
 for(const option of options){
  const label=document.createElement('label'), box=document.createElement('input');
  box.type='checkbox';box.value=option.id;box.checked=selected.has(option.id);box.disabled=!enabled;
  box.onchange=()=>{input.value=[...root.querySelectorAll('input:checked')].map(e=>e.value).join(',');};
  label.append(box,' '+option.label);root.append(label);
 }
}
async function loadSources(){
 const g=$('game').value;
 try{const d=await call('sources',null,g);namedChoices('source-options','sources',d.options);$('source-status').textContent=d.options.length?'No selection means any source.':'No sources advertised.';}
 catch(e){namedChoices('source-options','sources',[],false);$('source-status').textContent='Source list unavailable; existing selections retained.';}
}
async function loadFilters(){
 const g=$('game').value,d=await call('filters',null,g);
 fill('filters',d);
 $('difficulty-label').hidden=g==='fill-a-pix';
 $('filters').elements.difficulty.type=g==='nonogram'?'text':'hidden';
 $('solvability-label').hidden=g==='fill-a-pix';
 $('variant-label').hidden=g!=='galaxies';
 $('solvability-title').textContent=g==='slitherlink'?'Tiling':'Solvability';
 $('filter-help').textContent=g==='nonogram'?'Difficulty 1–5 (quarter steps). No selection means any.':'No selection means any.';
 namedChoices('difficulty-options','difficulty',d.difficultyOptions);
 namedChoices('solvability-options','solvability',d.solvabilityOptions);
 $('difficulty-options').hidden=g==='nonogram'||g==='fill-a-pix';
 $('solvability-options').hidden=g==='fill-a-pix';
 await loadSources();
}
async function run(fn){if(busy)return;busy=true;const controls=[...document.querySelectorAll('button,#game')];controls.forEach(e=>e.disabled=true);try{await fn();}catch(e){status(e.message||'Request failed');}finally{busy=false;controls.forEach(e=>e.disabled=false);}}
run(async()=>{for(const id of ['server','ftp','library','assists','guides'])fill(id,await call(id));await loadFilters();$('forms').hidden=false;status('Connected.');});
$('game').onchange=()=>run(async()=>{$('filters').hidden=true;await loadFilters();$('filters').hidden=false;status('Filters loaded.');});
$('refresh-sources').onclick=()=>run(loadSources);
for(const id of ['server','ftp','library','assists','guides','filters'])$(id).onsubmit=e=>{e.preventDefault();run(async()=>{const game=id==='filters'?$('game').value:'';const data=read(id);const saved=await call(id,data,game);fill(id,saved);status('Saved on the A4.');});};
</script></body></html>)KLP";
std::string value(JsonVariantConst v){const char* s=v.as<const char*>();return s?s:"";}
void send(WebServer& s,const JsonDocument& doc){
  if(doc.overflowed()){s.send(503,"text/plain","Not enough memory");return;}
  String raw;serializeJson(doc,raw);s.send(200,"application/json",raw);
}
bool fields(JsonDocument& doc,const char* const* names,size_t count){
  for(size_t i=0;i<count;++i)if(!doc[names[i]].is<const char*>())return false;
  return true;
}
bool flag(JsonDocument& doc,const char* key){return doc[key].is<bool>();}
constexpr const char* filterKeys[]={"width","height","difficulty","solvability","sources"};
constexpr const char* assistFlags[]={"fillAutoZeros","fillAutoMax","fillAutoMatched","nonogramNumbers"};
const std::string guidesPath=std::string(libraryDir)+"/hashi-guides";
}
void webSettingsPage(WebServer& server,const WebSession& session){
  if(!session.allowsHost(server.header("Host").c_str())){server.send(403,"text/plain","Open the device IP address on trusted Wi-Fi");return;}
  server.sendHeader("Cache-Control","no-store");server.sendHeader("X-Content-Type-Options","nosniff");
  server.send_P(200,"text/html",page,sizeof(page)-1);
}
void webSettingsApi(WebServer& s,const WebSession& session,bool save){
  s.sendHeader("Cache-Control","no-store");
  if(!session.authorize(s.header("Host").c_str(),s.header("X-KLP-Request").c_str())){s.send(403,"text/plain","Open puzzle settings via the device IP on trusted Wi-Fi");return;}
  const std::string section=s.arg("section").c_str(),game=s.arg("game").c_str();
  JsonDocument input,out;
  const auto invalid=[&](){s.send(400,"text/plain","Invalid setting or filter value");};
  const auto failure=[&](){s.send(500,"text/plain","Settings could not be read or saved; existing files retained where possible");};
  if(save){
    const String raw=s.arg("plain");
    if(raw.length()==0||raw.length()>4096||deserializeJson(input,raw)||!input.is<JsonObject>()){invalid();return;}
  }
  if(section=="server"){
    ServerConfig config;if(!loadConfig(config)){failure();return;}
    if(save){
      const char* keys[]={"origin","token"};
      if(!fields(input,keys,2)||!flag(input,"clearToken")){invalid();return;}
      std::string origin=trim(value(input["origin"])),token=value(input["token"]);
      while(!origin.empty()&&origin.back()=='/')origin.pop_back();
      if(input["clearToken"].as<bool>()&&!token.empty()){invalid();return;}
      ServerConfig next{origin,token.empty()&&origin==config.origin&&!input["clearToken"].as<bool>()?config.token:token};
      if(!next.valid()){invalid();return;}if(!saveConfig(next)){failure();return;}config=std::move(next);
    }
    out["origin"]=config.origin;out["hasToken"]=!config.token.empty();
  } else if(section=="ftp"){
    FtpConfig config;if(!loadFtpConfig(config)){failure();return;}
    if(save){
      const char* keys[]={"host","user","password"};
      if(!fields(input,keys,3)||!flag(input,"clearPassword")||!input["port"].is<int>()){invalid();return;}
      auto password=value(input["password"]);
      if(input["clearPassword"].as<bool>()&&!password.empty()){invalid();return;}
      FtpConfig next{trim(value(input["host"])),value(input["user"]),password,input["port"].as<int>()};
      if(password.empty()&&!input["clearPassword"].as<bool>()&&next.host==config.host&&next.port==config.port&&next.user==config.user)
        next.password=config.password;
      if(!next.valid()){invalid();return;}if(!saveFtpConfig(next)){failure();return;}config=std::move(next);
    }
    out["host"]=config.host;out["port"]=config.port;out["user"]=config.user;out["hasPassword"]=!config.password.empty();
  } else if(section=="sources"){
    if(save||!supportedGame(game)){invalid();return;}
    ServerConfig config;if(!loadConfig(config)){failure();return;}
    PuzzleServer client(config);
    std::vector<std::pair<std::string,std::string>> options;
    if(!client.sources(game,options)){s.send(503,"text/plain","Source list unavailable");return;}
    auto list=out["options"].to<JsonArray>();
    for(const auto& option:options){auto entry=list.add<JsonObject>();entry["id"]=option.first;entry["label"]=option.second;}
  } else if(section=="library"||section=="filters"){
    Preferences prefs;if(!loadPreferences(prefs)){failure();return;}
    if(section=="library"){
      if(save){
        if(!flag(input,"hideSolved")||!flag(input,"removeSyncedSolved")||(!input["edgeGesturesInPuzzles"].isUnbound()&&!flag(input,"edgeGesturesInPuzzles"))||!input["titleLanguage"].is<const char*>()){invalid();return;}
        if(!input["hiddenGames"].is<JsonArrayConst>()){invalid();return;}
        prefs.hiddenGames={};
        for(auto item:input["hiddenGames"].as<JsonArrayConst>())
          if(!item.is<const char*>()||!prefs.setHidden(value(item),true)){invalid();return;}
        if(input["edgeGesturesInPuzzles"].is<bool>())prefs.edgeGesturesInPuzzles=input["edgeGesturesInPuzzles"].as<bool>();
        prefs.hideSolved=input["hideSolved"].as<bool>();prefs.removeSyncedSolved=input["removeSyncedSolved"].as<bool>();prefs.titleLanguage=trim(value(input["titleLanguage"]));
        if(!validTitleLanguage(prefs.titleLanguage)){invalid();return;}
        if(!savePreferences(prefs)){failure();return;}
      }
      out["edgeGesturesInPuzzles"]=prefs.edgeGesturesInPuzzles;
      out["hideSolved"]=prefs.hideSolved;out["removeSyncedSolved"]=prefs.removeSyncedSolved;out["titleLanguage"]=prefs.titleLanguage;
      auto hidden=out["hiddenGames"].to<JsonArray>();
      for(auto type:games)if(prefs.hidden(type))hidden.add(type);
    }else{
      if(!supportedGame(game)){invalid();return;}auto& f=prefs.forGame(game);
      if(save){
        if(!fields(input,filterKeys,5)||!input["order"].is<const char*>()||!input["queue"].is<int>()||!input["variant"].is<const char*>()){invalid();return;}
        for(size_t i=0;i<5;++i){
          if(!normalizeGameFilter(game,static_cast<FilterField>(i),value(input[filterKeys[i]]),f.values[i])){invalid();return;}
        }
        f.order=value(input["order"]);f.queue=input["queue"].as<int>();f.variant=value(input["variant"]);
        if(!f.valid(game)){invalid();return;}if(!savePreferences(prefs)){failure();return;}
      }
      for(size_t i=0;i<5;++i)out[filterKeys[i]]=f.values[i];
      out["order"]=f.order;out["queue"]=f.queue;out["variant"]=f.variant;
      for(bool difficulty:{true,false}){
        auto list=out[difficulty?"difficultyOptions":"solvabilityOptions"].to<JsonArray>();
        for(const auto& option:ratingOptions(game,difficulty)){auto entry=list.add<JsonObject>();entry["id"]=option.first;entry["label"]=option.second;}
      }
    }
  }else if(section=="assists"){
    GridAssists a;if(!loadGridAssists(a)){failure();return;}
    if(save){
      for(const char* key:assistFlags)if(!flag(input,key)){invalid();return;}
      const auto mode=value(input["nonogramAutoTrivial"]);
      if(mode!="off"&&mode!="start"&&mode!="every_move"){invalid();return;}
      a={parseNonogramAssistMode(mode),input["fillAutoZeros"].as<bool>(),input["fillAutoMax"].as<bool>(),
         input["fillAutoMatched"].as<bool>(),input["nonogramNumbers"].as<bool>(),a.logigram};
      const char* logicFlags[]={"logicgridAutoExclude","logicgridAutoLast","logicgridAutoPropagate"};
      bool* logicValues[]={&a.logigram.exclude,&a.logigram.last,&a.logigram.propagate};
      for(int i=0;i<3;++i)if(!input[logicFlags[i]].isNull()){
        if(!flag(input,logicFlags[i])){invalid();return;}*logicValues[i]=input[logicFlags[i]].as<bool>();
      }
      if(!saveGridAssists(a)){failure();return;}
    }
    out["nonogramAutoTrivial"]=nonogramAssistModeName(a.nonogramAutoTrivial);
    out["fillAutoZeros"]=a.fillAutoZeros;out["fillAutoMax"]=a.fillAutoMax;
    out["fillAutoMatched"]=a.fillAutoMatched;out["nonogramNumbers"]=a.nonogramNumbers;
    out["logicgridAutoExclude"]=a.logigram.exclude;out["logicgridAutoLast"]=a.logigram.last;
    out["logicgridAutoPropagate"]=a.logigram.propagate;
  }else if(section=="guides"){
    bool guides=true;
    if(Storage.exists(guidesPath.c_str())){
      std::string raw;if(!Storage.readFileToString("KLP",guidesPath,3,raw)||(raw!="on"&&raw!="off")){failure();return;}guides=raw=="on";
    }
    if(save){
      if(!flag(input,"hashiGuides")){invalid();return;}
      guides=input["hashiGuides"].as<bool>();if(!atomicWrite(guidesPath,guides?"on":"off")){failure();return;}
    }
    out["hashiGuides"]=guides;
  }else{invalid();return;}
  send(s,out);
}
}
