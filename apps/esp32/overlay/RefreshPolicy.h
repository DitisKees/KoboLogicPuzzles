#pragma once
#include <array>

namespace klp {
inline constexpr int defaultFullRefreshInterval=5;
inline constexpr std::array<int,6> fullRefreshIntervals={1,3,5,10,15,20};
inline bool validFullRefreshInterval(int interval) {
  for(int n:fullRefreshIntervals)if(n==interval)return true;
  return false;
}
inline int nextFullRefreshInterval(int interval) {
  for(std::size_t i=0;i<fullRefreshIntervals.size();++i)
    if(fullRefreshIntervals[i]==interval)return fullRefreshIntervals[(i+1)%fullRefreshIntervals.size()];
  return defaultFullRefreshInterval;
}
// Count display requests, not committed marks. The panel may skip identical
// FAST frames; counting those too is conservative. Full paints reset cadence.
class RefreshPolicy {
  int interval,updates=0;
  bool pending=true,lastOverview=false;
 public:
  explicit RefreshPolicy(int value=defaultFullRefreshInterval):interval(validFullRefreshInterval(value)?value:defaultFullRefreshInterval){}
  void requestFull(){pending=true;}
  bool next(bool overview) {
    const bool full=pending||overview!=lastOverview||++updates>=interval;
    lastOverview=overview;pending=false;
    if(full)updates=0;
    return full;
  }
};
}
