#pragma once
#include "TrustRoots.h"
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <Logging.h>
#include <string>

namespace klp {
inline bool secureReadingSync(freeink::SecureHttpClient& http, const std::string& url) {
  if (url.rfind("https://", 0) != 0) {
    LOG_ERR("SYNC", "Reading sync requires HTTPS");
    return false;
  }
  if (trustedtime::trustedNow() == 0) {
    trustedtime::syncNow(5000);
    if (trustedtime::trustedNow() == 0) {
      LOG_ERR("SYNC", "Cannot establish trusted time for reading sync");
      return false;
    }
  }
  http.setCACert(publicRoots);
  return true;
}
}
