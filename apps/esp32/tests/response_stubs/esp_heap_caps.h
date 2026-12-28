#pragma once
#include <cassert>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <map>
inline constexpr unsigned MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2;
namespace mock {
inline bool psramPresent=true;
inline size_t psramLimit=8*1024*1024,psramUsed=0;
inline std::map<void*,size_t> allocations;
}
inline size_t heap_caps_get_total_size(unsigned caps){assert(caps==MALLOC_CAP_SPIRAM);return mock::psramPresent?8*1024*1024:0;}
inline void* heap_caps_malloc(size_t size,unsigned caps){
  assert(caps==(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if(!mock::psramPresent||size>mock::psramLimit-mock::psramUsed)return nullptr;
  auto p=std::malloc(size);
  if(p){mock::allocations[p]=size;mock::psramUsed+=size;}
  return p;
}
inline void heap_caps_free(void* p){
  if(!p)return;
  assert(mock::allocations.count(p));mock::psramUsed-=mock::allocations.at(p);mock::allocations.erase(p);std::free(p);
}
inline void* heap_caps_realloc(void* ptr,size_t size,unsigned caps){
  assert(caps==(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if(!ptr)return heap_caps_malloc(size,caps);
  const auto old=mock::allocations.at(ptr);
  if(size>mock::psramLimit-(mock::psramUsed-old))return nullptr;
  // Allocate-copy-free to exercise moving allocations, too.
  auto p=std::malloc(size);if(!p)return nullptr;
  std::memcpy(p,ptr,std::min(old,size));heap_caps_free(ptr);
  mock::allocations[p]=size;mock::psramUsed+=size;return p;
}
