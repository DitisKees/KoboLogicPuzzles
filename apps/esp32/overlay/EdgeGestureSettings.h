#pragma once
#include <HalFrontlight.h>
#include <I18n.h>
#include "CrossPointSettings.h"
#include "EdgeGestures.h"
#include "../util/SlideSwitch.h"

namespace klp {
inline constexpr StrId edgeGestureLabels[]={
  StrId::STR_KLP_EDGE_LEFT_UP,StrId::STR_KLP_EDGE_LEFT_DOWN,
  StrId::STR_KLP_EDGE_RIGHT_UP,StrId::STR_KLP_EDGE_RIGHT_DOWN};
inline constexpr StrId edgeActionLabels[]={
  StrId::STR_DISABLED,StrId::STR_KLP_BRIGHTER,StrId::STR_KLP_DARKER,
  StrId::STR_KLP_WARMER,StrId::STR_KLP_COOLER,StrId::STR_TOGGLE_FRONTLIGHT,StrId::STR_FORCE_REFRESH};
static_assert(sizeof(edgeActionLabels)/sizeof(edgeActionLabels[0])==static_cast<unsigned>(EdgeAction::Count));
inline constexpr uint8_t CrossPointSettings::* edgeGestureFields[]={
  &CrossPointSettings::edgeLeftUp,&CrossPointSettings::edgeLeftDown,
  &CrossPointSettings::edgeRightUp,&CrossPointSettings::edgeRightDown};
inline constexpr const char* edgeGestureKeys[]={"edgeLeftUp","edgeLeftDown","edgeRightUp","edgeRightDown"};
inline bool isEdgeGestureSetting(StrId id) {
  for(auto label:edgeGestureLabels)if(id==label)return true;
  return false;
}
inline EdgeCapabilities edgeCapabilities() {
  return {Frontlight.present(),Frontlight.hasColorTemperature(),slideSwitchOwnsLight()};
}
inline EdgeAction configuredEdgeAction(SideSwipe swipe) {
  if(swipe==SideSwipe::None)return EdgeAction::Off;
  return assignedEdgeAction(swipe,{SETTINGS.edgeLeftUp,SETTINGS.edgeLeftDown,
    SETTINGS.edgeRightUp,SETTINGS.edgeRightDown},edgeCapabilities());
}
// Only the selected action is saved; a no-op at a limit never writes settings.
inline void performEdgeLightAction(EdgeAction action) {
  const LightState before{Frontlight.brightness(),Frontlight.warmth(),Frontlight.isOn()};
  const auto next=adjustEdgeLight(before,action,edgeCapabilities());
  if(before==next)return;
  if(next.brightness!=before.brightness) {
    Frontlight.setBrightness(static_cast<uint8_t>(next.brightness));
    SETTINGS.frontlightBrightness=static_cast<uint8_t>(next.brightness);
  }
  if(next.warmth!=before.warmth) {
    Frontlight.setWarmth(static_cast<uint8_t>(next.warmth));
    SETTINGS.frontlightWarmth=static_cast<uint8_t>(next.warmth);
  }
  if(next.on!=before.on) {
    Frontlight.setOn(next.on);
    SETTINGS.frontlightOn=next.on?1:0;
  }
  SETTINGS.saveToFile();
}
} // namespace klp
