#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace klp {
// A checked, growing byte buffer. In firmware the allocator explicitly uses
// PSRAM; the ordinary std::string path remains available without PSRAM.
// Never allocate the entire protocol cap just to receive a small puzzle.
template<class Allocator> class ResponseBuffer {
  Allocator& allocator;
  const size_t limit;
  char* bytes=nullptr;
  size_t used=0,capacity=0;
 public:
  ResponseBuffer(Allocator& a,size_t cap):allocator(a),limit(cap) {}
  ~ResponseBuffer() {if(bytes)allocator.deallocate(bytes);}
  ResponseBuffer(const ResponseBuffer&)=delete;
  ResponseBuffer& operator=(const ResponseBuffer&)=delete;
  const char* data() const {return bytes?bytes:"";}
  size_t size() const {return used;}
  bool append(const uint8_t* chunk,size_t length) {
    if(length>limit-used)return false;
    if(!length)return true;
    const size_t required=used+length;
    if(required>capacity) {
      const size_t grown=capacity>limit/2?limit:capacity*2;
      const size_t next=std::min(limit,std::max({size_t(4096),grown,required}));
      void* block=bytes?allocator.reallocate(bytes,next):allocator.allocate(next);
      if(!block)return false; // Preserve the old block for cleanup on failure.
      bytes=static_cast<char*>(block);capacity=next;
    }
    std::memcpy(bytes+used,chunk,length);used=required;return true;
  }
};
}
