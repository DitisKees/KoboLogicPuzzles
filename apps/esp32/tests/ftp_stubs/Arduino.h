#pragma once
#include <chrono>
inline unsigned long millis(){
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
