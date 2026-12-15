#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace klp {
constexpr unsigned otaCapacity=0x640000;
using Version=std::array<unsigned,3>;
struct Manifest {
  std::string_view version;
  unsigned size=0;
  std::array<uint8_t,32> digest{};
};
inline bool number(std::string_view s,unsigned& result,unsigned limit) {
  if(s.empty() || (s.size()>1&&s.front()=='0')) return false;
  unsigned v=0;
  for(char c:s) {
    if(c<'0'||c>'9') return false;
    unsigned d=c-'0';
    if(d>limit||v>(limit-d)/10) return false;
    v=v*10+d;
  }
  result=v;
  return true;
}
inline bool versionParts(std::string_view s,Version& v) {
  for(unsigned i=0;i<3;++i) {
    auto pos=s.find('.');
    if((i==2)!=(pos==s.npos)) return false;
    if(!number(s.substr(0,pos),v[i],9999)) return false;
    if(i<2) s.remove_prefix(pos+1);
  }
  return true;
}
inline bool isNewer(std::string_view latest,std::string_view current) {
  Version a{},b{};
  return versionParts(latest,a)&&versionParts(current,b)&&a>b;
}
inline int hex(char c) {
  if(c>='0'&&c<='9') return c-'0';
  if(c>='a'&&c<='f') return c-'a'+10;
  return -1;
}
inline bool parseManifest(std::string_view text,Manifest& out) {
  std::array<std::string_view,5> lines{};
  for(auto& line:lines) {
    auto end=text.find('\n');
    if(end==text.npos) return false;
    line=text.substr(0,end);
    text.remove_prefix(end+1);
  }
  Version v{};
  Manifest candidate;
  if(!text.empty()||lines[0]!="KLP-ESP32-1"||!versionParts(lines[1],v)||
     lines[2]!="eego_a4"||!number(lines[3],candidate.size,otaCapacity)||
     candidate.size==0||lines[4].size()!=64) return false;
  candidate.version=lines[1];
  for(unsigned i=0;i<32;++i) {
    int a=hex(lines[4][2*i]), b=hex(lines[4][2*i+1]);
    if(a<0||b<0) return false;
    candidate.digest[i]=static_cast<uint8_t>(a*16+b);
  }
  out=candidate;
  return true;
}
}
