"""stage_player.py - assemble a player folder (exe + renderer DLLs + launcher graphics), 2026-10-15.

    python tools/stage_player.py [<out dir>]        default: caelum/player
    python3 tools/stage_player.py --linux [<out dir>]   the native Linux player, default caelum/player_linux
                                                    (see tools/stage_player_linux.py)

Copies Caelum.exe (build_o1s) and, when built, pso_recomp_ntsc.exe (build_ntsc_o1s), pso_gfx.dll and its runtime DLLs (build_aurora/extra) and the launcher folder.
caelum.ini is NOT touched (it is created by the first launch). The folder is the "next to the executable"
location of the settings file, the launcher folder, saves/ and mods/.
Launcher assets are updated in place, preserving the generated title_background.png
and extra local files. Source-tree cached retail backgrounds are never distributed.
"""
import os, shutil, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if '--linux' in sys.argv[1:]:
    sys.argv.remove('--linux')
    import stage_player_linux
    sys.exit(stage_player_linux.main(sys.argv[1] if len(sys.argv) > 1 else None))
out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'caelum', 'player')
os.makedirs(out, exist_ok=True)
exe = os.path.join(ROOT, 'caelum', 'build_o1s', 'Caelum.exe')
ext = os.path.join(ROOT, 'caelum', 'build_aurora', 'extra')
exe_ntsc = os.path.join(ROOT, 'caelum', 'build_ntsc_o1s', 'pso_recomp_ntsc.exe')      # the NTSC-U build (tools/build_ntsc.ps1)
# every DLL of the renderer's output folder: pso_gfx.dll and its runtime DLLs (MSVC: SDL3, nod, dxcompiler, dxil,
# webgpu_dawn, libpng16, zlib1; a MinGW / Linux cross build names zlib libzlib1.dll)
dlls = sorted(os.path.join(ext, n) for n in os.listdir(ext) if n.lower().endswith('.dll')) if os.path.isdir(ext) else []
if not any(os.path.basename(d).lower() == 'pso_gfx.dll' for d in dlls):
    dlls.append(os.path.join(ext, 'pso_gfx.dll'))   # reported as missing below
for src in [exe] + ([exe_ntsc] if os.path.exists(exe_ntsc) else []) + dlls:
    if not os.path.exists(src):
        print('missing', src)
        continue
    try:
        shutil.copy2(src, os.path.join(out, os.path.basename(src)))
    except PermissionError:   # a running game (or a test window) keeps its exe / DLLs locked
        print('NOT STAGED: ' + os.path.basename(src) + ' is in use. Close every Caelum window and run this again.')
        sys.exit(1)
dst = os.path.join(out, 'launcher')
# Overlay shipped assets; preserve the player's disc-derived PNG cache and optional font.
# Never ship a locally extracted retail background from the source assets directory.
shutil.copytree(os.path.join(ROOT, 'caelum', 'launcher'), dst, dirs_exist_ok=True,
                ignore=shutil.ignore_patterns('title_background.png'))
extras = os.path.join(ROOT, 'caelum', 'player_extras')      # launch scripts for development tests (play_card2.bat)
if os.path.isdir(extras):
    for n in os.listdir(extras):
        shutil.copy2(os.path.join(extras, n), os.path.join(out, n))
print('staged', out)
