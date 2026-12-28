#pragma once
#include <cstddef>
namespace mock {
inline bool tlsActive=false;
inline size_t internalFree=70000;
inline size_t tlsFree=26000;
}
struct FakeEsp {
  size_t getFreeHeap() const {return mock::tlsActive?mock::tlsFree:mock::internalFree;}
  size_t getMaxAllocHeap() const {return getFreeHeap();}
};
inline FakeEsp ESP;
inline unsigned long millis(){return 0;}
