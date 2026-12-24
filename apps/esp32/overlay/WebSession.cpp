#include "WebSession.h"
#include <WiFi.h>
namespace klp {
void WebSession::begin(){
  active=!(WiFi.getMode()&WIFI_MODE_AP);
}
bool WebSession::enabled()const{
  return active && !(WiFi.getMode()&WIFI_MODE_AP) && WiFi.status()==WL_CONNECTED;
}
bool WebSession::allowsHost(const std::string& host)const{
  if(!enabled())return false;
  // Reject DNS rebinding: only this device's actual IP address may host KLP.
  const std::string ip=WiFi.localIP().toString().c_str();
  return host==ip || host==ip+":80";
}
}
