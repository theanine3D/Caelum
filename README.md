<div align="center">
  <img alt="logo_caelum_small" src="https://github.com/user-attachments/assets/39d73476-3c5c-41fc-99b1-12d5d87a6124"/>
</div>

# Caelum

Caelum is an unofficial native PC port of **Phantasy Star Online Episode III: C.A.R.D. Revolution** (GameCube), built by static
recompilation. The game's machine code is translated to C, then replaced step by step with readable hand-written code.
Rendering goes through a patched copy of [Aurora](https://github.com/encounter/aurora). Currently, Windows and Linux are both supported.

**No game files are included. You need your own disc image of the game.** All 3 regional versions (PAL, USA, Japan) of the game will work.

To create your own mods for Caelum, check out the [Caelum Modkit](https://github.com/theanine3D/Caelum-Modkit).

Need help with the game? Or looking for a place to share your Caelum modding projects? Join the Caelum community on [Discord](https://discord.gg/j58wXpf2Ru)!

## Features
You can watch the [release trailer](https://www.youtube.com/watch?v=a3FmbNO5Uq8) to see some of these features in action:
- Plays all three releases of the game from the player's own disc, built once on the player's PC
- Widescreen with per-element UI anchoring, or the original 4:3
- Framerate unlock (60, 120, 144 fps or unlimited) with frame interpolation (the game itself runs at 30 ticks per second)
- Vulkan, Direct3D 12, Direct3D 11 or a software renderer; adjustable internal resolution; anti-aliasing (MSAA, FXAA,
  SMAA)
- Modern lighting options: per-pixel lighting, ambient occlusion, contact and sun shadows, bounce light, HDR rendering
  with Filmic / AgX tonemapping, bloom and depth of field
- Mod support: modpacks, texture packs, the Caelum Modkit, Mod Testing mode and server-provided packs
- Voice chat in online games (peer-to-peer, push-to-talk; needs a [server](https://www.github.com/theanine3d/teaserv) that supports it)
- Gameplay options: faster computer opponents, skip the opening, your own character in online battles, and more
- Two local controller ports with rebindable keyboard and gamepad input, four saved controller profiles
- Very easy to set a private server's address to connect to - right within the launcher. No complicated network settings to change.
- Launcher in English, Spanish, German, French and Japanese; automatic updates
- Windows and Linux (x86-64, experimental arm64); portable: everything stays in its folder


## Playing

1. Start `Caelum.exe` (the launcher).
2. On first launch, choose your disc image. Formats: `.iso .gcm .wbfs .rvz .wia .ciso .gcz .nfs .tgc`.
   Any of the three releases of Episode III works: European (`GPSP8P`), North American (`GPSE8P`) or Japanese
   (`GPSJ8P`). There is nothing to extract or dump: Caelum reads everything directly from the image.
3. Press **Start Game**. The first time, Caelum builds the game from your disc ("Building the game from your disc"):
   it checks the disc, translates the game's code to C, connects the readable code, compiles `CaelumGame.exe` with the
   bundled compiler and runs a short self-check. This takes a few minutes and happens once; after an update only the
   changed parts are rebuilt. Then the game starts.

Or install it from [RecompLauncher](https://recomplauncher.com), which sets it up from your disc.

The disc is remembered. To use another one, press **Change Disc Image** in the launcher; the built game plays all three
regions, so switching discs needs no rebuild. What the region changes:

| Disc | In-game languages |
|---|---|
| European | Japanese, English, German, French, Spanish |
| North American | English, Japanese |
| Japanese | Japanese (the in-game language option is hidden) |

All regions play the same game rules and share online lobbies.

### Launcher

| Button | What it does |
|---|---|
| Start Game | Builds the game if needed (first start, after an update, or when **Rebuild the game at the next start** is set in Options > Misc), then starts it |
| Servers | Set a private server address to connect to - or pick from saved favorites |
| Mods | Install, enable and test modpacks (see [Mods](#mods)) |
| Options | Enhance (graphics enhancements, lighting, gameplay), Video, Audio (including voice chat) and Misc settings |
| Controller Setup | Separate bindings and devices for players 1 and 2; **Saved Profiles...** keeps four profiles |
| Quit | Closes the launcher |
| Language (EN) | Launcher language: English, Spanish, German, French, Japanese (the first start follows the system language) |
| Change Disc Image | Picks another disc image; an unusable image is refused and the old one kept |
| Get Source Code | Opens the source repository |
| Update | Shown when a newer release exists: downloads it, checks it and installs it after the launcher closes |

### Keys

| Key | What it does |
|---|---|
| Esc, or the gamepad Guide button | In-game menu (return to game, options, controls, reset, quit). Remappable: **In-game Menu** in Controller Setup (for example when Steam's overlay takes the Guide button) |
| Alt+Enter | Switch between windowed and borderless fullscreen |

### Files next to the exe

Caelum is portable: it writes nothing outside of its own folder.

| Path | What it holds |
|---|---|
| `Caelum.exe` | The launcher |
| `CaelumGame.exe`, `CaelumGame.build.json` | The game built from your disc, and its build stamp |
| `caelum.ini` | All settings; edit only while the game is closed |
| `saves/card_a`, `saves/card_b` | Memory cards in slots A and B (`saves/mod_testing/` for Mod Testing mode) |
| `mods/` | Modpack ZIPs and their enable state |
| `launcher/` | Launcher artwork and layout, see [launcher/README.md](https://github.com/theanine3D/Caelum/blob/main/caelum/launcher/README.md) |
| `builder/` | The builder: its own Python, tools, compiler and release information |
| `build/` | The builder's work folder (generated code and objects, a few hundred MB) |
| `cache/`, `user/` | GPU pipeline cache; controller mappings and key bindings |
| `snapshots/`, `dump/` | Snapshots; textures written by **Dump Textures** |
| `licenses/`, `COPYING.txt` | Licence texts |
| `caelum*.log` | Logs |

### Linux

There are two Linux downloads: `caelum-<version>-linux-x86_64.tar.xz` for ordinary PCs and
`caelum-<version>-linux-arm64.tar.xz` for 64-bit ARM machines. Both need glibc 2.35 or newer (Ubuntu 22.04, Debian 12,
Fedora 36 or later) and a Vulkan driver (Mesa on most systems). Without a working GPU driver Caelum falls back to Mesa's
software renderer (lavapipe), which runs, but slowly.

1. Unpack into a folder on a Linux file system (ext4, btrfs, ...), for example with `tar -xf <file>.tar.xz`. Do not
   unpack onto a Windows/FAT/exFAT drive: the bundled compiler has file names that differ only in upper/lower case.
2. Run `./Caelum`. The first start builds the game from your disc with the bundled compiler: a few minutes on a
   desktop PC, much longer on a small ARM board. Later starts and updates are quick.

**arm64 is experimental.** It passes the same checks as x86-64 (identical game results, the builder's self-check, the
full build-and-play path), but only under emulation - it has not been tested on real ARM hardware yet. GPU drivers,
gamepads, audio devices and the frame rate are unverified. Expected drivers: Raspberry Pi 4/5 (Mesa V3DV), Mali
(Mesa PanVK), Adreno (Mesa Turnip), Apple silicon under Asahi Linux (Honeykrisp); use a recent Mesa. On Raspberry Pi
and other low-power GPUs, "Auto" internal resolution renders at 1x (640x480) - pick a higher one in Options > Video if
your device keeps up. Reports from real devices are welcome.

## Mods

Caelum loads modpacks: single ZIP files that replace game files, add textures or change card data. Creating them is
easiest with the **[Caelum Modkit](https://github.com/theanine3D/Caelum-Modkit)** (a separate application for Windows and Linux): open your own disc, make your
changes (models, scenes, textures, audio, text, cards, quests) and press **Build Modpack**.

### Mod installation

- Open **Mods** in the launcher and press **Install New...** to copy a modpack ZIP into the `mods/` folder (or drop
  the ZIP there yourself). Installing does not enable it: press **Enable** on its row.
- A pack that fails the checks is shown as **Invalid** and cannot be enabled; a pack made for another region than
  your disc is disabled for that disc. Two packs that replace the same file cannot both be enabled ("conflicts with
  ..."); card data files are merged, so card packs only conflict when they change the same card.
- Changes to an installed ZIP take effect at the next start. Enable states are kept beside the ZIPs
  (`<pack>.zip.enabled`).
- **Testing...** starts Mod Testing mode: a throwaway copy of the memory cards, no network, and every card in the
  collection for offline story mode - for trying a pack without touching your saves.

### Modpack format

A modpack is an ordinary ZIP (no ZIP64, encryption or symbolic links; at most 1 GiB compressed) with a `mod.txt` in
its root:

```
name=Better Lobby Music
author=Someone
version=1.0
website=https://example.com
region=any
```

`name`, `author` and `version` are required; `website` (shown as a link) and `region` (`any`, `pal`, `usa`, `japan`)
are optional. Files outside `texturepack/` replace the disc file with the same name, whatever folder they are in
(for example `music/kenkyu_c.adx`). Archives such as `.afs` or `.gvm` are replaced as a whole. Nothing is extracted to
disk; the game reads the files from the ZIP.

Caelum also reads its own data files from packs, for content the original game cannot express: card data and rules
(`caelum_cards.bin`, `caelum_card_alias.txt`, `caelum_card_skin.txt`, `caelum_card_sound.txt`, `caelum_story_chars.txt`,
`caelum_com_decks.txt`, `caelum_sc_weapons.txt`), per-card art (`caelum_cardtex_*.gvm`), lobbies and cities
(`caelum_lobbies.txt`, `caelum_lobby_lights.bin`, `caelum_cities.txt`, `caelum_bookmarks.txt`) and music / the jukebox
(`caelum_music.txt`). The Modkit writes these for you. The full rules are in
[launcher/MODPACKS.md](https://github.com/theanine3D/Caelum/blob/main/caelum/launcher/MODPACKS.md).

### Texture packs

Replacement textures go in the pack's `texturepack/` folder (any subfolders), named with Dolphin's texture hashes, for
example `texturepack/characters/tex1_128x128_00e114eb45398fde_14.png`. PNG and DDS work, including mipmap files.
To dump textures, the Modkit is the easiest, fastest method. Launch the Modkit, load your disc, wait for it to be indexed,
then go into the Files tab and click on **Batch Export** > **Export All Textures** in the top right of the window. This
will dump all textures from the disc in one single operation, cleanly organized by category. 

For manual texture dumping via the ingame "Dump Textures" feature, textures are written to `dump/` under their hashed
names (this slows the game down while on). Note that some textures differ between PAL vs USA vs Japan, and therefore,
texture packs are not automatically universal for all 3 versions..

**Options > Enhance > Higher-Quality Card Thumbnails** (on by default) improves the small card pictures in battle and
the deck editor, without the need for a texture pack.

### Online play

Replaced game files could give an unfair advantage, so they are switched off online: when you go online after mods
were loaded, Caelum asks to restart in a clean online mode (going back offline restarts with your mods). Texture packs
stay active online since they're purely cosmetic. A server can list packs that it requires: Caelum then offers to
download them (Download / Cancel), checks the download and installs it, still disabled until you enable it. Packs
that add new cards keep their players apart from players without them in games and trades; lobbies stay shared. Some
servers ship encrypted server modpacks that only work on that server; they appear under **Server Modpacks** and can
only be removed.

The launcher's own artwork (background, buttons, font) can be replaced too: see [launcher/README.md](https://github.com/theanine3D/Caelum/blob/main/caelum/launcher/README.md).

## Building

Caelum is currently a **partial decomp**. More than 10,000 of the game's player-facing functions (functions that
actually get called during normal gameplay) have been rewritten in a human-readable format already. The remaining functions,
which cover things like leftover Ep1&2 code as well as SDK & vendor code, remain in statically recompiled format pulled
from the player's own copy of the game.

The steps below build the Windows version on Windows. The Windows version can also be built on Linux with a
cross compiler: see [Cross-compiling the Windows version on Linux](#cross-compiling-the-windows-version-on-linux).
Plan for about 15 minutes of build time and 5 GB of disk space. The exe's generated code is about 230 MB of C.

### 1. Install the tools

| Tool | Used for | Notes |
|---|---|---|
| [Visual Studio 2022](https://visualstudio.microsoft.com/) | `pso_gfx.dll` | "Desktop development with C++" workload; includes CMake and Ninja |
| [MinGW-w64](https://www.mingw-w64.org/) GCC | `Caelum.exe`, DolRecomp | Needs `gcc`, `windres`, and `ninja` and `cmake` from any source, all on `PATH` |
| [Python 3](https://www.python.org/) | Helper scripts | |

The first renderer build also needs internet access, because Aurora downloads its dependencies.

Edit `tools/build_gfx.bat` and set `VS` to your Visual Studio folder, for example
`C:\Program Files\Microsoft Visual Studio\2022\Community`.

Run all commands below from the repository root, in Git Bash or a similar shell.

### 2. Get the game's code from your disc

Building needs the game's `boot.dol` from your own disc; it is only an input to the compiler. The readable code uses
the European (PAL, `GPSP8P`) layout. The steps below use a European disc directly. With a North American or Japanese
disc, either let the builder do steps 2 and 3 (`python tools/caelum_builder.py <disc image> <work folder> --exe
<a Caelum.exe or CaelumLauncher.exe>`, the same tool the launcher runs; the exe is used to read the disc; then point CMake at its output with `-DPSO_GEN_DIR_OVERRIDE=<work folder>/generated` and
`-DPSO_LEAVES_DIR_OVERRIDE=<work folder>/leaves`), or convert the DOL to the PAL layout first:
`python tools/builder_text.py --rebuild main.dol caelum/layout_maps/layout_usa.json pso_ep3_extracted/PsoV3.dol` (or
`layout_jpn.json`). The finished exe plays all three regions either way. The checksum below is for a European disc.

In [Dolphin](https://dolphin-emu.org/): right-click the game, **Properties > Filesystem**, right-click the disc, then
**Extract System Data**. Copy the resulting `sys/main.dol` to `pso_ep3_extracted/PsoV3.dol`.

Check that it is the expected file:

```sh
sha256sum pso_ep3_extracted/PsoV3.dol
# 8455bb4d3f9fffbc3e8056976600c5c034ffa9fc99d297284c1e8f27c4e46a03
```

### 3. Translate the code to C

```sh
cmake -S DolRecomp -B DolRecomp/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build DolRecomp/build
DolRecomp/build/dolrecomp.exe --gamecube -j8 pso_ep3_extracted/PsoV3.dol DolRecomp/pso_output
python tools/port_entries.py
python tools/gen_fast_dispatch.py
python tools/generated_checksum.py
# df995912ecebf073e060116b7afb2c8fdd69c18d5493dd60f23440e42e262b3b
```

Do not skip the two Python scripts. `port_entries.py` adds hooks to the generated code, and without them many calls
never reach the readable ports. Run both again whenever you regenerate the code. The last command confirms your translation matches the project's; a different result means a different DOL or recompiler.

### 4. Build the exe

The build folder must be named `build_o1s`, because the staging script looks there. The flags matter too: the generated
code is not safe without `-fno-strict-aliasing -fwrapv`. `-DPSO_ENABLE_DEBUG=ON` includes the developer features; see
[Debug and public builds](#debug-and-public-builds).

```sh
cmake -S caelum -B caelum/build_o1s -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_FLAGS_RELEASE=-O2 -fno-strict-aliasing -fwrapv -DNDEBUG" -DPSO_ENABLE_DEBUG=ON
ninja -C caelum/build_o1s Caelum.exe
```

### 5. Build the renderer

```sh
cmd //c "tools\build_gfx.bat pso_gfx ON"
```

The last word sets `PSO_ENABLE_DEBUG` for the renderer. It is remembered, so plain `tools\build_gfx.bat` keeps the setting.
Build the exe and the renderer with the same setting.

### 6. Assemble and run

```sh
python tools/stage_player.py
```

This fills `caelum/player` (or a folder you name as an argument) and leaves settings and saves alone. Start
`Caelum.exe` from there. Close the game before rebuilding or staging, because a running game locks `pso_gfx.dll`.

After this first build, only repeat steps 4 to 6.

### Common problems

| Symptom | Cause |
|---|---|
| CMake: `no DolRecomp output at ...` | Step 3 has not been run |
| `find_program` cannot find `windres` | MinGW-w64 is not on `PATH` |
| `build_gfx.bat` fails at once | `VS` does not point at your Visual Studio folder |
| Linking `pso_gfx.dll` fails with a permission error | The game is still running |
| The game starts but a ported fix has no effect | `port_entries.py` was not run after generating the code |

### Cross-compiling the Windows version on Linux

Everything Windows needs - `Caelum.exe`, `pso_gfx.dll` and its DLLs, `dolrecomp.exe`, the release's
`CaelumLauncher.exe` and `libcaelum_core.a` - can be built on Linux (x86-64, Ubuntu 22.04 or similar) with a MinGW-w64
cross compiler. Use the same compiler as the Windows build: GCC 14.1, UCRT, posix threads. A cross-built exe
gives exactly the same game results as one built on Windows; Caelum's replay checks confirm this. Visual Studio is not
needed: the renderer is built with the same MinGW compiler.

**1. Tools.** Install `gcc g++ make m4 bison flex texinfo bzip2 xz-utils cmake ninja-build python3 git`. Then build
the cross compiler once (about 15-60 minutes, ~1 GB) from the toolchain source release
`toolchain-sources-gcc-14.1.0-winlibs-r3` (the same GCC, Binutils and mingw-w64 the Windows release ships):

```sh
bash tools/linux_mingw_cross.sh /path/to/toolchain-sources-gcc-14.1.0-winlibs-r3 8    # -> ~/caelum/mingw
```

`CAELUM_MINGW` (environment variable) points the CMake toolchain file at another install folder. A distribution's
`x86_64-w64-mingw32-gcc` on `PATH` is used when that folder does not exist. It must be a UCRT, posix-threads build;
older or msvcrt-based packages, such as Ubuntu 22.04's GCC 10, are not supported.

**2. Game code.** Steps 2 and 3 above work the same on Linux. Build DolRecomp natively (the binary is
`DolRecomp/build/dolrecomp` instead of `dolrecomp.exe`) and run the Python scripts with `python3`.

**3. The exe and the renderer.** Use the same build folder names as on Windows, so `stage_player.py` finds the results.
Run from the repository root:

```sh
TC="$PWD/tools/windows_mingw.cmake"
cmake -S caelum -B caelum/build_o1s -G Ninja -DCMAKE_TOOLCHAIN_FILE="$TC" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_FLAGS_RELEASE=-O2 -fno-strict-aliasing -fwrapv -DNDEBUG" -DPSO_ENABLE_DEBUG=ON
ninja -C caelum/build_o1s Caelum.exe
cmake -S aurora-source -B caelum/build_aurora -G Ninja -DCMAKE_TOOLCHAIN_FILE="$TC" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DAURORA_ENABLE_RMLUI=ON -DAURORA_EXTRA_DIR="$PWD/caelum/gfx" -DPSO_ENABLE_DEBUG=ON -DAURORA_ENABLE_TESTS=OFF -DAURORA_ENABLE_EXAMPLES=OFF
cmake --build caelum/build_aurora --target pso_gfx
python3 tools/stage_player.py
```

Copy `caelum/player` to a Windows PC and start `Caelum.exe`. To build `dolrecomp.exe` for Windows, configure
`DolRecomp` with the same `-DCMAKE_TOOLCHAIN_FILE`. For the release pieces, use `-DPSO_ENABLE_DEBUG=OFF` and build the
targets `caelum_core caelum_launcher`.

Notes:

- Keep the repository path free of spaces. `windres` passes include paths to its preprocessor unquoted.
- One renderer source (`pso_post_tonemap.cpp`, with its 93 MB colour table) needs about 1.5 GB of RAM to compile. Use
  `-j 2` on machines with little memory.
- The MinGW renderer links the prebuilt Dawn, SDL and nod DLLs through their C interfaces. It names zlib
  `libzlib1.dll` instead of `zlib1.dll`. With debug info, `pso_gfx.dll` is about 330 MB; run
  `x86_64-w64-mingw32-strip --strip-debug` on it before sharing.
- The public Windows release is still built on Windows (MSVC renderer, `tools/stage_release.py`).

### Debug and public builds

`PSO_ENABLE_DEBUG` is the one compile option for all developer-only features. It is off unless you turn it on. Public
releases leave it off, in both the exe and the renderer:

```sh
cmake -S caelum -B caelum/build_o1s -DPSO_ENABLE_DEBUG=OFF
cmd //c "tools\build_gfx.bat pso_gfx OFF"
```

With `PSO_ENABLE_DEBUG=ON` the build includes:

- The debug window (**Shift+Esc**) with Inspect, culling and recording tools, plus **Load State** in its Misc tab
- **Tab** to fast-forward (this desyncs online play)
- Save states: **F5** saves one (`-DPSO_SAVESTATE_DIR=<folder>` sets the folder; set it, because the default is a local
  path), and `PSO_RESUME=<file>` starts from one. States only load in the build that made them.
- The **Readable game code (ports)** option in the launcher, and the `PSO_PORT` test switches, to run the generated code
  of already ported functions

With it off, none of these exist in the binary and the readable ports always run. The exe also leaves out the generated
code of functions that have been ported (`tools/strip_ported.py`, PAL builds only). Generated code of functions without a
port is always included.

## Source layout

| Path | What |
|---|---|
| `runtime/` | Exe entry, launcher boot, host hooks, memory card and disc access |
| `core/` | Readable game rules (cards, effects, damage, battle outcome) |
| `port/` | Readable ports of game functions, on by default; debug builds can switch back to generated code in Options. Each is named after the game function it replaces, and game functions are called by name |
| `gfx/` | `pso_gfx.dll` sources: render window, launcher, overlay, anchor rules |
| `launcher/` | Launcher assets |
| `player_extras/` | Extra launch scripts for testing |
| `res/` | Exe icon and version resources |
| `ntsc_src/`, `padscripts/` | Separate NTSC build sources; scripted test input |

## Acknowledgments

- [FuzziqerSoftware](https://github.com/fuzziqersoftware) for Newserv which was essential for online mode testing
- [DolRecomp](https://github.com/ExpansionPak/DolRecomp) for making the static recompile possible
- [Aurora](https://github.com/encounter/aurora) for the PC compatibility layer
- Note: AI assistance was used for this project, for decompilation and reverse engineering of the game's functions.
