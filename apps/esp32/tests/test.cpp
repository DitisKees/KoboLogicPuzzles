#include "../overlay/FillAPix.h"
#include "../overlay/OtaFeed.h"
#include <cassert>
#include <iostream>

int main() {
  klp::FillAPix p;
  assert(p.clue(0,0)==1);
  assert(p.clue(9,9)==0);
  assert(!p.solved());
  assert(!p.set(-1,0,klp::FillAPix::Black));
  assert(p.set(0,0,klp::FillAPix::Black));
  assert(!p.set(0,0,klp::FillAPix::Black));
  assert(p.undo() && p.marks[0]==klp::FillAPix::Unknown && !p.undo());
  for(int y=0;y<p.side;++y) for(int x=0;x<p.side;++x)
    p.set(x,y,p.picture[y][x]=='#'?klp::FillAPix::Black:klp::FillAPix::White);
  assert(p.solved());
  auto saved=p.serialize();
  klp::FillAPix restored;
  assert(restored.restore(saved) && restored.solved());
  assert(!restored.restore(saved.substr(0,saved.size()-1)));
  saved.back()='9';
  assert(!restored.restore(saved) && restored.solved());
  assert(p.set(0,0,klp::FillAPix::Black) && !p.solved());
  for(auto dimensions : {std::pair<int,int>{552,768},{768,552}}) {
    auto b=klp::BoardLayout::fit(dimensions.first,dimensions.second);
    int x,y;
    assert(b.cell>0 && b.top+b.cell*10<dimensions.second-146);
    for(int row=0;row<10;++row) for(int col=0;col<10;++col)
      assert(b.hit(b.left+col*b.cell+b.cell/2,b.top+row*b.cell+b.cell/2,x,y)&&x==col&&y==row);
    assert(!b.hit(b.left-1,b.top,x,y));
    assert(!b.hit(b.left+10*b.cell,b.top,x,y));
    assert(!b.hit(b.left,b.top+10*b.cell,x,y));
  }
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
  std::cout<<"Fill-a-Pix, save/restore, geometry, OTA manifest tests passed\n";
}
