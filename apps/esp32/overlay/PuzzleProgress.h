#pragma once
#include "LibraryModel.h"

namespace klp {
// Match the KOReader library (main.lua:libraryItems and each board's progress
// method). This measures progress, not correctness against a stored solution.
struct ProgressCounts {
  int done=0,total=0;
  std::string label() const {
    const int percent=total>0?std::min(100,100*done/total):0;
    return done>0&&percent==0?"<1%":std::to_string(percent)+"%";
  }
};
// Called with validated, canonical saved marks. Fixed givens and partial
// paths use the same semantics as their corresponding Kobo board rules.
inline ProgressCounts puzzleProgress(const FillDefinition& d,std::string_view marks) {
  if(d.logicgrid()) {int done=std::count(marks.begin(),marks.end(),'+');return {done,d.height*(d.height-1)/2*d.width};}
  if(d.hashi()) {
    const auto graph=d.hashiGraph();int sum=0,placed=0;
    for(auto island:graph.islands)sum+=island.clue;
    for(char c:marks)placed+=bridges(c);
    // Use doubled counts to preserve even an odd clue sum's exact ratio.
    return {2*placed,sum};
  }
  if(d.galaxies())return {d.galaxy.analyze(marks).closedCells,d.width*d.height};
  if(d.linkapix()) {
    const auto state=d.link.analyze(marks);
    return {state.confirmed,std::max(1,state.required)};
  }
  if(d.game=="akari") {
    const auto state=d.object.analyze(marks);
    return {state.akariDone(),state.akariTotal()};
  }
  if(d.game=="shikaku")return {d.region.analyze(marks).covered,d.width*d.height};
  if(d.slitherlink()||d.basicGrid()||d.game=="nurikabe") {
    // Nurikabe follows Kobo's generic marked-cell count, including preset
    // clue cells (encoded as crosses). Slitherlink counts decided edges.
    int done=0;for(char c:marks)done+=c=='#'||c=='x';
    return {done,d.slitherlink()?static_cast<int>(d.loop.edges.size()):d.width*d.height};
  }
  ProgressCounts result;
  for(int i=0;i<d.width*d.height;++i) {
    const bool playable=d.shakashaka()?d.triangles.playable(i):d.regions()?d.region.clues[i]==0:
        d.objects()?!d.object.locked(i):d.cellLoops()?!d.cellLoop.locked(i):d.shading()?!d.shade.locked(i):true;
    if(!playable)continue;
    ++result.total;
    // Placement boards count black and white marks; other imported grids
    // count every legal non-empty cell (including loop masks and numbers).
    result.done+=d.objects()?(marks[i]=='#'||marks[i]=='x'):marks[i]!='.';
  }
  return result;
}
}
