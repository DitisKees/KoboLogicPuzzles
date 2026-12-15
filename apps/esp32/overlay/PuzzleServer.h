#pragma once
#include "LibraryStore.h"

namespace klp {
struct CatalogPage {
  std::vector<LibrarySummary> puzzles;
  std::string beforeId, orderCursor;
  bool beforeSolved=false;
};
enum class SyncChoice { Normal, KeepLocal, UseServer };
class PuzzleServer {
  const ServerConfig config;
  bool request(const std::string& path,const std::string& body,size_t cap,std::string& response);
  bool readProgress(const SavedBoard& board,RemoteProgress& progress);
  bool upload(SavedBoard& board,const std::string& baseRevision);
 public:
  std::string message;
  explicit PuzzleServer(ServerConfig c):config(std::move(c)) {}
  bool catalog(const std::string& order,const CatalogPage& cursor,CatalogPage& result);
  bool download(const std::string& id,SavedBoard& result);
  bool sync(SavedBoard& board,SyncChoice choice=SyncChoice::Normal);
};
}
