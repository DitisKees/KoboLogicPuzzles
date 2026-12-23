#pragma once
#include "activities/Activity.h"
#include "FtpClient.h"
#include "PuzzleUi.h"
#include <memory>
namespace klp {
class FtpActivity final:public Activity {
 public:
  FtpActivity(GfxRenderer& renderer,MappedInputManager& input):Activity("FTP browser",renderer,input){}
  void onEnter()override;
  void onExit()override;
  void loop()override;
  void render(RenderLock&&)override;
  bool preventAutoSleep()override{return busy;}
 private:
  enum class Task {None,Connect,List,Child,Parent,Download};
  FtpConfig config;
  std::unique_ptr<FtpClient> client;
  std::vector<FtpEntry> entries;
  bool busy=false,browsing=false,ownsWifi=false,truncated=false;
  size_t page=0;
  Task task=Task::None;
  std::string selected,status,remotePath="/";
  void edit(int field);
  void connectWifi();
  void run(Task next);
  bool poll();
};
}
