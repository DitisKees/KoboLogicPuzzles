#include "../overlay/VerifiedOta.h"
#include "../overlay/FillAPix.h"
#include "../overlay/LibraryModel.h"
#include "../overlay/LibraryStore.h"
#include "../overlay/PuzzleProgress.h"
#include "../overlay/CatalogFilters.h"
#include "../overlay/OtaFeed.h"
#include <cassert>
#include <iostream>

#include "../overlay/PuzzleUi.h"
#include "../overlay/FtpPaths.h"
#include "../overlay/HashiSwipe.h"
#include "../overlay/EdgeGestures.h"
#include "../overlay/LoopView.h"
#include "../overlay/GalaxiesView.h"
#include "../overlay/LogigramView.h"

void testHashiSwipeAndFtpPaths() {
  using namespace klp;
  GridViewport viewport;
  const auto view=viewport.view(PuzzleLayout::make(552,768).board,10,10);
  TouchMotion motion;
  motion.begin({100,100},{1,1},view);
  assert(!hashiReleaseMoves(motion,{103,104},true,false,false));
  assert(hashiReleaseMoves(motion,{112,100},true,true,false));
  assert(hashiReleaseMoves(motion,{130,100},true,false,true));
  assert(hashiReleaseMoves(motion,{180,100},false,false,false));
  motion.move({120,100});
  assert(hashiReleaseMoves(motion,{101,100},true,false,false));
  HashiGraph graph;
  assert(graph.build(7,3,"2..2..1.............."));
  GridView swipeView{{0,0,140,60},20,7,3,0,0};
  const auto point=[&](Cell c){return swipeView.cellRect(c).center();};
  const auto a=point({0,0}),b=point({3,0}),c=point({6,0});
  assert(hashiSwipeEdge(graph,swipeView,a,b)==graph.edgeBetween(0,1));
  assert(hashiSwipeEdge(graph,swipeView,b,a)==graph.edgeBetween(0,1));
  assert(hashiSwipeEdge(graph,swipeView,a,{b.x-14,b.y+2})==graph.edgeBetween(0,1));
  assert(hashiSwipeEdge(graph,swipeView,a,{a.x+16,a.y})==graph.edgeBetween(0,1));
  assert(hashiSwipeEdge(graph,swipeView,a,a)==-1);
  // A directional flick selects the immediate neighbor even when it
  // overshoots it, rather than trying to connect to the second island.
  assert(hashiSwipeEdge(graph,swipeView,a,c)==graph.edgeBetween(0,1));
  assert(hashiSwipeEdge(graph,swipeView,a,{b.x,b.y+30})==-1);
  assert(hashiSwipeEdge(graph,swipeView,a,{a.x+8,a.y+1})==graph.edgeBetween(0,1));
  assert(hashiFlick(graph,swipeView,a,{a.x+4,a.y+1}).kind==HashiFlickKind::Tap);
  assert(hashiFlick(graph,swipeView,a,{a.x+10,a.y+10}).kind==HashiFlickKind::Diagonal);
  assert(hashiFlick(graph,swipeView,a,{a.x,a.y+12}).kind==HashiFlickKind::NoNeighbor);
  // The actual contact start, not the island center, defines direction.
  // Even when a flick starts left of center and ends inside that island.
  GridView large{{0,0,448,192},64,7,3,0,0};
  Point left{12,32};assert(hashiSwipeEdge(graph,large,left,{24,33})==graph.edgeBetween(0,1));
  HashiTouchMotion flick;
  flick.begin(a,{0,0},swipeView);flick.move({a.x+9,a.y+1});
  assert(flick.flick(graph,swipeView,a,{a.x+1,a.y}).edge==graph.edgeBetween(0,1));
  // A stale or reset trace cannot turn another contact into a bridge.
  assert(flick.flick(graph,swipeView,b,b).kind==HashiFlickKind::Tap);
  flick.reset();assert(flick.flick(graph,swipeView,a,a).kind==HashiFlickKind::Tap);
  // A missed press still has a raw release pair.
  assert(flick.flick(graph,swipeView,a,{a.x+8,a.y}).edge==graph.edgeBetween(0,1));
  // A neighbor outside the viewport is intentionally not edited.
  GridView clipped{{0,0,40,60},20,2,3,0,0};
  assert(hashiFlick(graph,clipped,a,{a.x+12,a.y}).kind==HashiFlickKind::NoNeighbor);
  Preferences prefs;
  assert(prefs.setHidden("hashi",true)&&prefs.hidden("hashi")&&prefs.hiddenId("hashi-local-example"));
  assert(!prefs.hidden("nonogram")&&!prefs.hiddenId("nonogram-webpbn-1"));
  for(auto type:games)if(std::string(type)!="nonogram")assert(prefs.setHidden(type,true));
  assert(!prefs.setHidden("nonogram",true)&&prefs.firstVisible()=="nonogram");
  assert(ratingOptions("slitherlink",false).size()==loopTilings.size());
  for(const auto& option:ratingOptions("slitherlink",false))assert(validLoopTiling(option.first));
  assert(namedSelection("square,honeycomb",ratingOptions("slitherlink",false))=="Squares, Honeycomb");
  assert(namedSelection("unknown-id",ratingOptions("slitherlink",false))=="1 selected");
  assert(ftpName("Book title.epub"));
  assert(!ftpName("../Book.epub"));
  assert(!ftpName("CROSSP~1"));
  assert(!ftpName("file. "));
  assert(!ftpName("a\\b"));
  assert(!ftpName("a/b"));
  assert(!ftpName("a\r\nRETR other"));
}
void testPhysicalSwipe() {
  using namespace klp;
  FillAPix board;
  GridViewport viewport;
  const auto view=viewport.view(PuzzleLayout::make(552,768).board,board.width,board.height);
  const auto point=[&](Cell c) { return view.cellRect(c).center(); };
  TouchMotion motion;
  // No intermediate held samples: the release endpoint must fill the row.
  motion.begin(point({0,0}),{0,0},view);
  assert(trackGridStroke(board,motion,view,InputMode::Fill,point({5,0})));
  assert(board.finishStroke());
  for(int x=0;x<=5;++x) assert(board.at({x,0})==Mark::Black);
  assert(board.at({6,0})==Mark::Unknown);
  assert(board.undo() && board.marks==board.blank());
  assert(board.redo() && board.at({5,0})==Mark::Black);
  // A held sample begins the stroke; the final sample extends it and preserves
  // the original axis. A single undo restores all affected cells.
  motion.begin(point({1,1}),{1,1},view);
  assert(trackGridStroke(board,motion,view,InputMode::Cross,point({1,2})));
  assert(!trackGridStroke(board,motion,view,InputMode::Cross,point({2,5}),true));
  assert(board.finishStroke());
  for(int y=1;y<=5;++y) assert(board.at({1,y})==Mark::White);
  assert(board.at({2,5})==Mark::Unknown);
  assert(board.undo() && board.at({1,5})==Mark::Unknown);
  // Short, deliberate release classified as a reader tap still draws between
  // cells, whereas a small lift/drift inside the starting cell stays a tap.
  motion.begin(point({2,2}),{2,2},view);
  assert(!trackGridStroke(board,motion,view,InputMode::Fill,
                          {motion.start.x+3,motion.start.y+4},true));
  assert(!board.strokeActive());
  assert(trackGridStroke(board,motion,view,InputMode::Fill,point({3,2}),true));
  assert(board.finishStroke() && board.at({3,2})==Mark::Black);
  // A release off-grid is clamped, never writes beyond the visible board.
  motion.begin(point({0,3}),{0,3},view);
  assert(trackGridStroke(board,motion,view,InputMode::Fill,{view.bounds.x+view.bounds.w+50,point({0,3}).y}));
  assert(board.finishStroke() && board.at({view.columns-1,3})==Mark::Black);
  // A multi-contact/suppressed release cancels rather than commits.
  const auto before=board.marks;
  motion.begin(point({0,4}),{0,4},view);
  assert(trackGridStroke(board,motion,view,InputMode::Fill,point({2,4})));
  board.cancelStroke(); motion.reset();
  assert(board.marks==before && !board.strokeActive());
  motion.begin(point({0,4}),{0,4},view);
  assert(trackGridStroke(board,motion,view,InputMode::Pan,point({3,4})));
  assert(!board.strokeActive() && board.marks==before && motion.last.x==point({3,4}).x);
}

void testGrid() {
  using namespace klp;
  FillAPix p;
  assert(p.clue(0,0)==1 && p.clue(9,9)==0);
  assert(!p.solved());
  assert(p.clueState(9,9)==FillAPix::ClueState::Matched);
  assert(!p.set(-1,0,Mark::Black));
  assert(p.beginStroke({0,0},InputMode::Fill));
  assert(p.extendStroke({3,1})); // horizontal axis locks at the first movement
  assert(p.extendStroke({5,4}));
  assert(p.finishStroke());
  for(int x=0;x<6;++x) assert(p.at({x,0})==Mark::Black);
  assert(p.at({3,1})==Mark::Unknown);
  assert(p.check().errors>0 && p.check().conflicts>0);
  assert(p.undo() && p.at({0,0})==Mark::Unknown && p.at({5,0})==Mark::Unknown);
  assert(p.redo() && p.at({5,0})==Mark::Black);
  assert(p.beginStroke({0,0},InputMode::Fill)); // matching first cell erases whole stroke
  assert(p.extendStroke({2,0}) && p.finishStroke());
  assert(p.at({2,0})==Mark::Unknown && p.at({3,0})==Mark::Black);
  assert(p.undo() && p.canRedo());
  p.beginStroke({0,0},InputMode::Cross);
  p.cancelStroke();
  assert(p.at({0,0})==Mark::Black && p.canRedo());
  p.beginStroke({0,0},InputMode::Cycle);
  assert(p.finishStroke() && p.at({0,0})==Mark::White && !p.canRedo());
  p.beginStroke({0,0},InputMode::Cycle);
  assert(p.finishStroke() && p.at({0,0})==Mark::Unknown);
  p.beginStroke({0,0},InputMode::Cycle);
  assert(p.finishStroke() && p.at({0,0})==Mark::Black);
  assert(!p.beginStroke({0,0},InputMode::Pan) && !p.strokeActive());
  const auto checkpoint=p.marks;
  assert(p.replace(p.blank()) && p.replace(checkpoint));
  assert(p.undo() && p.marks==p.blank() && p.redo() && p.marks==checkpoint);

  FillAPix solution;
  for(int y=0;y<solution.height;++y) for(int x=0;x<solution.width;++x)
    if(solution.picture[y][x]=='#') solution.set(x,y,Mark::Black);
  assert(solution.solved()); // KOReader does not require filling every white square
  assert(solution.check().remaining==0 && solution.check().errors==0);
  for(int y=0;y<solution.height;++y) for(int x=0;x<solution.width;++x)
    if(solution.picture[y][x]!='#') solution.set(x,y,Mark::White);
  assert(solution.solved() && solution.clueState(9,9)==FillAPix::ClueState::Satisfied);
  const auto saved=solution.serialize();
  FillAPix restored;
  assert(restored.restore(saved) && restored.solved() && !restored.canUndo());
  assert(!restored.restore(saved.substr(0,saved.size()-1)) && restored.solved());
  auto invalid=saved; invalid.back()='9';
  assert(!restored.restore(invalid) && restored.solved());
  assert(restored.set(0,0,Mark::Black) && !restored.solved());
  assert(restored.check().firstError==0 && restored.check().errors==1);

  // History is bounded and branching after undo discards only redo states.
  GridMarks ring(2,2);
  for (int i=0;i<200;++i) assert(ring.set(0,0,i%2?Mark::White:Mark::Black));
  int undone=0;
  while (ring.undo()) ++undone;
  assert(undone==100);
  int redone=0;
  while (ring.redo()) ++redone;
  assert(redone==100 && ring.at({0,0})==Mark::White);
  assert(ring.undo() && ring.set(1,1,Mark::Black) && !ring.canRedo());
}
void testGridAssists() {
  using namespace klp;
  // Exhaustively compare short lines against enumerated complete patterns.
  for(int n=1;n<=6;++n) {
    std::vector<std::string> candidates;
    for(int bits=0;bits<(1<<n);++bits) {
      std::string pattern(n,'x');
      for(int i=0;i<n;++i) if(bits&(1<<i)) pattern[i]='#';
      candidates.push_back(pattern);
    }
    int states=1;for(int p=0;p<n;++p) states*=3;
    for(int k=0;k<states;++k) {
      std::string marks(n,'.');int v=k;
      for(int i=0;i<n;++i){marks[i]="#x."[v%3];v/=3;}
      for(const auto& seed:candidates) {
        const auto clues=blackRuns(seed);
        int count=0;std::string expected;
        for(const auto& candidate:candidates) {
          if(blackRuns(candidate)!=clues) continue;
          bool compatible=true;
          for(int i=0;i<n;++i) if(marks[i]!='.' && marks[i]!=candidate[i]) compatible=false;
          if(compatible){++count;expected=candidate;}
        }
        assert(uniqueLine(marks,clues)==(count==1?expected:""));
      }
    }
  }
  FillDefinition nonogram;nonogram.game="nonogram";nonogram.width=nonogram.height=2;
  nonogram.rowClues={{1},{1}};nonogram.columnClues={{1},{1}};
  FillAPix n(nonogram);GridAssists options;options.nonogramAutoTrivial=NonogramAssistMode::EveryMove;
  assert(!n.applyAssists(options));
  assert(n.set(0,0,Mark::White) && n.applyAssists(options));
  assert(FillAPix::apiMarks(n.marks)=="x##x" && n.solved());
  assert(n.undo() && FillAPix::apiMarks(n.marks)=="x...");
  assert(n.undo() && n.marks==n.blank());
  assert(n.redo() && n.redo() && n.solved());
  assert(!n.applyAssists(options));
  n.load({Mark::White,Mark::Unknown,Mark::Unknown,Mark::Unknown});
  assert(!n.applyAssists({}));
  FillDefinition tight; tight.game="nonogram";tight.width=3;tight.height=2;
  tight.rowClues={{1,1},{1}};tight.columnClues={{1},{1},{1}};
  FillAPix t(tight);assert(t.applyAssists(options,true) && FillAPix::apiMarks(t.marks)=="#x#x#x");
  GridAssists start;start.nonogramAutoTrivial=NonogramAssistMode::AtStart;
  FillAPix startOnly(tight);
  assert(!startOnly.applyAssists(start) && startOnly.marks==startOnly.blank());
  assert(startOnly.applyAssists(start,true) && FillAPix::apiMarks(startOnly.marks)=="#x#x#x");
  assert(startOnly.undo() && startOnly.marks==startOnly.blank());
  assert(!startOnly.applyAssists(start));
  assert(startOnly.redo() && startOnly.solved());
  assert(startOnly.replace(startOnly.blank()) && startOnly.applyAssists(start,true));
  FillAPix noAssist(tight);
  assert(!noAssist.applyAssists({},true) && noAssist.marks==noAssist.blank());
  FillAPix startThenMove(nonogram);
  assert(!startThenMove.applyAssists(start,true));
  assert(startThenMove.set(0,0,Mark::White) && !startThenMove.applyAssists(start));
  assert(FillAPix::apiMarks(startThenMove.marks)=="x...");
  assert(startThenMove.applyAssists(options) && startThenMove.solved());
  for(auto mode:{NonogramAssistMode::Off,NonogramAssistMode::AtStart,NonogramAssistMode::EveryMove})
    assert(parseNonogramAssistMode(nonogramAssistModeName(mode))==mode);
  assert(parseNonogramAssistMode("invalid")==NonogramAssistMode::Off);

  auto definition=[](int w,int h,int index,char clue) {
    FillDefinition d;d.width=w;d.height=h;d.clues.assign(w*h,'.');d.clues[index]=clue;
    return d;
  };
  GridAssists zero;zero.fillAutoZeros=true;
  GridAssists full;full.fillAutoMax=true;
  GridAssists matched;matched.fillAutoMatched=true;
  FillAPix z(definition(3,3,0,'0'));
  assert(!z.applyAssists(matched) && z.applyAssists(zero));
  assert(FillAPix::apiMarks(z.marks)=="xx.xx....");
  assert(z.undo() && z.marks==z.blank() && z.redo());
  z.load(z.blank());z.set(0,0,Mark::Black);
  assert(!z.applyAssists(zero));
  FillAPix corner(definition(3,3,0,'4'));
  assert(!corner.applyAssists(zero) && corner.applyAssists(full) && FillAPix::apiMarks(corner.marks)=="##.##....");
  FillAPix edge(definition(3,3,1,'6'));
  assert(edge.applyAssists(full) && FillAPix::apiMarks(edge.marks)=="######...");
  FillAPix center(definition(3,3,4,'9'));
  assert(center.applyAssists(full) && center.solved());
  center.load(center.blank());center.set(0,0,Mark::White);
  assert(!center.applyAssists(full));
  FillAPix thin(definition(1,3,1,'3'));assert(thin.applyAssists(full) && thin.solved());
  FillAPix one(definition(1,1,0,'1'));assert(one.applyAssists(full) && one.solved());
  FillAPix m(definition(3,3,4,'1'));
  assert(!m.applyAssists(matched) && m.set(1,1,Mark::Black) && m.applyAssists(matched));
  assert(FillAPix::apiMarks(m.marks)=="xxxx#xxxx" && m.clueState(1,1)==FillAPix::ClueState::Satisfied);
  assert(m.undo() && FillAPix::apiMarks(m.marks)=="....#...." && m.clueState(1,1)==FillAPix::ClueState::Matched);
  assert(m.undo() && m.marks==m.blank() && m.redo() && m.redo());
  m.load(m.blank());m.set(1,1,Mark::Black);m.set(0,0,Mark::Black);
  assert(!m.applyAssists(matched));
  auto d=definition(3,3,0,'4');d.clues[1]='4';
  FillAPix combined(d);full.fillAutoMatched=true;
  assert(combined.applyAssists(full) && FillAPix::apiMarks(combined.marks)=="##x##x...");

  const auto tools=ToolsLayout::make(552,768,true);
  assert(tools.settings.h>=44 && !tools.close.contains(tools.settings.center()));
  const auto dialog=AssistLayout::make(552,768);
  assert(dialog.count==3);
  for(int i=0;i<dialog.count;++i)if(auto toggle=dialog.toggles[i];true) assert(toggle.h>=44 && !dialog.close.contains(toggle.center()));
}
void testView() {
  using namespace klp;
  for(auto dimensions : {std::pair<int,int>{552,768},{768,552}}) {
    const auto layout=PuzzleLayout::make(dimensions.first,dimensions.second);
    for(const auto& button:layout.buttons) {
      assert(button.box.w>44 && button.box.h>=44);
      assert(layout.hit(button.box.center())==button.action);
      assert(!layout.board.contains(button.box.center()));
    }
    GridViewport viewport;
    int previous=0;
    for(int z=GridViewport::minZoom;z<=GridViewport::maxZoom;++z) {
      viewport.zoom=z;
      const auto v=viewport.view(layout.board,10,10);
      assert(v.cell>previous && v.bounds.x>=layout.board.x && v.bounds.y>=layout.board.y);
      assert(v.bounds.x+v.bounds.w<layout.board.x+layout.board.w);
      assert(v.bounds.y+v.bounds.h<layout.board.y+layout.board.h);
      Cell c;
      for(int y=0;y<v.rows;++y) for(int x=0;x<v.columns;++x) {
        assert(v.hit(v.cellRect({x,y}).center(),c) && c.x==x && c.y==y);
      }
      assert(!v.hit({v.bounds.x-1,v.bounds.y},c));
      assert(v.hit({v.bounds.x-100,v.bounds.y+v.bounds.h+100},c,true) && c.y==v.rows-1);
      previous=v.cell;
    }
    const auto zoomed=viewport.view(layout.board,10,10);
    assert(viewport.panTo(0,0,{300,300},{0,0},layout.board,10,10));
    auto v=viewport.view(layout.board,10,10);
    assert((v.firstX>0)==(v.columns<10) && (v.firstY>0)==(v.rows<10));
    viewport.reveal(layout.board,10,10,{9,9});
    v=viewport.view(layout.board,10,10);
    assert(v.contains({9,9}) && v.columns==zoomed.columns);
    const auto full=viewport.view(layout.board,10,10,true);
    assert(full.columns==10 && full.rows==10 && full.firstX==0 && full.firstY==0);
    viewport.reveal(layout.board,10,10,{0,0});
    assert(viewport.firstX==0 && viewport.firstY==0);
    assert(!viewport.changeZoom(1,layout.board,10,10));
    assert(viewport.changeZoom(-1,layout.board,10,10));
    TouchMotion touch;
    touch.begin({10,10},{0,0},viewport.view(layout.board,10,10));
    assert(!touch.move({14,14}) && !touch.dragging);
    assert(touch.move({35,10}) && touch.dragging);
    touch.reset(); assert(!touch.active);
  }
  // The compact toolbar leaves 35% more board area on the A4.
  const auto compact=PuzzleLayout::make(552,768);
  assert(compact.board.w==536 && compact.board.h==627);
  for (const auto& b:ToolsLayout::make(552,768).buttons)
    assert(b.box.w>=44 && b.box.h>=44);
  std::vector<std::vector<int>> runs(30,{1,2,1,1,1,1,1,1});
  auto gutters=NonogramGutters::make(compact.board,-2,runs,runs);
  assert(gutters.left==99 && gutters.top==99);
  GridViewport dense;
  dense.zoom=-2;
  auto small=dense.view(gutters.grid(compact.board),30,30);
  assert(small.cell==12 && small.columns==30 && small.rows==30);
  auto window=NonogramGutters::window(runs[0],gutters.left-3,gutters.pitch,[&](int n){return gutters.rowWidth(n);});
  assert(!window.overflow && window.first==0 && window.used==96);
  std::vector<int> many(25,1);
  window=NonogramGutters::window(many,100,gutters.pitch,[&](int n){return gutters.rowWidth(n);});
  assert(window.overflow && window.first==18 && window.used==96);
  std::vector<int> wide={12,1,10};
  window=NonogramGutters::window(wide,48,12,[&](int n){return gutters.rowWidth(n);});
  assert(!window.overflow && window.used==48);
  dense.reveal(compact.board,50,50,{40,40});
  const auto old=dense.view(compact.board,50,50);
  dense.zoomTo(2,old,compact.board,50,50,{40,40});
  assert(dense.view(compact.board,50,50).contains({40,40}));
  for(int cell:{12,15,20,25,32,64}) {
    const auto type=ClueTypography::fit(150,12,cell,16,2);
    assert(type.scale>0 && type.scale<=256 && type.advance*2+type.gap+2<=cell);
    assert(type.height+2<=16);
  }
  assert(ClueTypography::fit(150,12,20,16,2).scale==256);
  GridViewport large;
  const auto layout=PuzzleLayout::make(552,768);
  auto detail=large.view(layout.board,50,45);
  assert(detail.cell>=20 && detail.columns<50 && detail.rows<45);
  large.reveal(layout.board,50,45,{49,44});
  assert(large.view(layout.board,50,45).contains({49,44}));
  const auto full=large.view(layout.board,50,45,true);
  assert(full.columns==50 && full.rows==45);
}
void testLibrary() {
  using namespace klp;
  FillDefinition d{3,2,"fill-a-pix-janko-1","fill-a-pix:"+std::string(64,'a'),"Title","Janko","1.1.1.","#....."};
  // Only clues whose neighbourhood matches this solution are allowed.
  d.clues="1.0.1.";
  assert(d.valid());
  FillAPix p(d);
  assert(p.clueState(1,0)==FillAPix::ClueState::Absent);
  assert(p.set(0,0,Mark::Black) && p.solved());
  SavedBoard b{d,"http://192.168.1.4:8080","......","","",false,false,false};
  assert(b.valid() && b.updateMarks(p) && b.dirty);
  const std::string rev(32,'a');
  RemoteProgress remote{"......",rev,false,true};
  assert(!applyPull(b,remote) && b.marks=="#.....");
  b.markConflict(rev);
  assert(b.valid() && b.conflict);
  assert(applyPull(b,remote,true) && !b.dirty && b.revision==rev);
  assert(!applyPull(b,RemoteProgress{}) && b.revision==rev);
  assert(!safeId("fill-a-pix-../x") && !validOrigin("https://a@b") && !validOrigin("http://x:0"));
  assert((!ServerConfig{"http://localhost",std::string(64,'a')}.valid()));
  assert((ServerConfig{"https://example.com",std::string(64,'a')}.valid()));
  assert(urlEncode("a+/=")=="a%2B%2F%3D");
  d.clues[0]='9'; assert(!d.valid());
  FillAPix::Board parsed;
  assert(!FillAPix::parseApiMarks("..z",3,parsed));
}
void testCatalogRatings() {
  using namespace klp;
  LibrarySummary p;
  p.game="nonogram";
  assignRatings(p,{3.25,2,4.75});
  assert(p.difficultyQuarter==13 && p.solvability==2 && p.qualityHundredths==475);
  assert(puzzleRatings(p)=="Difficulty 3.25/5 | Line logic | Quality 4.75/5");
  for(int difficult=4;difficult<=20;++difficult) {
    assignRatings(p,{difficult/4.0,6});
    assert(p.difficultyQuarter==difficult && p.solvability==6);
    assert(puzzleRatings(p)=="Difficulty "+starRating(difficult*25)+" | Much guessing");
  }
  for(const auto& option:ratingOptions("nonogram",false)) {
    assignRatings(p,{2.5,static_cast<double>(std::stoi(option.first))});
    assert(puzzleRatings(p)=="Difficulty 2.5/5 | "+option.second);
  }
  assignRatings(p,{3.2,7,5.1});
  assert(puzzleRatings(p)=="Difficulty unrated | Solvability unknown");
  assignRatings(p,{});
  assert(puzzleRatings(p)=="Difficulty unrated | Solvability unknown");

  // Test all the named-rating games, not just Hashi.
  for(const std::string game:games) {
    if(game=="nonogram" || game=="fill-a-pix" || game=="slitherlink") continue;
    LibrarySummary summary;summary.game=game;
    FillDefinition definition;definition.game=game;
    for(const auto& difficulty:ratingOptions(game,true)) for(const auto& logic:ratingOptions(game,false)) {
      RatingInput input;input.namedDifficulty=difficulty.first;input.namedSolvability=logic.first;
      assignRatings(summary,input);assignRatings(definition,input);
      assert(summary.namedDifficulty==difficulty.first && summary.namedSolvability==logic.first);
      const auto expected="Difficulty "+difficulty.second+" | "+(logic.first=="unknown"?"Solvability unknown":logic.second);
      assert(puzzleRatings(summary)==expected && puzzleRatings(definition)==expected);
    }
    assignRatings(summary,{0,0,0,-1,"easy,hard","not_a_rating"});
    assert(puzzleRatings(summary)=="Difficulty unrated | Solvability unknown");
  }
  p=LibrarySummary{};p.game="slitherlink";
  for(const auto& difficulty:ratingOptions(p.game,true)) for(const auto& tiling:ratingOptions(p.game,false)) {
    p.loopTiling=singleRatingId(p.game,false,tiling.first);
    assignRatings(p,{0,0,0,-1,difficulty.first,"basic_logic"});
    assert(puzzleRatings(p)=="Difficulty "+difficulty.second+" | "+tiling.second+" | Basic logic");
  }
  p.loopTiling=singleRatingId(p.game,false,"not-a-tiling");
  assignRatings(p,{});
  assert(puzzleRatings(p)=="Difficulty unrated | Tiling unknown | Solvability unknown");

  p=LibrarySummary{};
  assert(p.game=="fill-a-pix" && puzzleRatings(p)=="Solvability unknown");
  assignRatings(p,{4,5,4.35,0,"","advanced_logic"});
  assert(puzzleRatings(p)=="Advanced logic | Quality 4.35/5 | Complexity 0%");
  assignRatings(p,{0,0,4.5,100});
  assert(puzzleRatings(p)=="Solvability unknown | Quality 4.5/5 | Complexity 100%");
  assignRatings(p,{0,0,0,101});
  assert(puzzleRatings(p)=="Solvability unknown");
  assert(starRating(400)=="4/5" && starRating(405)=="4.05/5");
}
void testSolvedSyncPolicy() {
  using namespace klp;
  const std::string server="https://puzzles.example.net";
  const std::string revision(32,'a'),otherRevision(32,'b');
  assert(!Preferences{}.removeSyncedSolved);
  LibrarySummary summary;
  summary.origin=server;
  summary.completed=true;
  summary.revision=revision;
  assert(summary.syncedSolved() && summary.skipSolvedSync(false));
  assert(!summary.needsProgressIndex(server,false));
  // Opting in requires a fresh confirmation before local deletion.
  assert(!summary.skipSolvedSync(true) && summary.needsProgressIndex(server,true));
  assert(!summary.needsProgressIndex("https://other.example.net",true));
  summary.dirty=true;
  assert(!summary.syncedSolved() && !summary.skipSolvedSync(false) && !summary.needsProgressIndex(server,true));
  summary.conflict=true;
  assert(!summary.syncedSolved() && !summary.skipSolvedSync(true));
  summary.dirty=summary.conflict=false;
  summary.readable=false;
  assert(!summary.syncedSolved() && !summary.needsProgressIndex(server,true));
  summary.readable=true;
  summary.completed=false;
  assert(!summary.syncedSolved() && summary.needsProgressIndex(server,false));
  summary.completed=true;
  summary.revision.clear();
  assert(!summary.syncedSolved() && !summary.skipSolvedSync(false));
  summary.revision="bad";
  assert(!summary.syncedSolved());

  FillDefinition definition;
  definition.width=definition.height=1;
  definition.game="nonogram";
  definition.id="nonogram-webpbn-12";
  definition.key="nonogram-collection-"+std::string(64,'a');
  definition.rowClues=definition.columnClues={{1}};
  SavedBoard local{definition,server,".","","",false,false,false};
  assert(local.valid() && local.updateMarks("#",true));
  // A solved board is still pending until its receipt is acknowledged.
  assert(local.valid() && !local.syncedSolved());
  assert(!local.matchesSyncedSolved(server,revision));
  local.acknowledge(revision);
  assert(local.valid() && local.matchesSyncedSolved(server,revision));
  assert(!local.matchesSyncedSolved(server,otherRevision));
  assert(!local.matchesSyncedSolved("https://other.example.net",revision));
  local.markConflict(otherRevision);
  assert(!local.matchesSyncedSolved(server,revision));
  assert(applyPull(local,{".",otherRevision,false,true},true));
  assert(!local.syncedSolved() && !local.matchesSyncedSolved(server,otherRevision));
  assert(local.updateMarks("#",true) && !local.syncedSolved());
  local.acknowledge(otherRevision);
  assert(local.matchesSyncedSolved(server,otherRevision));
  assert(local.updateMarks(".",false) && !local.syncedSolved());
}
void testSlitherlinkStrokeStyle() {
  using namespace klp;
  for(double pitch:{8,16,24,48,80,150}) {
    const auto style=LoopStrokeStyle::forPitch(pitch);
    assert(style.guide==(pitch>=16?2:1));
    assert(style.wall>=style.guide+3 && style.wall<=9);
    assert(style.crossStroke>=2 && style.crossStroke<=3);
    const auto cross=LoopCrossGeometry::make({0,0},{pitch,0},style);
    assert(cross.center.x==pitch/2 && cross.center.y==0);
    assert(cross.unit.x==1 && cross.unit.y==0);
    assert(cross.radius<=pitch/4 && cross.gap>cross.radius && cross.gap<=pitch*.45);
  }
  const auto style=LoopStrokeStyle::forPitch(60);
  // A short diagonal inside a tiling with long sides still fits its own edge.
  const auto cross=LoopCrossGeometry::make({0,0},{3,4},style);
  assert(cross.center.x==1.5 && cross.center.y==2);
  assert(cross.unit.x==.6 && cross.unit.y==.8);
  assert(cross.radius==1.25 && cross.stroke==1 && cross.gap<=2.25);
  assert(LoopCrossGeometry::make({1,1},{1,1},style).radius==0);
  assert(LoopStrokeStyle::forPitch(8,true).wall==2);
  assert(loopClueInk(0,16)==4&&loopClueInk(2,16)==4);
  assert(loopClueInk(1,16)==2&&loopClueInk(1,7)==3);
}
void testNonogramAutoCross() {
  using namespace klp;
  FillDefinition d;d.game="nonogram";d.width=d.height=4;
  d.rowClues={{2},{1},{1},{2}};d.columnClues={{1},{1},{1,1},{2}};
  auto marks=[](const FillAPix& p){return FillAPix::apiMarks(p.marks);};
  auto load=[](FillAPix& p,std::string_view value) {
    FillAPix::Board board;
    assert(FillAPix::parseApiMarks(std::string(value),p.cells,board));
    p.load(board);
  };
  auto tap=[](FillAPix& p,int x,int y,InputMode mode) {
    assert(p.beginStroke({x,y},mode) && p.finishStroke());
  };

  FillAPix p(d);
  assert(!p.autoCrossAtStart());
  tap(p,3,0,InputMode::Cross);
  assert(p.beginStroke({0,0},InputMode::Fill));
  assert(p.extendStroke({1,0}));
  // A swipe is provisional; finish both rows and columns only on release.
  assert(marks(p)=="##.x............");
  assert(p.finishStroke() && marks(p)=="##xxxx..xx..xx..");
  assert(!p.applyAssists({})); // Auto-cross is independent of trivial-line mode.
  assert(p.undo() && marks(p)=="##.x............");
  assert(p.undo() && marks(p)=="...x............");
  assert(p.redo() && marks(p)=="##.x............");
  assert(p.redo() && marks(p)=="##xxxx..xx..xx..");

  // Clearing an automatic cross, or crossing an already finished line,
  // must not immediately re-cross the line.
  tap(p,2,0,InputMode::Clear);
  assert(marks(p)=="##.xxx..xx..xx..");
  tap(p,2,1,InputMode::Cross);
  assert(marks(p)=="##.xxxx.xx..xx..");
  // An unrelated fill can finish column 3, but must not re-cross row 0.
  tap(p,3,2,InputMode::Fill);
  tap(p,3,3,InputMode::Fill);
  assert(p.at({2,0})==Mark::Unknown);
  // A completed line that is broken and then completed again is eligible.
  tap(p,1,0,InputMode::Clear);
  tap(p,1,0,InputMode::Fill);
  assert(p.at({2,0})==Mark::White);

  // Equal black counts are not enough: the runs themselves must match.
  FillAPix mismatch(d);
  load(mismatch,"#...............");
  tap(mismatch,2,0,InputMode::Fill);
  assert(marks(mismatch)=="#.#.............");
  mismatch.beginStroke({1,0},InputMode::Fill);
  mismatch.cancelStroke();
  assert(marks(mismatch)=="#.#............." && !mismatch.finishStroke());

  // A load or checkpoint restoration preserves even uncrossed matched lines.
  FillAPix restored(d);
  load(restored,"##..............");
  assert(marks(restored)=="##.............." && !restored.canUndo());
  tap(restored,3,3,InputMode::Cross);
  assert(marks(restored)=="##.............x");
  const auto checkpoint=restored.marks;
  tap(restored,3,2,InputMode::Fill);
  assert(restored.replace(checkpoint) && marks(restored)=="##.............x");

  // Empty clues are auto-crossed at puzzle start and after restart, as a
  // separate action. Reopening the exact same marks does not apply the pass.
  FillDefinition empty;empty.game="nonogram";empty.width=4;empty.height=3;
  empty.rowClues={{1},{1,1},{}};empty.columnClues={{2},{},{1},{}};
  FillAPix start(empty);
  assert(start.autoCrossAtStart() && marks(start)==".x.x.x.xxxxx");
  assert(!start.autoCrossAtStart());
  assert(start.undo() && start.marks==start.blank());
  assert(start.redo() && marks(start)==".x.x.x.xxxxx");
  tap(start,0,0,InputMode::Fill);
  assert(start.replace(start.blank()));
  assert(start.autoCrossAtStart() && marks(start)==".x.x.x.xxxxx");
  assert(start.undo() && start.marks==start.blank());
  assert(start.undo() && marks(start)=="#xxx.x.xxxxx");

  // The optional unique-line assist still follows the auto-cross step.
  FillDefinition tiny;tiny.game="nonogram";tiny.width=tiny.height=2;
  tiny.rowClues={{1},{1}};tiny.columnClues={{1},{1}};
  FillAPix assisted(tiny);
  GridAssists options;options.nonogramAutoTrivial=NonogramAssistMode::EveryMove;
  tap(assisted,0,0,InputMode::Fill);
  assert(marks(assisted)=="#xx.");
  assert(assisted.applyAssists(options) && marks(assisted)=="#xx#" && assisted.solved());
  assert(assisted.undo() && marks(assisted)=="#xx.");
  assert(assisted.undo() && marks(assisted)=="#...");
  assert(assisted.undo() && assisted.marks==assisted.blank());

  // Fill-a-Pix should not gain an unconditional assist.
  FillAPix fill;
  assert(!fill.autoCrossAtStart());
  tap(fill,0,0,InputMode::Fill);
  assert(marks(fill)==("#"+std::string(fill.cells-1,'.')));
}
void testNonogram() {
  using namespace klp;
  FillDefinition d;
  d.game="nonogram";d.width=4;d.height=3;d.id="nonogram-webpbn-12";
  d.key="nonogram-collection-"+std::string(64,'a');
  d.rowClues={{1},{1,1},{}};d.columnClues={{2},{},{1},{}};
  d.solution="#...#.#.....";
  assert(d.valid());
  auto invalid=d;invalid.rowClues[0]={5};assert(!invalid.valid());
  invalid=d;invalid.solution[0]='.';assert(!invalid.valid());
  invalid=d;invalid.columnClues[0]={0};assert(!invalid.valid());
  FillAPix p(d);
  assert(!p.solved() && p.clue(0,0)==-1 && p.check().conflicts==0);
  assert(p.set(1,0,Mark::Black) && p.lineState(false,1)==FillAPix::ClueState::Conflict);
  assert(p.check().errors==1 && p.check().firstError==1);
  assert(p.undo());
  assert(p.set(0,0,Mark::Black) && p.set(0,1,Mark::Black) && p.set(2,1,Mark::Black) && p.solved());
  assert(p.check().errors==0 && p.check().unfinished==0);
  SavedBoard b{d,"http://localhost","............","","",false,false,false};
  assert(b.valid() && b.updateMarks(p) && b.completed && b.dirty);
  assert(!safeId("nonogram-webpbn-0") && !safeId("nonogram-collection-../x"));
  assert(validKey(d.key));
  auto wrong=b;wrong.definition.key="fill-a-pix:"+std::string(64,'b');assert(!wrong.valid());
  // The KOReader marks the first fixed run while the rest is unsolved.
  auto partial=analyzeLine("##.....",{2,1});
  assert(!partial.complete && !partial.impossible && partial.done(0) && !partial.done(1));
  assert(analyzeLine("...##....",{2,2}).fulfilled==0); // run index is ambiguous
  assert(analyzeLine("##....#",{2,1}).complete);
  assert(analyzeLine(".......",{}).complete);
  assert(analyzeLine("###....",{2,1}).impossible);
  assert(!analyzeLine("###....",{2,1}).done(0));
  assert(analyzeLine("##x....",{2,1}).done(0));
  assert(analyzeLine(std::string(49,'.')+"#",{1,1}).done(1));
  assert(analyzeLine(std::string(50,'.'),Runs(25,1)).fulfilled==0);
  assert(analyzeLine(std::string(50,'#'),{50}).complete);
  // Undo must immediately remove a strike; redo restores it.
  FillAPix progress(d);
  assert(progress.set(0,0,Mark::Black) && progress.lineClues(true,0).done(0));
  assert(progress.undo() && !progress.lineClues(true,0).done(0));
  assert(progress.redo() && progress.lineClues(true,0).done(0));
  // Brute force all partial 5-cell lines and every attainable clue pattern.
  for(int encoded=0;encoded<243;++encoded) {
    auto n=encoded;std::string partial;
    for(int i=0;i<5;++i) {partial+=".#x"[n%3];n/=3;}
    for(int clueBits=0;clueBits<32;++clueBits) {
      std::string example;
      for(int i=0;i<5;++i) example+=(clueBits&(1<<i))?'#':'.';
      auto runs=blackRuns(example);bool expected=false;
      uint32_t expectedDone=(uint32_t{1}<<runs.size())-1;
      std::vector<int> starts(runs.size(),-1);
      for(int bits=0;bits<32;++bits) {
        std::string solution;bool compatible=true;
        for(int i=0;i<5;++i) {
          const bool black=(bits&(1<<i))!=0;
          solution+=black?'#':'.';
          if((partial[i]=='#' && !black) || (partial[i]=='x' && black)) compatible=false;
        }
        if(compatible && blackRuns(solution)==runs) {
          expected=true;
          int run=0;
          for(int i=0;i<5;++i) {
            if(solution[i]!='#') continue;
            const int first=i;
            while(i+1<5 && solution[i+1]=='#') ++i;
            if(starts[run]>=0 && starts[run]!=first) expectedDone&=~(uint32_t{1}<<run);
            starts[run]=first;
            for(int j=first;j<=i;++j)
              if(partial[j]!='#') expectedDone&=~(uint32_t{1}<<run);
            ++run;
          }
        }
      }
      assert(feasibleLine(partial,runs)==expected);
      const auto status=analyzeLine(partial,runs);
      assert(status.impossible==!expected);
      assert(status.complete==(blackRuns(partial)==runs));
      assert(status.fulfilled==(expected?expectedDone:0));
    }
  }
}
void testFilters() {
  using namespace klp;
  std::string result;
  assert(normalizeFilter(FilterField::Width," 10 , 20 - 30 ",result) && result=="10,20-30");
  assert(normalizeFilter(FilterField::Difficulty,"2.50, 3-4.25",result) && result=="2.5,3-4.25");
  assert(normalizeFilter(FilterField::Solvability,"1,3,6",result) && result=="1,3,6");
  assert(normalizeFilter(FilterField::Source,"grandgames,sen-ltd",result) && result=="grandgames,sen-ltd");
  assert(!normalizeFilter(FilterField::Width,"0,50",result));
  assert(!normalizeFilter(FilterField::Width,"50-51",result));
  assert(!normalizeFilter(FilterField::Difficulty,"2.1",result));
  assert(!normalizeFilter(FilterField::Solvability,"1-3",result));
  assert(!normalizeFilter(FilterField::Source,"janko,&x",result));
  assert(!normalizeFilter(FilterField::Width,"10,",result));
  CatalogFilters f;assert(f.valid("fill-a-pix") && f.value(0)=="1-50");
  f.values[2]="3.5";assert(f.valid("nonogram") && !f.valid("fill-a-pix"));
}
void testHashi() {
  using namespace klp;
  FillDefinition d;d.game="hashi";d.width=d.height=5;
  d.id=d.key="hashi-local-"+std::string(64,'a');
  d.clues="2...2...............2...2";d.solution="1111";
  assert(d.valid() && identityMatches(d.id,d.key,"hashi"));
  auto g=d.hashiGraph();assert(g.islands.size()==4 && g.edges.size()==4);
  assert(g.edgeBetween(0,1)==0 && g.edgeBetween(0,2)==1 && g.edgeBetween(1,3)==2 && g.edgeBetween(2,3)==3);
  assert(g.validMarks("2..2") && !g.validMarks("2..2",true));
  auto closed=g.analyze("2..2");assert(closed.groups==2 && closed.closedGroups==2 && closed.degreesMatch && !closed.complete);
  HashiBoard b(g,d.solution,g.blank());assert(b.edit(0,HashiMode::Bridge) && b.marks=="1...");
  assert(b.edit(0,HashiMode::Bridge) && b.marks=="2..." && b.firstError()==0);
  assert(b.undo() && b.marks=="1..." && b.redo() && b.marks=="2...");
  assert(b.edit(0,HashiMode::NoBridge) && b.marks=="x..." && b.firstError()==0);
  assert(b.edit(0,HashiMode::Clear) && b.marks=="....");
  assert(b.replace("1111") && b.state.complete);
  assert(b.undo() && !b.state.complete && b.redo() && b.state.complete);
  SavedBoard saved{d,"http://localhost",blankMarks(d),"","",false,false,false};
  assert(saved.valid() && saved.updateMarks(b.marks,b.state.complete) && saved.dirty && saved.valid());
  auto rev=std::string(32,'b');
  assert(!applyPull(saved,{"2..2",rev,true,true},true));
  assert(applyPull(saved,{"1x..",rev,false,true},true) && saved.valid() && saved.marks=="1x..");
  auto wrong=saved;wrong.definition.key="hashi-local-"+std::string(64,'c');assert(!wrong.valid());
  HashiGraph cross;
  std::string grid(25,'.');for(int pos:{2,10,14,22}) grid[pos]='1';
  assert(cross.build(5,5,grid) && cross.edges.size()==2 && cross.crosses(0,1));
  HashiBoard crossing(cross,"",cross.blank());assert(crossing.edit(0,HashiMode::Bridge));
  assert(!crossing.edit(1,HashiMode::Bridge) && !cross.validMarks("11"));
  assert(crossing.edit(1,HashiMode::NoBridge) && crossing.marks=="1x");
  CatalogFilters f;f.values[2]="easy,hard";f.values[3]="basic_logic,unknown";assert(f.valid("hashi") && !f.valid("nonogram"));
  f.values[2]="2.5";assert(!f.valid("hashi"));
  // Large valid rectangular graph: a chain of 50 islands.
  HashiGraph longBoard;std::string chain(50,'2');chain.front()=chain.back()='1';
  assert(longBoard.build(50,1,chain) && longBoard.validSolution(std::string(49,'1')));
  // The maximum generated sizes can contain many more edges than cells
  // on a small demo. All analysis/history stays bounded, even with 625 islands.
  HashiGraph dense;std::string layout(2500,'.');
  for(int x=0;x<50;x+=2) for(int y=0;y<50;y+=2) layout[y*50+x]='2';
  layout[0]=layout[48*50+48]='1';
  assert(dense.build(50,50,layout) && dense.islands.size()==625 && dense.edges.size()==1200);
  std::string solution;
  for(auto edge:dense.edges) {
    auto a=dense.islands[edge.first],b=dense.islands[edge.second];
    solution+=(a.x==b.x || (a.y==b.y && a.y==((a.x/2)%2==0?48:0)))?'1':'0';
  }
  assert(dense.validSolution(solution));
  HashiBoard large(dense,solution,dense.blank());
  for(int i=0;i<20;++i) assert(large.edit(i,HashiMode::NoBridge));
  int undos=0;while(large.undo()) ++undos;
  assert(undos>0 && undos<=10);

}
void testLoop() {
  using namespace klp;
  LoopGraph g;
  g.vertices={{0,0},{0,10},{10,0},{10,10}};
  g.edges={{0,1},{0,2},{1,2},{1,3},{2,3}};
  g.faces={{3,3,2,{0,1,2}},{7,7,2,{2,3,4}}};
  assert(g.valid() && g.validSolution("##.##") && g.validMarks("##x##",true));
  assert(!g.validMarks("###..",true) && !g.validMarks("##..",false));
  auto state=g.analyze("##...");
  assert(state.faceState[0]==1 && state.fulfilledEdge[2] && state.groups.size()==1 && state.groups[0].length==2);
  assert(state.groups[0].endpoints==2 && !state.complete);
  auto junction=g.analyze("#.##.");assert(junction.junctions==1);
  auto bad=g.analyze("###..");assert(bad.badFaces==1);
  LoopGraph restored;assert(restored.restore(g.compact()) && restored.compact()==g.compact());
  assert(!restored.restore(g.compact()+"99,"));
  LoopBoard board(g,"#....");assert(board.replace("##...") && board.undo() && board.marks=="#....");
  assert(board.redo() && board.replace("##x##") && board.state.complete);
  assert(LoopGraph::label(0)=="A" && LoopGraph::label(25)=="Z" && LoopGraph::label(26)=="AA");
  // Two disconnected closed loops must never be accepted as solved.
  LoopGraph disconnected=g;
  disconnected.vertices.insert(disconnected.vertices.end(),{{20,0},{20,10},{30,0},{30,10}});
  disconnected.edges.insert(disconnected.edges.end(),{{4,5},{4,6},{5,6},{5,7},{6,7}});
  disconnected.faces.push_back({23,3,2,{5,6,7}});disconnected.faces.push_back({27,7,2,{7,8,9}});
  assert(disconnected.valid() && !disconnected.validMarks("##.####.##",true));
  auto ranked=disconnected.analyze("#....##...");
  assert(ranked.groups.size()==2 && ranked.groups[ranked.edgeGroup[5]].rank==0 && ranked.groups[ranked.edgeGroup[0]].rank==1);
  FillDefinition d;d.game="slitherlink";d.id="slitherlink-"+std::string(64,'a');d.key="slitherlink:"+std::string(64,'b');
  d.width=d.height=1;d.loop=g;d.loopTiling="triangular";d.solution="##.##";
  assert(d.valid() && identityMatches(d.id,d.key,d.game));
  SavedBoard saved{d,"http://localhost",g.blank(),"","",false,false,false};
  assert(saved.valid() && applyPull(saved,{"##x##",std::string(32,'a'),true,true}) && saved.completed);
  CatalogFilters f;f.values[2]="normal,hard";f.values[3]="triangular,altair";
  assert(f.valid("slitherlink") && !f.valid("hashi") && std::string(filterName("slitherlink",3))=="tilingFilter");
}
void testLargeLoop() {
  using namespace klp;
  LoopGraph g;
  constexpr int n=50,stride=n+1;
  for(int x=0;x<=n;++x) for(int y=0;y<=n;++y) g.vertices.push_back({x*10,y*10});
  std::string solution;
  for(int x=0;x<=n;++x) for(int y=0;y<=n;++y) {
    auto v=static_cast<uint16_t>(x*stride+y);
    if(y<n){g.edges.push_back({v,static_cast<uint16_t>(v+1)});solution+=(x==0||x==n)?'#':'.';}
    if(x<n){g.edges.push_back({v,static_cast<uint16_t>(v+stride)});solution+=(y==0||y==n)?'#':'.';}
  }
  auto edge=[&](int a,int b) {
    auto it=std::lower_bound(g.edges.begin(),g.edges.end(),LoopEdge{static_cast<uint16_t>(a),static_cast<uint16_t>(b)},[](auto l,auto r){return l.first<r.first||(l.first==r.first&&l.second<r.second);});
    assert(it!=g.edges.end()&&it->first==a&&it->second==b);return static_cast<uint16_t>(it-g.edges.begin());
  };
  for(int x=0;x<n;++x) for(int y=0;y<n;++y) {
    int a=x*stride+y;
    LoopFace f{x*10+5,y*10+5,0,{edge(a,a+1),edge(a,a+stride),edge(a+1,a+stride+1),edge(a+stride,a+stride+1)}};
    std::sort(f.edges.begin(),f.edges.end());
    for(auto e:f.edges) f.clue+=solution[e]=='#';
    g.faces.push_back(std::move(f));
  }
  assert(g.vertices.size()==2601&&g.edges.size()==5100&&g.faces.size()==2500);
  assert(g.valid()&&g.validSolution(solution));
  LoopGraph restored;assert(restored.restore(g.compact())&&restored.validSolution(solution));
  Rect region{8,56,536,627};LoopViewport viewport(g);
  auto fit=viewport.view(region);auto a=fit.screen({0,0}),b=fit.screen({500,500});
  assert(a.x>=region.x&&b.x<region.x+region.w&&a.y>=region.y&&b.y<region.y+region.h);
  viewport.zoomTo(region,5);viewport.reveal(region,{0,0});
  auto zoom=viewport.view(region);
  assert(zoom.scale>fit.scale);
  a=zoom.screen({0,0});b=zoom.screen({500,500});
  assert(zoom.clip(a,b)&&b.x<region.x+region.w&&b.y<region.y+region.h);
  auto p=zoom.screen({0,5});assert(zoom.hit(g,{static_cast<int>(std::lround(p.x)),static_cast<int>(std::lround(p.y))},6)==0);
}
void testGalaxies() {
  using namespace klp;
  GalaxyGraph g{3,2,{{2,1,true},{5,2,false},{2,3,false}},true};
  assert(g.valid()&&g.edgeCount()==7&&g.horizontal(1,1)==1&&g.vertical(0,1)==3&&g.vertical(1,2)==6);
  auto core=g.coreOwners();
  assert(!g.canMark(2,'#',core)&&!g.canMark(3,'#',core)&&!g.canMark(5,'#',core));
  assert(g.canMark(2,'x',core)&&g.canMark(4,'#',core));
  assert(!g.analyze(".......").complete);
  auto s=g.analyze("##xx#.#");
  assert(s.complete&&s.closedCells==6&&s.color[0]==2&&s.color[1]==2&&s.color[2]==1);
  assert(g.validSolution("##xx#x#")&&!g.validSolution("##xx#.#"));
  assert(g.validMarks("..#....")&&!g.validMarks("..#....",true)); // legacy sync can carry blocked walls
  assert(g.analyze("..#....").blockedWalls==1);
  assert(!g.analyze("##xx..#").complete);
  EdgeBoard<GalaxyGraph> board(g,"#......");
  assert(board.replace("##xx#.#")&&board.state.complete&&board.undo()&&!board.state.complete&&board.redo());
  auto checkpoint=board.marks;assert(board.replace(g.blank())&&board.replace(checkpoint)&&board.state.complete);
  GalaxyGraph restored;assert(restored.restore(3,2,true,g.compact())&&restored.validSolution("##xx#x#"));
  assert(!restored.restore(3,2,true,g.compact()+"x"));
  GalaxyGraph invalid=g;invalid.centers.push_back({3,3,false});assert(!invalid.valid()); // overlapping center
  GalaxyGraph corner{2,2,{{2,2,false}},false};assert(corner.valid()&&corner.validSolution("xxxx"));
  for(int i=0;i<4;++i)assert(!corner.canMark(i,'#',corner.coreOwners()));
  GalaxyGraph single{1,2,{{1,2,false}},false};assert(single.valid()&&single.validSolution("x"));
  GalaxyGraph two{1,1,{{1,1,true}},false};assert(two.valid()&&two.validSolution(""));
  GalaxyGraph big;big.width=big.height=50;big.picture=true;
  for(int y=0;y<50;++y)for(int x=0;x<50;++x)big.centers.push_back({2*x+1,2*y+1,(x+y)%2==0});
  assert(big.valid()&&big.edgeCount()==4900&&big.validSolution(std::string(4900,'#')));
  assert(restored.restore(50,50,true,big.compact())&&restored.valid());
  LoopViewport view(6,4,2);Rect r{8,56,536,627};auto v=view.view(r);
  auto p=v.screen({3,2});
  assert(galaxyHit(g,v,{static_cast<int>(std::lround(p.x)),static_cast<int>(std::lround(p.y))})==1);
  p=v.screen({2,2});assert(galaxyHit(g,v,{static_cast<int>(std::lround(p.x)),static_cast<int>(std::lround(p.y))})<0);
  FillDefinition d;d.width=3;d.height=2;d.game="galaxies";d.galaxy=g;d.id=d.key="galaxies-"+std::string(64,'a');d.solution="##xx#x#";
  assert(d.valid()&&identityMatches(d.id,d.key,d.game)&&blankMarks(d)==".......");
  SavedBoard saved{d,"http://localhost",g.blank(),"","",false,false,false};
  assert(saved.valid()&&applyPull(saved,{"##xx#.#",std::string(32,'a'),true,true})&&saved.completed);
  CatalogFilters f;f.variant="picture";f.values[2]="hard,expert";f.values[3]="basic_logic,advanced_logic";
  assert(f.valid("galaxies")&&!f.valid("hashi"));f.variant="bad";assert(!f.valid("galaxies"));
}
void testLinkAPix() {
  using namespace klp;
  LinkGraph g;g.width=5;g.height=3;g.clues.assign(15,0);
  g.clues[0]=g.clues[3]=4;g.clues[7]=1;g.clues[10]=g.clues[14]=5;
  assert(g.valid()&&g.neighbor(4,1)==-1&&g.direction(4,5)==-1);
  auto solution=g.blank();assert(g.appendPath(solution,{0,1,2,3})&&g.appendPath(solution,{10,11,12,13,14}));
  assert(solution=="2aa8......2aaa8"&&g.validSolution(solution));
  auto solved=g.analyze(solution);assert(solved.complete&&solved.confirmed==2&&solved.required==2&&solved.ink[7]);
  assert(g.validMarks("28.............")&&!g.validMarks("28.............",true));
  assert(!g.validMarks("2..............")&&!g.validMarks("x..............")&&!g.validMarks(".99............"));
  assert(!g.validMarks(".....28........")); // reciprocal, but not anchored to a clue
  assert(!g.validMarks("2828...........",true));
  LinkGraph invalid=g;invalid.clues[14]=4;assert(!invalid.valid());
  auto state=g.analyze("2828...........");assert(state.valid&&state.paths.size()==2);
  LinkStroke stroke(g);assert(stroke.begin(state,1)&&stroke.extend(state,"2828...........",2));
  assert(stroke.complete()&&stroke.marks(state,"2828...........")=="2aa8...........");
  auto joined=stroke.marks(state,"2828...........");
  state=g.analyze(joined);assert(state.confirmed==1);
  assert(stroke.begin(state,0)&&stroke.extend(state,joined,1)); // shorten from a completed end
  auto shortened=stroke.marks(state,joined);assert(shortened==".2a8..........."&&g.validMarks(shortened));
  state=g.analyze(shortened);assert(stroke.begin(state,1)&&stroke.extend(state,shortened,0));
  assert(stroke.marks(state,shortened)==joined);
  state=g.analyze(joined);assert(stroke.begin(state,10)&&stroke.extend(state,joined,12));
  auto partial=stroke.marks(state,joined);assert(partial=="2aa8......2a8.."&&g.validMarks(partial));
  state=g.analyze(partial);assert(stroke.begin(state,12)&&stroke.extend(state,partial,14));
  assert(stroke.marks(state,partial)==solution&&stroke.complete());
  assert(g.firstError(partial,solution)==-1);
  state=g.analyze("....x..........");assert(stroke.begin(state,3)&&!stroke.extend(state,"....x..........",4));
  assert(std::string(stroke.feedback)=="That cell is marked white");
  state=g.analyze(g.blank());assert(stroke.begin(state,0)&&stroke.extend(state,g.blank(),5)); // valid bent prefix
  assert(g.firstError(stroke.marks(state,g.blank()),solution)==0);
  assert(stroke.extend(state,g.blank(),7)&&std::string(stroke.feedback)=="Choose an equal number");
  LinkGraph corner;corner.width=2;corner.height=2;corner.clues={3,0,0,3};
  auto bent=corner.blank();assert(corner.valid()&&corner.appendPath(bent,{0,1,3})&&corner.validSolution(bent)&&bent=="2c.1");
  LinkGraph single;single.width=single.height=1;single.clues={1};assert(single.valid()&&single.analyze(".").complete);
  LinkGraph restored;assert(restored.restore(5,3,g.compact())&&restored.clues==g.clues&&!restored.restore(5,3,g.compact()+"x"));
  LinkGraph big;big.width=big.height=50;big.clues.assign(2500,2);std::string full;
  for(int i=0;i<1250;++i)full+="28";
  assert(big.valid()&&big.validSolution(full)&&restored.restore(50,50,big.compact()));
  EdgeBoard<LinkGraph> board(g,joined);assert(board.replace(solution)&&board.state.complete&&board.undo()&&board.marks==joined&&board.redo());
  FillDefinition d;d.game="link-a-pix";d.width=5;d.height=3;d.link=g;d.id=d.key="link-a-pix-"+std::string(64,'a');d.solution=solution;
  assert(d.valid()&&identityMatches(d.id,d.key,d.game)&&blankMarks(d)==g.blank());
  SavedBoard local{d,"http://localhost",g.blank(),"","",false,false,false};
  assert(local.valid()&&applyPull(local,{partial,std::string(32,'a'),false,true})&&local.marks==partial);
  assert(!applyPull(local,{"2..............",std::string(32,'b'),false,true}));
  CatalogFilters f;f.values[2]="hard,expert";f.values[3]="basic_logic,advanced_logic";assert(f.valid("link-a-pix"));
  const auto compact=PuzzleLayout::make(552,768,false);
  assert(compact.hit({275,736})==Action::Pan&&compact.hit({352,736})==Action::Undo);
}
void testShading() {
  using namespace klp;
  ShadeGrid n{3,2,ShadeKind::Nurikabe,{1,0,1,0,0,0}};
  assert(n.valid()&&n.blank()=="x.x..."&&n.validMarks("x#x###",true));
  assert(!n.validMarks("x#x##.",true)&&!n.validMarks("##x###")&&!n.validMarks("xxxxx#",true));
  assert(n.analyze("xxx...").conflicts>0);
  ShadeGrid islands{4,2,ShadeKind::Nurikabe,{1,0,0,0,0,0,0,0}};
  assert(islands.valid()&&!islands.validMarks("x#######",true)); // 2x2 pool
  assert(n.analyze("x#x.##").conflicts==0);
  ShadeGrid t{3,2,ShadeKind::Tapa,{-1,-1,-1,-1,3,-1}};
  assert(t.valid()&&t.validMarks("###...",true)&&t.validMarks("###x.x",true));
  assert(!t.validMarks("##..#.")&&!t.validMarks("#.#...",true));
  assert(t.analyze("#x#x.x").conflicts>0);
  assert(ShadeGrid::runs(0b10000001)==2&&ShadeGrid::runs(0b01010101)==1111&&ShadeGrid::runs(255)==8);
  ShadeGrid wrongT=t;wrongT.clues[4]=13;assert(!wrongT.valid());
  ShadeGrid h{3,2,ShadeKind::Heyawake,{2,1001,2002,2,1001,2002}};
  assert(h.valid()&&h.validMarks("#....#",true)&&h.validMarks("#xxxx#",true));
  assert(!h.validMarks("#.#...",true)&&!h.validMarks("##....",true)); // three-room run / adjacent black
  assert(h.analyze("xxx...").conflicts>0);
  ShadeGrid invalid=h;invalid.clues[4]=1002;assert(!invalid.valid());
  invalid=h;invalid.clues[4]=2002;assert(!invalid.valid()); // nonrectangular room
  for(const auto& item:std::array<std::pair<std::string,ShadeGrid>,3>{{{"nurikabe",n},{"tapa",t},{"heyawake",h}}}) {
    FillDefinition d;d.game=item.first;d.width=3;d.height=2;d.shade=item.second;
    d.id=d.key=d.game+"-"+std::string(64,'a');
    d.solution=d.game=="nurikabe"?"x#x###":d.game=="tapa"?"###x.x":"#xxxx#";
    assert(d.valid()&&identityMatches(d.id,d.key,d.game)&&supportedGame(d.game));
    FillAPix board(d);assert(FillAPix::apiMarks(board.marks)==blankMarks(d));
    if(d.game!="heyawake") {
      const int i=d.game=="nurikabe"?0:4;const Cell locked{i%3,i/3};
      assert(!board.beginStroke(locked,InputMode::Fill)&&!board.set(locked.x,locked.y,Mark::Black));
      assert(board.beginStroke({1,0},InputMode::Fill));board.extendStroke({2,0});board.finishStroke();
      if(d.game=="nurikabe")assert(board.marks[2]==Mark::White);
      assert(board.undo()&&board.redo());
    }
    FillAPix::Board marks;
    assert(FillAPix::parseApiMarks(d.solution,6,marks));
    board.replace(marks);assert(board.solved());
    assert(board.replace(board.blank())&&!board.solved()&&board.undo()&&board.solved());
    SavedBoard saved{d,"http://localhost",blankMarks(d),"","",false,false,false};
    assert(saved.valid()&&applyPull(saved,{d.solution,std::string(32,'a'),true,true})&&saved.valid());
    assert(!applyPull(saved,{"......",std::string(32,'b'),true,true}));
    CatalogFilters f;f.values[2]="easy,hard";f.values[3]="basic_logic";assert(f.valid(d.game));
    if(d.game!="nurikabe") {assert(f.value(0,d.game)=="2-12");f.values[0]="13";assert(!f.valid(d.game));}
  }
  ShadeGrid large{50,50,ShadeKind::Nurikabe,std::vector<int>(2500,0)};
  large.clues[0]=2499;std::string answer(2500,'x');answer.back()='#';
  assert(large.valid()&&large.validMarks(answer,true));
}
void testObjects() {
  using namespace klp;
  ObjectGrid tents{4,2,ObjectKind::Tents,"t#.t....",{1,-1},{0,1,-1,1},{}};
  assert(tents.valid()&&tents.blank()==".#......"&&tents.validMarks(".#.....#",true));
  assert(!tents.validMarks("##.....#")&&!tents.validMarks(".#....#.",true));
  auto ta=tents.analyze(".#......");
  assert(ta.rows[0]==ObjectState::Matched&&ta.rows[1]==ObjectState::Open&&ta.columns[0]==ObjectState::Matched&&ta.columns[2]==ObjectState::Open);
  ObjectGrid ambiguous{5,2,ObjectKind::Tents,"t.t.......",{-1,-1},{-1,-1,-1,-1,-1},{}};
  assert(ambiguous.valid()&&ambiguous.hasMatching(".#...#....")); // augmenting path changes first assignment
  assert(!ambiguous.hasMatching("...#.....#"));
  ObjectGrid ships{4,2,ObjectKind::Battleships,"w..x....",{2,-1},{1,1,0,-1},{1,1}};
  assert(ships.valid()&&ships.blank()=="#..x...."&&ships.validMarks("##.x...#",true));
  assert(!ships.validMarks("#..x..##",true)&&!ships.validMarks("#.#x...#",true));
  assert(ships.shipShape(0,"##.x...#")=='w'&&ships.shipShape(1,"##.x...#")=='e');
  auto sa=ships.analyze("##xx...#");assert(sa.solved&&sa.fleetRemaining==std::vector<int>({0,0}));
  ObjectGrid bent{3,3,ObjectKind::Battleships,".........",{-1,-1,-1},{-1,-1,-1},{0,0,1}};
  assert(bent.valid()&&!bent.validMarks("##.#.....",true)&&bent.analyze("##.#.....").conflicts>0);
  ObjectGrid ends{3,2,ObjectKind::Battleships,"e.....",{-1,-1},{-1,-1,-1},{0,1}};
  assert(ends.valid()&&!ends.validMarks("##....",true)); // fixed east end cannot be west end
  ObjectGrid akari{4,2,ObjectKind::Akari,".1#.....",{},{},{}};
  assert(akari.valid()&&akari.validMarks("#......#",true)&&akari.validMarks("#..xxxx#",true));
  assert(!akari.validMarks("##.....#")&&!akari.validMarks("#...#..#",true));
  auto aa=akari.analyze("#.......");assert(aa.unlit==4&&aa.lit[0]&&aa.lit[4]&&!aa.lit[3]&&aa.cells[1]==ObjectState::Matched);
  assert(akari.analyze("#...#..#").conflicts>0);
  auto progress=[](const ObjectGrid& g,const std::string& marks,int done,int total,int unlit,int satisfied,int conflicts,bool solved) {
    auto a=g.analyze(marks);
    assert(a.akariDone()==done&&a.akariTotal()==total&&a.unlit==unlit&&a.satisfied==satisfied&&a.conflicts==conflicts&&a.solved==solved);
    assert((done==total)==solved);
    assert(a.akariProgressLabel()==std::to_string(100*done/total)+"%");
  };
  progress(akari,"........",0,7,6,0,0,false);
  progress(akari,"x..xxxxx",0,7,6,0,1,false);
  progress(akari,"#.......",3,7,4,1,0,false);
  progress(akari,"#......#",7,7,0,1,0,true);
  progress(akari,"#..xxxx#",7,7,0,1,0,true);
  progress(akari,"#...#..#",1,7,0,1,3,false);
  ObjectGrid noClues{3,3,ObjectKind::Akari,".........",{},{},{}};
  progress(noClues,"#...#.#..",5,9,0,0,2,false);
  progress(noClues,"xxxxxxxxx",0,9,9,0,0,false);
  ObjectGrid zero{3,1,ObjectKind::Akari,"0..",{},{},{}};
  progress(zero,"...",1,3,2,1,0,false);
  progress(zero,".x.",1,3,2,1,0,false);
  progress(zero,".#.",2,3,0,0,1,false);
  progress(zero,"..#",3,3,0,1,0,true);
  ObjectGrid positive{3,1,ObjectKind::Akari,"1..",{},{},{}};
  progress(positive,"..#",2,3,0,0,0,false);
  // Exhaustively check 3^6 mark combinations: full progress iff a valid solution.
  for(int n=0;n<729;++n) {
    std::string marks=akari.blank();int code=n;
    for(int i=0;i<akari.size();++i)if(!akari.locked(i)){marks[i]=".#x"[code%3];code/=3;}
    auto a=akari.analyze(marks);
    assert(a.akariDone()<=a.akariTotal()&&((a.akariDone()==a.akariTotal())==akari.validMarks(marks,true)));
  }
  ObjectGrid one{1,1,ObjectKind::Akari,".",{},{},{}};assert(one.valid()&&one.validMarks("#",true));
  ObjectGrid large{50,50,ObjectKind::Akari,std::string(2500,'.'),{},{},{}};
  std::string lamps(2500,'.');for(int i=0;i<50;++i)lamps[i*50+i]='#';assert(large.valid()&&large.validMarks(lamps,true));
  assert(large.analyze(lamps).akariProgressLabel()=="100%");
  ObjectGrid isolated{50,50,ObjectKind::Akari,std::string(2500,'#'),{},{},{}};
  for(int y=0;y<50;y+=2)for(int x=0;x<50;x+=2)isolated.givens[y*50+x]='.';
  auto partial=isolated.blank();partial[0]='#';
  assert(isolated.analyze(partial).akariProgressLabel()=="<1%");
  for(const auto& item:std::array<std::pair<std::string,ObjectGrid>,3>{{{"tents",tents},{"battleships",ships},{"akari",akari}}}) {
    FillDefinition d;d.game=item.first;d.width=4;d.height=2;d.object=item.second;
    d.id=d.key=d.game+"-"+std::string(64,'a');
    d.solution=d.game=="tents"?".#.....#":d.game=="battleships"?"##.x...#":"#......#";
    assert(d.valid()&&identityMatches(d.id,d.key,d.game)&&supportedGame(d.game));
    FillAPix board(d);assert(FillAPix::apiMarks(board.marks)==blankMarks(d));
    const int locked=d.game=="akari"?1:0;assert(!board.beginStroke({locked,0},InputMode::Clear)&&!board.set(locked,0,Mark::White));
    FillAPix::Board marks;assert(FillAPix::parseApiMarks(d.solution,8,marks));
    board.replace(marks);assert(board.solved());
    assert(board.replace(board.blank())&&!board.solved()&&board.undo()&&board.solved());
    SavedBoard b{d,"http://localhost",blankMarks(d),"","",false,false,false};
    assert(b.valid()&&applyPull(b,{d.solution,std::string(32,'a'),true,true})&&b.valid());
    assert(!applyPull(b,{"........",std::string(32,'b'),true,true}));
    CatalogFilters f;f.values[2]="easy,hard";f.values[3]="basic_logic";assert(f.valid(d.game));
  }
}
void testCellLoops() {
  using namespace klp;
  CellLoopGraph masyu{3,3,false,{2,1,2,1,0,1,2,1,2}};
  const std::string answer="6ac5.53a9";
  assert(masyu.valid()&&masyu.validMarks(answer,true)&&masyu.validMarks("6ac5x53a9",true));
  assert(!masyu.validMarks("6ac5#53a9")&&!masyu.validMarks("6ac5.53a8",true));
  auto complete=masyu.analyze(answer);assert(complete.groups.size()==1&&complete.closed==1&&complete.matched==8);
  assert(masyu.analyze("2a8...2a8").groups.size()==2);
  auto groups=masyu.analyze("28....2a8");assert(groups.groups.size()==2&&groups.groups[0].rank==1&&groups.groups[1].rank==0);
  assert(cellLoopLabel(0)=="A"&&cellLoopLabel(25)=="Z"&&cellLoopLabel(26)=="AA");
  CellLoopGraph whiteCorner=masyu;whiteCorner.clues[0]=1;assert(!whiteCorner.validMarks(answer,true));
  CellLoopGraph blackStraight=masyu;blackStraight.clues[1]=2;assert(!blackStraight.validMarks(answer,true));
  CellLoopGraph blackNeighbor=masyu;blackNeighbor.clues[0]=2;
  assert(blackNeighbor.analyze("6c.39....").clues[0]==CellLoopGraph::ClueState::Conflict);
  CellLoopGraph premature{4,2,false,{2,0,0,2,0,0,0,0}};
  auto closed=premature.analyze("6c..39..");assert(closed.closed==1&&closed.conflicts>0&&!closed.complete);
  auto m=masyu.blank();assert(masyu.toggleEdge(m,0,1)&&m=="28.......");
  assert(masyu.toggleEdge(m,1,2)&&m=="2a8......");
  assert(!masyu.toggleEdge(m,1,4)); // a third branch is refused
  assert(masyu.toggleEdge(m,1,2)&&m=="28.......");
  assert(!masyu.markCell(m,0)&&masyu.markCell(m,4)&&m=="28..x....");
  assert(!masyu.toggleEdge(m,1,4)&&masyu.clearCell(m,4));
  std::string oneSided="2........";assert(masyu.validMarks(oneSided)&&masyu.analyze(oneSided).conflicts);
  assert(masyu.clearCell(oneSided,1)&&oneSided==masyu.blank());
  std::string branch="2e8.1....";assert(masyu.validMarks(branch)&&masyu.analyze(branch).conflicts);
  CellLoopGraph yajilin{4,3,true,{-1,-1,-1,-1,-1,101,-1,-1,-1,-1,-1,-1}};
  const std::string ya="6aac5.#53aa9";assert(yajilin.valid()&&yajilin.validMarks(ya,true));
  assert(!yajilin.validMarks("6aac5x#53aa9")&&!yajilin.validMarks("6aac5..53aa9",true));
  auto yan=yajilin.analyze("6aac5..53aa9");assert(yan.closed==1&&!yan.complete&&yan.conflicts==0);
  auto incorrect=yajilin;incorrect.clues[5]=102;assert(!incorrect.validMarks(ya,true));
  assert(yajilin.analyze("......##....").conflicts>0);
  std::string black=yajilin.blank();assert(!yajilin.markCell(black,5)&&yajilin.markCell(black,6)&&black[6]=='#');
  assert(!yajilin.toggleEdge(black,6,7)&&!yajilin.toggleEdge(black,4,5));
  assert(yajilin.clearCell(black,6)&&black==yajilin.blank());
  for(const auto& item:std::array<std::pair<std::string,CellLoopGraph>,2>{{{"masyu",masyu},{"yajilin",yajilin}}}) {
    FillDefinition d;d.game=item.first;d.width=item.second.width;d.height=item.second.height;d.cellLoop=item.second;
    d.id=d.key=d.game+"-"+std::string(64,'a');d.solution=d.game=="masyu"?answer:ya;
    assert(d.valid()&&identityMatches(d.id,d.key,d.game)&&supportedGame(d.game));
    auto initial=blankMarks(d);SavedBoard b{d,"http://localhost",initial,"","",false,false,false};
    assert(b.valid()&&applyPull(b,{d.solution,std::string(32,'a'),true,true})&&b.valid());
    std::string partial=initial;assert(d.cellLoop.toggleEdge(partial,0,1));
    EdgeBoard<CellLoopGraph> board(d.cellLoop,partial);assert(board.replace(d.solution)&&board.state.complete&&board.undo()&&board.marks==partial&&board.redo());
    assert(!applyPull(b,{initial,std::string(32,'b'),true,true}));
    CatalogFilters f;f.values[2]="easy,hard";f.values[3]="basic_logic";assert(f.valid(d.game)&&f.value(0,d.game)=="2-12");
    f.values[0]="13";assert(!f.valid(d.game));
  }
}
void testRegions() {
  using namespace klp;
  RegionGrid sh{4,2,false,{2,0,4,0,2,0,0,0}};
  const std::string answer="0,0,0,1;0,2,1,3;1,0,1,1";
  assert(sh.valid()&&sh.blank().empty()&&sh.validMarks("",false)&&!sh.validMarks("",true));
  assert(sh.validMarks(answer,true));
  assert(!sh.validMarks("00,0,0,1")&&!sh.validMarks("0,0,0,1;")&&!sh.validMarks("0,0,0,1;0,1,1,2"));
  assert(!sh.validMarks("1,0,1,1;0,0,0,1")&&!sh.validMarks("0,0,2,1"));
  std::string marks;assert(sh.rectangle(marks,0,1)&&marks=="0,0,0,1");
  assert(!sh.rectangle(marks,2,0)&&marks=="0,0,0,1");
  assert(sh.rectangle(marks,0,4)&&marks=="0,0,1,0"&&sh.analyze(marks).conflicts==2&&sh.firstError(marks,answer)==0);
  assert(sh.rectangle(marks,4,4,true)&&marks.empty());
  assert(sh.rectangle(marks,2,7)&&sh.rectangle(marks,0,1)&&sh.rectangle(marks,4,5)&&marks==answer);
  EdgeBoard<RegionGrid> board(sh,"",96);assert(board.replace(answer)&&board.state.complete&&board.undo()&&board.marks.empty()&&board.redo());
  RegionGrid large{50,50,false,std::vector<int>(2500,1)};
  std::vector<RegionRect> rectangles;for(int y=0;y<50;++y)for(int x=0;x<50;++x)rectangles.push_back({y,x,y,x});
  assert(large.validMarks(large.encode(rectangles),true));
  RegionGrid fi{3,2,true,{2,0,4,0,0,0}};
  assert(fi.valid()&&fi.blank()=="2.4..."&&fi.validMarks("244244",true));
  assert(!fi.validMarks("244444",true)&&!fi.validMarks("24424.",true)&&!fi.validMarks("144244"));
  assert(fi.analyze("244.44").matched[1]&&!fi.analyze("244.44").complete);
  marks=fi.blank();assert(!fi.number(marks,0,4)&&fi.number(marks,1,4)&&marks=="244...");
  assert(fi.number(marks,1,0)&&marks==fi.blank());
  RegionGrid big{10,6,true,std::vector<int>(60,0)};big.clues[0]=60;
  assert(big.valid()&&big.blank()[0]==regionAlphabet[60]&&big.validMarks(std::string(60,regionAlphabet[60]),true));
  RegionGrid oversized{8,8,true,std::vector<int>(64,0)};assert(!oversized.valid());
  for(auto g:{sh,fi}) {
    FillDefinition d;d.game=g.fillomino?"fillomino":"shikaku";d.width=g.width;d.height=g.height;d.region=g;
    d.id=d.key=d.game+"-"+std::string(64,'a');d.solution=g.fillomino?"244244":answer;
    SavedBoard b;b.definition=d;b.origin="http://127.0.0.1";b.marks=blankMarks(d);
    assert(b.valid()&&applyPull(b,{d.solution,std::string(32,'b'),true,true})&&b.valid());
    CatalogFilters f;f.values[2]="easy,hard";f.values[3]="basic_logic";assert(f.valid(d.game));
    assert(f.value(0,d.game)==(g.fillomino?"2-12":"1-50"));
  }
}
void testTrianglesAndParity() {
  using namespace klp;
  TriangleGrid g{3,2,{-2,-2,1,-2,-2,1}};
  assert(g.valid()&&g.blank()=="......"&&g.validMarks("12.43.",true));
  assert(g.validMarks("1.....")&&!g.validMarks("12.42.",true));
  assert(!g.validMarks("12143.")&&!g.validMarks("12.43#",false));
  assert(g.validMarks("12.43.",true)&&g.analyze("12.43.").matched==2);
  auto partial=g.analyze("1.....");assert(partial.conflicts==0&&!partial.complete);
  auto marks=g.blank();assert(g.mark(marks,0,'1')&&!g.mark(marks,2,'x')&&g.cycle('4')=='x'&&g.cycle('x')=='.');
  assert(g.firstError("2.....","12.43.")==0);
  EdgeBoard<TriangleGrid> board(g,marks);assert(board.replace("12.43.")&&board.state.complete&&board.undo()&&board.marks==marks&&board.redo());
  for(int a=0;a<6;++a)for(int b=0;b<6;++b)for(int c=0;c<6;++c)for(int d=0;d<6;++d){
    std::array<int,4> tiles{a,b,c,d};assert(triangleCornerSupport()[triangleCornerKey(tiles)]==validTriangleCorner(tiles));
  }
  FillDefinition def;def.game="shakashaka";def.width=3;def.height=2;def.triangles=g;def.id=def.key="shakashaka-"+std::string(64,'a');def.solution="12.43.";
  def.title="English legacy";def.originalTitle="Original";def.titleTranslations={{"en","English"},{"nl","Nederlands"}};def.titlesCached=true;
  assert(def.valid()&&def.titleFor("nl")=="Nederlands"&&def.titleFor("fr")=="Original"&&def.titleFor("original")=="Original");
  assert(validTitleLanguage("en")&&validTitleLanguage("nl")&&validTitleLanguage("zh-hans")&&!validTitleLanguage("../etc")&&!validTitleLanguage("a--b"));
  SavedBoard b;b.definition=def;b.origin="http://localhost";b.marks=blankMarks(def);
  assert(b.valid()&&applyPull(b,{def.solution,std::string(32,'b'),true,true})&&b.valid());
  CatalogFilters f;f.values[2]="easy";f.values[3]="basic_logic";assert(f.valid(def.game)&&f.value(0,def.game)=="1-50");
  const auto layout=AssistLayout::make(552,768,true);assert(layout.count==4);
  for(int i=0;i<layout.count;++i)assert(layout.toggles[i].h>=44&&!layout.close.contains(layout.toggles[i].center()));
  HashiGraph h;assert(h.build(3,3,"2.2...2.2"));auto state=h.analyze("1...");
  assert(state.groups==3&&state.groupRank[state.group[0]]==0);
}
// The SDK transport is replaced by a scripted client here; verify that the
// same production redirect code applies the public CA at every hop and
// cannot stream a redirect, HTTP downgrade or error body into flash.
struct OtaMock {
  struct Reply {int status; std::string location,body; bool complete=true;};
  inline static std::vector<Reply> script{};
  inline static size_t calls=0,caCalls=0;
  inline static std::vector<std::string> urls{};
  int status=0;bool complete=false,ca=false;
  static void reset(std::vector<Reply> replies) {
    script=std::move(replies);calls=caCalls=0;urls.clear();
  }
  void setCACert(const char* root){assert(root==klp::publicRoots);ca=true;++caCalls;}
  void setTimeout(int value){assert(value==60000);}
  void setReuse(bool value){assert(!value);}
  void setUserAgent(const std::string& value){assert(!value.empty());}
  bool begin(const std::string& url){assert(ca);urls.push_back(url);return true;}
  int GET(const klp::OtaSink& f) {
    assert(calls<script.size());auto& r=script[calls++];status=r.status;
    complete=r.complete;
    if(!r.body.empty()&&!f(reinterpret_cast<const uint8_t*>(r.body.data()),r.body.size()))complete=false;
    return status;
  }
  int getStatus()const{return status;}
  bool responseComplete()const{return complete;}
  std::string getHeader(std::string_view header)const{assert(header=="Location");return script[calls-1].location;}
  static bool resolveUrl(const std::string& base,const std::string& location,std::string& out) {
    if(location.substr(0,2)=="//")out="https:"+location;
    else if(location.substr(0,1)=="/")out=base.substr(0,base.find('/',8))+location;
    else out=location;
    return !out.empty();
  }
};
static void testVerifiedOta() {
  using namespace klp;
  const std::string start="https://github.com/DitisKees/KoboLogicPuzzles/releases/download/test.bin";
  const std::string asset="https://release-assets.githubusercontent.com/asset?sig=123";
  assert(allowedUpdateUrl(start)&&allowedUpdateUrl(asset));
  for(auto u:{"http://github.com/a","https://github.com.evil/a","https://github.com@evil/a","https://evil@github.com/a",
              "https://github.com:443/a","https://github.com\\evil/a","https://github.com/a#b","https://github.com/a\r\n",
              "https://github.com","https://example.net/asset"})assert(!allowedUpdateUrl(u));
  std::string pem="-----BEGIN CERTIFICATE-----\nQUJD\n-----END CERTIFICATE-----\n";
  assert(validCustomCa(pem)&&validCustomCa(pem+pem));
  assert(!validCustomCa("")&&!validCustomCa(pem+"garbage")&&!validCustomCa(pem.substr(0,30)));
  assert(!validCustomCa("-----BEGIN PRIVATE KEY-----\nQUJD\n-----END PRIVATE KEY-----"));
  const std::string roots=publicRoots;assert(roots.find("-----BEGIN CERTIFICATE-----")!=std::string::npos);
  std::string body;
  auto sink=[&](const uint8_t* b,size_t n){body.append(reinterpret_cast<const char*>(b),n);return true;};
  auto available=[](){return true;};
  OtaMock::reset({{302,asset,"redirect body"},{200,"","firmware"}});
  assert(fetchVerifiedOta<OtaMock>(start,sink,available)&&body=="firmware"&&OtaMock::caCalls==2);
  assert(OtaMock::urls==std::vector<std::string>({start,asset}));
  for(const char* bad:{"http://github.com/unsafe","https://example.net/unsafe","//evil.test/unsafe",""}) {
    body.clear();OtaMock::reset({{302,bad,"redirect body"}});
    assert(!fetchVerifiedOta<OtaMock>(start,sink,available)&&body.empty()&&OtaMock::calls==1);
  }
  body.clear();OtaMock::reset({{404,"","not found"}});
  assert(!fetchVerifiedOta<OtaMock>(start,sink,available)&&body.empty());
  OtaMock::reset({{-1,"","",false}});
  assert(!fetchVerifiedOta<OtaMock>(start,sink,available));
  OtaMock::reset({{200,"","partial",false}});
  assert(!fetchVerifiedOta<OtaMock>(start,sink,available));
  OtaMock::reset({{200,"","firmware"}});
  assert(!fetchVerifiedOta<OtaMock>(start,[](const uint8_t*,size_t){return false;},available));
  OtaMock::reset({{200,"","firmware"}});
  assert(!fetchVerifiedOta<OtaMock>(start,sink,[](){return false;})&&OtaMock::calls==0);
  OtaMock::reset(std::vector<OtaMock::Reply>(6,{302,start,""}));
  assert(!fetchVerifiedOta<OtaMock>(start,sink,available)&&OtaMock::calls==6);
}
void testRefreshPolicy() {
  using namespace klp;
  assert(Preferences{}.fullRefreshInterval==5);
  for(int n:fullRefreshIntervals) {
    assert(validFullRefreshInterval(n));
    RefreshPolicy policy(n);assert(policy.next(false));
    for(int round=0;round<3;++round) {
      for(int i=1;i<n;++i)assert(!policy.next(false));
      assert(policy.next(false));
    }
    assert(policy.next(true)); // overview on
    assert(policy.next(false)); // overview off, including tapping to jump
    policy.requestFull();assert(policy.next(false));
    for(int i=1;i<n;++i)assert(!policy.next(false));
    assert(policy.next(false));
  }
  assert(!validFullRefreshInterval(0)&&!validFullRefreshInterval(12));
  RefreshPolicy invalid(12);assert(invalid.next(false));
  for(int i=0;i<4;++i)assert(!invalid.next(false));
  assert(invalid.next(false));
  int setting=1;for(int n:fullRefreshIntervals){assert(setting==n);setting=nextFullRefreshInterval(setting);}assert(setting==1);
  for(bool settings:{false,true})for(auto screen:{std::pair<int,int>{552,768},{768,552}}){
    const auto tools=ToolsLayout::make(screen.first,screen.second,settings);
    assert(tools.buttons.back().action==Action::Refresh);
    for(size_t i=0;i<tools.buttons.size();++i) {
      const auto box=tools.buttons[i].box;assert(box.h>=44&&box.w>=44);
      assert(!tools.close.contains(box.center())&&!tools.settings.contains(box.center()));
      for(size_t j=0;j<i;++j)assert(!tools.buttons[j].box.contains(box.center()));
    }
  }
}
void testLibraryProgress() {
  using namespace klp;
  // Representative valid saved marks, with expected results calculated
  // directly from the Kobo library rules. Cover every supported game.
  auto check=[](const FillDefinition& d,std::string_view marks,const char* want){
    assert(validBoardMarks(d,marks));assert(puzzleProgress(d,marks).label()==want);
  };
  FillDefinition d;d.width=3;d.height=2;
  d.game="nonogram";check(d,"#x....","33%");
  d.game="fill-a-pix";check(d,"#x....","33%");
  d.width=3;d.height=3;d.game="hashi";d.clues="2.2...2.2";
  check(d,"2x..","50%");check(d,"xxxx","0%");
  d.game="slitherlink";d.loop.vertices={{0,0},{0,10},{10,0},{10,10}};
  d.loop.edges={{0,1},{0,2},{1,2},{1,3},{2,3}};d.loop.faces={{3,3,2,{0,1,2}},{7,7,2,{2,3,4}}};
  check(d,"#x...","40%");
  d.game="galaxies";d.width=2;d.height=1;d.galaxy={2,1,{{1,1,false},{3,1,false}},false};
  check(d,"x","0%");check(d,"#","100%");
  d.game="link-a-pix";d.width=5;d.height=3;d.link={5,3,{4,0,0,4,0,0,0,1,0,0,5,0,0,0,5}};
  auto path=d.link.blank();assert(d.link.appendPath(path,{0,1}));check(d,path,"0%");
  path=d.link.blank();assert(d.link.appendPath(path,{0,1,2,3}));check(d,path,"50%");
  d.width=3;d.height=2;d.game="nurikabe";d.shade={3,2,ShadeKind::Nurikabe,{1,0,1,0,0,0}};
  check(d,"x#x...","50%");
  d.game="tapa";d.shade={3,2,ShadeKind::Tapa,{-1,-1,-1,-1,3,-1}};check(d,"#x....","40%");
  d.game="heyawake";d.shade={3,2,ShadeKind::Heyawake,{2,1001,2002,2,1001,2002}};check(d,"#x....","33%");
  d.width=4;d.height=2;d.game="tents";d.object={4,2,ObjectKind::Tents,"t#.t....",{1,-1},{0,1,-1,1},{}};check(d,".#x....#","40%");
  d.game="battleships";d.object={4,2,ObjectKind::Battleships,"w..x....",{2,-1},{1,1,0,-1},{1,1}};check(d,"##.x..x.","33%");
  d.game="akari";d.object={4,2,ObjectKind::Akari,".1#.....",{},{},{}};check(d,"#.......","42%");check(d,"#...#..#","14%");
  d.game="masyu";d.width=d.height=3;d.cellLoop={3,3,false,{2,1,2,1,0,1,2,1,2}};check(d,"28..x....","33%");
  d.game="yajilin";d.width=4;d.height=3;d.cellLoop={4,3,true,{-1,-1,-1,-1,-1,101,-1,-1,-1,-1,-1,-1}};check(d,"28....#.....","27%");
  d.game="shikaku";d.width=4;d.height=2;d.region={4,2,false,{2,0,4,0,2,0,0,0}};check(d,"0,0,0,1","25%");
  d.game="fillomino";d.width=3;d.height=2;d.region={3,2,true,{2,0,4,0,0,0}};check(d,"244...","25%");
  d.game="shakashaka";d.triangles={3,2,{-2,-2,1,-2,-2,1}};check(d,"1x....","50%");
  d.game="nonogram";d.width=d.height=50;check(d,"#"+std::string(2499,'.'),"<1%");
  assert((ProgressCounts{0,0}.label()=="0%"));assert((ProgressCounts{11,10}.label()=="100%"));
  std::vector<LibrarySummary> library(6);
  library[0].completed=true;library[1].started=true;library[1].progress="33%";library[1].dirty=true;
  library[2].completed=true;library[2].dirty=true;library[3].game="hashi";
  library[4].readable=false;library[5].completed=true;library[5].conflict=true;
  Preferences prefs;
  assert(visibleLibrary(library,prefs,"")==std::vector<size_t>({1,3,4,0,2,5}));
  assert(visibleLibrary(library,prefs,"hashi")==std::vector<size_t>({3,4}));
  prefs.hideSolved=true;assert(visibleLibrary(library,prefs,"")==std::vector<size_t>({1,3,4,2,5}));
  prefs.setHidden("hashi",true);assert(visibleLibrary(library,prefs,"")==std::vector<size_t>({1,4,2,5}));
  assert(libraryStatus(library[1])=="33% - sync pending"&&libraryStatus(library[2])=="Solved - sync pending");
  assert(libraryStatus(library[5])=="Sync conflict"&&libraryStatus(library[0])=="Solved");
}
void testEdgeGestures() {
  using namespace klp;
  constexpr int w=552,h=768;
  const auto left=edgeBand(w)-1,right=w-edgeBand(w);
  assert(classifySideSwipe(left,400,left,300,w,h)==SideSwipe::LeftUp);
  assert(classifySideSwipe(left,300,left+5,400,w,h)==SideSwipe::LeftDown);
  assert(classifySideSwipe(right,400,right,300,w,h)==SideSwipe::RightUp);
  assert(classifySideSwipe(right,300,right-5,400,w,h)==SideSwipe::RightDown);
  assert(classifySideSwipe(edgeBand(w),400,edgeBand(w),300,w,h)==SideSwipe::None);
  assert(classifySideSwipe(right-1,400,right-1,300,w,h)==SideSwipe::None);
  assert(classifySideSwipe(left,100,left,220,w,h)==SideSwipe::None);
  assert(classifySideSwipe(right,700,right,550,w,h)==SideSwipe::None);
  assert(classifySideSwipe(left,300,left,320,w,h)==SideSwipe::None);
  assert(classifySideSwipe(left,300,150,300,w,h)==SideSwipe::None);
  assert(classifySideSwipe(left,300,left+30,345,w,h)==SideSwipe::None);
  assert(classifySideSwipe(300,300,300,420,w,h)==SideSwipe::None);
  assert(classifySideSwipe(-1,300,0,420,w,h)==SideSwipe::None);
  assert(classifySideSwipe(760,300,760,220,h,w)==SideSwipe::RightUp);
  const EdgeCapabilities both{true,true,false}, mono{true,false,false}, none{};
  const std::array<uint8_t,4> bindings{1,2,3,4};
  for(unsigned i=0;i<4;i++)assert(assignedEdgeAction(static_cast<SideSwipe>(i),bindings,both)==defaultSideActions[i]);
  assert(assignedEdgeAction(SideSwipe::RightUp,bindings,mono)==EdgeAction::Off);
  assert(assignedEdgeAction(SideSwipe::LeftUp,bindings,none)==EdgeAction::Off);
  assert(assignedEdgeAction(SideSwipe::None,bindings,both)==EdgeAction::Off);
  assert(assignedEdgeAction(SideSwipe::LeftUp,{255,0,0,0},both)==EdgeAction::Off);
  assert(assignedEdgeAction(SideSwipe::LeftUp,{6,0,0,0},none)==EdgeAction::Refresh);
  assert((adjustEdgeLight({60,50,false},EdgeAction::Brighter,both)==LightState{65,50,true}));
  assert((adjustEdgeLight({100,50,false},EdgeAction::Brighter,both)==LightState{100,50,true}));
  assert((adjustEdgeLight({60,50,false},EdgeAction::Darker,both)==LightState{60,50,false}));
  assert((adjustEdgeLight({3,50,true},EdgeAction::Darker,both)==LightState{1,50,true}));
  assert((adjustEdgeLight({60,98,false},EdgeAction::Warmer,both)==LightState{60,100,false}));
  assert((adjustEdgeLight({60,2,true},EdgeAction::Cooler,both)==LightState{60,0,true}));
  assert((adjustEdgeLight({60,50,true},EdgeAction::Warmer,mono)==LightState{60,50,true}));
  assert((adjustEdgeLight({60,50,false},EdgeAction::ToggleLight,both)==LightState{60,50,true}));
  assert((adjustEdgeLight({60,50,true},EdgeAction::ToggleLight,both)==LightState{60,50,false}));
  assert((adjustEdgeLight({60,50,false},EdgeAction::Brighter,{true,true,true})==LightState{65,50,false}));
  assert((adjustEdgeLight({60,50,true},EdgeAction::ToggleLight,{true,true,true})==LightState{60,50,true}));
  for(int width:{w,h}) {
    const auto normal=PuzzleLayout::make(width,h), reserved=PuzzleLayout::make(width,h,true,edgeBand(width));
    assert(normal.board.x==PuzzleLayout::margin);
    assert(reserved.board.x==edgeBand(width)&&reserved.board.x+reserved.board.w==width-edgeBand(width));
    for(unsigned i=0;i<normal.buttons.size();i++) {
      const auto a=normal.buttons[i].box,b=reserved.buttons[i].box;
      assert(a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h);
    }
  }
}
void testLogigram() {
  // The assists depend on marks alone (no publisher answer is passed).
  klp::Logigram logic;
  for(int i=0;i<3;++i)logic.categories.push_back({"Category",{"One","Two","Three"}});
  logic.hints={"Clue"};
  auto marks=logic.blank(3);marks[0]='+';marks.back()='1';
  const auto original=marks;
  logic.applyAssists(3,marks,{});assert(marks==original);
  logic.applyAssists(3,marks,{true,false,false});
  assert(marks.substr(0,9)=="+xxx..x.."&&marks.substr(9,18)==std::string(18,'.')&&marks.back()=='1');
  marks=logic.blank(3);marks[0]=marks[1]='x';
  logic.applyAssists(3,marks,{false,true,false});
  assert(marks.substr(0,9)=="xx+......");
  marks=logic.blank(3);marks[0]=marks[1]=marks[3]=marks[4]='x';
  logic.applyAssists(3,marks,{false,true,false});
  assert(marks.substr(0,9)=="xx.xx...."); // competing last possibilities
  marks=logic.blank(3);marks[0]='+';
  const int ac2=logic.relationIndex(3,0,0,2,1),ac3=logic.relationIndex(3,0,0,2,2);
  const int bc2=logic.relationIndex(3,1,0,2,1),bc3=logic.relationIndex(3,1,0,2,2);
  marks[ac2]='x';marks[ac3]='+';
  logic.applyAssists(3,marks,{false,false,true});
  assert(marks[bc2]=='x'&&marks[bc3]=='+'&&marks[1]=='.');
  marks=logic.blank(3);marks[0]='+';marks[ac3]='+';marks[bc3]='x';
  logic.applyAssists(3,marks,{true,true,true});
  assert(marks[ac3]=='+'&&marks[bc3]=='x'); // never overwrite a player's mark

  using namespace klp;
  for(int n=2;n<=8;++n)for(int k=2;k<=8;++k){
    const LogigramGrid grid{n,k};
    const int total=k*(k-1)/2*n*n;
    std::vector<bool> seen(total,false);
    int count=0;
    for(int r=0;r<grid.side();++r)for(int c=0;c<grid.side();++c){
      int index=grid.index({c,r});
      if(r/n>=k-1-c/n){assert(index<0);continue;}
      assert(index>=0&&index<total&&!seen[index]);seen[index]=true;++count;
      const auto original=grid.position(index);
      assert(original.x==c&&original.y==r);
    }
    assert(count==total&&grid.index({-1,0})<0&&grid.index({grid.side(),0})<0);
    int pair=0;
    for(int a=0;a<k-1;++a)for(int b=a+1;b<k;++b,++pair)
      for(int r=0;r<n;++r)for(int c=0;c<n;++c)
        assert(grid.index({(k-1-b)*n+c,a*n+r})==pair*n*n+r*n+c);
    for(auto screen:{Point{552,768},Point{768,552}}){
      const auto area=LogigramLayout::area(screen.x,screen.y,26);
      LogigramViewport v;
      const auto fit=v.view(area,grid.side());
      assert(fit.columns==grid.side()&&fit.rows==grid.side()&&fit.firstX==0&&fit.firstY==0);
      v.zoomBy(area,grid.side(),5);
      const auto zoom=v.view(area,grid.side());
      assert(zoom.cell>=fit.cell&&zoom.bounds.x+zoom.bounds.w<=area.x+area.w&&zoom.bounds.y+zoom.bounds.h<=area.y+area.h);
      const auto dest=grid.position(total-1);
      v.reveal(area,grid.side(),dest);assert(v.view(area,grid.side()).contains(dest));
      v.pan(area,grid.side(),{100,100},{10000,10000},v.firstX,v.firstY);
      assert(v.firstX==0&&v.firstY==0);
      v.zoomBy(area,grid.side(),0,true);
      assert(v.zoom==0&&v.firstX==0&&v.firstY==0);
    }
  }

  klp::FillDefinition d;d.game="logicgrid";d.width=2;d.height=2;
  d.logigram.categories={{"Person",{"A","B"}},{"Pet",{"Cat","Dog"}}};
  d.logigram.hints={"A has dog."};d.solution="x++x";
  assert(d.valid());assert(klp::blankMarks(d)=="....0");
  assert(klp::validBoardMarks(d,"x++x1",true));
  assert(klp::validBoardMarks(d,".++.0",true));
  assert(!klp::validBoardMarks(d,"++++0",true));
  assert(!klp::validBoardMarks(d,"x++xx"));
  assert(klp::safeId("logicgrid-"+std::string(64,'a')));
}
int main() {
  testLogigram();
  testEdgeGestures();
  testRefreshPolicy();
  testLibraryProgress();
  testVerifiedOta();
  testTrianglesAndParity();
  testRegions();
  testCellLoops();
  testObjects();
  testShading();
  testLinkAPix();
  testGalaxies();
  testLargeLoop();
  testLibrary();
  testCatalogRatings();
  testSolvedSyncPolicy();
  testSlitherlinkStrokeStyle();
  testHashi();
  testLoop();
  testNonogram();
  testNonogramAutoCross();
  testFilters();
  testGrid();
  testPhysicalSwipe();
  testHashiSwipeAndFtpPaths();
  testGridAssists();
  testView();
  std::string digest(64,'a');
  std::string valid="KLP-ESP32-1\n0.1.1\neego_a4\n5350400\n"+digest+"\n";
  klp::Manifest m;
  assert(klp::parseManifest(valid,m));
  assert(m.size==5350400 && m.version=="0.1.1" && m.digest[0]==0xaa);
  assert(klp::isNewer("0.10.0","0.9.9"));
  assert(!klp::isNewer("0.1.0","0.1.0"));
  assert(!klp::isNewer("0.0.9","0.1.0"));
  assert(!klp::isNewer("1.0.0-rc","0.1.0"));
  assert(!klp::isNewer("0.01.1","0.1.0"));
  auto make=[&](std::string ver,std::string board,std::string size,std::string sha) {
    return "KLP-ESP32-1\n"+ver+"\n"+board+"\n"+size+"\n"+sha+"\n";
  };
  assert(!klp::parseManifest(make("0.1.1","x4","1",digest),m));
  assert(!klp::parseManifest(make("0.1.1","eego_a4","0",digest),m));
  assert(!klp::parseManifest(make("0.1.1","eego_a4","6553601",digest),m));
  assert(!klp::parseManifest(make("0.1.1","eego_a4","99999999999",digest),m));
  assert(!klp::parseManifest(make("0.1.1","eego_a4","1",std::string(64,'g')),m));
  assert(!klp::parseManifest(valid+"extra\n",m));
  assert(!klp::parseManifest(valid.substr(0,valid.size()-1),m));
  std::cout<<"Fill-a-Pix, Nonogram, Hashi, Slitherlink, Galaxies, Link-a-Pix, Nurikabe, Tapa, Heyawake, Tents, Battleships, Akari, Masyu, Yajilin, Shikaku, Fillomino, Shakashaka, save/restore, geometry, OTA manifest tests passed\n";
}
