# launcher/ - the launcher window's files

Loaded at run time by `pso_gfx.dll` (RmlUi, from Aurora) from the `launcher` folder next to `Caelum.exe`.

| File | What |
|---|---|
| `launcher.rml` | the document: main page (Start Game, Servers, Mods, Options, Controller Setup, Quit) and management pages |
| `launcher.rcss` | styles (RmlUi's CSS dialect) |
| `bg.png`, `btn*.png`, `row*.png` | Fallback background and launcher controls from `tools/make_launcher_assets.py`; replace freely (same names) |
| `logo_cardinal.png` | Main-page header logo (2100x811, drawn at one third of the window width; main page only) |
| `title_background.png` | Generated locally from the selected disc on first use; cached title-screen background |
| `font.ttf` | Noto Sans (SIL OFL, `OFL-NotoSans.txt`); a replacement is registered as family "Caelum" like it; if absent the launcher falls back to Segoe UI / Arial (Windows) or Noto Sans / DejaVu Sans (Linux) |

Element ids the code looks for: `btn-start`, `btn-change-disc`, `btn-options`, `btn-controls`, `btn-quit`, `btn-controls-back`,
`btn-controls-reset`, `btn-options-back`, `btn-opt-res`, `btn-opt-mode`, `opt-dns`, `opt-server`, `options-hint`,
`control-list`, `controls-hint`, `disc-path`, `page-main`, `page-controls`, `page-options`. Card Library (`btn-cards`)
is a `disabled` placeholder. Settings live in `caelum.ini` (see `runtime/pso_config.h`).

Options > "Mute audio when in background" (ini `[audio] mute_in_background=1`, off by default): the host mixer outputs
silence while the game window is not the active one (not focused or minimized); the sounds keep running, so they are
audible again the moment the window is brought back.

Options > "Frame counter" (ini `[video] show_stats=1`, off by default): the fps / frame-time figures in the window title.
Off, the title is just "PSO Episode III (recomp)". Development runs without the launcher still show them
(PSO_SHOW_STATS=0 hides them).

## Short-button artwork

`short-button` is an additive decoration class for compact buttons. It is assigned to all
Options `+`/`-` controls (7vh), server-favorite Use/Edit/Remove buttons (10vh), and the
language selector (7vh). Regular action buttons span 26-44vh; these compact controls are
less than half that width. The 18vh page/player tabs retain their tab decoration.

Assign your shorter images in the four `button.short-button` rules at the **end of
launcher.rcss**: normal; hover/gamepad focus/selected; active (pressed); disabled.
The current filenames are existing-art placeholders so the UI remains usable before
short artwork is supplied. For example, change `image(row.png)` in the normal rule to
`image(btn_short.png)` and put that PNG next to launcher.rcss. Repeat for the other states
using your preferred filenames. A single image can be used in every state if desired.

For a future compact control, add the class alongside its existing functional class,
for example `<button class="obtn short-button">...</button>`. The class does not alter
button sizes, labels, actions or controller navigation. Shared in-game Options uses the
same rules. Stage both the rebuilt renderer DLL (which generates these controls) and
launcher.rcss when installing this change.

## Options page (2026-10-15)

The main page's **Change Disc Image** button sits above the selected-disc label at the lower left.
It uses the host's first-launch file picker and validates the image before updating the label and
`general.disc`. Cancelling or choosing an unreadable image/another game keeps the current selection.
Options and controller saves preserve the replacement. Start Game checks the final disc region before
runtime selection and save handling. Rebuild both the EXE and `pso_gfx.dll` for this feature; a DLL
used with an older host disables the button when no picker callback was registered.

Tabs Video / Audio / Network / Misc; the list of a tab scrolls (mouse wheel). Rows come from one table in `gfx/pso_launcher.cpp`
(`build_opt_table`); every value is an integer under `caelum.ini`:

| tab | option | ini key | status |
|---|---|---|---|
| Video | Graphics backend (Auto / Vulkan / Direct3D 12 / Direct3D 11 / Software) | video.backend | next start; Software = WARP (Windows) / lavapipe (Linux), heavy effects off |
| Video | Enable VSync | video.vsync | live (`aurora_enable_vsync`) |
| Video | Widescreen (default On) | video.widescreen | live |
| Video | Toggle Fullscreen (windowed / borderless) | video.fullscreen | live |
| Video | Window size (windowed) | video.width / video.height | live |
| Video | Unlock framerate (Off (30 fps) / Unlimited (default) / 60 / 120 / 144 fps) | video.unlock_fps | interpolated presentation; the simulation stays at 30 Hz |
| Video | Show FPS (title bar; off = just "ReRoll") | video.show_stats | next frame |
| Video | Internal resolution (Auto, 1x..12x of the GameCube frame buffer; shrunk to the GPU's largest texture size when a wide window would exceed it) | video.internal_scale | live (`VISetFrameBufferScale`) |
| Video | Post-processing: Bloom, Bloom brightness, Depth of field | video.bloom / .bloom_brightness / .dof | placeholders |
| Audio | Master volume (0..100 %) | audio.master_volume | game start (PSO_AUDIO_VOL) |
| Audio | Mute audio when in background | audio.mute_in_background | game start |
| Servers | Server address: an IPv4 address (saved as network.dns, the DNS server the game asks) or a domain name such as a DynDNS name (saved as network.server, looked up at each connection) | network.dns / network.server | game start |
| Misc | Swap Memory Cards A/B | misc.swap_memory_cards | restart required (default off) |
| Misc | Swap Memory Cards A/B | misc.swap_memory_cards | restart required (default off) |
| Controller Setup | Controller Rumble | input.rumble | the game's rumble on the player's gamepad, only while the game window is focused; live in game (default on) |
| Misc | Check for updates at start | update.check | asks the GitHub releases API when the launcher opens; a newer release shows an Update banner (default on) |
| Misc | Rebuild the game at the next start | builder.rebuild | the next Start Game builds every stage again from the disc; turns itself off after a successful build (default off) |
| Network | Recent servers (up to three unique DNS addresses) | network.recent_dns1 / .recent_dns2 / .recent_dns3 | fills DNS field immediately |

Recent servers are ordered newest first. Save and Return remembers the validated
DNS address while retaining the previous addresses; Start Game also records the
current address. Empty/invalid/duplicate entries are omitted, and older INIs seed
the list from their current `network.dns`. Clicking a recent address fills the
field; Save and Return applies it, like typing an address. Rebuild the graphics
DLL and stage it together with the updated launcher.rml/launcher.rcss assets.

The Misc checkbox swaps the default physical folders: checked maps saves/card_b to
logical slot A and saves/card_a to slot B. It changes no files and never remounts
cards during gameplay. The shared in-game Options page saves the pending setting;
restart the game to apply it. Explicit private --card-dir paths and PSO_CARD_B_DIR
remain logical-slot overrides for isolated tests/replays; standard card_a/card_b
launch selectors follow the checkbox when enabled.

The Misc checkbox swaps the default physical folders: checked maps saves/card_b to
logical slot A and saves/card_a to slot B. It changes no files and never remounts
cards during gameplay. The shared in-game Options page saves the pending setting;
restart the game to apply it. Explicit private --card-dir paths and PSO_CARD_B_DIR
remain logical-slot overrides for isolated tests/replays; standard card_a/card_b
launch selectors follow the checkbox when enabled.

## Disc-derived background cache

The launcher first checks `launcher/title_background.png` next to the executable.
If present, it loads that file without opening the disc for background extraction.
If absent, it reads `title_ae.pae` from the selected disc, decompresses its PAE payload,
decodes the five embedded background textures and assembles the original six pieces
into one640x479 PNG, discarding the bottom source row to remove its thin white edge. The image is written completely before publishing the cache file.

PAL, USA and Japan use the same path and produce identical pixels. Changing discs
keeps an existing PNG. You may edit or replace it; the launcher does not overwrite it.
To regenerate, close the launcher, delete this PNG, and reopen with a selected disc.
The shipped `bg.png` is the fallback if extraction or saving fails; this does not
prevent launching the game. Shared in-game Options/Controller Setup reuse an existing
cache and do not extract assets while the game is running.

`tools/stage_player.py` updates shipped launcher assets while retaining this cache,
optional fonts and other additional local files. It ignores a source-tree cached
background, so locally extracted retail pixels are not bundled into a fresh player.

## Controller Setup page

Two columns (since 2026-11-20): on the left the Player 1 / Player 2 tabs and the list of inputs, on the right the
input settings - the Gamepad button, the C-stick camera button, Mouse Sensitivity (- / + in steps of 10%, saved at
once; it used to be in Options > Misc) and a note about 1st Person View. The box is 128vh wide and fits a 4:3 window.
Gamepad Left / Right step between the columns.

The last input, **1st Person View** (player 1 only; default Tab and the gamepad's right stick pressed in), switches
between the usual camera and the character's own eyes wherever the C-stick camera works
(`pso_ep3_first_person_view.md`). ini: `[input] key.FPV`, `pad.FPV`.

Below it, **In-game Menu** (player 1's setting, any gamepad; default Esc and the Guide button) opens and closes the
in-game overlay menu (`pso_overlay.cpp` watch). It can be remapped because the Steam overlay takes the Guide button.
While the menu is open its navigation stays fixed: Esc / B back, Enter / A choose, arrows / D-pad move; the In-game
Menu input closes it again. While binding it, Esc binds Esc (the only way back to the default key besides Reset);
with both its key and button cleared Esc still opens the menu. ini: `[input] key.MENU`, `pad.MENU`.

## Saved input profiles

Controller Setup has a **Saved Profiles...** button in its top-left corner. It opens a window
with four slots, each with Load, Save and Delete. A profile holds both players' keyboard and
gamepad bindings, each player's Gamepad choice and the C-stick camera setting. Saving over a
used slot and deleting a slot ask first; B or Esc leaves the question, then the window. The
slots live in `caelum.ini` as `[profile1]` .. `[profile4]` (`saved`, `player1`, `player2`,
`device1`/`device2` with `.guid`, `.serial`, `.name`, `cstick_camera`). A `playerN` line lists
every input as `NAME=key,pad,axis,sign`, the same values as `[input]` / `[input2]`; an empty
field means the default. Loading a profile whose gamepad is unplugged keeps the choice: the
gamepad is taken as soon as it is connected. The page is the same in the launcher and in the
game.

## Submenu panels and main-screen credit

Options and Controller Setup have a black panel with50% opacity and beveled corners
behind their contents. The panels scale with window height and leave text/buttons
fully opaque. They do not intercept mouse/gamepad interaction. Shared in-game pages
use the same presentation. The main page alone shows "ported by Theanine3D" at the
bottom right, matching the disc-path typography and baseline. Long disc paths are
ellipsized to leave room for the credit.

The bevel is a small vector decorator in gfx/launcher_panel.hpp, registered before
loading launcher.rml. Deploy the renderer DLL together with launcher.rml/launcher.rcss.

## Shadow Quality (2026-10-31)

Enhance > **Shadow Quality** controls dynamic ground shadows for players, opponents,
creatures and NPCs: Default preserves the existing renderer; Medium and High
increase each axis by 2x and 4x. High is the maximum. The retired Very High setting
migrates to High. It applies on the next shadow pass and is
saved as `[video] shadow_quality=0..2`. Internal resolution already scales captures;
these multipliers apply to that existing physical size. GPU texture/memory limits
can reduce the effective level, displayed as `(limited to ...)` beside the choice.
Implementation and validation: `pso_ep3_shadow_quality_plan.md` in the project root.

In both launcher and in-game Options, the In-game Menu gamepad button (default Guide/Home) activates Save and Return.
Left/right shoulders or triggers cycle Enhance, Video, Audio and Misc; each press
moves one tab and wraps at either end. Up/Down loops between the top and bottom
of each tab, including Save and Return / Reset to Defaults / Cancel. Hidden or disabled controls are
skipped. In-game Options has a transparent background over the game; launcher
Options retains its existing background image and opaque body.

**Reset to Defaults**, to the right of Save and Return, restores all settings on
the currently viewed tab, including settings in collapsed panels or disabled
rows. Other tabs keep their values. The reset and any subsequent edits remain
unsaved until **Save and Return**; switching tabs does not save them. **Cancel**
restores the settings from when Options opened, including live previews. This
behavior is shared by launcher and in-game Options.

Cinematic Tonemapping is Off or On (2026-11-11). On tonemaps the 3D scene only; the
2D interface keeps its own colours. It used to offer Everything (UI included) and
3D Only; 3D Only proved free of flicker through the whole game, so Everything was
removed and 3D Only became On. A saved video.tonemap_mode of 2 is read as 1 (On).
Look defaults to Filmic and Contrast Boost to High Contrast.

Cinematic Tonemapping controls: Exposure (default 0.00 stops, -6.00 to +6.00)
multiplies the whole linear-light picture by 2^Exposure before Filmic/AgX and
its contrast look. Gamma (default 1.00, 0.10 to 5.00) applies the Blender-style
1/Gamma exponent to the displayed result; above 1 brightens midtones, below 1
darkens them. Both update live in the shared launcher/in-game Enhance page.
Contrast Boost remains High Contrast by default. All three controls are disabled
and have no rendering effect while Cinematic Tonemapping is Off. Highlight Boost
has been removed; its old saved key is ignored, without converting it into
whole-image Exposure. New INI keys video.tonemap_exposure and video.tonemap_gamma
store hundredths; missing keys use the neutral defaults. PSO_TONEMAP diagnostics
now accept mode,exposure,contrast,gamma (omitted values use neutral defaults).

Tables remain approximations of Blender, with finer shadow sampling and encoded
dark values to support Gamma. Very high Gamma can magnify residual interpolation
errors around AgX's clipped color channels.

ZIP modpacks: see [MODPACKS.md](MODPACKS.md) for installation, metadata, Dolphin textures, online behavior and Teaserv configuration.

In-game menu navigation also follows mouse movement: move up/down for vertical
lists and left/right for grids. Every 24 pixels of movement produces a short
D-pad tap; diagonal movement follows its dominant direction. Tiny movements
and stale queued motion are discarded. The wheel still works as before,
including its middle-button toggle between vertical and horizontal navigation;
mouse movement always uses both axes independently of that toggle. Existing
left-click A/right-click B behavior is retained. Clicking the game picture
captures the mouse for continuous movement without hitting the window edge.
Launcher/overlay/debug UI and an unfocused game do not accumulate mouse
navigation for later delivery to the game.
