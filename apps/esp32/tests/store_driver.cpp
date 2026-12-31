// Exercise the real SD library serialization and preferences with a host
// storage stub and the firmware's actual ArduinoJson version.
#include "../overlay/LibraryStore.h"
#include <HalStorage.h>
#include <ArduinoJson.h>
#include <cassert>
#include <iostream>
using namespace klp;
int main() {
  const std::string path=std::string(libraryDir)+"/preferences.json";
  Preferences prefs;assert(loadPreferences(prefs)&&prefs.fullRefreshInterval==5&&!prefs.edgeGesturesInPuzzles);
  prefs.titleLanguage="nl";prefs.hideSolved=true;prefs.edgeGesturesInPuzzles=true;assert(prefs.setHidden("hashi",true));
  prefs.forGame("nonogram").values[0]="20-40";
  for(int interval:fullRefreshIntervals) {
    prefs.fullRefreshInterval=interval;assert(savePreferences(prefs));
    Preferences restored;assert(loadPreferences(restored)&&restored.fullRefreshInterval==interval&&restored.edgeGesturesInPuzzles);
    assert(restored.titleLanguage=="nl"&&restored.hideSolved&&restored.hidden("hashi")&&restored.forGame("nonogram").values[0]=="20-40");
  }
  JsonDocument doc;assert(!deserializeJson(doc,Storage.files.at(path)));
  doc.remove("fullRefreshInterval");doc.remove("edgeGesturesInPuzzles"); // old preference format
  auto storeDoc=[&](){std::string raw;serializeJson(doc,raw);Storage.files[path]=raw;};storeDoc();
  Preferences migrated;assert(loadPreferences(migrated)&&migrated.fullRefreshInterval==5&&migrated.hidden("hashi")&&!migrated.edgeGesturesInPuzzles);
  doc["fullRefreshInterval"]=12;storeDoc();assert(loadPreferences(migrated)&&migrated.fullRefreshInterval==5&&migrated.titleLanguage=="nl");
  doc["fullRefreshInterval"]="5";storeDoc();assert(loadPreferences(migrated)&&migrated.fullRefreshInterval==5);
  doc["edgeGesturesInPuzzles"]="true";storeDoc();assert(loadPreferences(migrated)&&!migrated.edgeGesturesInPuzzles);
  prefs.fullRefreshInterval=0;assert(!savePreferences(prefs));
  // Legacy assist files retain their options; new assists are independently
  // persisted without changing the existing Nonogram or Fill-a-Pix settings.
  const std::string assistPath=std::string(libraryDir)+"/assists.json";
  Storage.files[assistPath]=R"({"version":1,"nonogramAutoTrivial":"every_move","fillAutoZeros":true})";
  GridAssists assists;assert(loadGridAssists(assists)&&assists.fillAutoZeros&&
    assists.nonogramAutoTrivial==NonogramAssistMode::EveryMove&&!assists.logigram.exclude&&!assists.logigram.last&&!assists.logigram.propagate);
  assists.logigram={true,false,true};assert(saveGridAssists(assists));
  GridAssists readAssists;assert(loadGridAssists(readAssists)&&readAssists.logigram.exclude&&!readAssists.logigram.last&&
    readAssists.logigram.propagate&&readAssists.fillAutoZeros&&readAssists.nonogramAutoTrivial==NonogramAssistMode::EveryMove);
  // Use real stored boards, including an unsynced solution and an existing
  // restored partial board. No progress field should be written to the SD.
  SavedBoard b;auto& d=b.definition;d.game="nonogram";d.width=d.height=2;
  d.rowClues={{1},{1}};d.columnClues={{1},{1}};d.solution="#..#";d.title="Test nonogram";
  b.origin="http://localhost";b.marks="#...";b.dirty=true;
  auto identify=[&](int i){d.id="nonogram-webpbn-"+std::to_string(i);d.key="nonogram-collection-"+std::string(64,static_cast<char>('a'+i));};
  identify(1);assert(addBoard(b));
  identify(2);b.marks="....";b.dirty=false;assert(addBoard(b));
  identify(3);b.marks="#xx#";b.dirty=true;b.completed=true;assert(addBoard(b));
  identify(4);b.marks="..x#";b.dirty=false;b.completed=false;b.revision=std::string(32,'a');assert(addBoard(b));
  std::vector<LibrarySummary> library;assert(listBoards(library)&&library.size()==4);
  assert(library[0].id==d.id&&library[0].progress=="50%"&&!library[0].dirty);
  assert(library[1].completed&&library[1].progress.empty()&&libraryStatus(library[1])=="Solved - sync pending");
  assert(!library[2].started&&library[2].progress.empty());
  assert(library[3].started&&library[3].progress=="25%"&&libraryStatus(library[3])=="25% - sync pending");
  assert(visibleLibrary(library,Preferences{},"")==std::vector<size_t>({0,2,3,1}));
  assert(Storage.files.at(boardPath(d.id)+".json").find("\"progress\"")==std::string::npos);
  // Updating the existing saved marks (as happens after playing or syncing)
  // changes the displayed progress immediately on the next library reload.
  b.marks="#x.#";b.dirty=true;assert(saveBoard(b));
  assert(listBoards(library)&&library[0].progress=="75%");
  std::cout<<"SD preference migration, refresh interval and saved library progress tests passed\n";
}
