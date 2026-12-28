#pragma once
#include "Arduino.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <deque>
#include <string>
namespace mock {
struct Reply {std::string body;int status=200;bool complete=true;};
inline std::deque<Reply> replies;
}
namespace freeink {
class SecureHttpClient {
  int status=0;
  bool complete=false;
 public:
  ~SecureHttpClient(){mock::tlsActive=false;}
  void setCACert(const char*){}
  void setTimeout(int){}
  void setReuse(bool){}
  void setUserAgent(const char*){}
  bool begin(const std::string&){return true;}
  void addHeader(const char*,const std::string&){}
  int getStatus()const{return status;}
  bool responseComplete()const{return complete;}
  template<class Sink,class Poll>
  int sendRequest(const char*,const uint8_t*,size_t,Sink sink,Poll poll){
    assert(!mock::replies.empty());mock::tlsActive=true;
    auto reply=std::move(mock::replies.front());mock::replies.pop_front();status=reply.status;
    for(size_t offset=0;offset<reply.body.size();) {
      const size_t count=std::min(size_t(713),reply.body.size()-offset);
      if(poll()||!sink(reinterpret_cast<const uint8_t*>(reply.body.data()+offset),count))return status;
      offset+=count;
    }
    complete=reply.complete;return status;
  }
};
}
