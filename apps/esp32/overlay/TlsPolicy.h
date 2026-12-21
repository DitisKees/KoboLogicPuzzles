#pragma once
#include <string_view>

namespace klp {
// A user-provided PEM is an explicit trust choice. A present but malformed
// file must never silently select the broader built-in trust store.
inline bool validCustomCa(std::string_view pem) {
  constexpr std::string_view begin="-----BEGIN CERTIFICATE-----", end="-----END CERTIFICATE-----";
  if(pem.empty() || pem.size()>8192) return false;
  unsigned count=0;
  auto whitespace=[](char c){return c==' '||c=='\t'||c=='\r'||c=='\n';};
  while(!pem.empty()) {
    while(!pem.empty()&&whitespace(pem.front()))pem.remove_prefix(1);
    if(pem.empty())break;
    if(pem.substr(0,begin.size())!=begin)return false;
    pem.remove_prefix(begin.size());
    const auto finish=pem.find(end);
    if(finish==std::string_view::npos)return false;
    unsigned encoded=0;
    for(char c:pem.substr(0,finish)) {
      if(whitespace(c))continue;
      if(std::string_view("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=").find(c)==std::string_view::npos)return false;
      ++encoded;
    }
    if(encoded==0||encoded%4!=0)return false;
    pem.remove_prefix(finish+end.size());
    if(++count>8)return false;
  }
  return count!=0;
}
inline bool allowedUpdateUrl(std::string_view url) {
  constexpr std::string_view scheme="https://";
  if(url.size()>8192||url.substr(0,scheme.size())!=scheme)return false;
  for(unsigned char c:url)if(c<=32||c>=127||c=='\\'||c=='#')return false;
  const auto rest=url.substr(scheme.size());
  const auto slash=rest.find('/');
  if(slash==std::string_view::npos)return false;
  const auto host=rest.substr(0,slash);
  // No userinfo, explicit port, lookalike or arbitrary redirect hosts.
  return host=="github.com"||host=="release-assets.githubusercontent.com"||
    host=="objects.githubusercontent.com"||host=="github-releases.githubusercontent.com";
}
inline bool otaRedirect(int status) {
  return status==301||status==302||status==303||status==307||status==308;
}
}
