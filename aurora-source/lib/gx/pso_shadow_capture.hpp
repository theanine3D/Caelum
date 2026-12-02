#pragma once
#include "gx.hpp"
#include <cstdlib>

namespace aurora::gx::pso_shadow {
// The shadow capture also contains ground markers and effects. Characters use
// unilluminated black lighting; item silhouettes instead disable lighting and
// use opaque, depth-writing LESS draws. Neither test applies to the main scene.
inline bool hide_capture_draw(const GXState& state,bool capturing,bool offscreen,bool replace) noexcept {
  if(!capturing||!replace)return false;
  const auto& c=state.colorChannelConfig[0];const auto& s=state.colorChannelState[0];
  if(c.matSrc!=GX_SRC_REG||s.matColor.x()!=0.f||s.matColor.y()!=0.f||s.matColor.z()!=0.f)return false;
  // 2026-11-21: a lit draw with a black register material is black whatever lights are enabled (GX multiplies
  // ambient + lights by the material). In battle the casters come with lights 1-3 enabled (mask 14,
  // play_1121_091720.q1), so the old "no light enabled" test kept them and the drop shadow stayed.
  if(c.lightingEnabled)return true;
  if(!s.lightMask.none())return false;
  // 2026-11-26 (recording robot_shadow): a glowing part - an additive (src alpha, one), textured, unlit black draw -
  // lights its surroundings instead of blocking light, yet the game draws it into its shadow too: the robot NPC's red
  // eye left a dark blob on the floor under Contact Shadows, and its alpha-blended halo a thin one beside it. This
  // NPC's capture draws go straight into the frame buffer (not offscreen), so the blended tests below run for them
  // too. PSO_SHADOW_KEEP_GLOW=1: the old behaviour (blended draws hidden only offscreen, additive ones never).
  static const bool keepGlow=std::getenv("PSO_SHADOW_KEEP_GLOW")&&std::getenv("PSO_SHADOW_KEEP_GLOW")[0]=='1';
  if(state.projType==GX_ORTHOGRAPHIC)return false;
  if(!keepGlow&&state.blendMode==GX_BM_BLEND&&state.blendFacSrc==GX_BL_SRCALPHA&&state.blendFacDst==GX_BL_ONE&&
     state.numTexGens>0)return true;
  if(!offscreen&&(keepGlow||state.blendMode!=GX_BM_BLEND))return false;
  if(state.blendMode==GX_BM_NONE)return state.depthCompare&&state.depthFunc==GX_LESS&&state.depthUpdate;
  // 2026-11-19: alpha-blended, textured black silhouettes are contributors too: the FOnewearl jester-hat pompoms
  // (texture 827FC6A0, LEQUAL without depth writes, alpha compare > 0) and hair cards in battle (80C710E0 /
  // 80C6AC40); each texture is also drawn as the visible model part in the main scene. Untextured draws stay as
  // they are (additive ones: see above).
  return state.blendMode==GX_BM_BLEND&&state.blendFacSrc==GX_BL_SRCALPHA&&state.blendFacDst==GX_BL_INVSRCALPHA&&
    state.numTexGens>0;
}
}
