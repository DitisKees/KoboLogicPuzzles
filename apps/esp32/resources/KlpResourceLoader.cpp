#include "KlpResourceLoader.h"

#include <InflateReader.h>

namespace klp {
HalMemory::PsramBuffer unpackResource(const PackedResource& resource) {
  if (!resource.data || !resource.compressedSize || !resource.size) return {};
  auto buffer = HalMemory::allocatePsram(resource.size);
  if (!buffer) return {};
  InflateReader reader;
  if (!reader.init(false)) return {};
  reader.setSource(resource.data, resource.compressedSize);
  if (!reader.read(buffer.get(), resource.size)) return {};
  // FNV-1a is a small, fast consistency check for these immutable firmware
  // assets. OTA separately verifies the cryptographic digest of the image.
  uint32_t checksum = 2166136261u;
  for (size_t i = 0; i < resource.size; ++i) {
    checksum = (checksum ^ buffer[i]) * 16777619u;
  }
  if (checksum != resource.checksum) return {};
  return buffer;
}
}  // namespace klp
