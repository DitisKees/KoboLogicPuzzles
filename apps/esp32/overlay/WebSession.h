#pragma once
#include <string>
namespace klp {
class WebSession {
 public:
  void begin();
  void stop(){secret.clear();}
  const std::string& password()const{return secret;}
  bool authorize(const std::string& supplied)const;
 private:
  std::string secret;
};
}
