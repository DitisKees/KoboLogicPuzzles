#pragma once
#include "CatalogFilters.h"
#include <ArduinoJson.h>
namespace klp {
inline bool decodeLogigram(JsonVariantConst v,Logigram& g) {
  if(!v["categories"].is<JsonArrayConst>()||!v["hints"].is<JsonArrayConst>()||!v["story"].is<const char*>())return false;
  auto cats=v["categories"].as<JsonArrayConst>(),hints=v["hints"].as<JsonArrayConst>();
  if(cats.size()>8||hints.size()>200)return false;
  g.story=v["story"].as<const char*>();
  for(auto c:cats) {
    if(!c["label"].is<const char*>()||!c["values"].is<JsonArrayConst>()||c["values"].size()>8)return false;
    LogigramCategory category;category.label=c["label"].as<const char*>();
    for(auto val:c["values"].as<JsonArrayConst>()){if(!val.is<const char*>())return false;category.values.emplace_back(val.as<const char*>());}
    g.categories.push_back(std::move(category));
  }
  for(auto hint:hints){if(!hint.is<const char*>())return false;g.hints.emplace_back(hint.as<const char*>());}
  const char* language=v["metadata"]["language"]|"";if(!*language)language=v["language"]|"";
  g.language=language;return true;
}
inline void encodeLogigram(JsonDocument& doc,const Logigram& g) {
  doc["story"]=g.story;doc["language"]=g.language;
  auto cats=doc["categories"].to<JsonArray>(),hints=doc["hints"].to<JsonArray>();
  for(const auto& c:g.categories){auto obj=cats.add<JsonObject>();obj["label"]=c.label;auto values=obj["values"].to<JsonArray>();for(const auto& value:c.values)values.add(value);}
  for(const auto& h:g.hints)hints.add(h);
}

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
