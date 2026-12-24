#pragma once
#include <string>
namespace klp {
class WebSession {
 public:
  void begin();
  void stop(){active=false;}
  bool enabled()const;
  bool allowsHost(const std::string& host)const;
  bool authorize(const std::string& host,const std::string& request)const {
    return allowsHost(host) && request=="1";
  }
 private:
  bool active=false;
};
}
