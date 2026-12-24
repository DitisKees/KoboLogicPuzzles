#include "FtpConfig.h"
#include "LibraryStore.h"
#include <ArduinoJson.h>
#include <HalStorage.h>
namespace klp {
namespace {constexpr char path[]="/.crosspoint/klp/ftp.json";}
bool loadFtpConfig(FtpConfig& out){
  if(!Storage.exists(path)){out={};return true;}
  std::string raw;JsonDocument doc;
  if(!Storage.readFileToString("KLP",path,4096,raw)||deserializeJson(doc,raw)||doc["version"]!=1||
     !doc["host"].is<const char*>()||!doc["user"].is<const char*>()||!doc["password"].is<const char*>()||!doc["port"].is<int>())return false;
  FtpConfig config{doc["host"].as<const char*>(),doc["user"].as<const char*>(),doc["password"].as<const char*>(),doc["port"].as<int>()};
  if(!config.valid())return false;
  out=std::move(config);return true;
}
bool saveFtpConfig(const FtpConfig& config){
  if(!config.valid())return false;
  JsonDocument doc;doc["version"]=1;doc["host"]=config.host;doc["port"]=config.port;
  doc["user"]=config.user;doc["password"]=config.password;
  std::string raw;serializeJson(doc,raw);
  return !doc.overflowed()&&atomicWrite(path,raw);
}
}
