// Run the actual A4 HashiActivity loop with touch samples matching the
// SDK contract, including flicks the reader still classifies as taps.
#include "../overlay/HashiActivity.h"
#include "../overlay/PuzzleActivity.h"
#include "../overlay/LoopActivity.h"
#include "../overlay/GalaxiesActivity.h"
#include "../overlay/LinkAPixActivity.h"
#include "../overlay/CellLoopActivity.h"
#include "../overlay/RegionActivity.h"
#include "../overlay/TriangleActivity.h"
#include "../overlay/LogigramActivity.h"
#include <cassert>
#include <iostream>
namespace {
using namespace klp;
std::string persisted;
int saves=0;
GridAssists storedAssists;
}
namespace klp {
bool loadGridAssists(GridAssists& out){out=storedAssists;return true;}
bool saveGridAssists(const GridAssists& a){storedAssists=a;return true;}
bool saveBoard(const SavedBoard& b){persisted=b.marks;++saves;return true;}
bool atomicWrite(const std::string&,const std::string&){return true;}
std::string boardPath(const std::string& id){return id;}
}
// Exercise real render and Tools handlers for every activity class, using
// a non-default interval supplied by the library. No board edits needed.
static void activityRefresh(Activity& activity,GfxRenderer& renderer,MappedInputManager& input,bool gameSettings=false) {
  using namespace klp;
  assert(activity.isPuzzleBoard()&&!activity.allowsSideGestures()&&activity.puzzleEdgeMargin()==0);
  activity.setPuzzleEdgeGestures(true);
  assert(activity.allowsSideGestures()&&activity.puzzleEdgeMargin()==edgeBand(552));
  input={};activity.onEnter();
  // Press/release in either reserved band must not commit an edit even
  // if the global handler is disabled or this stroke is not recognized.
  for(int x:{edgeBand(552)-1,552-edgeBand(552)}) {
    const int prior=saves;
    input={true,true,false,false,false,false,x,380,x,380};activity.loop();
    input={false,true,false,false,false,false,x,380,x,300};activity.loop();
    input={false,false,false,true,true,false,x,380,x,300};activity.loop();
    assert(saves==prior);
  }
  auto layout=PuzzleLayout::make(552,768);
  auto paint=[&](HalDisplay::Refresh expected){activity.render(RenderLock(activity));assert(renderer.lastRefresh==expected);};
  auto tap=[&](Point p){input={true,true,false,false,false,false,p.x,p.y,p.x,p.y};activity.loop();input={false,false,true,true,true,false,p.x,p.y,p.x,p.y};activity.loop();};
  auto action=[&](Action a){for(auto b:layout.buttons)if(b.action==a){tap(b.box.center());return;}assert(false);};
  const auto dialog=ToolsLayout::make(552,768,gameSettings);
  paint(HalDisplay::FULL_REFRESH);
  action(Action::Tools);paint(HalDisplay::FAST_REFRESH);
  tap(dialog.close.center());paint(HalDisplay::FAST_REFRESH);
  action(Action::Tools);paint(HalDisplay::FULL_REFRESH);
  tap(dialog.close.center());paint(HalDisplay::FAST_REFRESH);
  action(Action::Overview);paint(HalDisplay::FULL_REFRESH);
  action(Action::Overview);paint(HalDisplay::FULL_REFRESH);
  action(Action::Tools);paint(HalDisplay::FAST_REFRESH);
  tap(dialog.buttons.back().box.center());paint(HalDisplay::FULL_REFRESH);
  activity.onExit();
  activity.setPuzzleEdgeGestures(false);
  assert(!activity.allowsSideGestures());
}
static void testOtherActivities() {
  using namespace klp;
  GfxRenderer renderer;MappedInputManager input;
  SavedBoard b;auto& d=b.definition;
  // The ordinary grid activity covers Nonogram, Fill-a-Pix, shading and
  // object puzzles. The remaining activity classes use their own graphs.
  PuzzleActivity puzzle(renderer,input,3);activityRefresh(puzzle,renderer,input,true);
  d.game="slitherlink";d.width=d.height=1;
  d.loop.vertices={{0,0},{0,10},{10,0},{10,10}};
  d.loop.edges={{0,1},{0,2},{1,2},{1,3},{2,3}};d.loop.faces={{3,3,2,{0,1,2}},{7,7,2,{2,3,4}}};b.marks=d.loop.blank();
  LoopActivity loop(renderer,input,b,3);activityRefresh(loop,renderer,input);
  d.game="galaxies";d.width=3;d.height=2;d.galaxy={3,2,{{2,1,true},{5,2,false},{2,3,false}},true};b.marks=d.galaxy.blank();
  GalaxiesActivity galaxy(renderer,input,b,3);activityRefresh(galaxy,renderer,input);
  d.game="link-a-pix";d.width=5;d.height=3;d.link={5,3,{4,0,0,4,0,0,0,1,0,0,5,0,0,0,5}};b.marks=d.link.blank();
  LinkAPixActivity link(renderer,input,b,3);activityRefresh(link,renderer,input);
  d.game="masyu";d.width=d.height=3;d.cellLoop={3,3,false,{2,1,2,1,0,1,2,1,2}};b.marks=d.cellLoop.blank();
  CellLoopActivity cell(renderer,input,b,3);activityRefresh(cell,renderer,input);
  d.game="shikaku";d.width=4;d.height=2;d.region={4,2,false,{2,0,4,0,2,0,0,0}};b.marks=d.region.blank();
  RegionActivity region(renderer,input,b,3);activityRefresh(region,renderer,input);
  d.game="shakashaka";d.width=3;d.height=2;d.triangles={3,2,{-2,-2,1,-2,-2,1}};b.marks=d.triangles.blank();
  TriangleActivity triangle(renderer,input,b,3);activityRefresh(triangle,renderer,input);
}
static void testLogigramActivity() {
  using namespace klp;
  GfxRenderer renderer;MappedInputManager input;
  SavedBoard saved;auto& d=saved.definition;d.game="logicgrid";d.width=4;d.height=5;
  for(int a=0;a<d.height;++a)d.logigram.categories.push_back({"Category "+std::to_string(a),{"One","Two","Three","Four"}});
  d.logigram.hints={"A sample clue"};d.solution="";
  for(int a=0;a<10;++a)d.solution+="+xxxx+xxxx+xxxx+";
  assert(d.valid());saved.marks=d.logigram.blank(d.width);
  LogigramActivity activity(renderer,input,saved,3);activity.onEnter();
  LogigramGrid grid{d.width,d.height};
  const auto area=LogigramLayout::area(552,768);
  LogigramViewport expected;
  auto paint=[&](){activity.render(RenderLock(activity));};
  auto tap=[&](Point p){input={true,true,false,false,false,false,p.x,p.y,p.x,p.y};activity.loop();
    input={false,false,true,true,true,false,p.x,p.y,p.x,p.y};activity.loop();paint();};
  auto drag=[&](Point p,Point q){
    input={true,true,false,false,false,false,p.x,p.y,p.x,p.y};activity.loop();
    // Deliberately report the release as a tap as well.
    input={false,false,true,true,true,false,p.x,p.y,q.x,q.y};activity.loop();paint();
  };
  paint();
  const int before=saves;
  auto v=expected.view(area,grid.side());
  tap(v.cellRect({0,0}).center());assert(saves==before+1&&persisted[grid.index({0,0})]=='+');
  tap(v.cellRect({grid.side()-1,grid.side()-1}).center());assert(saves==before+1);
  const auto layout=PuzzleLayout::make(552,768);
  const Point plus=layout.buttons[10].box.center(),fit=layout.buttons[7].box.center();
  const Point clues=layout.buttons[1].box.center(),tools=layout.buttons[2].box.center();
  tap(plus);expected.zoomBy(area,grid.side(),1);
  v=expected.view(area,grid.side());
  const auto start=v.cellRect({v.firstX+1,v.firstY+1}).center();
  const Point end={start.x-v.cell*2,start.y-v.cell*2};
  drag(start,end);expected.pan(area,grid.side(),start,end,v.firstX,v.firstY);
  assert(saves==before+1);
  v=expected.view(area,grid.side());
  bool marked=false;
  for(int y=v.firstY;y<v.firstY+v.rows&&!marked;++y)for(int x=v.firstX;x<v.firstX+v.columns&&!marked;++x)
    if(grid.index({x,y})>0&&grid.index({x,y})!=grid.index({0,0})){
      tap(v.cellRect({x,y}).center());assert(saves==before+2&&persisted[grid.index({x,y})]=='+');marked=true;
    }
  assert(marked);tap(fit);expected.zoomBy(area,grid.side(),0,true);
  tap(clues); // clues
  tap({30,layout.board.y+8+5*32+16}); // first clue, after five category lists
  assert(persisted.back()=='1'&&saves==before+3);
  tap(clues); // return to same full grid
  v=expected.view(area,grid.side());
  tap(v.cellRect({0,0}).center());assert(persisted[grid.index({0,0})]=='x');
  // Use normal Tools > Game settings. Toggling a setting must not change
  // recorded marks until the next entry, and the assist shares its undo.
  const auto toolsLayout=ToolsLayout::make(552,768);
  const auto settings=AssistLayout::make(552,768);
  const auto prior=persisted;
  tap(tools);tap(toolsLayout.buttons.back().box.center());tap(settings.toggles[0].center());
  assert(storedAssists.logigram.exclude&&persisted==prior);
  tap(settings.close.center());tap(layout.buttons[3].box.center()); // Yes
  tap(v.cellRect({0,0}).center());
  assert(persisted[grid.index({0,0})]=='+'&&persisted[grid.index({1,0})]=='x'&&persisted[grid.index({0,1})]=='x');
  const auto assisted=persisted;
  tap(layout.buttons[8].box.center());assert(persisted==prior); // Undo
  tap(tools);tap(toolsLayout.buttons[0].box.center());assert(persisted==assisted);
  activity.onExit();
}
int main(){
  using namespace klp;
  SavedBoard saved;
  auto& d=saved.definition;d.game="hashi";d.id="hashi-local-"+std::string(64,'a');d.key=d.id;
  d.width=d.height=20;d.clues.assign(400,'.');
  // Four directions plus a second island to the right of the first neighbor.
  for(Cell c:{Cell{5,5},{2,5},{8,5},{11,5},{5,2},{5,8}})d.clues[c.y*20+c.x]='2';
  auto graph=d.hashiGraph();assert(graph.islands.size()==6);saved.marks=graph.blank();persisted=saved.marks;
  const auto find=[&](Cell cell){for(size_t i=0;i<graph.islands.size();++i)if(graph.islands[i].cell()==cell)return static_cast<int>(i);return -1;};
  const int from=find({5,5}),right=graph.edgeBetween(from,find({8,5})),left=graph.edgeBetween(from,find({2,5})),up=graph.edgeBetween(from,find({5,2})),down=graph.edgeBetween(from,find({5,8}));
  assert(right>=0&&left>=0&&up>=0&&down>=0);
  GfxRenderer renderer;MappedInputManager input;HashiActivity activity(renderer,input,saved);assert(activity.isPuzzleBoard()&&!activity.allowsSideGestures());activity.onEnter();
  auto layout=PuzzleLayout::make(552,768);auto view=GridViewport{}.view(layout.board,20,20);
  Point a=view.cellRect({5,5}).center();
  auto frame=[&](Point start,Point end,bool press,bool held,bool tap,bool release,bool single){
    input={press,held,tap,release,single,false,start.x,start.y,end.x,end.y};activity.loop();
  };
  auto tap=[&](Point p){frame(p,p,true,true,false,false,false);frame(p,p,false,false,true,true,true);};
  auto flick=[&](Point start,Point end){frame(start,start,true,true,false,false,false);frame(start,end,false,false,true,true,true);};
  // 9px toward the neighboring island, never leaving the origin's cell.
  flick(a,{a.x+9,a.y+1});assert(saves==1&&persisted[right]=='1');
  // A held peak followed by a rolled-back lift is still exactly one edit.
  frame(a,a,true,true,false,false,false);frame(a,{a.x+10,a.y},false,true,false,false,false);
  frame(a,{a.x+1,a.y},false,false,true,true,true);assert(saves==2&&persisted[right]=='2');
  // Missing the press and flicking past a neighbor cannot skip it.
  frame(a,view.cellRect({11,5}).center(),false,false,false,true,true);
  assert(saves==3&&persisted[right]=='.');
  flick(a,{a.x-9,a.y});assert(saves==4&&persisted[left]=='1');
  flick(a,{a.x,a.y-9});assert(saves==5&&persisted[up]=='1');
  flick(a,{a.x,a.y+9});assert(saves==6&&persisted[down]=='1');
  // Tiny jitter, diagonals and an unverified/multi-contact release cannot edit.
  flick(a,{a.x+3,a.y+2});assert(saves==6);
  flick(a,{a.x+12,a.y+12});assert(saves==6);
  frame(a,a,true,true,false,false,false);frame(a,{a.x+30,a.y},false,true,false,false,false);
  frame(a,{a.x+30,a.y},false,false,false,true,false);assert(saves==6);
  // The standard two-island tap interaction still works.
  // The jitter tap selected the origin; tap it again to deselect, then use
  // the normal two distinct taps.
  tap(a);tap(a);tap(view.cellRect({8,5}).center());
  assert(persisted[right]=='1'&&saves==7);
  // Pan and group mode never place a bridge, regardless of flick size.
  for(Action mode:{Action::Pan,Action::Cycle}){
    for(auto button:layout.buttons)if(button.action==mode)tap(button.box.center());
    flick(a,{a.x+20,a.y});assert(saves==7);
  }
  // Actual activity renders, including mode changes, now count toward a
  // full refresh. Verify Overview and the shared Tools action too.
  auto paint=[&](HalDisplay::Refresh expected){activity.render(RenderLock(activity));assert(renderer.lastRefresh==expected);};
  paint(HalDisplay::FULL_REFRESH);
  auto hitAction=[&](Action action){for(auto b:layout.buttons)if(b.action==action){tap(b.box.center());return;}assert(false);};
  for(int i=0;i<4;++i){hitAction(i%2?Action::Pan:Action::Fill);paint(HalDisplay::FAST_REFRESH);}
  hitAction(Action::Pan);paint(HalDisplay::FULL_REFRESH);
  hitAction(Action::Overview);paint(HalDisplay::FULL_REFRESH);
  hitAction(Action::Overview);paint(HalDisplay::FULL_REFRESH);
  hitAction(Action::Tools);paint(HalDisplay::FAST_REFRESH);
  tap(ToolsLayout::make(552,768).buttons.back().box.center());paint(HalDisplay::FULL_REFRESH);
  assert(saves==7);
  testOtherActivities();
  testLogigramActivity();
  std::cout<<"Hashi gestures and refresh controls for every puzzle activity passed\n";
}
