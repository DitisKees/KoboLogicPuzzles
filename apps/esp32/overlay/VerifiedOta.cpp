#include "VerifiedOta.h"
#include <Arduino.h>
#include <SecureHttpClient.h>
#include "network/WifiPowerSaveGuard.h"
#ifndef SIMULATOR
#include <TrustedTime.h>
#include <Logging.h>
#endif

namespace klp {
bool downloadVerifiedOta(const std::string& url,const OtaSink& sink) {
  WifiPowerSaveGuard guard;
#ifndef SIMULATOR
  if(trustedtime::trustedNow()==0) {
    trustedtime::syncNow(5000);
    if(trustedtime::trustedNow()==0) {
      LOG_ERR("KLP","OTA needs a valid clock for TLS");
      return false;
    }
  }
#endif
  return fetchVerifiedOta<freeink::SecureHttpClient>(url,sink,[] {
#ifdef SIMULATOR
    return true;
#else
    return ESP.getFreeHeap()>=40000 && ESP.getMaxAllocHeap()>=20000;
#endif
  });
}
}
