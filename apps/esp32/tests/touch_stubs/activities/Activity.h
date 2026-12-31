#pragma once
#include "../../../overlay/EdgeGestures.h"
#include <cstdint>
#include <array>
#include <string>
namespace EpdFontFamily {enum Style{REGULAR,BOLD};}
namespace Color {enum Value{LightGray,DarkGray};}
namespace HalDisplay {enum Refresh{FULL_REFRESH,FAST_REFRESH};}
class GfxRenderer {
 public:
  int getScreenWidth()const{return 552;}
  int getScreenHeight()const{return 768;}
  int getTextWidth(int,const char* s,EpdFontFamily::Style=EpdFontFamily::REGULAR)const{return static_cast<int>(std::string(s).size())*6;}
  int getLineHeight(int)const{return 12;}
  bool getCodepointMetrics(int,int,EpdFontFamily::Style,int32_t& a,int& top)const{a=96;top=10;return true;}
  int drawScaledCodepoint(int,int,EpdFontFamily::Style,int,int,int,int=4)const{return 6;}
  template<class... A>void drawText(A...)const{}
  template<class... A>void drawTextRotated90CW(A...)const{}
  std::string truncatedText(int,const char* s,int w)const{return std::string(s).substr(0,w>0?static_cast<size_t>(w/6):0);}
  std::array<int,4> getClipRect()const{return {0,0,getScreenWidth(),getScreenHeight()};}
  void setClipRect(int,int,int,int)const{}
  template<class... A>void drawPixel(A...)const{}
  template<class... A>void drawLine(A...)const{}
  template<class... A>void drawRect(A...)const{}
  template<class... A>void fillRect(A...)const{}
  template<class... A>void fillRectDither(A...)const{}
  void clearScreen()const{}
  mutable HalDisplay::Refresh lastRefresh=HalDisplay::FAST_REFRESH;
  void displayBuffer(HalDisplay::Refresh mode)const{lastRefresh=mode;}
};
class MappedInputManager {
 public:
  enum class Button{Back};
  bool press=false,hold=false,tap=false,release=false,single=false,back=false;
  int sx=0,sy=0,ex=0,ey=0;
  bool wasScreenTouchPressed(int& x,int& y)const{x=sx;y=sy;return press;}
  bool isScreenTouchHeld(int& x,int& y)const{x=ex;y=ey;return hold;}
  bool wasScreenTapped(int& x,int& y)const{x=sx;y=sy;return tap;}
  bool wasScreenTouchReleased()const{return release;}
  bool wasScreenTouchReleasedAt(int& x,int& y,int& a,int& b)const{x=sx;y=sy;a=ex;b=ey;return single;}
  bool wasReleased(Button)const{return back;}
  bool wasBackGesture()const{return false;}
  bool wasScreenLongPress(int&,int&)const{return false;}
};
class Activity;
class RenderLock {public:explicit RenderLock(Activity&){} };
class Activity {
  bool puzzleEdgeGestures=false;
 protected:
  GfxRenderer& renderer;
  MappedInputManager& mappedInput;
 public:
  Activity(const char*,GfxRenderer& r,MappedInputManager& i):renderer(r),mappedInput(i){}
  virtual ~Activity()=default;
  virtual bool isPuzzleBoard() const {return false;}
  void setPuzzleEdgeGestures(bool enabled){puzzleEdgeGestures=enabled;}
  bool allowsSideGestures()const{return !isPuzzleBoard()||puzzleEdgeGestures;}
  int puzzleEdgeMargin()const{return puzzleEdgeGestures?klp::edgeBand(renderer.getScreenWidth()):0;}
  virtual void onEnter(){}
  virtual void onExit(){}
  virtual void prepareForSleep(){}
  virtual void loop()=0;
  virtual void render(RenderLock&&)=0;
  void requestUpdate(){}
  void finish(){}
};
