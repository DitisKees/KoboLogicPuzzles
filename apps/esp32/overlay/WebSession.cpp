#include "WebSession.h"
#include <WiFi.h>
#include <esp_random.h>
#include <cstdio>
namespace klp {
void WebSession::begin(){
  stop();
  // CrossPoint hotspot mode is deliberately open; protect remote tokens
  // and FTP credentials by requiring a trusted joined network.
  if(WiFi.getMode()&WIFI_MODE_AP)return;
  char pass[17];snprintf(pass,sizeof(pass),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
  secret=pass;
}
bool WebSession::authorize(const std::string& supplied)const{
  if(secret.empty()||supplied.size()!=secret.size())return false;
  unsigned diff=0;for(size_t i=0;i<secret.size();++i)diff|=static_cast<unsigned char>(supplied[i]^secret[i]);
  return diff==0;
}
}
