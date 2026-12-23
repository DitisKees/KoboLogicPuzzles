#include "FtpActivity.h"
#include "FtpPaths.h"
#include "LibraryStore.h"
#include <Arduino.h>
#include <WiFi.h>
#include <HalStorage.h>
#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "fontIds.h"
#include "util/TaskWatchdog.h"
#include <Util.h>
#include <charconv>

namespace klp {
namespace {
constexpr int perPage=6;
struct Layout{
  int w,h;
  Rect button(int i)const{return {18,92+i*60,w-36,52};}
  Rect row(int i)const{return {18,126+i*((h-224)/perPage),w-36,(h-224)/perPage-6};}
  Rect top(int i)const{return {18+i*((w-36)/3),(int)18,(w-36)/3-4,46};}
  Rect bottom(int i)const{return {18+i*((w-36)/3),h-64,(w-36)/3-4,46};}
};
void label(GfxRenderer& g,Rect r,std::string text,bool bold=false){
  const auto style=bold?EpdFontFamily::BOLD:EpdFontFamily::REGULAR;
  auto font=UI_10_FONT_ID;
  if(g.getTextWidth(font,text.c_str(),style)>r.w-8)font=SMALL_FONT_ID;
  while(!text.empty()&&g.getTextWidth(font,text.c_str(),style)>r.w-8){
    size_t i=text.size()-1;while(i>0&&(static_cast<unsigned char>(text[i])&0xc0)==0x80)--i;text.resize(i);
  }
  g.drawText(font,r.x+(r.w-g.getTextWidth(font,text.c_str(),style))/2,
      r.y+(r.h-g.getLineHeight(font))/2,text.c_str(),true,style);
}
void button(GfxRenderer& g,Rect r,const std::string& text){g.drawRect(r.x,r.y,r.w,r.h);label(g,r,text);}
}
void FtpActivity::onEnter(){
  Activity::onEnter();
  if(!loadFtpConfig(config))status="FTP settings unreadable.";
  requestUpdate();
}
void FtpActivity::onExit(){
  client.reset();
  if(ownsWifi){WiFi.disconnect(true);WiFi.mode(WIFI_OFF);}
  Activity::onExit();
}
void FtpActivity::edit(int field){
  std::string title=field==0?"FTP host (hostname or IPv4)":field==1?"FTP port":field==2?"FTP username":"FTP password (empty clears)";
  std::string value=field==0?config.host:field==1?std::to_string(config.port):field==2?config.user:"";
  startActivityForResult(std::make_unique<KeyboardEntryActivity>(renderer,mappedInput,title,value,
    field==0?200:field==1?5:field==2?128:256,field==3?InputType::Password:InputType::Text),
    [this,field](const ActivityResult& result){
      if(result.isCancelled)return;
      const auto* key=std::get_if<KeyboardResult>(&result.data);if(!key)return;
      RenderLock lock(*this);auto next=config;
      if(field==0){next.host=key->text;if(next.host!=config.host)next.password.clear();}
      else if(field==1){
        const auto parsed=std::from_chars(key->text.data(),key->text.data()+key->text.size(),next.port);if(parsed.ec!=std::errc{}||parsed.ptr!=key->text.data()+key->text.size())next.port=0;
        if(next.port!=config.port)next.password.clear();
      }else if(field==2){next.user=key->text;if(next.user!=config.user)next.password.clear();}
      else next.password=key->text;
      if(!next.valid())status="Invalid FTP setting.";
      else if(!saveFtpConfig(next))status="Could not save FTP settings.";
      else{config=std::move(next);status="FTP settings saved.";}
    });
}
void FtpActivity::connectWifi(){
  if(!config.ready()){RenderLock lock(*this);status="Enter FTP host and username first.";requestUpdate();return;}
  if(WiFi.status()==WL_CONNECTED && !(WiFi.getMode()&WIFI_MODE_AP)){task=Task::Connect;return;}
  ownsWifi=true;WiFi.mode(WIFI_STA);
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer,mappedInput),[this](const ActivityResult& result){
    if(!result.isCancelled&&WiFi.status()==WL_CONNECTED)task=Task::Connect;
  });
}
bool FtpActivity::poll(){
  resetTaskWatchdogIfSubscribed();
  yield();mappedInput.update(true);
  return WiFi.status()==WL_CONNECTED&&!mappedInput.wasReleased(MappedInputManager::Button::Back)&&!mappedInput.wasBackGesture();
}
void FtpActivity::run(Task next){
  {
    RenderLock lock(*this);busy=true;status=next==Task::Connect?"Connecting to FTP...":next==Task::Download?"Downloading to /books...":"Reading FTP folder...";
  }
  requestUpdateAndWait();
  bool ok=false,downloaded=false;std::string outcome;
  std::vector<FtpEntry> found;bool limit=false;
  if(next==Task::Connect){
    client=std::make_unique<FtpClient>([this]{return poll();});ok=client->connect(config);
  }else if(client&&client->connected()){
    if(next==Task::List)ok=true;
    else if(next==Task::Child)ok=client->changeDirectory(selected);
    else if(next==Task::Parent)ok=client->parent();
    else if(next==Task::Download){
      const std::string path="/books/"+selected;
      constexpr char stage[]="/.crosspoint/klp/ftp-download.part";
      if(!ftpName(selected))outcome="Invalid file name.";
      else if(Storage.exists(path.c_str()))outcome="File already exists in /books.";
      else if(!Storage.ensureDirectoryExists("/books")||!Storage.ensureDirectoryExists(libraryDir))outcome="Cannot create destination folder.";
      else {
        Storage.remove(stage);HalFile file;
        if(!Storage.openFileForWrite("KLP FTP",stage,file))outcome="Cannot create download file.";
        else {
          const bool received=client->download(selected,[&](const uint8_t* bytes,size_t size){return file.write(bytes,size)==size;});
          file.flush();const bool closed=file.close();
          // Never replace an existing book. Only promote a fully acknowledged
          // transfer after the server's 226/250 reply and successful SD close.
          downloaded=received&&closed&&!Storage.exists(path.c_str())&&Storage.rename(stage,path.c_str());
          if(!downloaded){Storage.remove(stage);outcome=received?"Download could not be saved.":client->error;}
          else outcome="Downloaded: "+selected;
        }
      }
      ok=downloaded;
    }
  }
  if(next!=Task::Download&&ok)ok=client->list(found,limit);
  if(outcome.empty())outcome=ok?(limit?"First 256 entries. Open a smaller folder.":""):client&&!client->error.empty()?client->error:"FTP request failed.";
  {
    RenderLock lock(*this);
    busy=false;status=std::move(outcome);
    if(client&&client->connected()){
      browsing=true;remotePath=client->path;
      if(next!=Task::Download&&ok){entries=std::move(found);truncated=limit;page=0;}
      else if(next!=Task::Download){entries.clear();page=0;truncated=false;}
    }else{browsing=false;entries.clear();page=0;}
  }
  requestUpdate();
}
void FtpActivity::loop(){
  if(task!=Task::None){auto next=task;task=Task::None;run(next);return;}
  const Layout l{renderer.getScreenWidth(),renderer.getScreenHeight()};
  int x=0,y=0;const bool tap=mappedInput.wasScreenTapped(x,y);
  if(mappedInput.wasReleased(MappedInputManager::Button::Back)||mappedInput.wasBackGesture()||(tap&&l.top(0).contains({x,y}))){
    if(browsing){RenderLock lock(*this);client.reset();browsing=false;entries.clear();status.clear();requestUpdate();}
    else finish();
    return;
  }
  if(!tap)return;
  const Point point{x,y};
  if(!browsing){
    for(int i=0;i<4;++i)if(l.button(i).contains(point)){edit(i);return;}
    if(l.button(4).contains(point))connectWifi();
    return;
  }
  if(l.top(1).contains(point)){task=Task::Parent;return;}
  if(l.top(2).contains(point)){task=Task::List;return;}
  for(int i=0;i<perPage;++i)if(page*perPage+i<entries.size()&&l.row(i).contains(point)){
    selected=entries[page*perPage+i].name;task=entries[page*perPage+i].directory?Task::Child:Task::Download;return;
  }
  if(l.bottom(0).contains(point)&&page>0){RenderLock lock(*this);--page;requestUpdate();}
  else if(l.bottom(2).contains(point)&&(page+1)*perPage<entries.size()){RenderLock lock(*this);++page;requestUpdate();}
}
void FtpActivity::render(RenderLock&&){
  const Layout l{renderer.getScreenWidth(),renderer.getScreenHeight()};renderer.clearScreen();
  button(renderer,l.top(0),"Back");
  if(busy){
    label(renderer,{18,l.h/2-50,l.w-36,50},status,true);
    label(renderer,{18,l.h/2,l.w-36,50},"Back button cancels");
  }else if(!browsing){
    label(renderer,{18,65,l.w-36,26},"FTP browser",true);
    button(renderer,l.button(0),config.host.empty()?"Set host":config.host);
    button(renderer,l.button(1),"Port: "+std::to_string(config.port));
    button(renderer,l.button(2),"User: "+config.user);
    button(renderer,l.button(3),config.password.empty()?"Set password":"Replace / clear password");
    button(renderer,l.button(4),"Connect and browse");
    label(renderer,l.button(5),"Plain FTP - trusted Wi-Fi only.");
    label(renderer,l.button(6),status);
  }else{
    button(renderer,l.top(1),"Parent");button(renderer,l.top(2),"Refresh");
    label(renderer,{18,72,l.w-36,48},remotePath,true);
    for(size_t i=0;i<perPage&&page*perPage+i<entries.size();++i){
      const auto& e=entries[page*perPage+i];button(renderer,l.row(static_cast<int>(i)),(e.directory?"Folder: ":"Download: ")+e.name);
    }
    if(entries.empty())label(renderer,l.row(0),"No supported files or folders.");
    label(renderer,{18,l.h-106,l.w-36,36},status.empty()?(truncated?"First 256 entries":std::to_string(entries.size())+" items"):status);
    if(page>0)button(renderer,l.bottom(0),"Previous");
    label(renderer,l.bottom(1),std::to_string(page+1));
    if((page+1)*perPage<entries.size())button(renderer,l.bottom(2),"Next");
  }
  renderer.displayBuffer(HalDisplay::FULL_REFRESH);
}
}
