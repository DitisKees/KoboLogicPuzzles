#pragma once
#include "LibraryStore.h"
#include <functional>
#include <ArduinoJson.h>

namespace klp {
struct CatalogPage {
  std::vector<LibrarySummary> puzzles;
  std::string beforeId, orderCursor;
  bool beforeSolved=false;
};
struct IndexEntry {std::string id,key,revision;};
enum class SyncChoice { Normal, KeepLocal, UseServer };
class PuzzleServer {
  const ServerConfig config;
  const std::string language;
  bool request(const std::string& path,const std::string& body,size_t cap,std::string& response,
      const std::function<bool(const uint8_t*,size_t)>& consume={});
  bool requestJson(const std::string& path,const std::string& body,size_t cap,JsonDocument& doc,
      const char* invalidMessage);
  bool readProgress(const SavedBoard& board,RemoteProgress& progress);
  bool upload(SavedBoard& board,const std::string& baseRevision);
 public:
  std::string message;
  explicit PuzzleServer(ServerConfig c,std::string lang="en"):config(std::move(c)),language(std::move(lang)) {}
  bool catalog(const std::string& game,const CatalogFilters& filters,bool hideSolved,const CatalogPage& cursor,CatalogPage& result);
  bool sources(const std::string& game,std::vector<std::pair<std::string,std::string>>& result);
  bool queue(const std::string& game,const CatalogFilters& filters,int target,
             const std::vector<LibrarySummary>& library,std::vector<SavedBoard>& result,int& remaining);
  bool refreshMetadata(const std::vector<std::string>& ids);
  bool progressIndex(const std::function<void(const IndexEntry&)>& visit);
  bool hasStartedProgress(const IndexEntry& entry,bool& started);
  bool download(const std::string& id,SavedBoard& result);
  bool sync(SavedBoard& board,SyncChoice choice=SyncChoice::Normal);
};
}
