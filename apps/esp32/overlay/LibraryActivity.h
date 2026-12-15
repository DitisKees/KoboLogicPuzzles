#pragma once
#include "activities/Activity.h"
#include "PuzzleServer.h"
#include "PuzzleUi.h"

namespace klp {
class LibraryActivity final : public Activity {
  enum class Screen { Library, Catalog, Detail, Settings, Confirm };
  enum class Task { None, Catalog, Next, Download, Sync, KeepLocal, UseServer };
  enum class Confirm { None, Remove, KeepLocal, UseServer };
  Screen screen=Screen::Library;
  Task task=Task::None;
  Confirm confirm=Confirm::None;
  ServerConfig config;
  std::vector<LibrarySummary> library;
  CatalogPage catalog;
  std::string selected, message, order="newest";
  size_t page=0;
  bool busy=false, libraryOk=true, ownsWifi=false;
  void reload();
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
