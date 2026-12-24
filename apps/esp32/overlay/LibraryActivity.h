#pragma once
#include "activities/Activity.h"
#include "PuzzleServer.h"
#include "PuzzleUi.h"

namespace klp {
class LibraryActivity final : public Activity {
  enum class Screen { Library, Catalog, Detail, Settings, Confirm, Filters, Sources, Solvability, Difficulty, Games, Visibility };
  enum class Task { None, Catalog, Next, Download, Sync, KeepLocal, UseServer, SyncAll, Sources, Restore };
  enum class Confirm { None, Remove, KeepLocal, UseServer };
  Screen screen=Screen::Library;
  Task task=Task::None;
  Confirm confirm=Confirm::None;
  ServerConfig config;
  std::vector<LibrarySummary> library;
  CatalogPage catalog;
  Preferences preferences;
  std::vector<std::pair<std::string,std::string>> sources;
  std::string sourcesGame;
  std::vector<size_t> visible;
  size_t sourcePage=0,restoreOffset=0;
  std::string game="fill-a-pix",libraryGame;
  bool chooseCatalog=false;
  std::string selected, message;
  size_t page=0;
  bool busy=false, libraryOk=true, ownsWifi=false;
  void reload();
  std::string continueId()const;
  void editTitleLanguage();
  void updateVisible();
  bool savePrefs(Preferences next);
  void editFilter(int field);
  void syncAll(PuzzleServer& server);
  void restoreStarted(PuzzleServer& server);
  void openNetwork(Task task);
  void runNetwork();
  void play(bool demo);
  void settings(bool token);
  void goBack();
 public:
  LibraryActivity(GfxRenderer& renderer,MappedInputManager& input):Activity("Logic Puzzles",renderer,input) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override {return busy;}
};
}
