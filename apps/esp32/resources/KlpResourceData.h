#pragma once

#include <cstddef>
#include <cstdint>

namespace klp {
// Immutable build-time raw-DEFLATE payload. The checksum verifies the complete
// decompressed bytes, not just the output length returned by InflateReader.
struct PackedResource {
  const uint8_t* data;
  size_t compressedSize;
  size_t size;
  uint32_t checksum;
};
}  // namespace klp
