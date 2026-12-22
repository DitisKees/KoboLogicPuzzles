#pragma once
#include "CatalogFilters.h"
#include <vector>

namespace klp {
inline constexpr char libraryDir[]="/.crosspoint/klp";
inline constexpr size_t maxLibrary=40;
struct LibrarySummary {
  std::string id,key,title,source,origin;
  int width=0,height=0;
  bool dirty=false,conflict=false,completed=false,started=false,readable=true;
  std::string game="fill-a-pix",revision{};
  int difficultyQuarter=0,solvability=0;
  std::string namedDifficulty{},namedSolvability{},loopTiling{},loopDifficulty{};
  bool galaxyPicture=false;
  std::string akariProgress{}; // derived from saved marks, never persisted
};

bool atomicWrite(const std::string& path,const std::string& data);
bool loadGridAssists(GridAssists& assists);
bool saveGridAssists(const GridAssists& assists);
bool loadPreferences(Preferences& preferences);
bool savePreferences(const Preferences& preferences);
bool loadConfig(ServerConfig& config);
bool saveConfig(const ServerConfig& config);
bool loadBoard(const std::string& id,SavedBoard& board);
bool saveBoard(const SavedBoard& board);
bool listBoards(std::vector<LibrarySummary>& result,std::string_view language="en");
bool addBoard(const SavedBoard& board);
bool removeBoard(const std::string& id);
std::string boardPath(const std::string& id);
}
