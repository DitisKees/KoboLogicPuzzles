#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

namespace resource_test {
inline bool failAllocation = false;
inline size_t liveBytes = 0;
inline size_t peakBytes = 0;
inline size_t allocations = 0;
}

class HalMemory {
 public:
  struct PsramDeleter {
    void operator()(uint8_t* buffer) const {
      if (!buffer) return;
      auto* base = buffer - sizeof(size_t);
      size_t size;
      std::memcpy(&size, base, sizeof(size));
      resource_test::liveBytes -= size;
      delete[] base;
    }
  };
  using PsramBuffer = std::unique_ptr<uint8_t[], PsramDeleter>;
  static PsramBuffer allocatePsram(size_t bytes) {
    if (resource_test::failAllocation) return {};
    auto* base = new (std::nothrow) uint8_t[bytes + sizeof(size_t)];
    if (!base) return {};
    std::memcpy(base, &bytes, sizeof(bytes));
    resource_test::liveBytes += bytes;
    ++resource_test::allocations;
    if (resource_test::liveBytes > resource_test::peakBytes)
      resource_test::peakBytes = resource_test::liveBytes;
    return PsramBuffer(base + sizeof(size_t));
  }
};
