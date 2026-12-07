#pragma once
#include "gx.hpp"
#include <cstdlib>

namespace aurora::gx::pso_shadow {
// The game's drop shadow: between the shadow markers 1 and 2 the casters are drawn black (register material) into
// its shadow texture - into an offscreen target (Drop Shadow Quality Medium / High) or into the frame buffer, which is
// then copied (Default). Contact Shadows replace it, so those draws are dropped. The test is by class, not by object,
// and the same for both targets (2026-12-07, play_1207_161712.q1: with Default the Chain Sawd's unlit opaque
// silhouette went to the frame buffer, and the old "offscreen only" rule for opaque and blended draws kept it):
//   - a lit draw with a black register material is black whatever lights are enabled (GX multiplies ambient + lights
//     by the material): characters, in battle with lights 1-3 enabled (mask 14, play_1121_091720.q1);
//   - an unlit draw ignores the light mask, so the mask is not looked at (the Chain Sawd's blended parts: mask 14);
//   - every perspective black draw is a caster: opaque ones whatever their depth state, blended ones when textured
//     (weapons, items, pompoms, hair cards), additive textured ones too (a glow does not block light: the robot NPC's
//     red eye, recording robot_shadow). Only untextured blended draws (ground markers, the texture's own fills) and
//     orthographic draws stay. Draws with a vertex or non-black material are never casters.
// PSO_SHADOW_KEEP_GLOW=1 (test aid): the 2026-11 rule - opaque draws only offscreen with LESS depth writes, blended
// textured draws only (src alpha, inv src alpha), additive ones never.
inline bool hide_capture_draw(const GXState& state,bool capturing,bool offscreen,bool replace) noexcept {
  if(!capturing||!replace)return false;
  const auto& c=state.colorChannelConfig[0];const auto& s=state.colorChannelState[0];
  if(c.matSrc!=GX_SRC_REG||s.matColor.x()!=0.f||s.matColor.y()!=0.f||s.matColor.z()!=0.f)return false;
  if(c.lightingEnabled)return true;
  if(state.projType==GX_ORTHOGRAPHIC)return false;
  static const bool keepGlow=std::getenv("PSO_SHADOW_KEEP_GLOW")&&std::getenv("PSO_SHADOW_KEEP_GLOW")[0]=='1';
  if(keepGlow){
    if(!offscreen)return false;
    if(state.blendMode==GX_BM_NONE)return state.depthCompare&&state.depthFunc==GX_LESS&&state.depthUpdate;
    return state.blendMode==GX_BM_BLEND&&state.blendFacSrc==GX_BL_SRCALPHA&&state.blendFacDst==GX_BL_INVSRCALPHA&&
      state.numTexGens>0;
  }
  if(state.blendMode==GX_BM_NONE)return true;
  return state.blendMode==GX_BM_BLEND&&state.numTexGens>0;
}
}
