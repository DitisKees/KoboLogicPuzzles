#pragma once
#include "FtpConfig.h"
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>
#include <cstddef>
namespace klp {
struct FtpEntry {std::string name;bool directory=false;};
bool ftpParseEntry(std::string_view line,bool machine,FtpEntry& entry);
int ftpPassivePort(std::string_view reply,bool extended);
class FtpClient {
 public:
  using Poll=std::function<bool()>; // false cancels transfer
  using Sink=std::function<bool(const uint8_t*,size_t)>;
  explicit FtpClient(Poll poll={}):poll(std::move(poll)){}
  ~FtpClient(){close();}
  bool connect(const FtpConfig& config);
  void close();
  bool connected()const{return control>=0;}
  bool list(std::vector<FtpEntry>& entries,bool& truncated);
  bool changeDirectory(const std::string& name);
  bool parent();
  bool download(const std::string& name,const Sink& sink);
  std::string path="/",error;
 private:
  int control=-1;
  uint32_t peer=0;
  Poll poll;
  std::string pending;
  bool alive();
  bool wait(int fd,bool writing);
  int open(uint32_t address,int port);
  bool sendLine(const std::string& command);
  bool line(std::string& result);
  int reply(std::string& result);
  int command(const std::string& text,std::string& result);
  int passive();
  bool transfer(const std::string& command,const Sink& sink);
  void updatePath();
};
}
