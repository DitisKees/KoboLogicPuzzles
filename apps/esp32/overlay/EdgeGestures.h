#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace klp {
// Stable persisted identifiers, independent of the options a device exposes.
enum class EdgeAction : uint8_t { Off, Brighter, Darker, Warmer, Cooler, ToggleLight, Refresh, Count };
enum class SideSwipe : uint8_t { LeftUp, LeftDown, RightUp, RightDown, None };
inline constexpr std::array<EdgeAction,4> defaultSideActions={
  EdgeAction::Brighter,EdgeAction::Darker,EdgeAction::Warmer,EdgeAction::Cooler};
constexpr int edgeBand(int width) {return std::max(0,width*6/100);}

// Logical screen coordinates, so rotation is handled by the existing renderer
// transform. Leave CrossPoint's 14% top and bottom gesture bands untouched.
inline SideSwipe classifySideSwipe(int sx,int sy,int ex,int ey,int width,int height) {
  if(width<=0||height<=0||sx<0||sx>=width||sy<0||sy>=height||ex<0||ex>=width||ey<0||ey>=height)
    return SideSwipe::None;
  const int band=edgeBand(width),corners=height*14/100;
  if(sy<=corners||sy>=height-corners)return SideSwipe::None;
  const bool left=sx<band,right=sx>=width-band;
  const int dx=std::abs(ex-sx),dy=ey-sy,travel=std::abs(dy);
  if((!left&&!right)||travel<std::max(24,height/20)||travel<2*dx)return SideSwipe::None;
  // Stay roughly parallel to the bezel, allowing a little finger drift.
  if((left&&ex>=2*band)||(right&&ex<width-2*band))return SideSwipe::None;
  return left?(dy<0?SideSwipe::LeftUp:SideSwipe::LeftDown):
              (dy<0?SideSwipe::RightUp:SideSwipe::RightDown);
}
struct EdgeCapabilities {bool light=false,warmth=false,switchOwnsLight=false;};
inline bool availableEdgeAction(EdgeAction action,EdgeCapabilities caps) {
  switch(action) {
    case EdgeAction::Off:case EdgeAction::Refresh:return true;
    case EdgeAction::Brighter:case EdgeAction::Darker:return caps.light;
    case EdgeAction::Warmer:case EdgeAction::Cooler:return caps.light&&caps.warmth;
    case EdgeAction::ToggleLight:return caps.light&&!caps.switchOwnsLight;
    default:return false;
  }
}
inline EdgeAction assignedEdgeAction(SideSwipe swipe,const std::array<uint8_t,4>& bindings,EdgeCapabilities caps) {
  const auto i=static_cast<std::size_t>(swipe);
  if(i>=bindings.size())return EdgeAction::Off;
  const auto action=static_cast<EdgeAction>(bindings[i]);
  return availableEdgeAction(action,caps)?action:EdgeAction::Off;
}
struct LightState {
  int brightness=60,warmth=50;
  bool on=false;
  bool operator==(const LightState& other)const {
    return brightness==other.brightness&&warmth==other.warmth&&on==other.on;
  }
};
inline constexpr int edgeLightStep=5;
inline LightState adjustEdgeLight(LightState state,EdgeAction action,EdgeCapabilities caps) {
  if(!availableEdgeAction(action,caps))return state;
  switch(action) {
    case EdgeAction::Brighter:
      // Increase the remembered level, even when it is off or already 100%.
      state.brightness=std::clamp(state.brightness+edgeLightStep,1,100);
      if(!caps.switchOwnsLight)state.on=true;
      break;
    case EdgeAction::Darker:
      if(state.on)state.brightness=std::clamp(state.brightness-edgeLightStep,1,100);
      break;
    case EdgeAction::Warmer:state.warmth=std::clamp(state.warmth+edgeLightStep,0,100);break;
    case EdgeAction::Cooler:state.warmth=std::clamp(state.warmth-edgeLightStep,0,100);break;
    case EdgeAction::ToggleLight:
      if(!state.on)state.brightness=std::clamp(state.brightness,1,100);
      state.on=!state.on;
      break;
    default:break;
  }
  return state;
}
} // namespace klp
