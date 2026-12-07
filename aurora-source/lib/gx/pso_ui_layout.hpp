#pragma once
// Same-pass layout in original640x480 coordinates. Generic rules use geometry;
// explicit widget exceptions can also use draw markers captured by the renderer.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <numeric>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace aurora::gx::ui_layout {
enum Anchor { Center, Stretch, Left, Right };
inline void transform_projection(float* projection,Anchor anchor,float factor){
  for(unsigned k=0;k<4;k++){
    if(anchor==Stretch)projection[k]/=factor;
    else if(anchor==Left||anchor==Right)projection[k]+=projection[12+k]*(anchor==Left?factor-1:1-factor);
  }
}
// Known Arkz ending staff roll. Host movie quads have no guest-memory source;
// only strict 2D guest overlays inherit Left. Other scenes/modes stay generic.
inline bool credits_overlay_draw(unsigned scene,unsigned sub,unsigned mode,bool guestDraw,bool strictUi){
  return scene==27&&sub==1&&mode==5&&guestDraw&&strictUi;
}
// PAL execution ABI: the dedicated illust_demo package owner is set by both
// illustration constructors and cleared by both destructors. No page/UV marker.
inline bool manga_overlay_draw(bool guestDraw,bool strictUi,uint32_t package,uint32_t vtable,uint32_t guestSize){
  return guestDraw&&strictUi&&package>=0x80000000u&&(package&3)==0&&
    uint64_t(package)-0x80000000u+0x5cu<=guestSize&&vtable==0x8047B8DCu;
}
struct Rect { float x0{},y0{},x1{},y1{}; };
enum class DeckPart : uint8_t { None, Button, ScrollTrack, ScrollThumb, ScrollArrow, FooterTile, FooterIcon, MapFooterButton };
struct Element {
  Rect box;
  uint64_t context{}; // viewport/projection identity, not texture identity
  uint32_t texture{};
  float depth{};      // signed so smaller means in front
  uint64_t clip{};    // adjacency stays within a scissor; containment may cross it
  bool depthOrdered{}; // false for overlay/Always draws: submission order controls visibility
  bool tutorialBackground{}; // exact tutorial background texture/UV marker
  bool wordSelectNext{}; // eight-vertex NEXT panel, identified by atlas UVs
  bool deckNameField{},deckMenuPanel{}; // atlas-relative editor containers
  bool deckPortrait{},deckArtwork{}; // character-picker atlas/geometry markers
  bool deckAnimatedTile{}; // deck backdrop atlas region; independent of guest address
  bool deckEditor{},font{}; // captured with the draw, before deferred layout
  DeckPart deckPart=DeckPart::None;
  bool playerNamePanel{},centralMenuIcon{}; // semantic owners, isolated before overlap grouping
  bool chatBubble{}; // typed chat bubble tile (see chat_bubble_draw)
  bool statPanel{};  // battle stat container: portrait + HP (see stat_panel_draw)
  bool battleBar{},hintTicker{}; // battle player bars / top hint ticker, by atlas region (see below)
  bool battleCard{}; // battle hand/flying card frame, by atlas region (see below)
  bool worldHpBar{}; // HP bar sprite projected above a player's head (see world_sprite_split)
  bool smallFontGlyph{}; // 13 px glyph of the small font, used by nametags and others (see world_sprite_split)
  bool fieldSlot{};  // battle field card slot box (see field_slot_draw)
  bool exLabel{};    // "EX" of an "EX +n" experience popup (see ex_label_draw)
  bool sideCard{},playerTag{};
  bool combatPanel{},abilityTile{}; // combat status-row owner / tiled card-ability banner
  bool cursorCorner{};
  bool columnHpBar{}; // HP bar under each side card column (see column_hp_bar_draw) // one corner of the red card cursor (see cursor_corner_draw) // battle card columns at the screen sides and their 1P/2P tags (see side_card_draw)
  int ruleAnchor=-1; // simple explicit rule: excluded from generic grouping, retained for semantic ownership
  bool resultRows{},chartEdge{},chartSeparator{};
  bool compressedArtwork{}; // CMPR artwork; paletted tiled windows cannot be outcome titles
  // the guest UI object that issued the draw (frame interpolation's owner tags; 2026-11-26 coverage study, not used
  // by the layout yet): 0 none, 1 AE layer, 2 native text, 3 native window part; key = layer / text caller / window
  uint8_t ownerKind{};
  uint32_t owner{};
  // owner tag of the draw (battle widescreen by owner): kind 1 GXBegin, 2 Nj_DrawSpriteQuad, 3 display list; the guest
  // call chain (return address and stack frame of the caller, then five callers above it)
  uint8_t tagKind{};
  std::array<uint32_t,12> chain{},frame{};   // functions owning the caller frames, their call identities
  std::array<uint32_t,12> born{};   // render-list levels: the frame (+1) their object was first drawn (0: none)
};
// Exact equality of two draw lists (every field the layout reads): an unchanged frame reuses the last layout.
inline bool same_elements(const std::vector<Element>& a,const std::vector<Element>& b){
  if(a.size()!=b.size())return false;
  for(size_t i=0;i<a.size();i++){
    const Element& x=a[i];const Element& y=b[i];
    if(x.box.x0!=y.box.x0||x.box.y0!=y.box.y0||x.box.x1!=y.box.x1||x.box.y1!=y.box.y1||x.context!=y.context||
       x.texture!=y.texture||x.depth!=y.depth||x.clip!=y.clip||x.depthOrdered!=y.depthOrdered||
       x.tutorialBackground!=y.tutorialBackground||x.wordSelectNext!=y.wordSelectNext||x.deckNameField!=y.deckNameField||
       x.deckMenuPanel!=y.deckMenuPanel||x.deckPortrait!=y.deckPortrait||x.deckArtwork!=y.deckArtwork||
       x.deckAnimatedTile!=y.deckAnimatedTile||x.deckEditor!=y.deckEditor||x.font!=y.font||x.deckPart!=y.deckPart||
       x.playerNamePanel!=y.playerNamePanel||x.centralMenuIcon!=y.centralMenuIcon||
       x.chatBubble!=y.chatBubble||x.statPanel!=y.statPanel||x.battleBar!=y.battleBar||x.hintTicker!=y.hintTicker||x.battleCard!=y.battleCard||x.worldHpBar!=y.worldHpBar||x.smallFontGlyph!=y.smallFontGlyph||
       x.fieldSlot!=y.fieldSlot||x.exLabel!=y.exLabel||x.sideCard!=y.sideCard||x.playerTag!=y.playerTag||x.combatPanel!=y.combatPanel||x.abilityTile!=y.abilityTile||x.cursorCorner!=y.cursorCorner||x.columnHpBar!=y.columnHpBar||x.ruleAnchor!=y.ruleAnchor||x.resultRows!=y.resultRows||
       x.chartEdge!=y.chartEdge||x.chartSeparator!=y.chartSeparator||x.compressedArtwork!=y.compressedArtwork)
      return false;
  }
  return true;
}
inline bool tutorial_background_draw(uint32_t texture,unsigned w,unsigned h,unsigned format,bool uv,
                                     float u0,float v0,float u1,float v1){
  const float tolerance=1.f/1024;
  return texture==0x808B2920u&&w==256&&h==256&&format==14&&uv&&
         std::fabs(u0-1.f/512)<=tolerance&&std::fabs(v0-1.f/512)<=tolerance&&
         std::fabs(u1-1)<=tolerance&&std::fabs(v1-1)<=tolerance;
}
// Tutorial NPC portrait (scene 24): the cropped RGB5A3 artwork keeps the
// original 4:3 composition as dialogue windows open/close. Match its asset cell,
// not the heap address, position, or whatever container happens to overlap it.
inline bool tutorial_artwork_draw(uint32_t scene,unsigned vertices,unsigned w,unsigned h,unsigned format,
                                  bool uv,float u0,float v0,float u1,float v1){
  const float tolerance=1.f/1024;
  return scene==24&&(vertices==4||vertices==6)&&w==256&&h==256&&format==5&&uv&&
    std::fabs(u0-58.5f/256)<=tolerance&&std::fabs(v0-71.5f/256)<=tolerance&&
    std::fabs(u1-1)<=tolerance&&std::fabs(v1-1)<=tolerance;
}
// Atlas-relative marker: do not depend on the language-dependent guest address.
inline bool word_select_next_draw(unsigned vertices,unsigned w,unsigned h,unsigned format,bool uv,
                                  float u0,float v0,float u1,float v1){
  const float tolerance=1.f/1024;
  return vertices==8&&w==256&&h==256&&format==9&&uv&&
         std::fabs(u0-150.f/256)<=tolerance&&std::fabs(v0-200.f/256)<=tolerance&&
         std::fabs(u1-198.f/256)<=tolerance&&std::fabs(v1-220.f/256)<=tolerance;
}
// Player status panels share a C8 atlas cell in city and Free Battle modes.
// Match the asset region and original geometry, not a language/heap address.
inline bool player_name_panel(Rect box,unsigned vertices,unsigned w,unsigned h,unsigned format,
                              bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/1024;};
  return (vertices==4||vertices==6)&&w==256&&h==256&&format==9&&uv&&
    std::fabs(box.x1-box.x0-231)<=.75f&&std::fabs(box.y1-box.y0-53)<=.75f&&
    box.x0>=0&&box.x1<280&&near(u0,0)&&near(v0,54.f/256)&&near(u1,231.f/256)&&near(v1,107.f/256);
}
// Battle player bar: the screen-wide 640x55 CMPR strip behind each player's row on the Free Battle
// intro (one player per screen) and the dice-roll screen (all four rows). Atlas region and geometry,
// not the guest address, so it holds in every battle (play_1029_164245.q1-q5).
inline bool battle_bar_draw(Rect box,unsigned format,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  return format==14&&uv&&box.x1-box.x0>=8&&box.y1-box.y0>=2&&box.y1-box.y0<=65&&   // also while it grows in
    near(u0,.5801f)&&near(v0,.0059f)&&near(u1,.7930f)&&near(v1,.0352f);
}
// Battle hint ticker: its two container tiles at the top right (256x28 and 240x29, one atlas).
inline bool hint_ticker_draw(Rect box,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  const float w=box.x1-box.x0,h=box.y1-box.y0;
  return uv&&h>=26&&h<=31&&((std::fabs(w-256)<=2&&near(u0,.0020f)&&near(v0,.7090f)&&near(u1,1)&&near(v1,.8164f))||
    (std::fabs(w-240)<=2&&near(u0,.0645f)&&near(v0,.8887f)&&near(u1,1)&&near(v1,1))||
    (std::fabs(w-223)<=2&&near(u0,.0020f)&&near(v0,.1191f)&&near(u1,.8711f)&&near(v1,.2344f))||   // dice-roll ticker (233108.q1)
    (std::fabs(w-256)<=2&&near(u0,.0020f)&&near(v0,.0020f)&&near(u1,1)&&near(v1,.1172f)));        // and its left tile (135626.q1)
}
// Typed chat bubble tiles: three columns, two rows of one window atlas cell (play_1030_155429.q1), by texcoords only since
// the bubble scales as it opens. Battle speech bubbles use the same three columns with whole cell rows (0-.125 top,
// .125-.25 middle, .25-.375 bottom; play_1107_203447.q1): not recognised, their tiles and text split between Left,
// Center and Stretch.
// A narrow bubble crops its middle column and middle row instead of stretching them (play_1108_025711.q2, lobby: column
// (0.5078..0.5508), row (0.125..0.1797)); those pieces were not recognised, so the bubble split and they went Right.
inline bool chat_bubble_draw(bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/256;};
  if(!uv)return false;
  const bool middleColumn=near(u0,.5078f)&&u1-u0>1.f/256&&u1-u0<=.125f+1.f/256;
  if(!middleColumn&&(!near(u1-u0,.125f)||!(near(u0,.3828f)||near(u0,.6328f))))return false;
  const bool middleRow=near(v0,.125f)&&v1-v0>1.f/256&&v1-v0<=.125f+1.f/256;
  return (near(v0,0)&&near(v1,.1133f))||(near(v0,.2615f)&&near(v1,.375f))||
         (near(v0,0)&&near(v1,.125f))||middleRow||(near(v0,.25f)&&near(v1,.375f));
}
// Battle stat container, portrait + HP: 142x53 from one atlas cell (play_1030_151708.q19).
inline bool stat_panel_draw(Rect box,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  return uv&&std::fabs(box.x1-box.x0-142)<=3&&std::fabs(box.y1-box.y0-53)<=3&&near(u0,.4473f)&&near(v0,.0020f)&&near(u1,1)&&near(v1,.2070f);
}
// Battle card frame (hand cards and cards flying to a hand): 68x96 from the same 128x128 CMPR cell of
// each card's own texture (play_1029_164245.q10/q11), and the selected card growing to 82x115 (same shape,
// play_1029_174730.q7: it dropped to Center while it grew).
inline bool battle_card_draw(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  return w==128&&h==128&&format==14&&uv&&bw>=66&&bw<=90&&std::fabs(bh-bw*96.f/68.f)<=3&&
    near(u0,.0020f)&&near(v0,.0020f)&&near(u1,.5391f)&&near(v1,.7578f);
}
// Battle field card slots: 58x43 boxes (growing to 70x52 when selected) from a 64x64 CMPR cell, a row per
// player side (play_1029_174730.q7). Selecting one regrouped its neighbours and flipped them to Center.
inline bool field_slot_draw(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  return w==64&&h==64&&format==14&&uv&&bw>=40&&bw<=80&&std::fabs(bh-bw*43.f/58.f)<=3&&
    near(u0,.0020f)&&near(v0,.0020f)&&near(u1,.9062f)&&near(v1,.6719f);
}
// Battle card columns at the screen sides (the cards each player has in play, play_1104_181618.q9): a 75x102 frame
// from a 256x256 CMPR atlas cell, and the 89x28 "1P"/"2P" tag above each column. An "HP -n" damage popup drawn
// next to a column regrouped one card (with its contents) and the tag to Center for the popup's frames.
inline bool side_card_draw(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  const bool column=bw>=60&&bw<=100&&std::fabs(bh-bw*102.f/75.f)<=4;
  // The full card inspection panel uses the same cell at the screen edge;
  // horizontal card flips change its width without changing its height.
  const bool preview=bw>=0&&bw<=200&&bh>=245&&bh<=265&&((box.x0+box.x1)*.5f<=120||(box.x0+box.x1)*.5f>=520);
  return w==256&&h==256&&format==14&&uv&&(column||preview)&&
    near(u0,.0020f)&&near(v0,.0020f)&&near(u1,.7305f)&&near(v1,1);
}
inline bool player_tag_draw(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  // (No 256x56 "COM badge": that quad, 0.002..1 x 0.002..0.2188 at (194,214), is the centre phase / attack banner
  // - DRAW, DEF... - drawn as 13 stacked copies; following the nearest card column sent it Left/Right and made it
  // flicker, play_1107_204001.q1/q2. In play_1106_024317.q8 its texture 80B08780 holds the DEF banner too.)
  // The badge atlas (8095B9A0 in play_1107_210820.q1) is a 2x3 grid of 128x40 cells: 1P 3P / 2P 4P / - COM. The COM
  // badge (0.502,0.3145)-(0.9961,0.4688) beside the right column stayed Center while only 1P was recognised.
  const bool cell=near(u1-u0,.4941f)&&near(v1-v0,.1543f)&&(near(u0,.0020f)||near(u0,.5020f))&&
                  (near(v0,.0020f)||near(v0,.1582f)||near(v0,.3145f));
  const bool player=bw>=70&&bw<=145&&std::fabs(bh-bw*28.f/89.f)<=3&&cell;
  return w==256&&h==256&&format==14&&uv&&player;
}
// Red and blue combat status rows use adjacent cells in the same atlas. This
// marker establishes thumbnail ownership without changing the blue panel's
// existing Center anchor or the red stat panel's Left/Right policy.
// The atlas has four such cells (2026-11-30, play_1130_082001.q3/q6, a four-player battle on the Japanese disc): the
// third player's (v .4160-.6211) and the green COM / fourth player's (v .6230-.8281) top-row panels were not
// recognised, so their card thumbnails had no owner and split Left / Right around the green panel.
inline bool combat_panel_draw(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  return w==256&&h==256&&format==14&&uv&&std::fabs(box.x1-box.x0-142)<=3&&std::fabs(box.y1-box.y0-53)<=3&&
    near(u0,.4473f)&&near(u1,1)&&((near(v0,.0020f)&&near(v1,.2070f))||(near(v0,.2090f)&&near(v1,.4141f))||
                                  (near(v0,.4160f)&&near(v1,.6211f))||(near(v0,.6230f)&&near(v1,.8281f)));
}
inline bool ability_tile_draw(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  return w==128&&h==128&&format==14&&uv&&bw>=8&&bw<=40&&bh>=16&&bh<=28&&
    near(u0,.7676f)&&near(v0,.2051f)&&near(u1,1)&&near(v1,.3750f);
}

// HP bar under each side card column (play_1104_181618.q9): 81x5 from a 256x256 CMPR atlas row. The "HP" label and
// digits drawn on it moved with the damage popups instead of their column. Attack cutscenes enlarge it to 141x10.
inline bool column_hp_bar_draw(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  return w==256&&h==256&&format==14&&uv&&bw>=60&&bw<=205&&bh>=3&&bh<=15&&
    near(u0,.0020f)&&near(v0,.2402f)&&near(u1,.7891f)&&near(v1,.2930f);
}
// Damage/healing popup glyphs use the HUD number row (35x26 at unit scale), also as
// large translucent copies. The animated red HP word is a 64x26 cell in the
// 256x256 battle-message atlas; also recognize the separate 128x128 HP word cell.
// The popup plane distinguishes them from HUD values, even as they scale in/out.
inline bool hp_popup_draw(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float u1,float v1,float depth){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  // The stat-panel values share these cells at 35x26, but lie on the HUD plane (-.981); the cutscene column readout
  // on -.9899, the dice roll digit on -.9919. Popups were seen on -.995 only; a popup drawn a little in front or
  // behind (2026-11-28, play_1128_060829: user saw "HP" and "-2" anchored by position and apart, not reproduced) fell
  // to the generic layout piece by piece, so the popup plane is a band in front of everything else that uses them.
  if(format!=14||!uv||box.x1<=box.x0||box.y1<=box.y0||!(depth<=-.993f&&depth>=-.9995f))return false;
  // Two glyph rows: v .4727-.5664 and (2026-11-29, play_1129_154235.q1: "HP" and "5" of a red popup, drawn 35x26 and
  // scaled to 140x104) v .5742-.6680 - unrecognized, those went through the generic layout one by one (Right / Center).
  return (w==256&&h==256&&((near(v0,.4727f)&&near(v1,.5664f))||(near(v0,.5742f)&&near(v1,.6680f)))&&u0>=0&&u1<=1)||
    // the popup word: a 64x26 cell of the left column of the 256x256 battle-message atlas - red "HP" (v .002-.1016) and,
    // the cell below it, blue "AP" (v .1035-.2031; 2026-12-02, play_1202_181415.q1: the AP word went Left while its "+1"
    // stayed Center). Any cell of that column (one 0.0996 row high) on the popup plane is a popup word.
    (w==256&&h==256&&near(u0,.0020f)&&near(u1,.2500f)&&std::fabs((v1-v0)-.0996f)<=2.f/512&&v0>=0&&v1<=1)||
    (w==128&&h==128&&near(u0,.0020f)&&near(v0,.0020f)&&near(u1,.7266f)&&near(v1,.2031f));
}
// Red card cursor (play_1104_184546.q1): four 20x20 corners, each a quadrant cell of a 64x64 CMPR atlas
// (u0 .0039 / .6914, v0 .0039 / .5352, cells .3047 wide). While it slides to the next card the corners joined
// whatever they passed over and split between anchors.
inline bool cursor_corner_draw(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/256;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  return w==64&&h==64&&format==14&&uv&&bw>=14&&bw<=30&&std::fabs(bw-bh)<=1&&
    (near(u0,.0039f)||near(u0,.6914f))&&(near(v0,.0039f)||near(v0,.5352f))&&near(u1-u0,.3047f)&&near(v1-v0,.3047f);
}
// "EX +n" popup after a card is destroyed (play_1030_011355.q4): E and X are two cells of one 256x256 CMPR
// atlas row (u0 .252 / .377, v .2051-.3047); "+" and the digits come from the HUD atlas. Matched while they scale in.
inline bool ex_label_draw(unsigned w,unsigned h,unsigned format,bool uv,float u0,float v0,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  return w==256&&h==256&&format==14&&uv&&near(v0,.2051f)&&near(v1,.3047f)&&(near(u0,.2520f)||near(u0,.3770f));
}
// HP bar drawn above each player's head (q5 after a C-stick turn): a 50x8 cell of the battle HUD atlas,
// positioned and depth-sorted from the player's 3D position.
inline bool world_hp_bar_draw(Rect box,bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  auto close=[](float a,float b){return std::fabs(a-b)<=2.f/512;};
  const float w=box.x1-box.x0,h=box.y1-box.y0;
  auto size=[&](float W,float H){return std::fabs(w-W)<=1&&std::fabs(h-H)<=1;};
  return uv&&((size(50,8)&&near(u0,.4961f)&&near(v0,.3984f)&&near(u1,.6836f)&&near(v1,.4219f))||
    (size(56,14)&&close(u0,.693f)&&close(v0,.416f))||(size(52,10)&&close(u0,.490f)&&close(v0,.432f)));   // its frame
}
inline bool small_font_glyph(Rect box,unsigned w,unsigned h,unsigned format,bool uv,float v0,float v1){
  return uv&&w==256&&h==256&&format==8&&std::fabs(box.y1-box.y0-13)<=.5f&&std::fabs(v1-v0-13.f/256)<=1.f/512;
}
// Caelum voice chat: the talking icon port/render/text.c draws just before a talking player's lobby name tag (32x32
// IA8 at 0x817FC000 in the Caelum guest reserve). It belongs to the name tag: a world label, and it must not end the
// leading run of nametag glyphs (world_sprite_split), or every later name would go to 2D layout.
inline bool voice_talk_icon(unsigned addr,unsigned w,unsigned h,unsigned format){
  return (addr&0x7FFFFFFFu)==0x017FC000u&&w==32&&h==32&&format==3;
}
// Sprites the game projects from 3D (the HP bar, its frame and the player name above it) all carry that
// player's projected depth, unlike 2D UI on its fixed plane. They belong to the scene: Center, and they
// must not join 2D groups (they picked up Left/Right from nearby UI and flipped as the camera turned).
// Returns which elements are such sprites.
// The HP fill printed inside a 2D battle status panel uses the same 50x8 atlas cell whenever its width reaches 50
// (play_1111_005830.q1, blue panel (260.5,79)-(310.5,87)): it is that panel's, on the HUD plane, not a sprite over a
// player. Taken as one, every HUD draw at its depth (minimap, DICE box) went Center for those frames.
// A creature card's HP bar uses the same cells: the full-size edge card preview (play_1113_000729.q1, side card
// 809B3F40 (451,192)-(638,448), bar (487,381) 56x14 / 52x10 / 50x8) and hand cards draw it on their own plane. While
// the preview stood still, the minimap and DICE box went Center; while it narrowed on a stick press they were Left.
inline std::vector<bool> world_sprite_split(const std::vector<Element>& items){
  std::vector<bool> world(items.size(),false);
  auto in_status_panel=[&](const Element& bar){
    for(const auto& p:items)if((p.statPanel||p.combatPanel||p.sideCard||p.battleCard)&&p.context==bar.context&&std::fabs(p.depth-bar.depth)<=.001f&&
      bar.box.x0>=p.box.x0-.75f&&bar.box.y0>=p.box.y0-.75f&&bar.box.x1<=p.box.x1+.75f&&bar.box.y1<=p.box.y1+.75f)return true;
    return false;
  };
  for(const auto& bar:items)if(bar.worldHpBar&&!in_status_panel(bar))
    for(size_t i=0;i<items.size();i++)if(items[i].context==bar.context&&items[i].depth==bar.depth)world[i]=true;
  // Lobby nametags (any length): small-font glyphs drawn before all other UI. Chat bubbles and battle
  // text use the same font but always come after other UI (recordings/nametag_issue, all older dumps).
  for(size_t i=0;i<items.size()&&items[i].smallFontGlyph;i++)world[i]=true;
  return world;
}
// Inner-column menu emblems must not be pulled left by overlapping labels.
// The outer columns retain their existing left/right layout.
inline bool central_menu_icon(Rect box,unsigned vertices,unsigned w,unsigned h,unsigned format,
                              bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/1024;};
  const float cx=(box.x0+box.x1)*.5f;
  return vertices==4&&w==256&&h==256&&format==14&&uv&&cx>640.f/3&&cx<1280.f/3&&
    std::fabs(box.x1-box.x0-35)<=.75f&&std::fabs(box.y1-box.y0-33)<=.75f&&
    near(u0,.5f/256)&&near(v0,.5f/256)&&near(u1,49.f/256)&&near(v1,46.f/256);
}
// The same deck UI is hosted by offline scene14 and online scene15.
// Keep this shared by every marker and by deferred layout metadata.
inline bool deck_editor_scene(unsigned scene){return scene==14||scene==15;}
// This scrolling deck backdrop uses many scaled copies of one atlas region.
// UVs and aspect ratio stay constant while position, scale and RAM address vary.
inline bool deck_animated_tile(unsigned scene,Rect box,unsigned vertices,unsigned w,unsigned h,unsigned format,
                               bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/1024;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  return deck_editor_scene(scene)&&vertices==4&&w==256&&h==256&&format==14&&uv&&bh>0&&
         std::fabs(bw/bh-175.f/152)<.01f&&near(u0,.5f/256)&&near(v0,104.5f/256)&&
         near(u1,175.f/256)&&near(v1,1);
}
// Character-picker images: full artwork tiles and quarter-atlas portrait strips.
// Source UVs/geometry survive character and language changes; RAM addresses do not.
inline bool deck_character_image(unsigned scene,Rect box,unsigned vertices,unsigned w,unsigned h,unsigned format,
                                  bool uv,float u0,float v0,float u1,float v1,bool artwork){
  if(!deck_editor_scene(scene)||vertices!=4||w!=256||h!=256||format!=14||!uv)return false;
  auto uv_near=[](float a,float b){return std::fabs(a-b)<=1.f/1024;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  // The 2x2 artwork samples its tiles inset by a texel, or whole (2026-11-29, play_1129_135334.q2: the deck editor's
  // character select draws them 0..1; not taken as artwork, the tiles sliding in under the opening animation split
  // between Left and Center). The animation's own 256 tiles start half a texel in (.5/256) and stay out.
  if(artwork)return std::fabs(bw-256)<=.75f&&std::fabs(bh-256)<=.75f&&
    ((uv_near(u0,1.f/256)&&uv_near(v0,1.f/256)&&uv_near(u1,255.f/256)&&uv_near(v1,255.f/256))||
     (uv_near(u0,0)&&uv_near(v0,0)&&uv_near(u1,1)&&uv_near(v1,1)));
  // A few portrait rows use a one-texel different inset. Preserve that
  // variation without admitting a different atlas cell or image size.
  auto portrait_uv=[](float a,float b){return std::fabs(a-b)<=1.5f/256;};
  if(std::fabs(bw-190)>.75f||std::fabs(bh-64)>.75f||!portrait_uv(u0,.5f/256)||!portrait_uv(u1,190.f/256))return false;
  for(unsigned row=0;row<4;row++)if(portrait_uv(v0,(row*64+.5f)/256)&&portrait_uv(v1,(row+1)*64.f/256))return true;
  return false;
}
// Original-size widget geometry and atlas UVs, without animated X/Y positions.
inline bool deck_widget_draw(unsigned scene,Rect box,unsigned vertices,unsigned w,unsigned h,unsigned format,
                             bool uv,float u0,float v0,float u1,float v1,bool name){
  if(!deck_editor_scene(scene)||vertices!=4||w!=256||h!=256||format!=14||!uv)return false;
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/1024;};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  if(name)return std::fabs(bh-41)<=.75f&&
    ((std::fabs(bw-253)<=.75f&&near(u0,3.5f/256)&&near(v0,75.5f/256)&&near(u1,1)&&near(v1,116.f/256))||
     (std::fabs(bw-59)<=.75f&&near(u0,.5f/256)&&near(v0,117.5f/256)));
  return std::fabs(bw-220)<=.75f&&std::fabs(bh-50)<=.75f&&near(u0,.5f/256)&&
    near(v0,49.5f/256)&&near(u1,220.f/256)&&near(v1,99.f/256);
}
// Atlas coordinates identify controls even when language/assets move in RAM.
// Both card-game scenes host the deck editor, including its character picker.
inline DeckPart deck_editor_part(unsigned scene,Rect box,unsigned vertices,unsigned w,unsigned h,unsigned format,
                                 bool uv,float u0,float v0,float u1,float v1){
  if(!deck_editor_scene(scene)||vertices!=4||w!=256||h!=256||format!=14||!uv)return DeckPart::None;
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
  auto start=[&](float u,float v){return near(u0,u/256)&&near(v0,v/256);};
  const float bw=box.x1-box.x0,bh=box.y1-box.y0;
  if(box.y0>=400&&box.y1<=450&&std::fabs(bw-29)<=.75f&&std::fabs(bh-29)<=.75f&&
     near(v0,1.5f/256)&&near(v1,30.f/256)&&
     ((start(98.5f,1.5f)&&near(u1,127.f/256))||(start(128.5f,1.5f)&&near(u1,157.f/256))))
    return DeckPart::MapFooterButton;
  if(box.y0>=360&&box.y1<=480&&bw>=20&&bw<=40&&bh>=24&&bh<=32&&
     (start(223.5f,8.5f)||start(184.5f,8.5f)||start(5.5f,7.5f)||
      start(3.5f,134.5f)||start(37.5f,134.5f)||start(75.5f,137.5f)))return DeckPart::Button;
  if(std::fabs(bw-12)<=.75f&&std::fabs(bh-218)<=.75f&&start(22.5f,244.5f)&&near(v1,1))return DeckPart::ScrollTrack;
  // The View Card list's thumb is only ~3.6px tall (long list).
  if(std::fabs(bw-8)<=.75f&&bh>=3&&bh<=218&&start(24.5f,231.5f))return DeckPart::ScrollThumb;
  if(std::fabs(bw-22)<=.75f&&std::fabs(bh-30)<=.75f&&
     (start(151.5f,1.5f)||start(150.5f,31.5f)))return DeckPart::ScrollArrow;
  // View Card list arrows: 25x34, a different atlas region.
  if(std::fabs(bw-25)<=.75f&&std::fabs(bh-34)<=.75f&&near(v1,248.f/256)&&
     (start(105.5f,214.5f)||start(227.5f,214.5f)))return DeckPart::ScrollArrow;
  if(std::fabs(bh-124)<=.75f&&(std::fabs(bw-128)<=.75f||std::fabs(bw-256)<=.75f)&&
     (start(128.5f,132.5f)||start(.5f,132.5f))&&near(u1,1)&&near(v1,1))return DeckPart::FooterTile;
  // Other editor pages use different icon atlases and scales. These remain
  // candidates until a matching row of icons AND adjacent font labels proves
  // that they are footer controls, rather than arbitrary small pictures.
  if(box.y0>=360&&box.y1<=480&&bw>=20&&bw<=48&&bh>=24&&bh<=40)return DeckPart::FooterIcon;
  return DeckPart::None;
}
struct VirtualContainer {
  Rect box;
  uint64_t context{},clip{};
  uint32_t textTexture{};
  Anchor anchor=Center;
  float membershipPadding=0.75f;
  size_t firstItem{}; // input is submitted after the keyboard; do not capture UI behind it
  bool allTextures=false; // widget panels may own icons, text and untextured decoration
};
inline float width(Rect r){return r.x1-r.x0;}
inline float height(Rect r){return r.y1-r.y0;}
inline float area(Rect r){return std::max(0.f,width(r))*std::max(0.f,height(r));}
inline Rect combine(Rect a,Rect b){return {std::min(a.x0,b.x0),std::min(a.y0,b.y0),std::max(a.x1,b.x1),std::max(a.y1,b.y1)};}
inline Rect attachment_bounds(Rect a,Rect b){
  // Small decorations (cursor corners, outlines) can overhang their owner by
  // a pixel without changing its layout size or equal-size menu membership.
  auto owns=[](Rect parent,Rect child){
    const float slack=std::max(0.75f,std::min(2.f,std::min(width(parent),height(parent))*0.02f));
    return area(parent)>=area(child)*2&&child.x0>=parent.x0-slack&&child.y0>=parent.y0-slack&&
           child.x1<=parent.x1+slack&&child.y1<=parent.y1+slack;
  };
  if(owns(a,b))return a;if(owns(b,a))return b;return combine(a,b);
}
inline float overlap_area(Rect a,Rect b){return std::max(0.f,std::min(a.x1,b.x1)-std::max(a.x0,b.x0))*std::max(0.f,std::min(a.y1,b.y1)-std::max(a.y0,b.y0));}
inline Rect edge_tolerance(Rect r){return {r.x0-0.75f,r.y0-0.75f,r.x1+0.75f,r.y1+0.75f};}
inline bool mostly_overlaps(Rect a,Rect b){
  // Keep the50% rule, with the same subpixel edge tolerance as adjacency.
  // A19px nametag overlapping a panel by9px is half a pixel short; a strict
  // area comparison splits it even though its intended attachment is clear.
  return overlap_area(edge_tolerance(a),b)>=0.5f*area(b)||
         overlap_area(a,edge_tolerance(b))>=0.5f*area(a);
}
inline bool same_plane(const Element& a,const Element& b){return a.context==b.context&&a.clip==b.clip&&std::fabs(a.depth-b.depth)<=0.00001f;}
inline bool adjacent(Rect a,Rect b){
  // Only shared edges, never touching corners or overlapping overlays. A small
  // horizontal kerning gap lets ordinary font quads remain a single word.
  const float oy=std::min(a.y1,b.y1)-std::max(a.y0,b.y0),ox=std::min(a.x1,b.x1)-std::max(a.x0,b.x0);
  // (+.01: float rounding; play_1202_162414.q1's GAME CERTIFICATE / CONFIRMATION header images sit 2.000001 apart, and
  // CONFIRMATION went Right while the other two went Left, 2026-12-02)
  const float gap=std::max(0.75f,std::min(2.f,std::min(height(a),height(b))*0.15f))+.01f;
  return (oy>0.75f&&(std::fabs(a.x1-b.x0)<=gap||std::fabs(b.x1-a.x0)<=gap))||
         (ox>0.75f&&(std::fabs(a.y1-b.y0)<=0.75f||std::fabs(b.y1-a.y0)<=0.75f));
}
inline bool text_line_neighbors(Rect a,Rect b){
  const float h=height(a);
  if(h<6||h>32||std::fabs(a.y0-b.y0)>0.75f||std::fabs(a.y1-b.y1)>0.75f)return false;
  const float gap=std::max(a.x0,b.x0)-std::min(a.x1,b.x1);
  return gap>=0&&gap<=h*1.25f;
}
inline bool caret_neighbors(const Element& a,const Element& b){
  if(!a.texture&&b.texture)return width(a.box)<=height(a.box)*0.5f&&
      height(a.box)>=6&&height(a.box)<=32&&std::fabs(a.box.y0-b.box.y0)<=0.75f&&
      std::fabs(a.box.y1-b.box.y1)<=0.75f&&
      (std::fabs(a.box.x0-b.box.x1)<=0.75f||std::fabs(a.box.x1-b.box.x0)<=0.75f);
  if(a.texture&&!b.texture)return caret_neighbors(b,a);
  return false;
}
inline bool background_neighbors(Rect a,Rect b){
  // Background tiles continue an aligned row/column edge. A glyph or icon
  // touching a scrolling tile is not part of that background. Allow overlap
  // along the tiling axis (wrapped/scrolled tiles can overlap at the seam).
  // Contained overlays are not tiles, even when an animated edge happens to
  // align. Identical rectangles may be duplicate submissions of the same tile.
  const bool duplicate=std::fabs(a.x0-b.x0)<=0.001f&&std::fabs(a.y0-b.y0)<=0.001f&&
                       std::fabs(a.x1-b.x1)<=0.001f&&std::fabs(a.y1-b.y1)<=0.001f;
  if(!duplicate&&overlap_area(a,b)>0.5f*std::min(area(a),area(b)))return false;
  const bool row=(std::fabs(a.y0-b.y0)<=0.75f||std::fabs(a.y1-b.y1)<=0.75f)&&
                 std::min(height(a),height(b))>=0.5f*std::max(height(a),height(b));
  const bool column=(std::fabs(a.x0-b.x0)<=0.75f||std::fabs(a.x1-b.x1)<=0.75f)&&
                    std::min(width(a),width(b))>=0.5f*std::max(width(a),width(b));
  return (row&&
          std::min(a.x1,b.x1)>=std::max(a.x0,b.x0)-0.75f)||
         (column&&
          std::min(a.y1,b.y1)>=std::max(a.y0,b.y0)-0.75f);
}
inline bool complete_tile_edge(Rect a,Rect b){
  return (std::fabs(a.y0-b.y0)<=0.75f&&std::fabs(a.y1-b.y1)<=0.75f)||
         (std::fabs(a.x0-b.x0)<=0.75f&&std::fabs(a.x1-b.x1)<=0.75f);
}
inline bool tile_detail(const Element& parent,const Element& child){
  // Some animated tiled backdrops submit a smaller, same-aspect quadrant
  // immediately after each full tile. It overlaps instead of sharing a seam.
  // Only a substantial corner-aligned detail of that same texture/plane may
  // inherit a proven background; arbitrary contained UI remains foreground.
  if(!parent.texture||parent.texture!=child.texture||!same_plane(parent,child)||
     area(parent.box)<=0||area(child.box)<=0)return false;
  const auto p=parent.box,c=child.box;
  const float sx=width(c)/width(p),sy=height(c)/height(p);
  auto near=[](float a,float b){return std::fabs(a-b)<=0.75f;};
  return sx>=0.35f&&sx<=0.71f&&std::fabs(sx-sy)<=0.005f&&
         c.x0>=p.x0-0.75f&&c.y0>=p.y0-0.75f&&c.x1<=p.x1+0.75f&&c.y1<=p.y1+0.75f&&
         (near(c.x0,p.x0)||near(c.x1,p.x1))&&(near(c.y0,p.y0)||near(c.y1,p.y1));
}
struct Sets {
  std::vector<size_t> p;
  explicit Sets(size_t n):p(n){std::iota(p.begin(),p.end(),0);}
  size_t root(size_t i){while(p[i]!=i){p[i]=p[p[i]];i=p[i];}return i;}
  void join(size_t a,size_t b){a=root(a);b=root(b);if(a!=b)p[b]=a;}
};
struct Visibility {
  std::vector<uint64_t> before,after;
  bool compatible(const Visibility& other)const{
    if(before.empty()||other.before.empty())return true;
    for(size_t i=0;i<before.size();i++)if((before[i]&other.after[i])||(after[i]&other.before[i]))return false;
    return true;
  }
  void absorb(const Visibility& other){
    if(other.before.empty())return;
    if(before.empty()){*this=other;return;}
    for(size_t i=0;i<before.size();i++){before[i]|=other.before[i];after[i]|=other.after[i];}
  }
};
struct Group {Rect box,layoutBox,core;uint64_t context;float depth;size_t last;float covered;bool background=false;};
struct Result {std::vector<Anchor> anchors;size_t groups{},backgrounds{},comparisons{};bool limited=false;};
// The game's soft-keyboard layout has a307x136 outline and a19px key grid.
// Recognize that rendered widget, without scene IDs or texture addresses, then
// provide the explicitly requested input-field container in its local space.
// This node is layout metadata only: no vertices, texture, depth or GPU state.
inline std::vector<VirtualContainer> keyboard_input_containers(const std::vector<Element>& items){
  std::vector<VirtualContainer> result;if(items.size()>20000)return result;
  auto bits=[](unsigned v){unsigned n=0;for(;v;v&=v-1)++n;return n;};
  unsigned candidates=0;
  for(const auto& frame:items){
    if(frame.texture||std::fabs(width(frame.box)-307)>0.75f||std::fabs(height(frame.box)-136)>0.75f)continue;
    if(++candidates>16)break;
    struct Keys {uint32_t texture;uint64_t low{},high{};unsigned count{},rows{},columns{};size_t lastItem{};};
    std::vector<Keys> fonts;
    for(const auto& key:items){
      if(!key.texture||key.context!=frame.context||key.clip!=frame.clip||
         std::fabs(height(key.box)-18)>0.75f||width(key.box)<3||width(key.box)>18)continue;
      const float row=(key.box.y0-frame.box.y0-2)/19;
      const float column=((key.box.x0+key.box.x1)*0.5f-frame.box.x0-49)/19;
      if(!std::isfinite(row)||!std::isfinite(column)||row<-.1f||row>5.1f||column<-.1f||column>13.1f)continue;
      const unsigned r=unsigned(std::round(row)),c=unsigned(std::round(column));
      if(std::fabs(row-r)*19>1.5f||std::fabs(column-c)*19>1.5f)continue;
      auto it=std::find_if(fonts.begin(),fonts.end(),[&](const Keys& f){return f.texture==key.texture;});
      if(it==fonts.end()){fonts.push_back({key.texture});it=fonts.end()-1;}
      const unsigned cell=r*14+c;auto& mask=cell<64?it->low:it->high;
      it->lastItem=size_t(&key-items.data());
      const uint64_t bit=uint64_t(1)<<(cell%64);
      if(!(mask&bit)){mask|=bit;++it->count;it->rows|=1u<<r;it->columns|=1u<<c;}
    }
    const Keys* best=nullptr;
    for(const auto& f:fonts)if(f.count>=30&&bits(f.rows)>=4&&bits(f.columns)>=10&&(!best||f.count>best->count))best=&f;
    if(!best)continue;
    VirtualContainer field{{frame.box.x1+5,frame.box.y1-77,frame.box.x1+200,frame.box.y1-39},
                           frame.context,frame.clip,best->texture,Center,9.f,best->lastItem+1}; // half-glyph overhang, not layout growth
    if(std::none_of(result.begin(),result.end(),[&](const VirtualContainer& v){return v.context==field.context&&v.clip==field.clip&&
        std::fabs(v.box.x0-field.box.x0)<0.75f&&std::fabs(v.box.y0-field.box.y0)<0.75f;}))result.push_back(field);
  }
  return result;
}
// Character creation draws the keyboard backing as repeated 10/19px atlas
// tiles before its untextured outline. Font-only manual rules can remove the
// labels from automatic layout, so identify the backing independently of them.
inline std::vector<VirtualContainer> keyboard_panel_containers(const std::vector<Element>& items){
  std::vector<VirtualContainer> result;if(items.size()>20000)return result;
  auto near=[](float a,float b){return std::fabs(a-b)<=.75f;};
  auto bits=[](unsigned v){unsigned n=0;for(;v;v&=v-1)++n;return n;};
  unsigned candidates=0;
  for(size_t f=0;f<items.size();f++){
    if(items[f].texture)continue;
    // The collapsing main outline can become a full-width solid strip,
    // handled before this classifier. Its 231x22 mode-strip outline survives.
    for(unsigned part=0;part<2;part++){
    Element frame=items[f];
    const float sx=width(frame.box)/(part?231:307),sy=height(frame.box)/(part?22:136);
    if(part)frame.box={frame.box.x0-38*sx,frame.box.y0+27*sy,
                      frame.box.x1+38*sx,frame.box.y0+163*sy};
    if(!std::isfinite(sx)||!std::isfinite(sy)||sx<.01f||sy<.01f||sx>8||sy>8)continue;
    if(++candidates>32)return result;
    struct Tiles {uint32_t texture;unsigned rows{},columns{},count{};size_t first;float coverage{};};
    std::vector<Tiles> atlases;
    for(size_t i=0;i<f;i++){
      const auto& tile=items[i];
      if(!tile.texture||tile.context!=frame.context||tile.clip!=frame.clip||
         width(tile.box)<=0||height(tile.box)<=0||
         tile.box.x0<frame.box.x0-.75f||tile.box.x1>frame.box.x1+.75f)continue;
      const float row=(tile.box.y0-frame.box.y0-sy)/(19*sy);
      if(!std::isfinite(row)||row<-.01f||row>6.01f||std::fabs(row-std::round(row))*19*sy>.75f)continue;
      const float span=(height(tile.box)/sy-1)/19;
      if(!std::isfinite(span)||span<.99f||span>7.01f||std::fabs(span-std::round(span))*19*sy>.75f)continue;
      auto it=std::find_if(atlases.begin(),atlases.end(),[&](const Tiles& t){return t.texture==tile.texture;});
      if(it==atlases.end()){atlases.push_back({tile.texture,0,0,0,i});it=atlases.end()-1;}
      // Renderer batching may merge several adjacent cells into one draw.
      // Count the covered grid rows/columns rather than submitted rectangles.
      for(unsigned r=unsigned(std::round(row));r<std::min(7u,unsigned(std::round(row+span)));r++)it->rows|=1u<<r;
      const unsigned c0=unsigned(std::max(0.f,(tile.box.x0-frame.box.x0)/(19*sx)));
      const unsigned c1=std::min(16u,unsigned(std::max(0.f,(tile.box.x1-frame.box.x0)/(19*sx))));
      for(unsigned c=c0;c<=c1;c++)it->columns|=1u<<c;
      ++it->count;it->coverage+=area(tile.box);
    }
    for(const auto& t:atlases)if(t.count>=3&&bits(t.rows)>=4&&bits(t.columns)>=10&&t.coverage>=area(frame.box)*.8f){
      // Include the mode strip and the input line/caret above the grid.
      const Rect box{frame.box.x0,frame.box.y0-66*sy,frame.box.x1,frame.box.y1};
      size_t first=t.first;
      for(size_t i=0;i<first;i++)if(items[i].texture==t.texture&&items[i].context==frame.context&&
          items[i].clip==frame.clip&&overlap_area(box,items[i].box)>=area(items[i].box)*.99f){first=i;break;}
      if(std::none_of(result.begin(),result.end(),[&](const VirtualContainer& v){return v.context==frame.context&&v.clip==frame.clip&&
          near(v.box.x0,box.x0)&&near(v.box.y0,box.y0)&&near(v.box.x1,box.x1)&&near(v.box.y1,box.y1);}))
        result.push_back({box,frame.context,frame.clip,0,Center,.75f,first,true});break;
    }
    }
  }
  return result;
}
// Word Select is one composite widget, even when its columns slide offscreen.
// Recognize its18x120 scrollbar, six20px list rows and three64x20 mode tabs.
// Learn the panel texture from those controls, then center their actual panel
// footprints and contents. No fixed texture address, language or scene is used;
// unrelated HUD submitted before the widget is not part of this layout scope.
// Once recognised, the widget's panel skin in that screen context stays one Center widget (2026-11-30,
// play_1130_095741.q1/q2, all three discs): on A / B the whole widget zooms around its centre - list rows stretch to
// -440..1020 and flatten to 2 units - so the scrollbar / row / tab test fails for a few passes and the generic layout
// split it Left / Center / Right. While no widget is recognised, the remembered skin's draws in that context are the
// widget again, for 90 calls after the last recognised one.
// The memory holds only Word Select's own windows (2026-12-07, play_1207_110112.q1 + X: X switches Word Select to the
// Symbol Chat, whose orange highlight bar is drawn with the same skin texture in the same context; it went Center for
// the 90 calls, ~40 frames, then Left). A window is told by its render function: the call under the window screen's
// render list (TWindowCtrlScreen_Render 8015726C -> Obj_RenderChildren 80134750 -> the window's render function).
// A draw whose chain shows no window function is still taken (no owner tags).
inline uint32_t screen_window_fn(const Element& e){
  for(size_t k=2;k<e.chain.size();k++)if(e.chain[k]==0x8015726Cu&&e.chain[k-1]==0x80134750u)return e.chain[k-2];
  return 0;
}
struct WordSelectMemory { uint32_t texture = 0; uint64_t context = 0, clip = 0; unsigned misses = 0; std::vector<uint32_t> windows; };
inline WordSelectMemory g_wordSelectMemory;
inline std::vector<VirtualContainer> word_select_containers(const std::vector<Element>& items){
  std::vector<VirtualContainer> result;if(items.size()>20000)return result;
  auto near=[](float a,float b){return std::fabs(a-b)<=0.75f;};
  unsigned candidates=0;
  for(size_t s=0;s<items.size();s++){
    const auto& scroll=items[s];
    if(!scroll.texture||!near(width(scroll.box),18)||!near(height(scroll.box),120))continue;
    if(++candidates>16)break;
    size_t first=s;bool list=false,tabs=false;unsigned rowCandidates=0;
    for(size_t j=0;j<items.size();j++){
      const auto& row=items[j];
      if(row.texture!=scroll.texture||row.context!=scroll.context||row.clip!=scroll.clip||
         !near(height(row.box),20)||!near(row.box.y0,scroll.box.y0))continue;
      const bool listStart=near(row.box.x0,scroll.box.x1)&&width(row.box)>=200&&width(row.box)<=480.75f;
      const bool tabStart=near(width(row.box),64);if(!listStart&&!tabStart)continue;
      if(++rowCandidates>64)return {}; // bounded recognition on pathological passes
      unsigned mask=0;size_t start=j;
      for(size_t k=0;k<items.size();k++){
        const auto& next=items[k];
        if(next.texture!=row.texture||next.context!=row.context||next.clip!=row.clip||
           !near(next.box.x0,row.box.x0)||!near(width(next.box),width(row.box))||!near(height(next.box),20))continue;
        const float step=(next.box.y0-row.box.y0)/20;
        if(!std::isfinite(step)||step<-.01f||step>5.01f)continue;
        const unsigned r=unsigned(std::round(step));if(!near(step*20,r*20.f))continue;
        mask|=1u<<r;start=std::min(start,k);
      }
      if(listStart&&mask==63){list=true;first=std::min(first,start);}
      if(tabStart&&(mask&7)==7){tabs=true;first=std::min(first,start);}
    }
    if(!list||!tabs)continue;
    for(size_t j=first;j<items.size();j++){
      const auto& panel=items[j];
      if(panel.texture!=scroll.texture||panel.context!=scroll.context||panel.clip!=scroll.clip||area(panel.box)<=0)continue;
      result.push_back({panel.box,panel.context,panel.clip,0,Center,0.75f,first,true});
    }
    g_wordSelectMemory={scroll.texture,scroll.context,scroll.clip,0,{}};
    for(const auto& v:result){   // the widget's windows, by the panels' render functions
      for(size_t j=v.firstItem;j<items.size();j++){const auto& e=items[j];
        if(e.texture!=scroll.texture||e.context!=scroll.context)continue;
        const uint32_t w=screen_window_fn(e);auto& ws=g_wordSelectMemory.windows;
        if(w&&ws.size()<16&&std::find(ws.begin(),ws.end(),w)==ws.end())ws.push_back(w);}
      break;
    }
    break;
  }
  auto& memory=g_wordSelectMemory;
  if(result.empty()&&memory.texture){
    // the layout runs once per subsystem, and while the widget zooms its windows can fall into different subsystems
    // (the header and tab windows apart from the list): every draw of the skin in the context is the widget, for 90
    // calls after the last recognised one - a few passes
    if(++memory.misses>90){memory=WordSelectMemory{};return result;}
    auto widget=[&](const Element& e){
      if(e.texture!=memory.texture||e.context!=memory.context||area(e.box)<=0)return false;
      const uint32_t w=screen_window_fn(e);
      return !w||memory.windows.empty()||std::find(memory.windows.begin(),memory.windows.end(),w)!=memory.windows.end();
    };
    size_t first=items.size();
    for(size_t j=0;j<items.size();j++)if(widget(items[j])){first=j;break;}
    for(size_t j=first;j<items.size();j++){const auto& e=items[j];
      if(widget(e))result.push_back({e.box,e.context,e.clip,0,Center,0.75f,first,true});}
  }
  return result;
}
// Hide only the Word Select NEXT header when its column is absent. Work in
// original UI coordinates, before anchoring, and use the completed current pass
// so panels submitted later in the frame count too. Four pixels tolerate seams
// and sliding transitions; another header/label at the same height is no column.
inline std::vector<bool> word_select_hidden(const std::vector<Element>& items,
                                           const std::vector<VirtualContainer>& wordPanels){
  std::vector<bool> hidden(items.size(),false);
  if(wordPanels.empty())return hidden;
  // Pages parked off screen for the slide animation (2026-11-30, play_1130_095741.q1: list columns at x -260..-20)
  // are outside the 4:3 picture, so the game shows nothing there; widescreen revealed them at the screen's left edge
  // as a separate column. A panel wholly outside 0..640 and what is drawn on it are hidden.
  for(const auto& p:wordPanels){
    if(p.box.x1>.5f&&p.box.x0<639.5f)continue;
    for(size_t i=p.firstItem;i<items.size();i++){const auto& e=items[i];
      if(e.context==p.context&&area(e.box)>0&&overlap_area(edge_tolerance(p.box),e.box)>=area(e.box)*.9f)hidden[i]=true;}
  }
  constexpr float margin=4.f;
  for(size_t i=0;i<items.size();i++){
    const auto& next=items[i];
    if(!next.wordSelectNext||std::fabs(width(next.box)-166)>0.75f||std::fabs(height(next.box)-20)>0.75f)continue;
    const auto owner=std::find_if(wordPanels.begin(),wordPanels.end(),[&](const VirtualContainer& p){
      return p.context==next.context&&p.clip==next.clip&&i>=p.firstItem&&
             std::fabs(p.box.x0-next.box.x0)<0.75f&&std::fabs(p.box.y0-next.box.y0)<0.75f&&
             std::fabs(p.box.x1-next.box.x1)<0.75f&&std::fabs(p.box.y1-next.box.y1)<0.75f;
    });
    if(owner==wordPanels.end())continue;
    bool below=false;
    for(size_t j=owner->firstItem;j<items.size();j++){
      const auto& panel=items[j];
      if(i==j||panel.wordSelectNext||panel.texture!=next.texture||panel.context!=next.context||panel.clip!=next.clip)continue;
      const float horizontal=std::min(panel.box.x1,next.box.x1+margin)-std::max(panel.box.x0,next.box.x0-margin);
      if(horizontal>0.75f&&panel.box.y0>=next.box.y1-margin&&panel.box.y0<=next.box.y1+margin&&
         height(panel.box)>margin){below=true;break;}
    }
    if(below)continue;
    hidden[i]=true;
    // The NEXT label is separate font geometry immediately following its panel.
    // Stop at the next atlas panel; never hide another window's overlapping text.
    for(size_t j=i+1;j<items.size();j++){
      const auto& label=items[j];
      if(label.context!=next.context||label.clip!=next.clip)continue;
      if(label.texture==next.texture)break;
      if(label.box.x0>=next.box.x0-0.75f&&label.box.x1<=next.box.x1+0.75f&&
         label.box.y0>=next.box.y0-0.75f&&label.box.y1<=next.box.y1+0.75f)hidden[j]=true;
    }
  }
  return hidden;
}
// Explicit jukebox exception: its two605px-wide framed windows identify the
// widget. The small right-aligned status strip between them shares Center.
// Its width varies with animation/text; learn the atlas from the window corners.
inline std::vector<VirtualContainer> jukebox_containers(const std::vector<Element>& items){
  std::vector<VirtualContainer> result;if(items.size()>20000)return result;
  auto near=[](float a,float b){return std::fabs(a-b)<=0.75f;};
  unsigned candidates=0;
  for(const auto& origin:items){
    if(!origin.texture||!near(width(origin.box),32)||!near(height(origin.box),32))continue;
    if(++candidates>256)break; // unmerged windows (UI interpolation) have many 32x32 tiles
    auto corner=[&](float x,float y){return std::any_of(items.begin(),items.end(),[&](const Element& e){
      return e.texture==origin.texture&&e.context==origin.context&&e.clip==origin.clip&&
             near(e.box.x0,x)&&near(e.box.y0,y)&&near(width(e.box),32)&&near(height(e.box),32);
    });};
    const float x=origin.box.x0,y=origin.box.y0;
    if(!corner(x+573,y)||!corner(x,y+136)||!corner(x+573,y+136)||
       !corner(x,y+208)||!corner(x+573,y+208)||!corner(x,y+292)||!corner(x+573,y+292))continue;
    // One merged draw, or its unmerged pieces while UI interpolation keeps them apart (left cap, middle, right cap):
    // follow the row leftwards from the window's right edge.
    float right=x+605;
    for(bool found=true;found;){
      found=false;
      for(size_t i=0;i<items.size();i++){
        const auto& strip=items[i];
        if(strip.texture==origin.texture&&strip.context==origin.context&&strip.clip==origin.clip&&
           near(height(strip.box),27)&&near(strip.box.y0,y+179)&&near(strip.box.x1,right)&&
           width(strip.box)>0&&right-strip.box.x0<=605){
          result.push_back({strip.box,strip.context,strip.clip,0,Center,0.75f,i,true});
          right=strip.box.x0;found=true;
          break;
        }
      }
    }
    break;
  }
  return result;
}
// Every tutorial menu is identified by its background draw AND selection box.
// Learn the font/indent from the selected row and follow adjacent option rows;
// preview images, number of choices and menu position are not fixed.
inline std::vector<VirtualContainer> tutorial_containers(const std::vector<Element>& items){
  std::vector<VirtualContainer> result;if(items.size()>20000)return result;
  auto near=[](float a,float b){return std::fabs(a-b)<=0.75f;};
  unsigned candidates=0;
  for(size_t i=0;i<items.size();i++){
    const auto& highlight=items[i];
    if(highlight.texture||!near(width(highlight.box),576)||!near(height(highlight.box),18))continue;
    if(++candidates>16)break;
    size_t first=items.size();
    for(size_t j=0;j<i;j++)if(items[j].tutorialBackground&&items[j].context==highlight.context&&items[j].clip==highlight.clip)first=j+1;
    if(first==items.size())continue;
    uint32_t font=0;float indent=highlight.box.x1;
    auto text_row=[&](const Element& text){return text.texture&&same_plane(text,highlight)&&near(height(text.box),18)&&
      text.box.x0>=highlight.box.x0-0.75f&&text.box.x1<=highlight.box.x1+0.75f;};
    for(size_t j=first;j<items.size();j++){
      const auto& text=items[j];
      if(text_row(text)&&near(text.box.y0,highlight.box.y0)&&text.box.x0<indent){font=text.texture;indent=text.box.x0;}
    }
    if(!font)continue;
    struct Row {float y,left;};std::vector<Row> rows;
    for(size_t j=first;j<items.size();j++){
      const auto& text=items[j];if(text.texture!=font||!text_row(text))continue;
      auto r=std::find_if(rows.begin(),rows.end(),[&](const Row& row){return near(row.y,text.box.y0);});
      if(r==rows.end()){if(rows.size()==64)return {};rows.push_back({text.box.y0,text.box.x0});}
      else r->left=std::min(r->left,text.box.x0);
    }
    float top=highlight.box.y0,bottom=top;bool changed;
    do{changed=false;for(const auto& row:rows)if(near(row.left,indent)){
      if(top-row.y>=17.25f&&top-row.y<=27){top=row.y;changed=true;}
      if(row.y-bottom>=17.25f&&row.y-bottom<=27){bottom=row.y;changed=true;}
    }}while(changed);
    result.push_back({{highlight.box.x0,top,highlight.box.x1,bottom+18},highlight.context,highlight.clip,font,Center,0.75f,first});
  }
  return result;
}
// The confirmation choice panel hangs below the main dialog with only a small
// overlap. Its complete 58-high frame and the dialog's341x16 bottom strip identify
// this compound widget without changing the general50% containment policy.
// The panel's width follows its options (2026-11-27, recording quitmenu: the Start menu's "Quit Game" panel
// (443,344)-(612,402) is 169 wide, the yes/no panel 104; it went Right on its own): the horizontal scale comes from
// the strip (or the inset's 64x16 corner tile), the panel's unscaled width from that scale.
inline std::vector<VirtualContainer> confirmation_containers(const std::vector<Element>& items){
  std::vector<VirtualContainer> result;unsigned candidates=0;
  auto near=[](float a,float b){return std::fabs(a-b)<=.75f;};
  for(size_t i=0;i<items.size();i++){
    auto panel=items[i];const bool inset=!panel.texture;
    if(width(panel.box)<(inset?20:60)||height(panel.box)<.5f)continue;
    const float sy=height(panel.box)/(inset?50:58);
    if(sy<.01f||sy>4)continue;
    float sx=0;   // horizontal scale: from the inset's corner tile, else from the strip below
    if(inset){
      // The translucent inset survives both unmerged border tiles and the
      // independent X/Y scaling used while this compound dialog animates.
      for(size_t k=i+1;k<items.size();k++){
        const auto& tile=items[k];const float tx=width(tile.box)/64;
        if(tile.texture&&same_plane(tile,items[i])&&tx>=.01f&&tx<=4&&near(height(tile.box),16*sy)&&
           near(tile.box.x1,panel.box.x1+4*tx)&&near(tile.box.y0,panel.box.y0-4*sy)){panel.texture=tile.texture;sx=tx;break;}
      }
      panel.box={panel.box.x0-4*sx,panel.box.y0-4*sy,panel.box.x1+4*sx,panel.box.y1+4*sy};
      unsigned tiles=0;bool bottom=false;
      for(size_t k=i+1;k<items.size();k++)if(panel.texture&&items[k].texture==panel.texture&&same_plane(items[k],items[i])&&
          overlap_area(edge_tolerance(panel.box),items[k].box)>=area(items[k].box)*.99f){
        ++tiles;bottom|=near(items[k].box.y1,panel.box.y1);
      }
      if(tiles<4||!bottom)continue;
    }
    if(!panel.texture)continue;
    if(++candidates>64)break;
    for(size_t j=0;j<i;j++){
      const auto& strip=items[j];
      if(strip.texture!=panel.texture||strip.context!=panel.context||strip.clip!=panel.clip||!near(height(strip.box),16*sy))continue;
      const float s=inset?sx:width(strip.box)/341;
      if(s<.01f||s>4||(inset&&!near(width(strip.box),341*s)))continue;
      const float unscaled=width(panel.box)/s;   // 104 for yes / no, wider for longer options
      if(unscaled<100||unscaled>300)continue;
      const bool sharedOrigin=near(panel.box.x0,strip.box.x1-47*s)&&near(panel.box.y0,strip.box.y0+6*sy);
      // During closing each window scales about its own centre, so the
      // attachment's centre offset stays fixed instead of scaling with it.
      // Vertically the panel's centre sits 27 below the strip's, plus (1 - sy) times the strip's distance below its
      // main window's centre (51 in the yes / no dialog, 41 under the Start menu): any distance up to 120.
      const float dy=(panel.box.y0+panel.box.y1-strip.box.y0-strip.box.y1)*.5f-27.f,reach=120*(1-sy);
      const bool localOrigins=near((panel.box.x0+panel.box.x1-strip.box.x0-strip.box.x1)*.5f,123.5f+unscaled*.5f)&&
        dy>=std::min(0.f,reach)-.75f&&dy<=std::max(0.f,reach)+.75f;
      if(!sharedOrigin&&!localOrigins)continue;
      size_t first=i;
      for(size_t k=j+1;k<i;k++)if(items[k].context==panel.context&&items[k].clip==panel.clip&&
        overlap_area(panel.box,items[k].box)>0){first=k;break;}
      result.push_back({panel.box,panel.context,panel.clip,0,Center,1.f,first,true});break;
    }
  }
  return result;
}
inline std::vector<VirtualContainer> widget_containers(const std::vector<Element>& items,std::vector<bool>* hidden=nullptr){
  auto result=keyboard_input_containers(items);auto panels=keyboard_panel_containers(items);
  result.insert(result.end(),panels.begin(),panels.end());auto words=word_select_containers(items);
  if(hidden)*hidden=word_select_hidden(items,words);
  result.insert(result.end(),words.begin(),words.end());auto jukebox=jukebox_containers(items);
  result.insert(result.end(),jukebox.begin(),jukebox.end());auto tutorial=tutorial_containers(items);
  result.insert(result.end(),tutorial.begin(),tutorial.end());auto confirmation=confirmation_containers(items);
  result.insert(result.end(),confirmation.begin(),confirmation.end());return result;
}
// The deck editor renders a three-column card grid with 3px gutters. The
// gutters intentionally prevent ordinary edge adjacency; a moving cursor must
// not determine whether the columns share an anchor. Recognize the card frames
// in original UI coordinates, independently of their language/texture address.
// A plate drawn over one card of the deck editor's card list (the "picked up" highlight of a card move, E001F934
// (6,100)-(113,228) over the cell (7.5,99)-(111.5,229), play_1123_113850.q1 after A) takes that card's anchor
// (2026-11-23). Grouped on its own it went Left on the leftmost column and floated away from the card.
inline void anchor_deck_cell_overlays(const std::vector<Element>& items,Result& result){
  for(size_t i=0;i<items.size();i++){
    const auto& o=items[i];
    if(!o.deckEditor||!o.texture||o.ruleAnchor>=0||width(o.box)<90||width(o.box)>125||height(o.box)<110||height(o.box)>145)continue;
    for(size_t k=0;k<i;k++){
      const auto& c=items[k];
      if(!c.deckEditor||!c.texture||c.texture==o.texture||!same_plane(c,o)||c.clip!=o.clip)continue;
      if(std::fabs(c.box.x0-o.box.x0)<=3&&std::fabs(c.box.y0-o.box.y0)<=3&&std::fabs(c.box.x1-o.box.x1)<=3&&
         std::fabs(c.box.y1-o.box.y1)<=3){result.anchors[i]=result.anchors[k];break;}
    }
  }
}
inline void center_deck_editor_grid(const std::vector<Element>& items,Result& result){
  auto near=[](float a,float b){return std::fabs(a-b)<=0.75f;};
  auto frame=[&](const Element& e){return e.texture&&near(width(e.box),159)&&near(height(e.box),133);};
  unsigned candidates=0;
  for(const auto& origin:items){
    if(!frame(origin))continue;
    if(++candidates>64)return;
    auto cell_at=[&](float x,float y){return std::any_of(items.begin(),items.end(),[&](const Element& e){
      return frame(e)&&same_plane(e,origin)&&near(e.box.x0,x)&&near(e.box.y0,y);
    });};
    float x=origin.box.x0;const float y=origin.box.y0;
    bool grid=true;
    for(unsigned col=0;col<3;col++)grid&=cell_at(x+162*col,y);
    // A short list may contain only one populated card plus its New slot.
    // Validate the editor's inset card image rather than demanding six decks.
    if(!grid&&origin.deckEditor)grid=std::any_of(items.begin(),items.end(),[&](const Element& image){
      return image.texture&&image.deckEditor&&same_plane(image,origin)&&
        near(width(image.box),130)&&near(height(image.box),92)&&
        near(image.box.x0,x+15)&&near(image.box.y0,y+1.5f);
    });
    if(!grid)continue;
    // The empty New slot can precede the populated image used as our seed.
    for(const auto& cell:items)if(frame(cell)&&same_plane(cell,origin)&&near(cell.box.y0,y)){
      const float offset=(cell.box.x0-origin.box.x0)/162;
      if(std::fabs(offset)<=2.01f&&near(offset*162,std::round(offset)*162))x=std::min(x,cell.box.x0);
    }
    for(size_t i=0;i<items.size();i++){
      const auto& cell=items[i];if(!frame(cell)||!same_plane(cell,origin))continue;
      const float column=(cell.box.x0-x)/162,row=(cell.box.y0-y)/136;
      if(column<-.01f||column>2.01f||!near(column*162,std::round(column)*162)||
         // Pixel rounding during scrolling can put a later row one pixel
         // beyond the136px lattice seeded by an offscreen row.
         std::fabs(row*136-std::round(row)*136)>1.5f)continue;
      // Each frame is followed by its image, labels and icons. Stop at the
      // next unrelated submission so foreground masks/footer controls retain
      // their generic anchors, even where they cover a scrolled card.
      for(size_t j=i;j<items.size();j++){
        const auto& child=items[j];
        if(!same_plane(cell,child)||child.box.x0<cell.box.x0-1.5f||child.box.y0<cell.box.y0-1.5f||
           child.box.x1>cell.box.x1+1.5f||child.box.y1>cell.box.y1+1.5f)break;
        result.anchors[j]=Center;
      }
      // Cursor corners are drawn later, above the masks. Require the complete
      // four-corner20px cursor around a recognized cell, not an arbitrary icon.
      for(size_t j=0;j<items.size();j++){
        const auto& corner=items[j];
        if(!corner.texture||corner.context!=cell.context||corner.clip!=cell.clip||
           !near(width(corner.box),20)||!near(height(corner.box),20)||
           !near(corner.box.x0,cell.box.x0)||!near(corner.box.y0,cell.box.y0))continue;
        auto cursor_at=[&](float cx,float cy,const Element& e){return e.texture==corner.texture&&same_plane(e,corner)&&
          near(width(e.box),20)&&near(height(e.box),20)&&near(e.box.x0,cx)&&near(e.box.y0,cy);};
        const float right=cell.box.x0+140,bottom=cell.box.y0+114;
        if(!std::any_of(items.begin(),items.end(),[&](const Element& e){return cursor_at(right,cell.box.y0,e);})||
           !std::any_of(items.begin(),items.end(),[&](const Element& e){return cursor_at(cell.box.x0,bottom,e);})||
           !std::any_of(items.begin(),items.end(),[&](const Element& e){return cursor_at(right,bottom,e);}))continue;
        for(size_t k=0;k<items.size();k++)if(cursor_at(cell.box.x0,cell.box.y0,items[k])||
          cursor_at(right,cell.box.y0,items[k])||cursor_at(cell.box.x0,bottom,items[k])||cursor_at(right,bottom,items[k]))
          result.anchors[k]=Center;
      }
    }
    return;
  }
}
// The card-selection list is a four-column grid of104x130 card frames,109-110px apart, that
// scrolls vertically. Rows partly above the screen leave the generic grouping free to split a
// column off to the left edge (seen with the Japan disc's text). Center every frame that has a
// neighbour frame one column apart in its row (or, for a last row holding a single card, one row
// apart in its column, 134px), plus the items drawn inside it right after it.
inline void center_deck_card_grid(const std::vector<Element>& items,Result& result){
  auto near=[](float a,float b,float t){return std::fabs(a-b)<=t;};
  auto frame=[&](const Element& e){return e.texture&&e.deckEditor&&near(width(e.box),104,.75f)&&near(height(e.box),130,.75f);};
  for(size_t i=0;i<items.size();i++){
    const auto& cell=items[i];if(!frame(cell))continue;
    if(!std::any_of(items.begin(),items.end(),[&](const Element& e){
      return frame(e)&&same_plane(e,cell)&&(
        (near(e.box.y0,cell.box.y0,.75f)&&near(std::fabs(e.box.x0-cell.box.x0),109.5f,1.f))||
        (near(e.box.x0,cell.box.x0,1.f)&&near(std::fabs(e.box.y0-cell.box.y0),134,1.5f)));
    }))continue;
    for(size_t j=i;j<items.size();j++){
      const auto& child=items[j];
      // The View Card list adds two stacked 128x128 overlays per card that share the frame's left
      // edge and overhang it (22px above, past the right/bottom edges).
      const bool overlay=child.texture&&same_plane(cell,child)&&near(width(child.box),128,.75f)&&
        near(height(child.box),128,.75f)&&near(child.box.x0,cell.box.x0,.75f)&&
        child.box.y1>cell.box.y0&&child.box.y0<cell.box.y1;
      if(!overlay&&(!same_plane(cell,child)||child.box.x0<cell.box.x0-1.5f||child.box.y0<cell.box.y0-1.5f||
         child.box.x1>cell.box.x1+1.5f||child.box.y1>cell.box.y1+1.5f))break;
      result.anchors[j]=Center;
    }
    // The cursor is four20px corners at the frame's corners (drawn later, nearer): all four, one texture.
    for(const auto& corner:items){
      if(!corner.texture||corner.context!=cell.context||corner.clip!=cell.clip||!near(width(corner.box),20,.75f)||!near(height(corner.box),20,.75f)||
         !near(corner.box.x0,cell.box.x0,.75f)||!near(corner.box.y0,cell.box.y0,.75f))continue;
      auto at=[&](float x,float y){for(size_t k=0;k<items.size();k++){const auto& e=items[k];
        if(e.texture==corner.texture&&same_plane(e,corner)&&near(width(e.box),20,.75f)&&near(height(e.box),20,.75f)&&
           near(e.box.x0,x,.75f)&&near(e.box.y0,y,.75f))return k;}return items.size();};
      const float x0=cell.box.x0,x1=cell.box.x1-19,y0=cell.box.y0,y1=cell.box.y1-19;   /* 1px past the frame */
      const size_t c[4]={at(x0,y0),at(x1,y0),at(x0,y1),at(x1,y1)};
      if(c[1]==items.size()||c[2]==items.size()||c[3]==items.size())continue;
      for(size_t k=0;k<items.size();k++){   // every copy: the cursor can be submitted more than once
        const auto& e=items[k];
        if(e.texture!=corner.texture||!same_plane(e,corner)||!near(width(e.box),20,.75f)||!near(height(e.box),20,.75f))continue;
        for(float x:{x0,x1})for(float y:{y0,y1})if(near(e.box.x0,x,.75f)&&near(e.box.y0,y,.75f))result.anchors[k]=Center;
      }
    }
  }
}
// A footer row can use an atlas not covered by the individual button markers.
// Require two separated icons from one atlas and two adjacent label starts.
// Keep submission-layer boundaries: scrolling cards behind a later backdrop
// cannot become part of a foreground control row.
inline void center_deck_footer_rows(const std::vector<Element>& items,Result& result){
  auto icon=[](const Element& e){return e.deckEditor&&(e.deckPart==DeckPart::Button||e.deckPart==DeckPart::FooterIcon);};
  unsigned candidates=0;
  for(size_t i=0;i<items.size();i++){
    const auto& origin=items[i];if(!icon(origin))continue;
    if(++candidates>128)return;
    const float baseline=(origin.box.y0+origin.box.y1)*.5f;
    size_t end=items.size();
    const Rect rowAtOrigin{origin.box.x0,baseline-12,origin.box.x1,baseline+12};
    for(size_t k=i+1;k<items.size();k++)if(same_plane(items[k],origin)&&width(items[k].box)>=128&&
      height(items[k].box)>=64&&overlap_area(items[k].box,rowAtOrigin)>0){end=k;break;}
    std::vector<size_t> icons;
    for(size_t k=i;k<end;k++)if(icon(items[k])&&same_plane(items[k],origin)&&
      std::fabs((items[k].box.y0+items[k].box.y1)*.5f-baseline)<=6)icons.push_back(k);
    bool separated=false;
    for(size_t k:icons)if(items[k].texture==origin.texture&&std::fabs(items[k].box.x0-origin.box.x0)>=64)separated=true;
    if(!separated)continue;
    auto font=[&](size_t k){const auto& text=items[k];return text.deckEditor&&text.font&&same_plane(text,origin)&&
      height(text.box)>=6&&height(text.box)<=24&&std::fabs((text.box.y0+text.box.y1)*.5f-baseline)<=6;};
    std::vector<bool> owned(end-i,false),seedIcon(end-i,false);unsigned labels=0;
    for(size_t k=i+1;k<end;k++)if(font(k)){
      for(size_t j:icons)if(j<k&&items[k].box.x0>=items[j].box.x1-16&&items[k].box.x0<=items[j].box.x1+16){
        owned[j-i]=owned[k-i]=seedIcon[j-i]=true;++labels;
      }
    }
    if(labels<2||std::count(seedIcon.begin(),seedIcon.end(),true)<2)continue;
    // Grow only connected label words and inline button-combination graphics.
    // A separate status readout on the same baseline is not part of the row.
    bool changed;
    do{changed=false;for(size_t k=i;k<end;k++)if(!owned[k-i]&&(font(k)||icon(items[k]))&&same_plane(items[k],origin)){
      for(size_t j=i;j<end;j++)if(owned[j-i]){
        const bool kFont=font(k),jFont=font(j);const auto x=items[k].box,y=items[j].box;
        bool linked=false;
        if(kFont&&jFont)linked=std::fabs(x.y0-y.y0)<=.75f&&std::fabs(x.y1-y.y1)<=.75f&&
          (text_line_neighbors(x,y)||overlap_area(x,y)>0);
        else if(!kFont&&!jFont)linked=std::fabs((x.y0+x.y1-y.y0-y.y1)*.5f)<=6&&
          (overlap_area(x,y)>0||(std::max(x.x0,y.x0)-std::min(x.x1,y.x1)<=2));
        else{const Rect text=kFont?x:y,button=kFont?y:x;
          linked=std::fabs((button.y0+button.y1)*.5f-baseline)<=6&&
            ((text.x0>=button.x1-16&&text.x0<=button.x1+16)||
             (button.x0>=text.x1-2&&button.x0<=text.x1+height(text)*1.25f));
        }
        if(linked){owned[k-i]=true;changed=true;break;}
      }
    }}while(changed);
    for(size_t k=i;k<end;k++)if(owned[k-i])result.anchors[k]=Center;
    // The editor's description sits above the controls at the same vertical
    // position in every language. A Japanese sentence can switch font pages
    // between glyphs, so position/plane and font geometry define membership,
    // not the texture address or adjacency of one page's glyphs. Reuse this
    // proven footer's submission range to exclude cards behind its backdrop.
    for(size_t k=i+1;k<end;k++){
      const auto& text=items[k];
      if(text.deckEditor&&text.font&&same_plane(text,origin)&&
        text.box.y0>=380&&text.box.y0<=392&&std::fabs(height(text.box)-18)<=.75f)
        result.anchors[k]=Center;
    }
  }
}
// The name-entry field's RGB5A3 atlas cell is independent of its heap address.
inline bool typing_field_draw(Rect box,unsigned vertices,unsigned w,unsigned h,unsigned format,
                              bool uv,float u0,float v0,float u1,float v1){
  auto near=[](float a,float b){return std::fabs(a-b)<=1.f/1024;};
  return vertices==4&&w==256&&h==256&&format==5&&uv&&width(box)>=100&&width(box)<=600&&
    height(box)>=16&&height(box)<=80&&near(u0,64.f/256)&&near(v0,42.f/256)&&near(u1,112.f/256)&&near(v1,82.f/256);
}
inline bool typing_caret_draw(Rect field,Rect box){
  return width(box)>0&&width(box)<=8&&height(box)>=6&&height(box)<=32&&
    overlap_area(edge_tolerance(field),box)>=area(box)*.99f;
}
inline bool typing_paint_draw(bool fieldOwned,bool depthMask,bool opaque,Rect box,float w,float h){
  return fieldOwned&&depthMask&&opaque&&std::fabs(box.x0)<=4&&std::fabs(box.y0)<=4&&
    std::fabs(width(box)-w)<=4&&std::fabs(height(box)-h)<=4;
}
// Global full-screen effects need no texture or strict UI classification. The
// smaller projected sprites excluded by strict UI remain outside this policy.
inline bool stretch_solid_draw(bool automatic,bool strictUi,bool flat,unsigned textures,Rect box,float screenWidth,float screenHeight){
  if(!flat||textures||!(screenWidth>0&&screenHeight>0)||
     !std::isfinite(box.x0)||!std::isfinite(box.y0)||!std::isfinite(box.x1)||!std::isfinite(box.y1))return false;
  const bool fullWidth=box.x0<=screenWidth*.025f&&box.x1>=screenWidth*.975f;
  const bool fullHeight=box.y0<=screenHeight*.025f&&box.y1>=screenHeight*.975f;
  return fullWidth&&(!automatic||strictUi||fullHeight);
}
// Footer controls are an explicit deck-editor widget. Keep the generic layout
// intact and override only identified controls and their foreground text.
// Require the repeated backdrop in this pass, rather than matching a lone
// picture with coincidentally similar atlas coordinates on another editor page.
inline void stretch_deck_animated_tiles(const std::vector<Element>& items,Result& result){
  for(size_t i=0;i<items.size();i++){
    const auto& tile=items[i];if(!tile.deckEditor||!tile.deckAnimatedTile)continue;
    unsigned copies=0;
    for(const auto& other:items)if(other.deckEditor&&other.deckAnimatedTile&&
      other.texture==tile.texture&&same_plane(tile,other))++copies;
    if(copies<8)continue;
    for(size_t k=0;k<items.size();k++)if(items[k].deckEditor&&items[k].deckAnimatedTile&&
      items[k].texture==tile.texture&&same_plane(tile,items[k]))result.anchors[k]=Stretch;
  }
}
inline void anchor_deck_character_picker(const std::vector<Element>& items,Result& result){
  auto near=[](float a,float b){return std::fabs(a-b)<=.75f;};
  for(size_t i=0;i<items.size();i++){
    const auto& origin=items[i];if(!origin.deckEditor)continue;
    if(origin.deckPortrait){
      // A scrolling column, not a screen-filling background. Merged adjacent
      // strips retain the marker; no dependence on their animated Y positions.
      unsigned strips=0;
      for(const auto& other:items)if(other.deckEditor&&other.deckPortrait&&same_plane(origin,other)&&
        near(other.box.x0,origin.box.x0)&&near(other.box.x1,origin.box.x1))++strips;
      if(strips>=3)for(size_t k=0;k<items.size();k++)if(items[k].deckEditor&&items[k].deckPortrait&&
        same_plane(origin,items[k])&&near(items[k].box.x0,origin.box.x0)&&near(items[k].box.x1,origin.box.x1))
        result.anchors[k]=Left;
    }
    if(!origin.deckArtwork)continue;
    // Character changes briefly submit only the already-loaded artwork tiles.
    // The portrait column proves the picker even while the 2x2 is incomplete.
    bool picker=false;
    for(const auto& portrait:items)if(portrait.deckEditor&&portrait.deckPortrait&&same_plane(origin,portrait)){
      unsigned strips=0;
      for(const auto& other:items)if(other.deckEditor&&other.deckPortrait&&same_plane(portrait,other)&&
        near(other.box.x0,portrait.box.x0)&&near(other.box.x1,portrait.box.x1))++strips;
      if(strips>=3){picker=true;break;}
    }
    if(picker){result.anchors[i]=Center;continue;}
    // Otherwise require a complete consecutive 2x2 illustration. Never pull
    // adjacent overlays or unrelated 256px pictures into the artwork's group.
    if(i+3>=items.size())continue;
    bool found[4]={};bool grid=true;
    for(size_t k=i;k<i+4;k++){
      const auto& tile=items[k];
      const int col=int(std::round((tile.box.x0-origin.box.x0)/256));
      const int row=int(std::round((tile.box.y0-origin.box.y0)/256));
      if(!tile.deckEditor||!tile.deckArtwork||!same_plane(origin,tile)||col<0||col>1||row<0||row>1||
        !near(tile.box.x0,origin.box.x0+col*256)||!near(tile.box.y0,origin.box.y0+row*256)) {grid=false;break;}
      if(found[row*2+col]){grid=false;break;}found[row*2+col]=true;
    }
    if(grid)for(size_t k=i;k<i+4;k++)result.anchors[k]=Center;
  }
}
inline void anchor_deck_editor_controls(const std::vector<Element>& items,Result& result){
  center_deck_footer_rows(items,result);
  auto near=[](float a,float b){return std::fabs(a-b)<=.75f;};
  auto footer_text=[](const Element& e){return e.deckEditor&&e.font&&height(e.box)>=6&&height(e.box)<=24;};
  auto boundary=[&](const Element& e,const Element& origin){return same_plane(e,origin)&&
    width(e.box)>=128&&height(e.box)>=64&&e.box.y1>360&&e.box.y0<480;};
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];if(!e.deckEditor)continue;
    if(e.deckPart==DeckPart::ScrollTrack||e.deckPart==DeckPart::ScrollThumb||e.deckPart==DeckPart::ScrollArrow)
      result.anchors[i]=Right;
    if(e.deckPart==DeckPart::FooterTile&&near(e.box.x0,0)&&near(e.box.x1,128)&&near(e.box.y1,480)){
      size_t middle=items.size(),right=items.size();
      // All three tiles must be present in the same submission layer.
      for(size_t k=i>2?i-2:0;k<std::min(items.size(),i+3);k++){
        const auto& tile=items[k];if(!tile.deckEditor||tile.deckPart!=DeckPart::FooterTile||!same_plane(e,tile)||
          !near(tile.box.y0,e.box.y0)||!near(tile.box.y1,e.box.y1))continue;
        if(near(tile.box.x0,128)&&near(tile.box.x1,384))middle=k;
        if(near(tile.box.x0,384)&&near(tile.box.x1,640))right=k;
      }
      if(middle==items.size()||right==items.size())continue;
      result.anchors[i]=result.anchors[middle]=result.anchors[right]=Stretch;
      for(size_t k=std::max({i,middle,right})+1;k<items.size();k++){
        const auto& text=items[k];if(boundary(text,e))break;
        if(footer_text(text)&&same_plane(text,e)&&text.box.y0>=e.box.y0-.75f&&text.box.y1<=e.box.y1+.75f)
          result.anchors[k]=Center;
      }
    }
    if(e.deckPart!=DeckPart::Button)continue;
    result.anchors[i]=Center;
    size_t end=items.size();float limit=640;
    const float baseline=(e.box.y0+e.box.y1)*.5f;
    for(const auto& next:items)if(next.deckEditor&&next.deckPart==DeckPart::Button&&same_plane(next,e)&&
      std::fabs((next.box.y0+next.box.y1)*.5f-baseline)<=6&&next.box.x0>e.box.x1)
      limit=std::min(limit,next.box.x0-2);
    // A character-picker decoration can be submitted between icons and
    // labels on the other side of the screen. Only a background covering this
    // label's own row/column is a barrier for this control.
    const Rect labelRegion{e.box.x1-8,baseline-12,limit,baseline+12};
    for(size_t k=i+1;k<items.size();k++)if(boundary(items[k],e)&&overlap_area(items[k].box,labelRegion)>0){end=k;break;}
    auto label=[&](const Element& text){return footer_text(text)&&same_plane(text,e)&&
      std::fabs((text.box.y0+text.box.y1)*.5f-baseline)<=6&&text.box.x0>=e.box.x1-8&&text.box.x1<=limit;};
    size_t first=end;
    for(size_t k=i+1;k<end;k++)if(label(items[k])&&items[k].box.x0<=e.box.x1+12&&
      (first==end||items[k].box.x0<items[first].box.x0))first=k;
    if(first==end)continue;
    const auto& seed=items[first];float extent=seed.box.x1;bool changed;
    result.anchors[first]=Center;
    do{changed=false;for(size_t k=i+1;k<end;k++){
      const auto& text=items[k];if(label(text)&&text.texture==seed.texture&&near(text.box.y0,seed.box.y0)&&
        near(text.box.y1,seed.box.y1)&&text.box.x0<=extent+height(seed.box)*1.25f){
        result.anchors[k]=Center;if(text.box.x1>extent){extent=text.box.x1;changed=true;}
      }
    }}while(changed);
  }
}
// Map selection submits its footer font at a different depth from the icons.
// Match only the paired atlas buttons and their adjacent foreground label runs;
// do not change generic containment/depth rules or other footer/status text.
inline void center_map_footer_controls(const std::vector<Element>& items,Result& result){
  for(size_t i=0;i<items.size();i++){
    const auto& button=items[i];
    if(!button.deckEditor||button.deckPart!=DeckPart::MapFooterButton)continue;
    const float baseline=(button.box.y0+button.box.y1)*.5f;
    auto peer=[&](const Element& e){return e.deckEditor&&e.deckPart==DeckPart::MapFooterButton&&
      e.texture==button.texture&&same_plane(e,button)&&
      std::fabs((e.box.y0+e.box.y1)*.5f-baseline)<=1;};
    bool pair=false;float limit=640;
    for(const auto& other:items)if(peer(other)){
      if(std::fabs(other.box.x0-button.box.x0)>=64)pair=true;
      if(other.box.x0>button.box.x1)limit=std::min(limit,other.box.x0-2);
    }
    if(!pair)continue;
    result.anchors[i]=Center;
    const Rect labelRegion{button.box.x1-2,baseline-12,limit,baseline+12};
    size_t end=items.size();
    for(size_t k=i+1;k<items.size();k++)if(items[k].context==button.context&&
      width(items[k].box)>=128&&height(items[k].box)>=64&&overlap_area(items[k].box,labelRegion)>0){end=k;break;}
    auto label=[&](const Element& e){return e.deckEditor&&e.font&&e.context==button.context&&e.clip==button.clip&&
      height(e.box)>=6&&height(e.box)<=24&&std::fabs((e.box.y0+e.box.y1)*.5f-baseline)<=6&&
      e.box.x0>=button.box.x1-2&&e.box.x1<=limit;};
    size_t first=end;
    for(size_t k=i+1;k<end;k++)if(label(items[k])&&items[k].box.x0<=button.box.x1+16&&
      (first==end||items[k].box.x0<items[first].box.x0))first=k;
    if(first==end)continue;
    result.anchors[first]=Center;const auto& seed=items[first];float extent=seed.box.x1;
    bool changed;
    do{changed=false;for(size_t k=i+1;k<end;k++){
      const auto& text=items[k];
      if(label(text)&&same_plane(text,seed)&&std::fabs(text.box.y0-seed.box.y0)<=.75f&&
        std::fabs(text.box.y1-seed.box.y1)<=.75f&&text.box.x0<=extent+height(seed.box)*1.25f){
        result.anchors[k]=Center;
        if(text.box.x1>extent){extent=text.box.x1;changed=true;}
      }
    }}while(changed);
  }
}
// View Card artwork: a 2x2 block of 256x256 tiles (textures vary per card) inset from both screen
// edges, so it cannot be the screen-wide backdrop tiles. Keep the block whole and Center; while the
// screen opens, the first frame can submit only three of the tiles. Text drawn after the block inside
// it (the top-left card label, the bottom strings such as "Guard" and the artist) stays Center with the
// art, including frames where its ~17.5px label strip is not drawn yet; the strips themselves are
// Center too. Footer labels drawn before the block that only overlap a strip keep their own anchors.
inline void anchor_view_card_artwork(const std::vector<Element>& items,Result& result){
  auto near=[](float a,float b){return std::fabs(a-b)<=.75f;};
  auto tile=[&](const Element& e){return e.texture&&e.deckEditor&&near(width(e.box),256)&&near(height(e.box),256);};
  for(size_t i=0;i+2<items.size();i++){
    if(!tile(items[i]))continue;
    size_t end=i+1;
    while(end<items.size()&&end<i+4&&tile(items[end])&&same_plane(items[end],items[i]))end++;
    if(end-i<3)continue;
    float x=items[i].box.x0,y=items[i].box.y0;
    for(size_t k=i+1;k<end;k++){x=std::min(x,items[k].box.x0);y=std::min(y,items[k].box.y0);}
    if(x<32||x+512>608)continue;
    unsigned seen=0;bool lattice=true;
    for(size_t k=i;k<end;k++){unsigned hit=0;
      for(unsigned q=0;q<4;q++)if(near(items[k].box.x0,x+256*(q&1))&&near(items[k].box.y0,y+256*(q>>1)))hit=1u<<q;
      lattice&=hit&&!(seen&hit);seen|=hit;}
    if(!lattice)continue;
    for(size_t k=i;k<end;k++)result.anchors[k]=Center;
    const Rect art{x,y,x+512,y+512};
    for(size_t b=0;b<items.size();b++){const auto& bar=items[b];
      if(bar.texture&&!bar.font&&same_plane(bar,items[i])&&width(bar.box)>=32&&width(bar.box)<=513.5f&&
         std::fabs(height(bar.box)-17.5f)<=1&&std::fabs(bar.box.x0-x)<=1.5f&&bar.box.y0>=art.y0-1&&bar.box.y1<=art.y1)
        result.anchors[b]=Center;
    }
    // Up to the next 256x256 tile: a second copy of the screen restarts with its backdrop tiles.
    for(size_t k=end;k<items.size()&&!tile(items[k]);k++){const auto& g=items[k];
      if(g.font&&g.deckEditor&&g.box.x0>=art.x0-1.5f&&g.box.y0>=art.y0-1.5f&&g.box.x1<=art.x1+1.5f&&g.box.y1<=art.y1+1.5f)
        result.anchors[k]=Center;}
    i=end-1;   // every copy: a frame can submit the screen more than once
  }
}
// Name-entry glyphs are rendered in a later pass than their box. Carry only
// recognized name fields between passes of THIS frame; reset at begin_recording.
inline void anchor_deck_widgets(const std::vector<Element>& items,Result& result,std::vector<Element>& nameFields){
  for(const auto& e:items)if(e.deckEditor&&e.deckNameField&&nameFields.size()<16&&
    std::none_of(nameFields.begin(),nameFields.end(),[&](const Element& f){return f.context==e.context&&f.clip==e.clip&&
      std::fabs(f.box.x0-e.box.x0)<.75f&&std::fabs(f.box.y0-e.box.y0)<.75f&&
      std::fabs(f.box.x1-e.box.x1)<.75f&&std::fabs(f.box.y1-e.box.y1)<.75f;}))nameFields.push_back(e);
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];if(!e.deckEditor)continue;
    if(e.deckNameField)result.anchors[i]=Center;
    const bool caret=!e.texture&&width(e.box)<=8&&height(e.box)>=6&&height(e.box)<=24;
    if(e.font||caret)for(const auto& field:nameFields)if(e.context==field.context&&e.clip==field.clip&&
      area(e.box)>0&&overlap_area(edge_tolerance(field.box),e.box)>=area(e.box)*.5f)result.anchors[i]=Center;
    if(!e.deckMenuPanel)continue;
    result.anchors[i]=Center;
    size_t end=items.size();
    for(size_t k=i+1;k<items.size();k++)if(items[k].context==e.context&&area(items[k].box)>area(e.box)*2&&
      overlap_area(items[k].box,e.box)>=area(e.box)*.5f){end=k;break;}
    // The inset panel is submitted just before its outer frame; labels and
    // cursor decoration follow. The50% child rule includes overhanging text.
    for(size_t k=i?i-1:0;k<end;k++){
      const auto& child=items[k];
      if(child.deckEditor&&child.context==e.context&&child.clip==e.clip&&area(child.box)>0&&
        overlap_area(edge_tolerance(e.box),child.box)>=area(child.box)*.5f)result.anchors[k]=Center;
    }
  }  // after classify: a virtual container can own the frames, leaving the cursor in another subset
  center_deck_editor_grid(items,result);
  center_deck_card_grid(items,result);
  anchor_view_card_artwork(items,result);
  anchor_deck_cell_overlays(items,result);   // after the card grid passes: a picked-up card plate follows its cell
}
// Everything drawn on a battle player bar after it (portrait, name, labels, rolling dice, the
// row's glyphs) is one row: Center, with the bar itself Stretch. Generic grouping split the row
// by position (the 123x51 piece went Right) and the rolling dice changed the split every frame.
// The hint ticker's tiles and the text scrolling inside them stay at the right edge together;
// keyed on the tiles, never on the text, which changes during a battle.
// Membership is by the bar's/ticker's horizontal band (half the item's height inside it), so pieces sliding
// in from off screen and ticker text still waiting to the right of the tiles belong too; only items on the
// same UI plane (depth within 0.01), never sprites projected from 3D.
inline void anchor_battle_bars(const std::vector<Element>& items,Result& result){
  Rect ticker{};bool haveTicker=false;uint64_t tickerContext=0;float tickerDepth=0;
  for(size_t i=0;i<items.size();i++)if(items[i].hintTicker){
    ticker=haveTicker?combine(ticker,items[i].box):items[i].box;haveTicker=true;tickerContext=items[i].context;
    tickerDepth=items[i].depth;result.anchors[i]=Right;}
  // The ticker text is sometimes drawn in a pass without its tiles (play_1030_003916.q1/q3): those passes use the
  // tiles of the last pass that drew them (up to 8 passes back), else the text fell to Center / Stretch and flickered.
  static Rect lastTicker{};static uint64_t lastContext=0;static float lastDepth=0;static uint32_t serial=0,lastSeen=0;++serial;
  bool remembered=false;
  if(haveTicker){lastTicker=ticker;lastContext=tickerContext;lastDepth=tickerDepth;lastSeen=serial;}
  else if(lastSeen&&serial-lastSeen<=8){ticker=lastTicker;tickerContext=lastContext;tickerDepth=lastDepth;haveTicker=remembered=true;}
  auto band=[](Rect owner,Rect e){
    const float in=std::max(0.f,std::min(owner.y1+.75f,e.y1)-std::max(owner.y0-.75f,e.y0));return in>=height(e)*.5f;};
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];if(e.battleBar||e.hintTicker||area(e.box)<=0)continue;
    // non-text items must lie inside / right of the tiles: the Z menu's left bar (0..175, play_1030_011355.q1)
    // shares the band and was pulled Right
    if(haveTicker&&(!remembered||e.font)&&(e.font||(e.box.x0+e.box.x1)*.5f>=ticker.x0)&&
       e.context==tickerContext&&std::fabs(e.depth-tickerDepth)<=.01f&&band(ticker,e.box)){
      result.anchors[i]=Right;continue;}   // incl. text scrolling in/out beside the tiles
    for(size_t b=i;b-->0;)if(items[b].battleBar){   // the latest bar drawn before it whose band holds it
      if(items[b].context==e.context&&std::fabs(e.depth-items[b].depth)<=.01f&&band(items[b].box,e.box)){result.anchors[i]=Center;break;}
    }
  }
  for(size_t i=0;i<items.size();i++)if(items[i].battleBar)result.anchors[i]=Stretch;
}
// Hand cards sit in the lower-left or lower-right corner: Left / Right by their side of the screen, with
// everything drawn inside a card after it (art, costs, labels). Generic grouping split hands and flipped
// cards between Center and a side (q11). A card flying to a hand (q10: from (320,-120), above the screen,
// down to a corner) keeps the side it first moved towards, decided while it is still off screen, or the
// side of the hand it left; cards are tracked by texture and nearest previous position across passes.
struct CardTrack{float x,y;Anchor side;uint32_t seen;};
inline void anchor_battle_cards(const std::vector<Element>& items,Result& result){
  static std::unordered_map<uint32_t,std::vector<CardTrack>> tracks;static uint32_t serial=0;++serial;
  if(std::none_of(items.begin(),items.end(),[](const Element& e){return e.battleCard;}))return;
  constexpr float handTop=300;
  std::vector<Anchor> cardAnchor(items.size(),Center);
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];if(!e.battleCard)continue;
    const float cx=(e.box.x0+e.box.x1)*.5f,cy=(e.box.y0+e.box.y1)*.5f;
    auto& list=tracks[e.texture];CardTrack* t=nullptr;float best=240*240;   // flights move ~150 units a frame
    for(auto& c:list)if(c.seen!=serial){const float d=(c.x-cx)*(c.x-cx)+(c.y-cy)*(c.y-cy);if(d<best){best=d;t=&c;}}
    if(!t){list.push_back({cx,cy,Center,serial});t=&list.back();t->seen=0;}
    Anchor side=t->side;
    const bool played=width(e.box)>=85&&e.box.y0>=300&&e.box.y0<=350&&std::fabs(cx-320)<=48;
    if(played)side=Center; // enlarged card already placed in the central action slot
    else if(e.box.y0>=handTop)side=cx<320?Left:Right;                 // resting in a hand
    else if(side==Center&&std::fabs(cx-t->x)>.5f)side=cx<t->x?Left:Right;   // first move of a flight
    t->x=cx;t->y=cy;t->side=side;t->seen=serial;cardAnchor[i]=side;
  }
  for(auto& [tex,list]:tracks)list.erase(std::remove_if(list.begin(),list.end(),[](const CardTrack& c){return serial-c.seen>120;}),list.end());
  for(size_t i=0;i<items.size();i++)if(items[i].battleCard){
    result.anchors[i]=cardAnchor[i];
    // only the card's own plane: a dialog drawn over the card later (play_1107_202425.q1, depth -0.77/-0.87 over a
    // card at -0.995) keeps its own anchor
    for(size_t k=i+1;k<items.size()&&!items[k].battleCard;k++){
      const auto& c=items[k];
      if(c.context==items[i].context&&std::fabs(c.depth-items[i].depth)<=.03f&&area(c.box)>0&&
         overlap_area(edge_tolerance(items[i].box),c.box)>=area(c.box)*.5f)
        result.anchors[k]=cardAnchor[i];
    }
  }
}
// The stat container keeps its side with what is drawn on its plane inside it. Generic grouping sent it to Center when a
// card preview opened on the other side of the screen (play_1030_151708.q19, stick Up).
// A badge printed on the panel from a plane just in front of it also follows the panel: the "1P" badge on the red
// panel at (206,67) (play_1120_072359.q1: 46x19 at (208,70), depth -0.985 against the panel's -0.980) was left to
// its own position and went Center while the panel and its ATK/DEF text went Left, so it slid off the panel onto
// the DEF text. Only small draws (at most half the panel) wholly inside the panel, on the same scissor and at most
// .01 in front, and no other semantic owner (cards, slots, cursor corners, panels).
// A field slot and the portrait drawn over it (same box) keep the anchor their slot pass gave them (2026-11-23): on the
// four-player Status page (play_1123_112108.q2) the fourth roster slot (32,238)-(90,281) overlaps the red stat panel
// (9,260)-(151,313) of the battle HUD on the same plane by half and went Left with it, out of the centered window.
inline bool slot_or_its_picture(const std::vector<Element>& items,size_t i){
  const auto& e=items[i];
  if(e.fieldSlot)return true;
  for(const auto& s:items)if(s.fieldSlot&&s.context==e.context&&std::fabs(s.box.x0-e.box.x0)<2&&std::fabs(s.box.y0-e.box.y0)<2&&
      std::fabs(s.box.x1-e.box.x1)<2&&std::fabs(s.box.y1-e.box.y1)<2)return true;
  return false;
}
// A separate layer drawn between a panel (items[owner]) and a later item over the item's place: a larger textured
// piece, not mostly inside the panel, covering at least half the item - the Start menu's background tiles drawn over
// the battle HUD (recording "molaeventi (2)"). The item belongs to that layer, not to the panel under it.
inline bool layer_between(const std::vector<Element>& items,size_t owner,size_t i){
  if(i<=owner+1)return false;
  const auto& e=items[i];const Rect t=edge_tolerance(items[owner].box);
  for(size_t k=owner+1;k<i;k++){
    const auto& c=items[k];
    if(c.font||!c.texture||c.context!=e.context||area(c.box)<area(e.box)*1.5f)continue;
    const float onPanel=overlap_area(t,c.box);
    if(onPanel>=area(c.box)*.9f)continue;   // the panel's own parts
    // drawn over the panel itself: the next tile of the same window only touches it (play_1108_031408.q1 help window)
    if(onPanel<std::min(area(c.box),area(items[owner].box))*.05f)continue;
    if(overlap_area(c.box,e.box)>=area(e.box)*.5f)return true;
  }
  return false;
}
// Battle widescreen: subsystems kept apart (2026-11-26, pso_ep3_widescreen_plan.md "Battle owners"). In a battle stage
// every draw carries its game call chain (owner tags, host_gfx.c): for each caller frame the function owning it and that
// call's identity. The battle's 2D objects hang in one render list (TObject_RenderChildren 80134750 called from
// TAdDrawLineTask_RenderWithControl3D 801339E0); the render function of a draw's top-level object in that list is its
// subsystem: TCardModTex_Render for the HUD (status panels, cards, name tags), TWindowCtrlScreen_Render for the Start
// menu, and so on. The geometric layout then runs once per subsystem, so pieces of different subsystems never group,
// join a panel or take each other's anchor. Chains cut off before the list are completed from other draws' chains (the
// same call identities). 0: no tag, or no list found (those share one group).
constexpr uint32_t kObjRenderChildren=0x80134750u,kDrawLineTask=0x801339E0u,kWindowScreen=0x8015726Cu;
// splitScreens ("everywhere" test mode): a window screen (TWindowCtrlScreen_Render 8015726C, which holds every
// window of the lobby or a menu) is no subsystem itself - each window under it is (TWindowRoom_Render,
// TWindowChatSymbol_Render, TWindowMenu_Render...)
inline std::vector<uint32_t> battle_subsystems(const std::vector<Element>& items,bool splitScreens=false){
  struct Info{uint32_t fn=0,parent=0,born=0;};
  std::unordered_map<uint32_t,Info> info;
  for(const auto& e:items){
    if(!e.tagKind)continue;
    for(size_t k=0;k<e.frame.size()&&e.frame[k];k++){
      auto& in=info[e.frame[k]];
      if(!in.fn)in.fn=e.chain[k];
      if(!in.born)in.born=e.born[k];
      if(!in.parent&&k+1<e.frame.size())in.parent=e.frame[k+1];
    }
  }
  std::vector<uint32_t> out(items.size(),0);
  std::vector<uint32_t> screen(items.size(),0);   // splitScreens: the window screen's render-list call of a window draw
  std::vector<uint32_t> born(items.size(),0);     // and the frame (+1) that window was first drawn
  std::vector<std::pair<uint32_t,uint32_t>> path;
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];
    if(!e.tagKind)continue;
    path.clear();
    for(size_t k=0;k<e.frame.size()&&e.frame[k];k++)path.push_back({e.chain[k],e.frame[k]});
    if(path.empty())continue;
    for(int hops=0;hops<32;hops++){   // above the chain's end: what other draws saw there
      const auto it=info.find(path.back().second);
      if(it==info.end()||!it->second.parent)break;
      const auto up=info.find(it->second.parent);
      if(up==info.end())break;
      path.push_back({up->second.fn,it->second.parent});
    }
    size_t at=0;
    for(size_t j=path.size();j-->1;)
      if(path[j].first==kObjRenderChildren&&j+1<path.size()&&path[j+1].first==kDrawLineTask){at=j;break;}
    if(!at&&splitScreens)for(size_t j=path.size();j-->1;)if(path[j].first==kObjRenderChildren){at=j;break;}   // other lists
    if(!at)continue;
    out[i]=path[at-1].first;
    if(splitScreens&&out[i]==kWindowScreen&&at>=3&&path[at-2].first==kObjRenderChildren){
      out[i]=path[at-3].first;screen[i]=path[at-2].second;
      const auto w=info.find(path[at-3].second);born[i]=w!=info.end()?w->second.born:0;
    }
  }
  // One menu is several windows of the screen drawn edge to edge (play_1126_061838.q1 Word Select: the history and
  // SELECT header TWindowDD_WS_String, the TScrollListWindow list, the L/R bar and the Send/Return/EXIT buttons, which
  // went Left / Center / Right apart). Windows of one screen, first drawn in the same frame (Element::born: a menu's
  // windows appear together), whose draws of one texture (the menu's window skin) are within 16 units of each other
  // (jukebox_test: the MESETA bar sits 2 units above the message window and 11 below the song list) are one subsystem,
  // keyed by the lowest render function among them. A window apart from the others (the TWindowStatus name plate)
  // stays alone, and so do windows of different menus side by side (symbolchat_test: the lobby TWindowMenu, already
  // on screen, and the symbol chat parts and help windows opened later and their popups; one subsystem, the help
  // palette 801804C0 flipped Right/Center) and windows that only touch with different skins.
  if(splitScreens){
    std::vector<size_t> win;
    for(size_t i=0;i<items.size();i++)if(screen[i]&&!items[i].font&&area(items[i].box)>0)win.push_back(i);   // glyphs sit on panels
    std::unordered_map<uint64_t,size_t> id;std::vector<uint64_t> keys;
    auto key=[&](size_t i){return (uint64_t(screen[i])<<32)|out[i];};
    for(size_t i:win)if(id.try_emplace(key(i),keys.size()).second)keys.push_back(key(i));
    if(keys.size()>1){
      Sets sets(keys.size());
      for(size_t a=0;a<win.size();a++)for(size_t b=a+1;b<win.size();b++){
        const size_t ka=id[key(win[a])],kb=id[key(win[b])];
        if(screen[win[a]]!=screen[win[b]]||sets.root(ka)==sets.root(kb))continue;
        const Rect p=items[win[a]].box,q=items[win[b]].box;
        if(born[win[a]]==born[win[b]]&&items[win[a]].texture==items[win[b]].texture&&p.x0-16<q.x1&&q.x0-16<p.x1&&p.y0-16<q.y1&&q.y0-16<p.y1)sets.join(ka,kb);
      }
      std::vector<uint32_t> lowest(keys.size(),~0u);
      for(size_t k=0;k<keys.size();k++){auto& l=lowest[sets.root(k)];l=std::min(l,uint32_t(keys[k]));}
      for(size_t i=0;i<items.size();i++)if(screen[i]){
        const auto it=id.find(key(i));
        if(it!=id.end())out[i]=lowest[sets.root(it->second)];
      }
    }
  }
  return out;
}
// Tickers (2026-11-26, play_1126_053952.q1 + A). The whole battle HUD is one subsystem (one TCardModTex_Render
// call); each widget in it is an animation layer (a TAeLayer_DrawFrame call 8024F3C0). The JUDGE box's message ticks
// right to left through the box on its own scissor, from past the box's right end to past the screen's left edge.
// Its glyphs joined the left card container and the box into one classify group, whose anchor followed the line's
// position: the box went Left, the card Center. A ticker is a line of font glyphs on one scissor and one row, in the
// same layer as a panel drawn before it (the layer's largest textured non-font draw, not screen-wide), on a scissor
// other than the panel's, the row inside the panel's height and the line crossing the panel's width. Splitting the
// HUD by layer instead lost the context the status panels need (molaeventi (2): the top panels went Left / Center).
// Returns, per item, the index of the panel its ticker follows, or items.size().
inline uint32_t ae_layer_call(const Element& e){
  constexpr uint32_t kLayer=0x8024F3C0u;
  if(!e.tagKind)return 0;
  for(size_t k=0;k<e.chain.size();k++)if(e.chain[k]==kLayer)return e.frame[k];
  return 0;
}
// Sweep layers (2026-11-29, play_1129_171056.q1 + A: DICE BONUS). The battle HUD is one subsystem, so the DICE BONUS
// animation layer (letters flying in from past the right edge, flares, a light streak up to 2900 units wide) was
// grouped with the HUD: overlapping the right card container or the DICE bar by more than half, it joined them, and
// the union (wider than the screen) took both to Stretch on every pass the overlap held, flipping them between Right /
// Left and Stretch until the animation ended. A screen effect is an animation layer whose draws together are at least
// as wide as the screen, with a draw wholly past a side edge (letters flying in) or past both edges by more than 32
// units (the streak). In a battle stage (recording.cpp enqueue_pass) it is Stretch as one layer and kept out of
// grouping. Laid out alone instead, its letters changed anchor as they crossed the screen thirds. Not screen effects:
// panels sliding in (narrower than the screen), the battle intro lines (wide, partly off screen), title and menu
// backdrops a little wider than the screen (not battle stages; the widescreen gate caught them), message bars whose
// text scrolls in from off screen (font glyphs do not count).
inline std::vector<bool> sweep_layers(const std::vector<Element>& items){
  struct Span{Rect box;bool off=false,any=false;};
  std::unordered_map<uint32_t,Span> spans;
  std::vector<uint32_t> layer(items.size(),0);
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];layer[i]=ae_layer_call(e);
    // font glyphs do not count: a message bar's line scrolls in from past the right edge (gate battle, passes 281-290)
    if(!layer[i]||e.font||!(area(e.box)>0)||!std::isfinite(e.box.x0)||!std::isfinite(e.box.x1))continue;
    auto& s=spans[layer[i]];
    s.box=s.any?combine(s.box,e.box):e.box;s.any=true;
    // within 8 units of an edge (2026-11-30, play_1130_073905.q4: letters at x 638, the streak from -28)
    s.off|=e.box.x0>=632.f||e.box.x1<=8.f||(e.box.x0< -16.f&&e.box.x1>656.f);
  }
  std::vector<bool> out(items.size(),false);
  for(size_t i=0;i<items.size();i++){
    if(!layer[i])continue;
    const auto it=spans.find(layer[i]);
    out[i]=it!=spans.end()&&it->second.off&&width(it->second.box)>=640*.99f;
  }
  return out;
}
// Side widgets keep their side (2026-11-30, play_1130_073905.q4: DICE BONUS on the Japanese disc). However an effect
// layer is shaped, a HUD widget must not go Stretch because another layer's draw overlapped it: the sweep test above
// missed passes where the flying letters sat 2 units inside the right edge, and the card container and the DICE bar
// went Stretch on those passes again. In a battle stage, an animation layer whose non-font draws lie on screen within a
// box at most 0.6 screen wide, centred in the left or right third, is a side widget: its draws the layout made Stretch
// take its side (Left / Right). Centred widgets and full-width bars are left alone (Stretch can be theirs).
inline void keep_side_widgets(const std::vector<Element>& items,Result& result){
  struct Span{Rect box;bool any=false,bad=false;};
  std::unordered_map<uint32_t,Span> spans;
  std::vector<uint32_t> layer(items.size(),0);
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];layer[i]=ae_layer_call(e);
    if(!layer[i]||e.font||!(area(e.box)>0))continue;
    auto& s=spans[layer[i]];
    s.bad|=!std::isfinite(e.box.x0)||!std::isfinite(e.box.x1)||e.box.x0< -1.f||e.box.x1>641.f||e.ruleAnchor>=0;
    if(!s.bad){s.box=s.any?combine(s.box,e.box):e.box;s.any=true;}
  }
  for(size_t i=0;i<items.size();i++){
    if(!layer[i]||result.anchors[i]!=Stretch)continue;
    const auto it=spans.find(layer[i]);
    if(it==spans.end()||!it->second.any||it->second.bad||width(it->second.box)>640*.6f)continue;
    const float cx=(it->second.box.x0+it->second.box.x1)*.5f;
    if(cx<640*.33f)result.anchors[i]=Left;
    else if(cx>640*.67f)result.anchors[i]=Right;
  }
}
inline std::vector<size_t> layer_tickers(const std::vector<Element>& items){
  const size_t none=items.size();
  std::vector<size_t> out(items.size(),none);
  std::unordered_map<uint32_t,size_t> panel;
  std::vector<uint32_t> layer(items.size());
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];layer[i]=ae_layer_call(e);
    if(!layer[i]||e.font||!e.texture||area(e.box)<=0||(e.box.x0<=2&&e.box.x1>=638))continue;
    auto [it,fresh]=panel.try_emplace(layer[i],i);
    if(!fresh&&area(e.box)>area(items[it->second].box))it->second=i;
  }
  if(panel.empty())return out;
  struct Line{Rect box;std::vector<size_t> glyphs;size_t panel;};
  std::map<std::tuple<uint32_t,uint64_t,int,int>,Line> lines;
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];
    if(!layer[i]||!e.font||!e.texture||area(e.box)<=0)continue;
    const auto p=panel.find(layer[i]);
    if(p==panel.end()||p->second>=i||e.clip==items[p->second].clip)continue;
    auto& l=lines[{layer[i],e.clip,int(std::lround(e.box.y0)),int(std::lround(e.box.y1))}];
    l.box=l.glyphs.empty()?e.box:combine(l.box,e.box);l.glyphs.push_back(i);l.panel=p->second;
  }
  for(const auto& [key,l]:lines){
    const Rect p=items[l.panel].box;
    if(l.box.y0<p.y0-1||l.box.y1>p.y1+1||l.box.x1<=p.x0||l.box.x0>=p.x1||area(p)<area(l.box)*2)continue;
    for(size_t i:l.glyphs)out[i]=l.panel;
  }
  return out;
}
// the subsystem keys hashed (function addresses: stable from frame to frame), for the renderer's layout cache
inline uint64_t owner_pattern(const std::vector<Element>& items,bool splitScreens=false){
  uint64_t h=0xCBF29CE484222325ull;
  for(uint32_t k:battle_subsystems(items,splitScreens))h=(h^k)*0x100000001B3ull;
  return h;
}
// The blue combat panel of a two-player battle drawn alone in the top row (2026-11-27, play_1127_020954.q1: the COM
// panel (206,67)-(348,120), centre x 277, went Center). It has the place and size of the red stat panel when the
// player is the one on top (Left, play_1120_072359.q1), so it anchors the same way, with what is drawn on it; the field
// slots under it copy its side (anchor_combat_rosters runs later). A row of several panels is anchor_status_row's.
inline bool lone_top_combat_panel(const std::vector<Element>& items,size_t pi){
  const auto& p=items[pi];
  if(!p.combatPanel||p.statPanel||p.ruleAnchor>=0||p.box.y1>240)return false;
  for(size_t k=0;k<items.size();k++){
    const auto& e=items[k];
    if(k!=pi&&e.texture==p.texture&&e.context==p.context&&std::fabs(e.box.y0-p.box.y0)<=2&&
       std::fabs(height(e.box)-height(p.box))<=2&&std::fabs(width(e.box)-width(p.box))<=3&&std::fabs(e.depth-p.depth)<=.001f)return false;
  }
  return true;
}
inline void anchor_stat_panels(const std::vector<Element>& items,Result& result){
  for(size_t pi=0;pi<items.size();pi++){
    const bool lone=!items[pi].statPanel&&lone_top_combat_panel(items,pi);
    if(!items[pi].statPanel&&!lone)continue;
    const auto& panel=items[pi];
    const Anchor side=(panel.box.x0+panel.box.x1)*.5f<320?Left:Right;
    const Rect t=edge_tolerance(panel.box);
    // The lone combat panel's phase stamp ("SET", "DRAW", "MOVE", "ACT": (215.5,92)-(338.5,115), .012 in front;
    // recording phaseoffset) stayed Center beside the Left panel. Its contents reach as far in front as a row's do
    // (anchor_status_row: .03).
    const float reach=lone?.03f:.01f;
    // 2026-11-26 (recording "molaeventi (2)"): the Start menu's status window lists Break's row (HP bar, "HP 19") right
    // over the 1P status panel's place in 640x480 units; the row went Left with the panel. The menu's background
    // tiles are drawn between them: the row belongs to that layer (layer_between).
    for(size_t i=0;i<items.size();i++){
      const auto& e=items[i];
      if(e.context!=panel.context||area(e.box)<=0)continue;
      if(layer_between(items,pi,i))continue;
      const float front=panel.depth-e.depth;
      if(std::fabs(front)<=.001f){
        if(slot_or_its_picture(items,i))continue;
        if(overlap_area(t,e.box)>=area(e.box)*.5f)result.anchors[i]=side;
      }else if(front>0&&front<=reach&&e.clip==panel.clip&&area(e.box)<=area(panel.box)*.5f&&
               !e.statPanel&&!e.combatPanel&&!e.battleCard&&!e.sideCard&&!e.fieldSlot&&!e.cursorCorner&&!e.playerTag&&
               e.box.x0>=t.x0&&e.box.y0>=t.y0&&e.box.x1<=t.x1&&e.box.y1<=t.y1)result.anchors[i]=side;
    }
  }
}
// A chat bubble is one Center unit with its text and its tail. Grouped by geometry the wide bubble crossed into the Right
// third while the tail's black shadow stayed Center: the text left the bubble, and the pink tail moved under the bubble
// leaving only the black shadow visible.
// The soft keyboard and its input line by their game objects (2026-12-02, play_1202_173310.q1 / q2: typed text with
// many spaces reached x 486-503; the green text cursor (5x18, untextured) and the last glyphs went Right while the rest
// of the keyboard stayed Center - fixed before by geometry, back again). Everything the input line draws - typed text
// (TWindowKeyBoard_DrawWideText 801655AC via TWindowKeyBoardBase_DrawInputLine 80165758), the cursor and the input
// background (TWindowChat_DrawInputBg 80164E8C) - is drawn under PSO3_TWindowKeyBoardBase_Render (80165930), and every
// key, glyph and frame line under PSO3_TWindowKeyBoardSoft_Render (80169634); the keyboards of the city, the character
// creation and the Serial Number screen use the same two. Those draws are Center, wherever they reach.
inline constexpr uint32_t kKeyboardInputRender=0x80165930u,kKeyboardSoftRender=0x80169634u;
inline bool keyboard_window_piece(const Element& e){
  if(!e.tagKind)return false;
  for(auto f:e.chain)if(f==kKeyboardInputRender||f==kKeyboardSoftRender)return true;
  return false;
}
inline void anchor_keyboard_windows(const std::vector<Element>& items,Result& result){
  for(size_t i=0;i<items.size()&&i<result.anchors.size();i++)
    if(items[i].ruleAnchor<0&&keyboard_window_piece(items[i]))result.anchors[i]=Center;
}
// Chat balloons by their game object (2026-12-02, play_1202_165133.q1 + A: a short battle balloon cropped its tile rows
// and, opening, its columns; the texcoord test below missed them, the balloon went Left and its name tag Center).
// Everything a balloon draws - frame tiles (TWindowChatLog_DrawFrame 8015C09C), tail (TChatBalloon_DrawTail 8015BEAC),
// text and the speaker's name tag (TChatBalloon_DrawNameTag 8015BB8C) - is drawn under PSO3_TChatBalloon_Render
// (8015C434, port_TChatBalloon_Render), whatever its size or animation step. Those draws are the balloon: Center. The
// texcoord test stays for draws without a call chain.
inline constexpr uint32_t kChatBalloonRender=0x8015C434u;
inline bool chat_balloon_piece(const Element& e){
  if(!e.tagKind)return false;
  for(auto f:e.chain)if(f==kChatBalloonRender)return true;
  return false;
}
inline void anchor_chat_bubbles(const std::vector<Element>& items,Result& result){
  for(size_t i=0;i<items.size()&&i<result.anchors.size();i++)if(items[i].ruleAnchor<0&&chat_balloon_piece(items[i]))result.anchors[i]=Center;
  struct Bubble{Rect box;uint64_t context;size_t first,last;float depth;};std::vector<Bubble> bubbles;
  // A piece touching several partial bubbles merges them (tiles arrive row by row and column by column: joining only
  // the first bubble touched left the lobby bubble of play_1108_025711.q2 in fragments with gaps between them).
  for(size_t i=0;i<items.size();i++)if(items[i].chatBubble){
    const auto& e=items[i];const Rect grown{e.box.x0-4,e.box.y0-4,e.box.x1+4,e.box.y1+4};
    Bubble merged{e.box,e.context,i,i,e.depth};
    for(size_t b=0;b<bubbles.size();)if(bubbles[b].context==e.context&&overlap_area(bubbles[b].box,grown)>0){
      merged.box=combine(merged.box,bubbles[b].box);
      if(bubbles[b].first<merged.first){merged.first=bubbles[b].first;merged.depth=bubbles[b].depth;}
      bubbles.erase(bubbles.begin()+b);
    }else b++;
    bubbles.push_back(merged);
  }
  for(const auto& b:bubbles)for(size_t i=b.first>8?b.first-8:0;i<items.size();i++){
    const auto& e=items[i];if(e.context!=b.context||area(e.box)<=0)continue;
    const bool tail=!e.texture&&i<=b.last+8&&overlap_area(b.box,e.box)>0;
    // the speaker's name tag sits on the top edge, mostly above the bubble
    const Rect tag{b.box.x0,b.box.y0-16,b.box.x1,b.box.y1};
    const bool named=i>=b.first&&e.texture&&e.box.y1<=b.box.y0+24&&overlap_area(tag,e.box)>=area(e.box)*.5f&&std::fabs(e.depth-b.depth)<=.03f;
    if(tail||named||(i>=b.first&&(e.chatBubble||overlap_area(b.box,e.box)>=area(e.box)*.5f)))result.anchors[i]=Center;
  }
}
// Widgets drawn over the battle HUD (keyboard, Word Select) keep their container's anchor: the "drawn inside a card"
// passes would otherwise take the keys that happen to lie over a hand card (play_1030_151708.q12/q13).
inline void apply_widget_containers(const std::vector<Element>& items,const std::vector<VirtualContainer>& containers,Result& result){
  for(size_t i=0;i<items.size();i++)for(const auto& c:containers){
    const auto& e=items[i];const bool caret=!e.texture&&width(e.box)<=height(e.box)*0.5f&&height(e.box)>=6&&height(e.box)<=32;
    const Rect m{c.box.x0-c.membershipPadding,c.box.y0-c.membershipPadding,c.box.x1+c.membershipPadding,c.box.y1+c.membershipPadding};
    if(i>=c.firstItem&&e.context==c.context&&e.clip==c.clip&&(c.allTextures||e.texture==c.textTexture||caret)&&area(e.box)>0&&
       overlap_area(m,e.box)>=area(e.box)*.5f){result.anchors[i]=c.anchor;break;}
  }
}
// An "EX +n" popup is one string wherever it appears: its letters and the "+n" after them on the same plane and row
// are Center (near the left edge the EX went Left and split from "+3").
inline void anchor_ex_labels(const std::vector<Element>& items,Result& result){
  for(const auto& ex:items)if(ex.exLabel)
    for(size_t i=0;i<items.size();i++){
      const auto& e=items[i];const float cy=(e.box.y0+e.box.y1)*.5f;
      if(e.context==ex.context&&std::fabs(e.depth-ex.depth)<=.001f&&cy>=ex.box.y0-4&&cy<=ex.box.y1+4&&
         e.box.x0>=ex.box.x0-4&&e.box.x0<=ex.box.x1+260&&height(e.box)<=height(ex.box)*1.6f)result.anchors[i]=Center;
    }
}
// Field slots keep their side of the screen (Left / Right), with what is drawn inside each after it.
// The same atlas also frames full-size pictures in centered menus/rosters; those are one Center unit.
inline void anchor_field_slots(const std::vector<Element>& items,Result& result){
  // A coextensive picture alone is not enough: the foreground battle slot can
  // also contain full-frame artwork. The centered status roster has multiple
  // pictured slots on one plane, including slots in the middle of the screen.
  // Its generic anchors can change during animation, so detect that roster
  // independently rather than inheriting a picture's transient generic anchor.
  auto picture_of=[&](size_t i){
    for(size_t k=0;k<items.size();k++)if(k!=i&&!items[k].fieldSlot&&items[k].texture&&items[k].texture!=items[i].texture&&
      items[k].context==items[i].context&&items[k].clip==items[i].clip&&
      std::fabs(items[k].depth-items[i].depth)<=.0001f&&!items[k].font&&
      std::fabs(items[k].box.x0-items[i].box.x0)<2&&std::fabs(items[k].box.y0-items[i].box.y0)<2&&
      std::fabs(items[k].box.x1-items[i].box.x1)<2&&std::fabs(items[k].box.y1-items[i].box.y1)<2)return int(k);
    return -1;
  };
  // a larger textured panel (not a slot, not text) on the slot's plane and scissor holds it
  // or by adjacent tiles of such panels together (2026-11-30, play_1130_073905.q2: the Start menu status window is a
  // grid of 90x125 tiles; a slot across a tile seam was in no panel, missed the column roster and went Right)
  auto in_panel=[&](size_t i){
    const Rect s=items[i].box;float covered=0;
    for(size_t k=0;k<items.size();k++){
      const auto& p=items[k];
      if(k==i||p.fieldSlot||p.font||!p.texture||p.context!=items[i].context||p.clip!=items[i].clip||
         std::fabs(p.depth-items[i].depth)>.0001f||area(p.box)<area(s)*1.5f)continue;
      const Rect t=edge_tolerance(p.box);
      if(s.x0>=t.x0&&s.y0>=t.y0&&s.x1<=t.x1&&s.y1<=t.y1)return true;
      covered+=overlap_area(p.box,s);
    }
    return covered>=area(s)*.99f;
  };
  // A frame inside a battle intro bar (the dice-roll / VS screen's full-width player strips) is that roster's
  // portrait: always Center. Waiting for a second pictured frame made it flip to Left on any frame where a
  // portrait was not (yet) drawn coextensive with its frame (Japanese disc, play_1104_164520.q3).
  auto in_intro_bar=[&](size_t i){
    const float cy=(items[i].box.y0+items[i].box.y1)*.5f;
    for(const auto& b:items)if(b.battleBar&&b.context==items[i].context&&width(b.box)>=600&&cy>=b.box.y0&&cy<=b.box.y1)return true;
    return false;
  };
  // 2026-11-26 (recording "molaeventi (2)"): on the Start menu's first frame only the top portrait was drawn in its
  // frame; the frames below had no picture yet, failed the pictured-peer test below and slid Left for that frame. A
  // column of frames (same x, a row apart) each inside a larger panel of their plane is the roster, pictured or not.
  auto column_roster=[&](size_t i){
    if(!in_panel(i))return false;
    for(size_t j=0;j<items.size();j++)if(j!=i&&items[j].fieldSlot&&items[j].context==items[i].context&&items[j].clip==items[i].clip&&
        std::fabs(items[j].depth-items[i].depth)<=.0001f&&std::fabs(items[j].box.x0-items[i].box.x0)<2&&
        std::fabs(items[j].box.x1-items[i].box.x1)<2&&std::fabs(items[j].box.y0-items[i].box.y0)>=height(items[i].box)*.9f&&in_panel(j))
      return true;
    return false;
  };
  // Equipped item rows (2026-11-30, overrideissue2/3): a player's item cards are slots of one size in a row, each a
  // stride of half to one slot width from the next and on a plane one step (.00005-.00015) away. Such a row is never a
  // roster; it keeps the side of its own centre (the slot's own when the row is over 400 wide: two rows meeting).
  std::vector<size_t> rowOf(items.size());
  for(size_t i=0;i<items.size();i++)rowOf[i]=i;
  auto rowRoot=[&](size_t i){while(rowOf[i]!=i)i=rowOf[i]=rowOf[rowOf[i]];return i;};
  std::vector<char> inRow(items.size(),0);
  for(size_t i=0;i<items.size();i++)if(items[i].fieldSlot)for(size_t j=i+1;j<items.size();j++)if(items[j].fieldSlot){
    const auto& a=items[i];const auto& b=items[j];
    const float w=width(a.box),dx=std::fabs(b.box.x0-a.box.x0),dz=std::fabs(b.depth-a.depth);
    if(a.context!=b.context||std::fabs(width(b.box)-w)>2||std::fabs(height(b.box)-height(a.box))>2||
       std::fabs(b.box.y0-a.box.y0)>2||dx<w*.5f||dx>w*1.02f||dz<.00005f||dz>.00015f)continue;
    inRow[i]=inRow[j]=1;rowOf[rowRoot(i)]=rowRoot(j);
  }
  std::unordered_map<size_t,Rect> rowBox;
  for(size_t i=0;i<items.size();i++)if(inRow[i]){auto [it,fresh]=rowBox.try_emplace(rowRoot(i),items[i].box);if(!fresh)it->second=combine(it->second,items[i].box);}
  for(size_t i=0;i<items.size();i++)if(items[i].fieldSlot){
    const int picture=picture_of(i);
    if(inRow[i]){
      const Rect row=rowBox[rowRoot(i)];
      const float cx=width(row)<=400?(row.x0+row.x1)*.5f:(items[i].box.x0+items[i].box.x1)*.5f;
      const Anchor side=cx<320?Left:Right;
      result.anchors[i]=side;
      if(picture>=0)result.anchors[picture]=side;
      for(size_t k=i+1;k<items.size()&&!items[k].fieldSlot;k++){
        const auto& c=items[k];
        if(c.context==items[i].context&&area(c.box)>0&&overlap_area(edge_tolerance(items[i].box),c.box)>=area(c.box)*.9f)
          result.anchors[k]=side;
      }
      continue;
    }
    const bool introBar=in_intro_bar(i);
    bool roster=introBar||column_roster(i);
    if(introBar)   // its portrait, wherever it sits in the draw list
      for(size_t k=0;k<items.size();k++)if(k!=i&&!items[k].fieldSlot&&items[k].context==items[i].context&&area(items[k].box)>0&&
        overlap_area(edge_tolerance(items[i].box),items[k].box)>=area(items[k].box)*.9f)result.anchors[k]=Center;
    // A peer shares the slot's plane (2026-11-30, Japanese recordings overrideissue2/3): the battle's equipped item
    // cards are a row of slots, each on its own plane one step (.0000833) nearer than the last; with .0001 the next
    // slot counted as a peer, and once a slot's centre passed x 160 (five or more items) the whole row went Center,
    // slot by slot as their pictures appeared. The centered rosters' slots share one plane exactly.
    if(picture>=0)for(size_t j=0;j<items.size();j++)if(j!=i&&items[j].fieldSlot&&
      items[j].context==items[i].context&&items[j].clip==items[i].clip&&
      std::fabs(items[j].depth-items[i].depth)<=.00001f&&picture_of(j)>=0){
      const float cx=(items[j].box.x0+items[j].box.x1)*.5f;
      const float own=(items[i].box.x0+items[i].box.x1)*.5f;
      if((cx>=160&&cx<=480)||(own>=160&&own<=480)){roster=true;break;}
      // 2026-11-21: the in-battle Status page of a two-player game (play_1121_073720.q5) lists both players'
      // portraits in one column at x 32, each slot inside its row of the centered status window (same plane).
      // Neither slot is in the middle, so the column went Left and slid off the window. A pictured peer in the
      // same column, a row below or above, with both slots inside larger panels of their plane is that roster.
      if(std::fabs(items[j].box.x0-items[i].box.x0)<2&&std::fabs(items[j].box.x1-items[i].box.x1)<2&&
         std::fabs(items[j].box.y0-items[i].box.y0)>=height(items[i].box)*.9f&&in_panel(i)&&in_panel(j)){roster=true;break;}
    }
    const Anchor side=roster?Center:(items[i].box.x0+items[i].box.x1)*.5f<320?Left:Right;
    result.anchors[i]=side;
    if(picture>=0)result.anchors[picture]=side;
    for(size_t k=i+1;k<items.size()&&!items[k].fieldSlot;k++){
      const auto& c=items[k];
      if(c.context==items[i].context&&area(c.box)>0&&overlap_area(edge_tolerance(items[i].box),c.box)>=area(c.box)*.9f)
        result.anchors[k]=side;
    }
  }
}
// Combat thumbnails belong to the status row above them. Unlike the centered
// dice/intro roster they may extend past either end of its 142px name panel.
// Copy the owner's resolved anchor; do not infer one from each thumbnail's x.
// Two panels side by side (2026-11-30, play_1130_082001.q3, a four-player battle: 3P (175,67) and COM (322,67)) can
// both qualify, at one distance; the COM panel's thumbnails (273-459) reach under the 3P panel. The owner is the
// qualifying panel overlapping the thumbnail's whole row (slots on its line, each within 8 units of the next) the
// most, then the nearest.
inline void anchor_combat_rosters(const std::vector<Element>& items,Result& result){
  auto row_of=[&](size_t i){
    Rect r=items[i].box;const float cy=(r.y0+r.y1)*.5f;
    for(bool grew=true;grew;){grew=false;
      for(const auto& s:items)if(s.fieldSlot&&s.context==items[i].context&&std::fabs((s.box.y0+s.box.y1)*.5f-cy)<=10&&
         s.box.x0<=r.x1+8&&s.box.x1>=r.x0-8&&(s.box.x0<r.x0||s.box.x1>r.x1)){r=combine(r,s.box);grew=true;}}
    return r;
  };
  for(size_t i=0;i<items.size();i++)if(items[i].fieldSlot&&items[i].ruleAnchor<0){
    const auto& slot=items[i];const float cy=(slot.box.y0+slot.box.y1)*.5f;int owner=-1;float best=1e9f,bestOverlap=-1;
    Rect row{};bool haveRow=false;
    for(size_t p=0;p<items.size();p++)if(items[p].combatPanel&&items[p].context==slot.context&&items[p].clip==slot.clip&&
        std::fabs(items[p].depth-slot.depth)<=.03f){
      const Rect b=items[p].box;
      if(cy<b.y0+25||cy>b.y1+45||slot.box.x0<b.x0-90||slot.box.x1>b.x1+170)continue;
      if(!haveRow){row=row_of(i);haveRow=true;}
      const float overlap=std::max(0.f,std::min(row.x1,b.x1)-std::max(row.x0,b.x0));
      const float distance=std::fabs(cy-b.y1);
      if(overlap>bestOverlap+.5f||(std::fabs(overlap-bestOverlap)<=.5f&&distance<best)){bestOverlap=overlap;best=distance;owner=int(p);}
    }
    if(owner<0)continue;
    const Anchor side=result.anchors[owner];result.anchors[i]=side;
    for(size_t k=0;k<items.size();k++){
      const auto& child=items[k];
      if(k==i||child.ruleAnchor>=0||child.fieldSlot||child.combatPanel||child.playerTag||child.cursorCorner||child.context!=slot.context||
          child.clip!=slot.clip||std::fabs(child.depth-slot.depth)>.02f||area(child.box)<=0||area(child.box)>area(slot.box)*1.1f)continue;
      if(overlap_area(edge_tolerance(slot.box),child.box)>=area(child.box)*.9f)result.anchors[k]=side;
    }
  }
}
// Each ability banner is a connected run of tiles. Its union chooses the side,
// carrying its caps and label; individual tiles crossing x=320 never split it.
inline void anchor_battle_abilities(const std::vector<Element>& items,Result& result){
  struct Banner{Rect box;uint64_t context;uint32_t texture;float depth;};std::vector<Banner> banners;
  for(const auto& e:items)if(e.abilityTile){
    bool joined=false;
    for(auto& b:banners)if(b.context==e.context&&b.texture==e.texture&&std::fabs(b.depth-e.depth)<=.003f&&
        std::fabs(b.box.y0-e.box.y0)<=.75f&&std::fabs(b.box.y1-e.box.y1)<=.75f&&
        e.box.x0<=b.box.x1+1.5f&&e.box.x1>=b.box.x0-1.5f){b.box=combine(b.box,e.box);joined=true;break;}
    if(!joined)banners.push_back({e.box,e.context,e.texture,e.depth});
  }
  for(const auto& b:banners){
    const Anchor side=(b.box.x0+b.box.x1)*.5f<320?Left:Right;
    const Rect extent{b.box.x0-13,b.box.y0-2,b.box.x1+13,b.box.y1+2};
    for(size_t i=0;i<items.size();i++){
      const auto& e=items[i];
      if(e.ruleAnchor>=0||e.context!=b.context||std::fabs(e.depth-b.depth)>.03f||area(e.box)<=0||height(e.box)>height(extent))continue;
      if((e.font||e.texture==b.texture)&&overlap_area(extent,e.box)>=area(e.box)*.95f)result.anchors[i]=side;
    }
  }
}
// Text on a button: the label glyphs sit on their own plane just in front of the panel they are printed on
// (play_1104_174945.q3 "Select", q4 "Cards List": depth -0.4098 vs the panel's -0.4048), so plane-based grouping
// never joined them and they flipped anchors while the buttons animated. A glyph lying inside a panel-sized
// textured draw made earlier on a nearby plane (same context and scissor) takes that panel's anchor; the
// smallest such panel wins. A panel as tall as its glyphs counts with the usual sub-unit edge tolerance: the
// Browse Card header field (play_1108_022927.q1, 80C640A0 at (64.6,43.5)-(132.9,61.3), 17.75 tall under frame
// interpolation) carries 18-unit glyphs, and a strict height test let the 256x40 Left panel behind it take them.
inline void anchor_text_on_panels(const std::vector<Element>& items,Result& result){
  for(size_t i=0;i<items.size();i++){
    const auto& g=items[i];
    if(!g.font||g.ruleAnchor>=0||area(g.box)<=0)continue;   // a glyph's own rule wins
    int best=-1;
    // a button is often several pieces (left cap, middle, right cap: 13-53, 53-133, 133-173 in
    // play_1104_180537.q1); a glyph across a seam is inside their union, not inside one piece
    bool any=false,mixed=false;Rect joined{};Anchor shared=Center;
    for(size_t k=0;k<i;k++){
      const auto& p=items[k];
      if(result.anchors[k]==Stretch)continue;   // a stretched background is no button: text on it keeps its own anchor
      // a nearby plane: within .03 (the lobby help window of play_1108_031408.q1 has its text .0201 in front of its
      // frame; at .02 the frame never took its text, which stayed where its own position put it - Center in Japanese,
      // outside the Right window)
      if(p.font||!p.texture||p.context!=g.context||p.clip!=g.clip||std::fabs(p.depth-g.depth)>.03f||
         width(p.box)>400||height(p.box)+1.5f<height(g.box)||height(p.box)>120)continue;
      // 2026-11-26: a menu layer drawn over this panel before the glyph owns the glyph (the left DICE panel fading out
      // under the opening Start menu took the menu's name glyphs Left, recording "molaeventi (2)")
      if(overlap_area(p.box,g.box)>0&&layer_between(items,k,i))continue;
      if(overlap_area(p.box,g.box)>0){
        if(!any){joined=p.box;shared=result.anchors[k];any=true;}
        else{joined=combine(joined,p.box);mixed|=result.anchors[k]!=shared;}
      }
      const auto t=edge_tolerance(p.box);
      if(g.box.x0<t.x0||g.box.y0<t.y0||g.box.x1>t.x1||g.box.y1>t.y1)continue;
      if(best<0||area(p.box)<area(items[best].box))best=int(k);
    }
    if(best>=0)result.anchors[i]=result.anchors[best];
    else if(any&&!mixed){
      const auto t=edge_tolerance(joined);
      if(g.box.x0>=t.x0&&g.box.y0>=t.y0&&g.box.x1<=t.x1&&g.box.y1<=t.y1)result.anchors[i]=shared;
    }
  }
}
// Side card columns keep their side (Left / Right) with what is drawn inside each card after it; 1P/2P tags too.
inline void anchor_side_cards(const std::vector<Element>& items,Result& result){
  for(size_t i=0;i<items.size();i++)if(items[i].sideCard||items[i].playerTag){
    const Anchor side=(items[i].box.x0+items[i].box.x1)*.5f<320?Left:Right;
    result.anchors[i]=side;
    if(!items[i].sideCard)continue;
    for(size_t k=i+1;k<items.size()&&!items[k].sideCard&&!items[k].playerTag;k++){
      const auto& c=items[k];
      // only what is drawn on the card (its plane, within .03): a dialog window in front of it (the disconnect message
      // of play_1123_113254.q1, depth -0.77 against the card's -0.98) lost its pieces over the card to the card's
      // anchor and split in half (2026-11-23)
      if(c.context==items[i].context&&area(c.box)>0&&std::fabs(c.depth-items[i].depth)<=.03f&&
         overlap_area(edge_tolerance(items[i].box),c.box)>=area(c.box)*.9f)
        result.anchors[k]=side;
    }
  }
}
// A column HP bar keeps its side with what sits on it (label, digits, fill: small draws mostly inside the bar's row,
// which reaches a few units above it for the label), in any draw order.
inline void anchor_column_hp_bars(const std::vector<Element>& items,Result& result){
  for(size_t i=0;i<items.size();i++)if(items[i].columnHpBar&&items[i].ruleAnchor<0){
    const Anchor side=(items[i].box.x0+items[i].box.x1)*.5f<320?Left:Right;
    result.anchors[i]=side;
    const float scale=std::max(1.f,height(items[i].box)/5.6f);
    const Rect row{items[i].box.x0-1.5f,items[i].box.y0-8.f*scale,items[i].box.x1+1.5f,items[i].box.y1+4.f*scale};
    for(size_t k=0;k<items.size();k++){
      const auto& c=items[k];
      if(k==i||c.ruleAnchor>=0||c.columnHpBar||c.context!=items[i].context||c.clip!=items[i].clip||
         std::fabs(c.depth-items[i].depth)>.001f||area(c.box)<=0||height(c.box)>16*scale)continue;
      if(overlap_area(row,c.box)>=area(c.box)*.8f)result.anchors[k]=side;
    }
  }
}
// The row of player status panels across the top of a battle with several opponents (2026-11-25, recording
// override_issue_COM): the marked combat panel (199,67) and the COM panels beside it (351,67) and (496,67) - same
// texture and size, other colours. Only the first carries the combatPanel mark, so the others took their anchor
// from generic grouping: the middle one (centre x 422, at the Center/Right line) went Center whenever the COM
// selection cursor's corners joined its group and Right otherwise, with its badge, thumbnails and digits.
// Now the row anchors by its ends: the outermost panel in the right third and the panels touching it (gaps up to 4
// units) are Right, likewise Left on the left, the rest Center; what is drawn on a panel (and a cursor framing its
// badge) follows it.
// A single panel (the two-player blue panel) is not a row and keeps its own rules.
// The row's places and sides, kept while the row is not drawn (2026-11-27, recording OVERRIDEtopissue: in the
// passes between turns the game draws the "SET" stamp (208,92)-(331,115) over the blue panel's place while the row
// itself is not drawn; on its own the stamp went Center, then Left again with the panel - a jump). A draw wholly over a
// remembered place (as over a live panel), in the row's screen context and plane, with a texture seen over the live
// row, takes that place's side, for up to 120 calls of that context without a row.
struct StatusRowMemory { uint64_t context = 0; float depth = 0; std::vector<std::pair<Rect, Anchor>> places; std::vector<uint32_t> textures; unsigned idle = 0; };
inline StatusRowMemory g_statusRowMemory;
// Every row, and each panel by the half of the screen its centre lies in (2026-11-30, play_1130_090158.q1-q3, a
// four-player battle on the Japanese disc): a top row (3P (175,67), COM (322,67)) and the bottom row (11,262) /
// (491,262) are both status rows. Only the first row in draw order was laid out - pressing A reordered the draws - so
// the top row's panels flipped between this pass's sides and the generic layout's Center. And the old sides (Right only
// for the outermost panel in the right third, Left for the first left-of-centre group, Center between) kept the COM
// panel Center. User decision: a status panel is Left or Right, by the half it is most inside.
// remember=false (recording.cpp, also before anchor_combat_rosters, so the thumbnails under a panel copy its final
// side): the sides only; the memory of the row's places is kept by the later call alone.
inline void anchor_status_row(const std::vector<Element>& items,Result& result,bool remember=true){
  std::vector<size_t> row;std::vector<char> done(items.size(),0);bool anyRow=false;
  for(size_t c=0;c<items.size();c++)if(items[c].combatPanel&&items[c].ruleAnchor<0&&!done[c]){
    const auto& p=items[c];row.clear();
    for(size_t k=0;k<items.size();k++){
      const auto& e=items[k];
      if(e.texture==p.texture&&e.context==p.context&&e.ruleAnchor<0&&std::fabs(e.box.y0-p.box.y0)<=2&&
         std::fabs(height(e.box)-height(p.box))<=2&&std::fabs(width(e.box)-width(p.box))<=3&&std::fabs(e.depth-p.depth)<=.001f)row.push_back(k);
    }
    for(size_t k:row)done[k]=1;
    if(row.size()<2)continue;
    std::sort(row.begin(),row.end(),[&](size_t a,size_t b){return items[a].box.x0<items[b].box.x0;});
    std::vector<Anchor> side(row.size(),Center);
    auto cxOf=[&](size_t r){return (items[row[r]].box.x0+items[row[r]].box.x1)*.5f;};
    // (2026-11-26, recording bluecontainer: the blue panel (199,67), centre x 270, went Center; recordings
    // OVERRIDEtopissue / (2): it flipped Left / Center as the Start menu opened and closed - by its own centre it is Left)
    for(size_t r=0;r<row.size();r++)side[r]=cxOf(r)<320.f?Left:Right;
    for(size_t r=0;r<row.size();r++){
      const auto& p=items[row[r]];result.anchors[row[r]]=side[r];
      for(size_t k=0;k<items.size();k++){
        const auto& e=items[k];
        if(e.ruleAnchor>=0||e.context!=p.context||std::fabs(e.depth-p.depth)>.03f||area(e.box)<=0||area(e.box)>area(p.box)*.5f||
           std::find(row.begin(),row.end(),k)!=row.end())continue;
        // wholly over the panel; up to 20 units above its top for the selected badge's bounce
        if(!e.cursorCorner&&e.box.x0>=p.box.x0-2&&e.box.x1<=p.box.x1+2&&e.box.y0>=p.box.y0-20&&e.box.y1<=p.box.y1+2)
        {result.anchors[k]=side[r];if(remember&&e.texture&&g_statusRowMemory.textures.size()<64&&
          std::find(g_statusRowMemory.textures.begin(),g_statusRowMemory.textures.end(),e.texture)==g_statusRowMemory.textures.end())
          g_statusRowMemory.textures.push_back(e.texture);}
      }
    }
    // a cursor framing a badge on the row: its corners' box centre lies over one panel
    Rect cur{};bool any=false;
    for(const auto& e:items)if(e.cursorCorner&&e.context==items[row[0]].context&&e.box.y1>=items[row[0]].box.y0-24&&
        e.box.y0<=items[row[0]].box.y1){cur=any?combine(cur,e.box):e.box;any=true;}
    // A cursor framing a card slot (a thumbnail under a panel) keeps the slot's side from anchor_card_cursor
    // (2026-11-30, play_1130_092013.q1: framing the COM panel's first thumbnail (273,79), centre x 308 - under the 3P
    // panel - it went Left with that panel and jumped across the screen on the next move).
    const float ccx=(cur.x0+cur.x1)*.5f,ccy=(cur.y0+cur.y1)*.5f;
    if(any&&std::any_of(items.begin(),items.end(),[&](const Element& s){return s.fieldSlot&&s.context==items[row[0]].context&&
         ccx>=s.box.x0&&ccx<=s.box.x1&&ccy>=s.box.y0&&ccy<=s.box.y1;}))any=false;
    if(any){
      const float cx=ccx;
      for(size_t r=0;r<row.size();r++)if(cx>=items[row[r]].box.x0-6&&cx<=items[row[r]].box.x1+6){
        for(size_t k=0;k<items.size();k++){const auto& e=items[k];
          if(e.cursorCorner&&e.context==items[row[0]].context&&e.box.y1>=items[row[0]].box.y0-24&&e.box.y0<=items[row[0]].box.y1)result.anchors[k]=side[r];}
        break;
      }
    }
    if (!remember) { anyRow = true; continue; }
    auto& memory = g_statusRowMemory;
    if (!anyRow) { memory.context = items[row[0]].context; memory.depth = items[row[0]].depth; memory.idle = 0; memory.places.clear(); }
    anyRow = true;
    for (size_t r = 0; r < row.size(); r++) memory.places.push_back({items[row[r]].box, side[r]});
  }
  if (anyRow || !remember) return;
  auto& memory = g_statusRowMemory;   // no row this pass: draws over its remembered places
  if (memory.places.empty()) return;
  if (!std::any_of(items.begin(), items.end(), [&](const Element& e) { return e.context == memory.context; })) return;
  if (++memory.idle > 120) { memory.places.clear(); memory.textures.clear(); return; }
  for (size_t k = 0; k < items.size(); k++) {
    const auto& e = items[k];
    if (e.ruleAnchor >= 0 || e.cursorCorner || e.context != memory.context || std::fabs(e.depth - memory.depth) > .03f || area(e.box) <= 0 ||
        std::find(memory.textures.begin(), memory.textures.end(), e.texture) == memory.textures.end())
      continue;
    for (const auto& [box, side] : memory.places)
      if (area(e.box) <= area(box) * .5f && e.box.x0 >= box.x0 - 2 && e.box.x1 <= box.x1 + 2 && e.box.y0 >= box.y0 - 20 &&
          e.box.y1 <= box.y1 + 2) { result.anchors[k] = side; break; }
  }
}
// The cursor's corners move as one: the anchor of the hand / field card they frame (its centre inside the corners'
// box; the nearest such card), else - while the cursor slides between cards - the nearest card within 80 units, else
// the corners' most common anchor. Runs after every card and slot owner (combat rows included) has its final anchor:
// run before the combat-row pass, the corners kept a slot's old anchor while that pass moved the slot and took only
// the corners lying inside it (play_1106_024317.q5, Left/Right).
inline void anchor_card_cursor(const std::vector<Element>& items,Result& result){
  std::vector<std::vector<size_t>> sets;   // corners per context
  for(size_t i=0;i<items.size();i++)if(items[i].cursorCorner){
    bool put=false;
    for(auto& s:sets)if(items[s[0]].context==items[i].context&&items[s[0]].texture==items[i].texture){s.push_back(i);put=true;break;}
    if(!put)sets.push_back({i});
  }
  // Two players' cursors share the corner atlas (red and blue cells of one 64x64 texture, play_1121_235415.q1/q2)
  // and are drawn back to back, so one set held both; its box spanned the screen and both cursors took one anchor:
  // the red cursor on the left portrait went Right, the blue one on NEXT went Left. A set made of groups of four
  // consecutive corners that each form a rectangle (two columns, two rows) is split into those cursors.
  {
    std::vector<std::vector<size_t>> split;
    auto rectangle=[&](const size_t* q){
      size_t c[4]={q[0],q[1],q[2],q[3]};
      std::sort(c,c+4,[&](size_t a,size_t b){const auto& p=items[a].box;const auto& r=items[b].box;
        return std::fabs(p.y0-r.y0)>1.5f?p.y0<r.y0:p.x0<r.x0;});
      const Rect a=items[c[0]].box,b=items[c[1]].box,d=items[c[2]].box,e=items[c[3]].box;
      return std::fabs(a.y0-b.y0)<=1.5f&&std::fabs(d.y0-e.y0)<=1.5f&&std::fabs(a.x0-d.x0)<=1.5f&&std::fabs(b.x0-e.x0)<=1.5f&&
             b.x0>a.x0+1.5f&&d.y0>a.y0+1.5f;
    };
    for(auto& s:sets){
      bool ok=s.size()>4&&s.size()%4==0;
      for(size_t q=0;ok&&q<s.size();q+=4)ok=s[q+3]==s[q]+3&&rectangle(&s[q]);
      if(!ok){split.push_back(s);continue;}
      for(size_t q=0;q<s.size();q+=4)split.push_back({s[q],s[q+1],s[q+2],s[q+3]});
    }
    sets.swap(split);
  }
  for(const auto& s:sets){
    Rect box=items[s[0]].box;for(size_t i:s)box=combine(box,items[i].box);
    int card=-1;float best=1e9f;bool inside=false;
    const float bx=(box.x0+box.x1)*.5f,by=(box.y0+box.y1)*.5f;
    for(size_t k=0;k<items.size();k++)if((items[k].battleCard||items[k].fieldSlot||items[k].sideCard)&&items[k].context==items[s[0]].context){
      const float cx=(items[k].box.x0+items[k].box.x1)*.5f,cy=(items[k].box.y0+items[k].box.y1)*.5f;
      const bool in=cx>=box.x0&&cx<=box.x1&&cy>=box.y0&&cy<=box.y1;
      const float d=(cx-bx)*(cx-bx)+(cy-by)*(cy-by);
      if(in&&!inside){inside=true;best=1e9f;}
      if(in!=inside)continue;
      if(d<best&&(inside||d<=80*80)){best=d;card=int(k);}
    }
    Anchor a;
    if(card>=0)a=result.anchors[card];
    else{unsigned n[4]{};for(size_t i:s)n[result.anchors[i]]++;a=Center;for(int k=1;k<4;k++)if(n[k]>n[a])a=Anchor(k);}
    for(size_t i:s)result.anchors[i]=a;
  }
}
// Server announcement text (play_1104_164520.q4, Japanese disc; shown over any screen): one line of font glyphs
// on a plane of its own in front of the HUD (no panel, tile or picture at that depth). Japanese draws its glyphs
// from several font textures, so texture-based grouping split the line and part of it went Right. The whole
// line is Center, whichever fonts it uses. A line starting at the left margin is left-aligned text, not a banner:
// the chat line being typed (play_1108_032659.q3 Japanese, q4 English: x0 30 / 39, glyphs alone on their plane, the
// caret on another) is Left. Made Center it left the caret and the input highlight (Left) and flickered with them.
inline void anchor_announcement_text(const std::vector<Element>& items,Result& result){
  // Projected name tags already belong to the world. Camera pitch can align two players' names on one row;
  // treating their shared depth as an announcement then pulls both Left if one name is near the margin.
  const auto world=world_sprite_split(items);
  std::vector<char> done(items.size(),0);
  for(size_t i=0;i<items.size();i++){
    const auto& g=items[i];
    if(world[i]||done[i]||!g.font||g.depth<=-0.9f||height(g.box)<10||height(g.box)>32)continue;
    bool alone=true;std::vector<size_t> line;
    for(size_t k=0;k<items.size();k++){
      const auto& e=items[k];
      if(world[k]||e.context!=g.context||e.clip!=g.clip||std::fabs(e.depth-g.depth)>.0001f)continue;
      if(!e.font){alone=false;break;}
      line.push_back(k);
    }
    for(size_t k:line)done[k]=1;
    if(!alone||line.size()<2)continue;
    // A chat balloon's text and name tag (drawn under TChatBalloon_Render) keep the anchor anchor_chat_bubbles gave them
    // (2026-12-06, recording nametagoffset: in the lobby the C-stick turned a balloon into the left margin; its name tag
    // started at x 49 and went Left here, away from the Center balloon - the "near a bubble" test below only knew
    // balloons by their texcoords, and none of this balloon's tiles matched them).
    if(std::any_of(line.begin(),line.end(),[&](size_t k){return chat_balloon_piece(items[k]);}))continue;
    bool oneLine=true;   // every glyph on the first one's row
    float x0=g.box.x0;
    for(size_t k:line){if(std::fabs(items[k].box.y0-g.box.y0)>.75f||std::fabs(items[k].box.y1-g.box.y1)>.75f)oneLine=false;
      x0=std::min(x0,items[k].box.x0);}
    if(!oneLine)continue;
    {
      // A line printed inside a 2D box (the union of the textured pieces under it, at any depth) is that box's text,
      // not a free announcement: the online server clock of play_1108_035442.q1 (glyphs at -0.719 in the Right
      // 80853860 box at -0.637) went Center whenever its glyphs came as separate draws and Right when they came as one,
      // flickering in and out of the box.
      Rect box=items[line[0]].box;for(size_t k:line)box=combine(box,items[k].box);
      bool any=false;Rect under{};
      for(size_t k=0;k<items.size();k++){
        const auto& p=items[k];
        // Welcome-window rows merge to 494 units wide. Excluding those rows made the first
        // line look like chat input until the second line appeared. A wide nearby panel
        // still owns its text; whole-screen strips and stretched backgrounds do not.
        const bool panelWidth=width(p.box)<=400||(width(p.box)<639&&
          std::fabs(p.depth-g.depth)<=.03f&&result.anchors[k]!=Stretch);
        if(!p.font&&p.texture&&p.context==g.context&&height(p.box)>=height(box)&&height(p.box)<=120&&
           panelWidth&&overlap_area(p.box,box)>0){under=any?combine(under,p.box):p.box;any=true;}
      }
      const Rect t=edge_tolerance(under);
      if(any&&box.x0>=t.x0&&box.y0>=t.y0&&box.x1<=t.x1&&box.y1<=t.y1)continue;
    }
    if(x0<64){
      // a speaker's name on a battle speech bubble also starts near the margin (play_1107_203447.q1, x 60): it
      // stays with its bubble (anchor_chat_bubbles)
      Rect box=items[line[0]].box;for(size_t k:line)box=combine(box,items[k].box);
      const Rect near{box.x0-8,box.y0-8,box.x1+8,box.y1+8};
      if(std::any_of(items.begin(),items.end(),[&](const Element& b){
           return (b.chatBubble||chat_balloon_piece(b))&&b.context==g.context&&overlap_area(near,b.box)>0;}))
        continue;
      for(size_t k:line)result.anchors[k]=Left;
    }else for(size_t k:line)result.anchors[k]=Center;
    // The text caret goes with its line (2026-11-21, deck editor "name your deck", play_1121_073720.q3): an
    // untextured bar about as tall as the glyphs, at most 8 wide, on its own plane just in front of them, at the
    // line's end (or inside it while editing). Left to its own position it stayed with the generic Left anchor of
    // the short name (centre x 209) while this pass made the name Center, 80 units from the caret.
    {
      Rect box=items[line[0]].box;for(size_t k:line)box=combine(box,items[k].box);
      const Anchor a=result.anchors[line[0]];
      for(size_t k=0;k<items.size();k++){
        const auto& c=items[k];
        if(world[k]||c.font||c.texture||c.ruleAnchor>=0||c.context!=g.context||c.clip!=g.clip||std::fabs(c.depth-g.depth)>.03f||
           width(c.box)<=0||width(c.box)>8||std::fabs(height(c.box)-height(box))>4)continue;
        const float oy=std::min(c.box.y1,box.y1)-std::max(c.box.y0,box.y0);
        if(oy>=height(box)*.5f&&c.box.x0>=box.x0-2&&c.box.x0<=box.x1+12)result.anchors[k]=a;
      }
    }
  }
}
// The info message window (PSO3_TWindowMessageInfomation_Render 80170578; 2026-11-29, recording pettest: the "$pet"
// command's confirmation, typed line by line at x 377-611 on the right half). Its text has no panel under it, so each
// line was laid out on its own by its width: full lines Right, short ones (377-465) Center - the block split, and a
// line flipped as it was typed. Everything one such window draws (the owner chain names the window's render call) is
// one block, anchored by where its text column starts: right of the screen's centre Right, ending left of it Left,
// else Center - fixed from the first glyph, as typing only adds to the right and below. Keyed by that render function
// only: chat bubbles, the lobby chat and other windows' text never carry it.
inline constexpr uint32_t kMessageInfoWindowRender=0x80170578u;
inline uint32_t message_info_window(const Element& e){   // that window's call identity, 0: not drawn by it
  if(!e.tagKind)return 0;
  for(size_t k=0;k<e.chain.size();k++)if(e.chain[k]==kMessageInfoWindowRender)return e.frame[k]?e.frame[k]:1;
  return 0;
}
// Edge frames (2026-12-02, play_1202_145013.q1 / play_1202_145905.q1 + A, "Connecting to the DNS server"): the screen
// is framed by untextured pieces - 2-unit lines and small corner pieces - joined end to end from the left screen edge:
// corner (-1,312)-(17,341) then a line growing to (16,312)-(640,314); line (0,442)-(73,444), corner (72,416)-(90,444),
// then a line growing to (89,416)-(640,418). Grouped apart, the corners went Left and the long lines Center (short of
// the Stretch width) - split, and flipping while the lines grew. Untextured lines (at most 4 high, at least 8 wide) and
// corner pieces (at most 40 x 40) that touch (3 units) form a chain; a chain with a line that touches a side edge of
// the 4:3 picture is Stretch as a whole, from its first frame (the bottom line starts growing before its corner shows).
inline void stretch_edge_frames(const std::vector<Element>& items,Result& result){
  if(result.anchors.size()!=items.size())return;
  auto line=[&](const Element& e){return !e.texture&&e.ruleAnchor<0&&height(e.box)>0&&height(e.box)<=4&&width(e.box)>=8;};
  auto corner=[&](const Element& e){return !e.texture&&e.ruleAnchor<0&&area(e.box)>0&&width(e.box)<=40&&height(e.box)<=40&&!(height(e.box)<=4);};
  std::vector<size_t> piece;
  for(size_t i=0;i<items.size();i++)if(line(items[i])||corner(items[i]))piece.push_back(i);
  if(piece.size()<2||piece.size()>512)return;
  std::vector<size_t> root(piece.size());for(size_t k=0;k<root.size();k++)root[k]=k;
  auto find=[&](size_t k){while(root[k]!=k)k=root[k]=root[root[k]];return k;};
  for(size_t a=0;a<piece.size();a++)for(size_t b=a+1;b<piece.size();b++){
    const auto& x=items[piece[a]];const auto& y=items[piece[b]];
    if(x.context!=y.context)continue;
    if(x.box.x0<=y.box.x1+3&&y.box.x0<=x.box.x1+3&&x.box.y0<=y.box.y1+3&&y.box.y0<=x.box.y1+3)root[find(a)]=find(b);
  }
  std::unordered_map<size_t,std::array<bool,3>> chain;   // has a line, has a corner, touches a side edge
  for(size_t k=0;k<piece.size();k++){const auto& e=items[piece[k]];auto& c=chain[find(k)];
    c[0]=c[0]||line(e);c[1]=c[1]||corner(e);c[2]=c[2]||e.box.x0<=1.f||e.box.x1>=639.f;}
  for(size_t k=0;k<piece.size();k++){const auto& c=chain[find(k)];if(c[0]&&c[2])result.anchors[piece[k]]=Stretch;}
}
inline void anchor_message_info_text(const std::vector<Element>& items,Result& result){
  std::vector<std::pair<uint64_t,uint32_t>> keys;std::vector<Rect> boxes;
  std::vector<int> block(items.size(),-1);
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];const uint32_t w=message_info_window(e);
    if(!w||e.ruleAnchor>=0||area(e.box)<=0)continue;
    size_t b=0;while(b<keys.size()&&!(keys[b].first==e.context&&keys[b].second==w))b++;
    if(b==keys.size()){keys.push_back({e.context,w});boxes.push_back(e.box);}else boxes[b]=combine(boxes[b],e.box);
    block[i]=int(b);
  }
  for(size_t b=0;b<keys.size();b++){
    const Anchor a=boxes[b].x0>=320?Right:boxes[b].x1<=320?Left:Center;
    for(size_t i=0;i<items.size();i++)if(block[i]==int(b))result.anchors[i]=a;
  }
}
// Window light effects (PSO3_TWindowEffectLight_Render 80198F18, its streaks drawn by TWindowEffectLight_DrawStreak;
// 2026-11-29, play_1129_144308.q1: pressing a key of the soft keyboard flashes a small square over that key). The
// effect is its own render-list object, so with subsystem isolation it was laid out alone and took Left from its
// position (x 146-176), away from the Center keyboard. After every subsystem is laid out, each light draw takes the
// anchor of the smallest draw behind it (same screen context) that holds its centre - the key it lights; with nothing
// under it, it keeps its own. Keyed by that render function only. "Behind" is a greater depth or an earlier draw
// (2026-12-02, play_1202_143107.q1 / play_1202_143827.q2: the name-entry keyboards outside the city draw their keys at
// depth -0.526 and the light at -0.49998, after them - by depth alone nothing was behind it and it stayed Left).
inline constexpr uint32_t kWindowEffectLightRender=0x80198F18u;
inline bool window_effect_light(const Element& e){
  if(!e.tagKind)return false;
  for(auto f:e.chain)if(f==kWindowEffectLightRender)return true;
  return false;
}
inline void anchor_window_effect_lights(const std::vector<Element>& items,Result& result){
  if(result.anchors.size()!=items.size())return;
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];
    if(e.ruleAnchor>=0||!window_effect_light(e))continue;
    const float cx=(e.box.x0+e.box.x1)*.5f,cy=(e.box.y0+e.box.y1)*.5f;
    size_t best=items.size();float bestArea=0;
    for(size_t k=0;k<items.size();k++){
      const auto& u=items[k];
      if(k==i||window_effect_light(u)||u.context!=e.context||!(u.depth>e.depth||k<i)||area(u.box)<=0||
         cx<u.box.x0||cx>u.box.x1||cy<u.box.y0||cy>u.box.y1)continue;
      if(best==items.size()||area(u.box)<bestArea){best=k;bestArea=area(u.box);}
    }
    if(best<items.size())result.anchors[i]=result.anchors[best];
  }
}
// Result rows and the scrollable four-column chart are owned by atlas regions, not text,
// texture addresses or the language's number of glyphs. Bounds follow the animated rows.
inline void anchor_result_content(const std::vector<Element>& items,Result& result){
  for(const auto& marker:items)if(marker.resultRows)
    for(size_t i=0;i<items.size();i++)if(items[i].context==marker.context&&items[i].font&&items[i].ruleAnchor<0&&
      items[i].box.y0>=108&&items[i].box.y1<=142)result.anchors[i]=Center;
  for(const auto& top:items)if(top.chartEdge&&height(top.box)>25&&top.box.y0<200){
    const Element* bottom=nullptr;
    for(const auto& e:items)if(e.chartEdge&&e.context==top.context&&e.box.y0>300&&height(e.box)<30&&
      (!bottom||e.box.y1>bottom->box.y1))bottom=&e;
    if(!bottom)continue;
    Rect bounds{std::min(top.box.x0,bottom->box.x0),top.box.y0,std::max(top.box.x1,bottom->box.x1),bottom->box.y1};
    for(size_t i=0;i<items.size();i++)if(items[i].context==top.context&&items[i].ruleAnchor<0){   // explicit rules win (233108.q6 footer)
      const auto& e=items[i];const float cy=(e.box.y0+e.box.y1)*.5f;
      if((e.font?cy>=bounds.y0&&cy<=bounds.y1:overlap_area(bounds,e.box)>0)||e.chartSeparator)
        result.anchors[i]=Stretch;
    }
  }
}
// Large centered title rows, including short outcomes and translations split across different textures.
// Require a continuous baseline with no large gaps; field-slot and hand-card widgets are excluded.
// Track each tile after recognition so the opening row remains centered while its tiles fly apart.
struct LetterTrack{float x,y;uint32_t seen;uint32_t texture;uint64_t context;float depth;};
inline void anchor_title_letters(const std::vector<Element>& items,Result& result){
  static std::vector<LetterTrack> tracks;static uint32_t serial=0;++serial;
  std::unordered_map<uint64_t,std::vector<size_t>> byTex;
  for(size_t i=0;i<items.size();i++){const float h=height(items[i].box),cy=(items[i].box.y0+items[i].box.y1)*.5f;
    if(items[i].compressedArtwork&&!items[i].font&&!items[i].fieldSlot&&!items[i].battleCard&&!items[i].playerTag&&!items[i].combatPanel&&!items[i].abilityTile&&h>=28&&h<=100&&width(items[i].box)<=320&&cy>=170&&cy<=280)byTex[items[i].context].push_back(i);}
  std::vector<bool> letter(items.size(),false);
  for(auto& [tex,list]:byTex){
    if(list.size()<2)continue;
    for(size_t a:list){
      const float cy=(items[a].box.y0+items[a].box.y1)*.5f;std::vector<size_t> row;
      for(size_t b:list)if(items[b].depth==items[a].depth&&std::fabs(height(items[b].box)-height(items[a].box))<=8&&
        std::fabs((items[b].box.y0+items[b].box.y1)*.5f-cy)<=8)row.push_back(b);
      std::sort(row.begin(),row.end(),[&](size_t x,size_t y){return items[x].box.x0<items[y].box.x0;});
      if(row.empty())continue;float lo=items[row.front()].box.x0,hi=items[row.front()].box.x1;bool continuous=true;
      for(size_t b:row){if(items[b].box.x0-hi>height(items[a].box)*1.5f)continuous=false;hi=std::max(hi,items[b].box.x1);}
      if(row.size()>=2&&continuous&&hi-lo>=180&&std::fabs((lo+hi)*.5f-320)<=65)letter[a]=true;
    }
  }
  std::vector<bool> used(tracks.size(),false);
  for(size_t i=0;i<items.size();i++){
    const auto& e=items[i];const float cx=(e.box.x0+e.box.x1)*.5f,cy=(e.box.y0+e.box.y1)*.5f;
    if(!e.compressedArtwork||e.font||e.fieldSlot||e.battleCard||e.playerTag||e.combatPanel||e.abilityTile||width(e.box)>350||height(e.box)>120)continue;
    size_t best=tracks.size();float bd=letter[i]?1e18f:60*60;
    for(size_t t=0;t<tracks.size();t++)if(!used[t]&&tracks[t].texture==e.texture&&tracks[t].context==e.context&&tracks[t].depth==e.depth){
      const float d=(tracks[t].x-cx)*(tracks[t].x-cx)+(tracks[t].y-cy)*(tracks[t].y-cy);if(d<bd){bd=d;best=t;}}
    if(best<tracks.size()&&(letter[i]||bd<60*60)){used[best]=true;tracks[best]={cx,cy,serial,e.texture,e.context,e.depth};result.anchors[i]=Center;}
    else if(letter[i]){tracks.push_back({cx,cy,serial,e.texture,e.context,e.depth});used.push_back(true);result.anchors[i]=Center;}
  }
  tracks.erase(std::remove_if(tracks.begin(),tracks.end(),[](const LetterTrack& t){return serial-t.seen>30;}),tracks.end());
}
inline Result classify(const std::vector<Element>& items,const std::vector<VirtualContainer>& virtualContainers={}){
  Result result;result.anchors.resize(items.size(),Center);const size_t n=items.size();if(!n)return result;
  if(n>20000){result.limited=true;return result;}
  // Remove status-panel submissions before generic overlap/tiling. Only the
  // panel's immediately following font run belongs to it; later dialog glyphs
  // can overlap the same rectangle without changing either owner's anchor.
  if(std::any_of(items.begin(),items.end(),[](const Element& e){return e.playerNamePanel||e.centralMenuIcon;})){
    std::vector<Element> remaining;std::vector<size_t> indices;
    size_t owner=n;
    for(size_t i=0;i<n;i++){
      const auto& e=items[i];bool owned=false;
      if(e.playerNamePanel){owner=i;owned=true;}
      else if(owner<n){
        const auto& panel=items[owner];
        owned=e.font&&e.context==panel.context&&e.clip==panel.clip&&
          overlap_area(edge_tolerance(panel.box),e.box)>=area(e.box)*.99f;
        if(!owned)owner=n;
      }
      if(owned)result.anchors[i]=Left;
      else if(!e.centralMenuIcon){remaining.push_back(e);indices.push_back(i);}
    }
    auto other=classify(remaining,virtualContainers);
    for(size_t j=0;j<indices.size();j++)result.anchors[indices[j]]=other.anchors[j];
    result.groups=other.groups+1;result.backgrounds=other.backgrounds;
    result.comparisons=other.comparisons;result.limited=other.limited;return result;
  }
  if(!virtualContainers.empty()){
    std::vector<Element> remaining;std::vector<size_t> indices;size_t owned=0;
    for(size_t i=0;i<n;i++){
      bool attached=false;
      for(const auto& container:virtualContainers){
        const auto& e=items[i];const bool caret=!e.texture&&width(e.box)<=height(e.box)*0.5f&&height(e.box)>=6&&height(e.box)<=32;
        const float pad=container.membershipPadding;
        const Rect membership{container.box.x0-pad,container.box.y0-pad,container.box.x1+pad,container.box.y1+pad};
        if(i>=container.firstItem&&e.context==container.context&&e.clip==container.clip&&(container.allTextures||e.texture==container.textTexture||caret)&&area(e.box)>0&&
           overlap_area(membership,e.box)>=area(e.box)*0.5f){
          result.anchors[i]=container.anchor;attached=true;++owned;break;
        }
      }
      if(!attached){remaining.push_back(items[i]);indices.push_back(i);}
    }
    auto other=classify(remaining);
    for(size_t i=0;i<indices.size();i++)result.anchors[indices[i]]=other.anchors[i];
    result.groups=other.groups+(owned?virtualContainers.size():0);result.backgrounds=other.backgrounds;
    result.comparisons=other.comparisons;result.limited=other.limited;return result;
  }
  auto valid=[](const Element& e){return std::isfinite(e.box.x0)&&std::isfinite(e.box.y0)&&std::isfinite(e.box.x1)&&std::isfinite(e.box.y1)&&std::isfinite(e.depth)&&area(e.box)>0;};
  if(std::any_of(items.begin(),items.end(),[&](const Element& e){return !valid(e);})){
    std::vector<Element> filtered;std::vector<size_t> indices;
    for(size_t i=0;i<n;i++)if(valid(items[i])){indices.push_back(i);filtered.push_back(items[i]);}
    auto partial=classify(filtered);for(size_t j=0;j<indices.size();j++)result.anchors[indices[j]]=partial.anchors[j];
    result.groups=partial.groups;result.backgrounds=partial.backgrounds;result.comparisons=partial.comparisons;result.limited=partial.limited;return result;
  }
  Sets regular(n),tiles(n);
  std::vector<bool> caretDecoration(n,false);
  std::vector<std::pair<size_t,size_t>> regularEdges,tileEdges;
  // A spatial index avoids a whole-screen all-pairs scan of individual glyphs.
  std::unordered_map<int64_t,std::vector<size_t>> grid;
  std::vector<size_t> seen(n,~size_t{});
  for(size_t i=0;i<n;i++){
    const auto& a=items[i];if(!std::isfinite(area(a.box))||area(a.box)<=0)continue;
    const float padding=height(a.box)>=6&&height(a.box)<=32?std::max(2.f,height(a.box)*1.25f):2.f;
    int x0=std::clamp(int(std::floor((a.box.x0-padding)/32)),-32,64),x1=std::clamp(int(std::floor((a.box.x1+padding)/32)),-32,64);
    int y0=std::clamp(int(std::floor((a.box.y0-2)/32)),-32,64),y1=std::clamp(int(std::floor((a.box.y1+2)/32)),-32,64);
    for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){
      auto& cell=grid[(int64_t(y+32)<<32)|uint32_t(x+32)];
      for(size_t j:cell){if(seen[j]==i)continue;seen[j]=i;
        if(++result.comparisons>500000){result.limited=true;return result;}
        if(a.context==items[j].context){
          // A container can change depth/scissor between its border pieces.
          // These constrain GPU batching, not whether the pieces move together.
          // Uneven-edge tiles must be consecutive submissions of one strip;
          // a later mask must not recruit earlier card/text geometry through
          // incidental partial-edge contacts elsewhere in the menu.
          if(same_plane(a,items[j])&&background_neighbors(a.box,items[j].box)&&
             (complete_tile_edge(a.box,items[j].box)||i==j+1)){tiles.join(i,j);tileEdges.emplace_back(i,j);}
          if(a.texture==items[j].texture&&((std::fabs(a.depth-items[j].depth)<=0.001f&&adjacent(a.box,items[j].box))||
             (a.texture&&same_plane(a,items[j])&&text_line_neighbors(a.box,items[j].box))))regularEdges.emplace_back(i,j);
          // Japanese lines take their glyphs from several font textures (play_1108_025711.q1 Browse Card: 807BE300 and
          // 807C6320 alternate in one line): font glyphs side by side on one plane and baseline are one line whatever
          // their textures; split by texture, the line's right half went Right.
          else if(a.font&&items[j].font&&a.texture&&items[j].texture&&same_plane(a,items[j])&&
                  (adjacent(a.box,items[j].box)||text_line_neighbors(a.box,items[j].box)))regularEdges.emplace_back(i,j);
          else if(a.clip==items[j].clip&&caret_neighbors(a,items[j])){
            regularEdges.emplace_back(i,j);caretDecoration[i]=!a.texture;caretDecoration[j]=!items[j].texture;
          }
        }
      }cell.push_back(i);
    }
  }
  // Mixed-texture tiles may form a background, but never a regular container.
  auto groups_of=[&](Sets& sets,std::vector<size_t>& membership){
    std::unordered_map<size_t,size_t> ids;std::vector<Group> groups;
    for(size_t i=0;i<n;i++){
      const bool decoration=&sets==&regular&&caretDecoration[i];
      size_t r=sets.root(i);auto [it,added]=ids.emplace(r,groups.size());membership[i]=it->second;
      if(added)groups.push_back({items[i].box,decoration?Rect{}:items[i].box,items[i].box,items[i].context,items[i].depth,i,area(items[i].box)});
      else {auto& g=groups[it->second];g.box=combine(g.box,items[i].box);
        if(!decoration)g.layoutBox=area(g.layoutBox)>0?attachment_bounds(g.layoutBox,items[i].box):items[i].box;
        g.core={std::max(g.core.x0,items[i].box.x0),std::max(g.core.y0,items[i].box.y0),std::min(g.core.x1,items[i].box.x1),std::min(g.core.y1,items[i].box.y1)};
        g.last=i;g.covered+=area(items[i].box);}
    }
    for(auto& g:groups)if(area(g.layoutBox)<=0)g.layoutBox=g.box;
    return groups;
  };
  std::vector<size_t> tileId(n),groupId(n);auto backgrounds=groups_of(tiles,tileId);
  auto screen_span=[](Rect r){return (r.x0<=1&&r.x1>=639)||(r.y0<=1&&r.y1>=479)||
                                   (width(r)>=640*0.99f&&height(r)>=480*0.99f);};
  for(auto& g:backgrounds){
    // A strip can have a ragged far edge and still cover the complete screen
    // along its tiling axis. Require a substantial common band and aligned
    // outer edge; sparse chains of decorations must not qualify.
    const bool row=g.box.x0<=1&&g.box.x1>=639&&height(g.core)>=0.5f*height(g.box)&&
                   (g.core.y0-g.box.y0<=0.75f||g.box.y1-g.core.y1<=0.75f);
    const bool column=g.box.y0<=1&&g.box.y1>=479&&width(g.core)>=0.5f*width(g.box)&&
                      (g.core.x0-g.box.x0<=0.75f||g.box.x1-g.core.x1<=0.75f);
    g.background=screen_span(g.box)&&(g.covered>=area(g.box)*0.98f||row||column);
  }
  // Inherit only after the larger tile has been independently proven to be
  // background. Do not let nested details inflate coverage or recruit UI into
  // background recognition. Retain an edge so both use the same visibility wall.
  std::vector<bool> provenBackground(n);for(size_t i=0;i<n;i++)provenBackground[i]=backgrounds[tileId[i]].background;
  for(size_t i=1;i<n;i++)if(provenBackground[i-1]&&tile_detail(items[i-1],items[i])){
    backgrounds[tileId[i]].background=true;tileEdges.emplace_back(i-1,i);
  }
  // Treat a tiled background as one visibility barrier, including its entire
  // row/column span. Split at foreground submissions: repeated render layers
  // at the same depth must not become one barrier with ambiguous ordering.
  Sets walls(n);std::vector<size_t> run(n);size_t serial=0;bool previous=false;
  for(size_t i=0;i<n;i++){
    bool bg=backgrounds[tileId[i]].background;
    if(bg&&!previous)++serial;run[i]=serial;previous=bg;
  }
  for(auto [a,b]:tileEdges)if(run[a]==run[b]&&backgrounds[tileId[a]].background&&backgrounds[tileId[b]].background)walls.join(a,b);
  std::vector<Element> barriers;std::vector<size_t> barrierIndex;
  std::vector<std::vector<Rect>> barrierTiles;
  std::unordered_map<size_t,size_t> wallIds;
  for(size_t i=0;i<n;i++)if(backgrounds[tileId[i]].background){
    auto [it,added]=wallIds.emplace(walls.root(i),barriers.size());
    if(added){barriers.push_back(items[i]);barrierIndex.push_back(i);barrierTiles.push_back({items[i].box});}
    else {barriers[it->second].box=combine(barriers[it->second].box,items[i].box);barrierIndex[it->second]=i;barrierTiles[it->second].push_back(items[i].box);}
  }
  std::vector<Visibility> visibility(n);
  size_t foreground=0;for(size_t i=0;i<n;i++)foreground+=!backgrounds[tileId[i]].background;
  if(!barriers.empty()&&foreground>2000000/barriers.size()){result.limited=true;return result;}
  for(size_t i=0;i<n;i++)if(!backgrounds[tileId[i]].background&&!barriers.empty()){
    auto& v=visibility[i];v.before.resize((barriers.size()+63)/64);v.after.resize(v.before.size());
    for(size_t b=0;b<barriers.size();b++){
      const size_t k=barrierIndex[b];const auto& wall=barriers[b];
      if(items[i].context!=wall.context||overlap_area(items[i].box,wall.box)<=0)continue;
      // A ragged strip does not cover the empty corners of its bounding box.
      bool covered=false;
      for(Rect tile:barrierTiles[b]){
        if(++result.comparisons>2000000){result.limited=true;return result;}
        if(overlap_area(items[i].box,tile)>0){covered=true;break;}
      }
      if(!covered)continue;
      const bool depth=items[i].depthOrdered&&wall.depthOrdered&&std::fabs(items[i].depth-wall.depth)>0.00001f;
      const bool front=depth?items[i].depth<wall.depth:i>k;
      (front?v.after:v.before)[b/64]|=uint64_t(1)<<(b%64);
    }
  }
  // Reusing an atlas for a background stripe and card frames must not make
  // foreground pieces background when the animated stripe touches them.
  for(auto [a,b]:regularEdges)if(backgrounds[tileId[a]].background==backgrounds[tileId[b]].background){
    a=regular.root(a);b=regular.root(b);
    if(visibility[a].compatible(visibility[b])){visibility[a].absorb(visibility[b]);regular.join(a,b);}
  }
  auto groups=groups_of(regular,groupId);
  std::vector<Visibility> groupVisibility(groups.size());
  for(size_t i=0;i<n;i++)groupVisibility[groupId[i]]=visibility[regular.root(i)];
  for(size_t i=0;i<n;i++)if(backgrounds[tileId[i]].background)groups[groupId[i]].background=true;
  result.groups=groups.size();for(const auto& g:backgrounds)result.backgrounds+=g.background;
  // Fifty percent of either bounding box is enough to join. Revisit enlarged
  // boxes until stable: a new master may overlap another group that neither
  // original member overlapped. Backgrounds never absorb foreground UI.
  const size_t count=groups.size();Sets containers(count);
  // Separate windows stay separate. A framed window is one same-texture group with a tile in each corner of its box
  // (a 9-slice frame). Every other group belongs to the nearest frame behind it whose box holds it. Two windows
  // on different planes, neither inside the other, never join by overlap, even when they reuse the same atlas. The lobby duel-table
  // status window (frame 80833820, lower right) scales past the screen edges while it closes, and the Start menu
  // (frame 80853860) opening over it joined it and went Right, then Stretch, for those frames (recording dueltable_issue).
  // A closing frame can span the screen and become a background. Still assign its text to that window:
  // Serial Number closing over Options (play_1114_155536.q2) must not let that text stretch the other frame.
  std::vector<int> window(count,-1);std::vector<Rect> frameBox(count);
  {
    std::vector<std::vector<size_t>> members(count);
    for(size_t i=0;i<n;i++)members[groupId[i]].push_back(i);
    auto near=[](float a,float b){return std::fabs(a-b)<=.75f;};
    for(size_t g=0;g<count;g++){
      // 48, not 64 (2026-11-19): the battle counter's Min/Max roll lists are 50-wide 2x5 frames; unrecognized,
      // their highlighted first row joined the Setup panel it overlaps and went Right (play_1119_023810.q5).
      // Frames of small tiles (each at most 34x34, as in every Battle Rules option popup) also count from four
      // pieces and 24 wide: Character HP is a 32-wide 2x5 frame, Dialogue a 41-wide 2x2 one
      // (play_1119_115902.q1/q2). Large-tile blocks keep the 8-piece/48-wide minimum.
      const auto& m=members[g];
      const bool smallTiles=m.size()>=4&&std::all_of(m.begin(),m.end(),[&](size_t k){return width(items[k].box)<=34.f&&height(items[k].box)<=34.f;});
      if(m.size()<(smallTiles?4u:8u)||m.size()>256||!items[m[0]].texture||width(groups[g].box)<(smallTiles?24.f:48.f))continue;
      // 9-slice tiles meet at seams; overlapping cells (a card's 3x3 cost pips, play_1030 battle_ui c13) are no frame
      bool overlapping=false;
      for(size_t a=0;a<m.size()&&!overlapping;a++)for(size_t b=a+1;b<m.size();b++)
        if(overlap_area(items[m[a]].box,items[m[b]].box)>1){overlapping=true;break;}
      if(overlapping)continue;
      // corner tiles span neither the whole width nor the whole height: at least two rows and two columns (a line of
      // glyphs or a single strip of tiles is no frame)
      bool same=true,c[4]{};const Rect b=groups[g].box;
      for(size_t i:m){const Rect r=items[i].box;same&=items[i].texture==items[m[0]].texture&&!items[i].font;
        if(near(r.x0,b.x0)&&near(r.x1,b.x1))continue;
        if(near(r.y0,b.y0)&&near(r.y1,b.y1))continue;
        c[0]|=near(r.x0,b.x0)&&near(r.y0,b.y0);c[1]|=near(r.x1,b.x1)&&near(r.y0,b.y0);
        c[2]|=near(r.x0,b.x0)&&near(r.y1,b.y1);c[3]|=near(r.x1,b.x1)&&near(r.y1,b.y1);}
      // A screen-spanning tiled canvas can also have four corners. Only recognize it as a frame with
      // at least three rows and columns, as in a 9-slice window, rather than a two-row scenery strip.
      if(groups[g].background){
        std::vector<float> xs,ys;
        for(size_t i:m){const Rect r=items[i].box;
          if(std::none_of(xs.begin(),xs.end(),[&](float x){return near(x,r.x0);}))xs.push_back(r.x0);
          if(std::none_of(ys.begin(),ys.end(),[&](float y){return near(y,r.y0);}))ys.push_back(r.y0);}
        same&=xs.size()>=3&&ys.size()>=3;
      }
      if(same&&c[0]&&c[1]&&c[2]&&c[3]){window[g]=int(g);frameBox[g]=b;}
    }
    auto inside=[](Rect child,Rect parent){return child.x0>=parent.x0-.75f&&child.y0>=parent.y0-.75f&&child.x1<=parent.x1+.75f&&child.y1<=parent.y1+.75f;};
    for(size_t g=0;g<count;g++)if(window[g]<0&&!groups[g].background){
      int best=-1;
      for(size_t f=0;f<count;f++)if(window[f]==int(f)&&groups[f].context==groups[g].context&&
        groups[g].depth<=groups[f].depth+.001f&&inside(groups[g].box,frameBox[f])&&
        (best<0||groups[f].depth<groups[best].depth||(groups[f].depth==groups[best].depth&&area(frameBox[f])<area(frameBox[best]))))best=int(f);
      window[g]=best;
    }
  }
  auto separate_windows=[&](size_t i,size_t j){
    const int a=window[i],b=window[j];
    if(a<0||b<0||a==b||std::fabs(groups[a].depth-groups[b].depth)<=.001f)return false;
    const Rect x=frameBox[a],y=frameBox[b];
    auto inside=[](Rect child,Rect parent){return child.x0>=parent.x0-.75f&&child.y0>=parent.y0-.75f&&child.x1<=parent.x1+.75f&&child.y1<=parent.y1+.75f;};
    return !inside(x,y)&&!inside(y,x);
  };
  // Same-sheet overlay strips (2026-11-19): a thin non-font strip cut from the same texture as a thin bar (both at most
  // 32 high), on the bar's exact plane, overlapping at least half the narrower width and a quarter of the lower height,
  // moves with that bar. The File Select / confirmation help ticker slides along the Left help bar but overlaps it by
  // only 4-6 of its 15 rows; alone it went Center once its centre passed x 213, and only in passes without the backdrop
  // tiles (play_1119_023810.q2). Taller same-sheet groups (menus, sprites, windows) keep the 50% rule.
  std::vector<uint32_t> groupTex(count,0);
  {
    std::vector<char> seenTex(count,0);
    for(size_t i=0;i<n;i++){const size_t g=groupId[i];const uint32_t t=items[i].font?0u:items[i].texture;
      if(!seenTex[g]){seenTex[g]=1;groupTex[g]=t;}else if(groupTex[g]!=t)groupTex[g]=0;}
  }
  auto overlay_strip=[&](size_t i,size_t j){
    if(!groupTex[i]||groupTex[i]!=groupTex[j]||std::fabs(groups[i].depth-groups[j].depth)>0.00001f)return false;
    const Rect a=groups[i].box,b=groups[j].box;
    if(height(a)>32.f||height(b)>32.f)return false;
    const float ox=std::min(a.x1,b.x1)-std::max(a.x0,b.x0),oy=std::min(a.y1,b.y1)-std::max(a.y0,b.y0);
    return ox>0&&oy>0&&ox>=std::min(width(a),width(b))*0.5f&&oy>=std::min(height(a),height(b))/4;
  };
  // Contested containment (2026-11-19): when a group lies wholly inside one group's box but also overlaps, by more than
  // half, another group that does not hold it, it belongs to the smallest group that holds it. Order-dependent overlap
  // joins otherwise gave the highlighted first row of a Battle Rules option popup to the Setup panel it overlaps (Right)
  // whenever the popup frame was not recognized as a 9-slice window - always with merged UI draws (unlock_fps 0), where
  // a popup frame is a few overlapping full-width pieces (play_1119_023810.q5, play_1119_115902.q1/q2).
  // Uncontested containment is left to the generic loop below.
  {
    auto inside=[](Rect child,Rect parent){return child.x0>=parent.x0-.75f&&child.y0>=parent.y0-.75f&&child.x1<=parent.x1+.75f&&child.y1<=parent.y1+.75f;};
    auto cellOf=[](float v){return std::clamp(int(std::floor(v/64)),-16,32);};
    std::unordered_map<int64_t,std::vector<size_t>> cells;
    for(size_t f=0;f<count;f++)if(!groups[f].background&&area(groups[f].box)>0){
      const Rect b=groups[f].box;
      const int x0=cellOf(b.x0),x1=cellOf(b.x1),y0=cellOf(b.y0),y1=cellOf(b.y1);
      for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++)cells[(int64_t(y+16)<<32)|uint32_t(x+16)].push_back(f);
    }
    std::vector<std::pair<size_t,size_t>> moves;
    for(size_t j=0;j<count;j++)if(!groups[j].background){
      const Rect c=groups[j].box;
      // every group touching j touches one of the cells j covers
      std::vector<size_t> near;
      const int x0=cellOf(c.x0),x1=cellOf(c.x1),y0=cellOf(c.y0),y1=cellOf(c.y1);
      if(int64_t(x1-x0+1)*(y1-y0+1)>64)continue;
      for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++)
        if(const auto it=cells.find((int64_t(y+16)<<32)|uint32_t(x+16));it!=cells.end())near.insert(near.end(),it->second.begin(),it->second.end());
      std::sort(near.begin(),near.end());near.erase(std::unique(near.begin(),near.end()),near.end());
      size_t best=count;bool contested=false;
      std::vector<size_t> panels;   // single-texture groups holding j
      for(size_t f:near){
        if(f==j||groups[f].context!=groups[j].context||!groupVisibility[f].compatible(groupVisibility[j]))continue;
        if(++result.comparisons>2000000){result.limited=true;result.anchors.assign(n,Center);return result;}
        if(area(groups[f].box)<=area(c)||!inside(c,groups[f].box)||separate_windows(f,j))continue;
        if(best==count||area(groups[f].box)<area(groups[best].box))best=f;
        if(groupTex[f])panels.push_back(f);
      }
      // Contested only when a panel holding j is a popup in front of a larger panel (at least 1.25x its area) of the same
      // skin that overlaps j by more than half without holding it (a popup over its parent panel).
      for(size_t f:panels)for(size_t k:near){
        if(contested)break;
        if(k==j||k==f||groups[k].context!=groups[j].context||groups[k].background||inside(c,groups[k].box))continue;
        if(groupTex[k]==groupTex[f]&&groups[f].depth<groups[k].depth-0.001f&&area(groups[k].box)>=1.25f*area(groups[f].box)&&
           mostly_overlaps(groups[k].box,c))contested=true;
      }
      if(best!=count&&contested)moves.emplace_back(best,j);
    }
    // smallest children first, so nested popups settle inside out
    std::stable_sort(moves.begin(),moves.end(),[&](auto a,auto b){return area(groups[a.second].box)<area(groups[b.second].box);});
    for(auto [f,j]:moves){
      const size_t rf=containers.root(f),rj=containers.root(j);
      if(rf==rj)continue;
      containers.join(rf,rj);
      if(window[rf]<0)window[rf]=window[rj];
      groups[rf].box=combine(groups[rf].box,groups[rj].box);
      groups[rf].layoutBox=attachment_bounds(groups[rf].layoutBox,groups[rj].layoutBox);
      groupVisibility[rf].absorb(groupVisibility[rj]);
    }
  }
  std::vector<char> deckGroup(count,0);   // the group holds a deck-editor draw (see the screen-wide strip test below)
  for(size_t i=0;i<n;i++)if(items[i].deckEditor)deckGroup[containers.root(groupId[i])]=1;
  bool changed;
  do{
    changed=false;
    for(size_t i=0;i<count;i++)if(containers.root(i)==i&&!groups[i].background)
      for(size_t j=i+1;j<count;j++)if(containers.root(j)==j&&!groups[j].background){
        if(++result.comparisons>2000000){result.limited=true;result.anchors.assign(n,Center);return result;}
        if(groups[i].context!=groups[j].context||!groupVisibility[i].compatible(groupVisibility[j]))continue;
        const bool strip=!mostly_overlaps(groups[i].box,groups[j].box);
        if(strip&&!overlay_strip(i,j))continue;
        if(separate_windows(i,j))continue;
        // A framed window (or its contents) joins a group outside every window only if that group lies inside the frame
        // (2026-11-23): the disconnect message window of play_1123_113254.q1 holds its text, which also overlaps the large
        // battle card reaching far above the window; through it the window joined the card, the hand and the centre
        // banner and went Center whenever the card's page arrows showed (it reaches 113 units above the frame). The frame
        // keeps a margin of one 32-unit tile (2026-11-24): a menu's "Select" tab sits 13 units above its frame
        // (play_1124_055009.q1) and, kept apart, went Left with the other menu's tab.
        if((window[i]>=0)!=(window[j]>=0)){
          const int w=window[i]>=0?window[i]:window[j];const size_t other=window[i]>=0?j:i;
          const Rect f=frameBox[w],o=groups[other].box;
          if(o.x0<f.x0-32.75f||o.y0<f.y0-32.75f||o.x1>f.x1+32.75f||o.y1>f.y1+32.75f)continue;
        }
        // A screen-wide deck-editor strip (Stretch by its width) takes only what lies inside it (2026-11-21). The deck
        // editor's scrolling band (E001DB07, 648 wide, 68 high, moving up and down) passes under the DECK EDIT title
        // (9,44) and, wherever it covered more than half of the title, pulled it to Stretch for a pass every few
        // seconds (play_1121_073720.q3). Limited to deck-editor draws: other screens build whole Stretch layouts from
        // partly overlapping full-width bands (temp/hp_anchor_1113 dumps).
        if(!strip&&std::fabs(groups[i].depth-groups[j].depth)<=.001f){   // one plane: a banner sweeping over in front still joins
          const bool wi=width(groups[i].box)>=640*0.99f&&deckGroup[i],wj=width(groups[j].box)>=640*0.99f&&deckGroup[j];
          if(wi!=wj){
            const Rect s=groups[wi?i:j].box,o=groups[wi?j:i].box;
            if(o.y0<s.y0-.75f||o.y1>s.y1+.75f)continue;
          }
        }
        containers.join(i,j); // retain i as the aggregate owner
        if(window[i]<0)window[i]=window[j];
        groups[i].box=combine(groups[i].box,groups[j].box);
        // an overlay strip takes the bar's reference box; it never widens it
        if(strip){if(area(groups[j].layoutBox)>area(groups[i].layoutBox))groups[i].layoutBox=groups[j].layoutBox;}
        else groups[i].layoutBox=attachment_bounds(groups[i].layoutBox,groups[j].layoutBox);
        groupVisibility[i].absorb(groupVisibility[j]);deckGroup[i]|=deckGroup[j];changed=true;
      }
  }while(changed);
  // Docked auxiliary windows can touch an owner without changing its anchor
  // reference. Assemble each panel first, then retain the larger panel's
  // layout bounds instead of centering the combined width when a popup opens.
  for(size_t i=0;i<count;i++)if(containers.root(i)==i&&!groups[i].background)
    for(size_t j=i+1;j<count;j++)if(containers.root(j)==j&&!groups[j].background){
      auto& a=groups[i];auto& b=groups[j];
      if(a.context!=b.context||std::fabs(a.depth-b.depth)<=0.001f||
         !groupVisibility[i].compatible(groupVisibility[j]))continue;
      Rect x=a.layoutBox,y=b.layoutBox;
      if(std::min(width(x),width(y))<64||std::min(height(x),height(y))<48||
         std::fabs(x.y0-y.y0)>0.75f||std::fabs(x.y1-y.y1)>0.75f||
         (std::fabs(x.x1-y.x0)>0.75f&&std::fabs(y.x1-x.x0)>0.75f))continue;
      if(area(y)>area(x)){a.layoutBox=y;a.depth=b.depth;}
      a.box=combine(a.box,b.box);groupVisibility[i].absorb(groupVisibility[j]);containers.join(i,j);
    }
  auto root=[&](size_t i){return containers.root(i);};
  // Battle status panels are not menu entries: the red stat panel (9,260) and the blue combat panel (206,67) are both
  // 142x53, and as one "menu" their union (centre x 178) pulled the blue panel Left (play_1111_005409.q1).
  std::vector<bool> statusPanel(count,false);
  for(size_t i=0;i<n;i++)if(items[i].statPanel||items[i].combatPanel)statusPanel[root(groupId[i])]=true;
  // Similar top-level menu containers become one master before anchoring.
  Sets menus(count);std::vector<bool> used(count,false);
  for(size_t i=0;i<count;i++)if(root(i)==i&&!groups[i].background&&!used[i]&&!statusPanel[i]){
    std::vector<size_t> similar;size_t left=0,right=0;
    Visibility clusterVisibility=groupVisibility[i];
    for(size_t j=i;j<count;j++)if(root(j)==j&&!groups[j].background&&!used[j]&&!statusPanel[j]&&groups[j].context==groups[i].context&&
      clusterVisibility.compatible(groupVisibility[j])&&
      std::fabs(width(groups[j].layoutBox)-width(groups[i].layoutBox))<=0.5f&&std::fabs(height(groups[j].layoutBox)-height(groups[i].layoutBox))<=0.5f){
      similar.push_back(j);clusterVisibility.absorb(groupVisibility[j]);
      float cx=(groups[j].box.x0+groups[j].box.x1)/2;left+=cx<320;right+=cx>320;
    }
    for(size_t j:similar)used[j]=true;
    if(similar.size()>=2&&std::max(left,right)*4>=similar.size()*3)for(size_t j:similar)
      if(groupVisibility[i].compatible(groupVisibility[j])){groupVisibility[i].absorb(groupVisibility[j]);menus.join(i,j);}
  }
  std::vector<Rect> master;for(const auto& g:groups)master.push_back(g.layoutBox);
  for(size_t i=0;i<count;i++)if(root(i)==i)master[menus.root(i)]=combine(master[menus.root(i)],groups[i].layoutBox);
  result.groups=0;
  for(size_t i=0;i<count;i++)if(root(i)==i&&menus.root(i)==i)result.groups++;
  for(size_t i=0;i<n;i++){
    size_t g=groupId[i];if(groups[g].background){result.anchors[i]=Stretch;continue;}
    g=menus.root(root(g));Rect box=master[g];float cx=(box.x0+box.x1)/2;
    result.anchors[i]=width(box)>=640*0.99f?Stretch:cx<640*0.33f?Left:cx>640*0.67f?Right:Center;
  }
  center_deck_editor_grid(items,result);anchor_deck_editor_controls(items,result);stretch_deck_animated_tiles(items,result);anchor_deck_character_picker(items,result);center_map_footer_controls(items,result);anchor_deck_cell_overlays(items,result);return result;
}
} // namespace aurora::gx::ui_layout
