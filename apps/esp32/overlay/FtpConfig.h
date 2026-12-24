#pragma once
#include <string>
namespace klp {
struct FtpConfig {
  std::string host,user="anonymous",password;
  int port=21;
  bool valid()const{
    if(host.size()>200||host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")!=std::string::npos||
       (!host.empty()&&(host.front()=='.'||host.front()=='-'||host.back()=='.'||host.back()=='-'))||
       port<1||port>65535||user.empty()||user.size()>128||password.size()>256)return false;
    for(unsigned char c:user)if(c<32||c==127)return false;
    for(unsigned char c:password)if(c<32||c==127)return false;
    return true;
  }
  bool ready()const{return valid()&&!host.empty();}
};
bool loadFtpConfig(FtpConfig& out);
bool saveFtpConfig(const FtpConfig& config);
}
