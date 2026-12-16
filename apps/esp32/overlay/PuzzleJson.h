#pragma once
#include "FillAPix.h"
#include <ArduinoJson.h>
namespace klp {
bool decodeRuns(JsonVariantConst value,int count,int length,std::vector<Runs>& result);
void encodeRuns(JsonArray array,const std::vector<Runs>& lines);
}
