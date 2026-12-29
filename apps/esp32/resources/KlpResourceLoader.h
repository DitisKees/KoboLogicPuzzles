#pragma once

#include <HalMemory.h>

#include "KlpResourceData.h"

namespace klp {
// Allocate only in PSRAM. A failed allocation, decode or checksum returns null;
// neither a partial buffer nor an internal-heap fallback is exposed.
HalMemory::PsramBuffer unpackResource(const PackedResource& resource);
}  // namespace klp
