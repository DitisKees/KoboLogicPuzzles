#pragma once
#include "CatalogFilters.h"
#include <ArduinoJson.h>
namespace klp {
// Use the same metadata decoder for catalog summaries, downloaded boards,
// and conditional metadata refreshes; none needs extra server requests.
template<typename Puzzle>
void decodeRatings(JsonVariantConst metadata,Puzzle& p) {
  auto number=[&](const char* name,double fallback) {
    const auto value=metadata[name];
    return value.is<double>()||value.is<int>()?value.as<double>():fallback;
  };
  auto named=[&](const char* name) {
    const auto* value=metadata[name].as<const char*>();
    return std::string(value?value:"");
  };
  assignRatings(p,{number("difficulty",0),number("solvability",0),number("quality",0),number("complexity",-1),
    named("difficulty"),named("solvability")});
}

bool decodeRuns(JsonVariantConst value,int count,int length,std::vector<Runs>& result);
void encodeRuns(JsonArray array,const std::vector<Runs>& lines);
}
