#pragma once
#include "TlsPolicy.h"
#include "TrustRoots.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace klp {
using OtaSink=std::function<bool(const uint8_t*,size_t)>;

// A new client for every HTTPS redirect, no cross-origin credentials or
// partial-body replay. A failed transfer must be aborted by the caller.
template<class Client,class CanConnect>
bool fetchVerifiedOta(std::string url,const OtaSink& sink,CanConnect canConnect) {
  if(!sink)return false;
  constexpr int maxRedirects=5;
  for(int hop=0;hop<=maxRedirects;++hop) {
    if(!allowedUpdateUrl(url)||!canConnect())return false;
    Client http;
    http.setCACert(publicRoots);
    http.setTimeout(60000);
    http.setReuse(false);
    http.setUserAgent("KoboLogicPuzzles-A4-OTA");
    if(!http.begin(url))return false;
    // Never pass redirect or error bodies to the firmware/manifest sink.
    bool stopped=false;
    const int status=http.GET([&](const uint8_t* data,size_t n) {
      if(http.getStatus()!=200)return true;
      if(!sink(data,n)){stopped=true;return false;}
      return true;
    });
    if(stopped)return false;
    if(status==200)return http.responseComplete();
    if(!otaRedirect(status)||hop==maxRedirects)return false;
    const auto location=http.getHeader("Location");
    std::string next;
    if(location.empty()||location.size()>8192||
       !Client::resolveUrl(url,location,next)||!allowedUpdateUrl(next))return false;
    url=std::move(next);
  }
  return false;
}
bool downloadVerifiedOta(const std::string& url,const OtaSink& sink);
}
