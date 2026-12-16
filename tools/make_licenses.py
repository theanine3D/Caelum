"""make_licenses.py - assemble caelum/licenses/: the licence texts of every component a Caelum release ships, and
THIRD_PARTY_NOTICES.md (component, version, licence, files, where the source is). pso_ep3_licensing.md.

    python tools/make_licenses.py [--check] [--linux [--arch aarch64]]

--linux: the Linux release's components (C_LINUX) into caelum/licenses_linux (tools/stage_release_linux.py).
--arch aarch64 (with --linux): the Linux arm64 release (C_LINUX_A64) into caelum/licenses_linux_aarch64.

Sources: the licence files already in the repository / dependency trees (paths below) and the upstream texts fetched
once into caelum/licenses/_fetched (temp/lic/fetch.sh; user approved 2026-11-23). Re-run after a dependency
update; --check only reports missing sources. tools/stage_release.py copies the folder into every release.
"""
import os, shutil, sys
from pathlib import Path

R = Path(__file__).resolve().parents[1]
OUT = R / 'caelum' / 'licenses'
F = OUT / '_fetched'
DEPS = R / 'caelum' / 'build_aurora' / '_deps'
TP = R / 'third_party'
REPO = 'https://github.com/theanine3d/caelum'
TOOLCHAIN_SOURCES = REPO + '/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3'

# (component, version, licence, where it ships, [(file in licenses/, source path)], source note)
C = [
    ('Caelum (launcher, runtime, readable ports, builder tools)', 'this release', 'GPL-3.0',
     'Caelum.exe, pso_gfx.dll, builder/', [('GPL-3.0.txt', F / 'GPL-3.0.txt')], 'full source: ' + REPO),
    ('DolRecomp (recompiler; its CPU runtime is compiled into the game)', 'modified', 'GPL-3.0',
     'builder/DolRecomp/, the built CaelumGame.exe', [('DolRecomp-LICENSE.txt', R / 'DolRecomp/LICENSE')],
     'source with our changes: ' + REPO),
    ('Aurora (GameCube SDK reimplementation, renderer)', 'modified', 'MIT', 'pso_gfx.dll',
     [('Aurora-LICENSE.txt', R / 'aurora-source/LICENSE')], REPO),
    ('Dawn (WebGPU)', 'encounter/dawn 1155e0ed', 'BSD-3-Clause', 'webgpu_dawn.dll',
     [('Dawn-LICENSE.txt', F / 'Dawn-LICENSE.txt')], 'https://github.com/encounter/dawn'),
    ('  bundled in Dawn: Abseil', '20240722.0', 'Apache-2.0', 'webgpu_dawn.dll, pso_gfx.dll',
     [('Abseil-LICENSE.txt', DEPS / 'abseil-cpp-src/LICENSE')], 'https://github.com/abseil/abseil-cpp'),
    ('  bundled in Dawn: SPIRV-Tools', '', 'Apache-2.0', 'webgpu_dawn.dll',
     [('SPIRV-Tools-LICENSE.txt', F / 'SPIRV-Tools-LICENSE.txt')], 'https://github.com/KhronosGroup/SPIRV-Tools'),
    ('  bundled in Dawn: SPIRV-Headers', '', 'MIT (Khronos)', 'webgpu_dawn.dll',
     [('SPIRV-Headers-LICENSE.txt', F / 'SPIRV-Headers-LICENSE.txt')], 'https://github.com/KhronosGroup/SPIRV-Headers'),
    ('  bundled in Dawn: Vulkan-Headers / Vulkan-Utility-Libraries', '', 'Apache-2.0 OR MIT', 'webgpu_dawn.dll',
     [('Vulkan-Headers-LICENSE.md', F / 'Vulkan-Headers-LICENSE.md'),
      ('Vulkan-Utility-Libraries-LICENSE.md', F / 'Vulkan-Utility-Libraries-LICENSE.md')],
     'https://github.com/KhronosGroup'),
    ('DirectX Shader Compiler (dxcompiler.dll)', 'Dawn prebuilt', 'NCSA (LLVM) and MIT', 'dxcompiler.dll',
     [('DXC-LICENSE.txt', F / 'DXC-LICENSE.txt'), ('DXC-LICENSE-LLVM.txt', F / 'DXC-LICENSE-LLVM.txt'),
      ('DXC-LICENCE-MIT.txt', F / 'DXC-LICENCE-MIT.txt'), ('DXC-ThirdPartyNotices.txt', F / 'DXC-ThirdPartyNotices.txt')],
     'https://github.com/microsoft/DirectXShaderCompiler'),
    ('DXIL signer (dxil.dll)', 'Dawn prebuilt', 'Microsoft Software License Terms (redistributable, binary only)',
     'dxil.dll', [('DXC-LICENSE-MS.txt', F / 'DXC-LICENSE-MS.txt')], 'closed source (Microsoft)'),
    ('SDL', '3.4.10', 'Zlib', 'SDL3.dll', [('SDL3-LICENSE.txt', DEPS / 'sdl3_prebuilt-src/licenses/SDL3/LICENSE.txt')],
     'https://github.com/libsdl-org/SDL'),
    ('nod (disc image reader)', '2.0.0-alpha.12', 'MIT OR Apache-2.0', 'nod.dll',
     [('nod-LICENSE-MIT.txt', F / 'nod-LICENSE-MIT.txt'), ('nod-LICENSE-APACHE.txt', F / 'nod-LICENSE-APACHE.txt')],
     'https://github.com/encounter/nod'),
    ('RmlUi (encounter fork)', '215513c5', 'MIT', 'pso_gfx.dll', [('RmlUi-LICENSE.txt', DEPS / 'rmlui-src/LICENSE.txt')],
     'https://github.com/encounter/RmlUi'),
    ('FreeType', '2.14.3', 'FreeType License (FTL)', 'pso_gfx.dll',
     [('FreeType-LICENSE.txt', DEPS / 'freetype-src/LICENSE.TXT'), ('FreeType-FTL.txt', DEPS / 'freetype-src/docs/FTL.TXT')],
     'https://freetype.org'),
    ('Dear ImGui', '1.91.9b-docking', 'MIT', 'pso_gfx.dll', [('ImGui-LICENSE.txt', DEPS / 'imgui-src/LICENSE.txt')],
     'https://github.com/ocornut/imgui'),
    ('libpng', '1.6.58', 'libpng License', 'libpng16.dll', [('libpng-LICENSE.txt', DEPS / 'png-src/LICENSE')],
     'https://github.com/pnggroup/libpng'),
    ('zlib-ng', '2.3.3', 'Zlib', 'zlib1.dll', [('zlib-ng-LICENSE.md', DEPS / 'zlib-src/LICENSE.md')],
     'https://github.com/zlib-ng/zlib-ng'),
    ('Zstandard', '1.5.7 (pso_gfx.dll), 1.5.6 (toolchain)', 'BSD-3-Clause (chosen of BSD / GPL-2.0)',
     'pso_gfx.dll, builder/toolchain', [('zstd-LICENSE.txt', DEPS / 'zstd-src/LICENSE')], 'https://github.com/facebook/zstd'),
    ('xxHash', '0.8.3', 'BSD-2-Clause', 'pso_gfx.dll', [('xxHash-LICENSE.txt', DEPS / 'xxhash-src/LICENSE')],
     'https://github.com/Cyan4973/xxHash'),
    ('{fmt}', '12.1.0', 'MIT', 'pso_gfx.dll', [('fmt-LICENSE.txt', DEPS / 'fmt-src/LICENSE')], 'https://github.com/fmtlib/fmt'),
    ('SQLite', '3.51.3', 'Public domain', 'pso_gfx.dll', [], 'https://sqlite.org'),
    ('libdatachannel (voice chat)', '0.24.6', 'MPL-2.0', 'pso_gfx.dll',
     [('libdatachannel-LICENSE.txt', TP / 'libdatachannel/LICENSE')],
     'unmodified upstream: https://github.com/paullouisageneau/libdatachannel (also in ' + REPO + ')'),
    ('  libjuice', 'libdatachannel 0.24.6 submodule', 'MPL-2.0', 'pso_gfx.dll',
     [('libjuice-LICENSE.txt', TP / 'libdatachannel/deps/libjuice/LICENSE')], 'https://github.com/paullouisageneau/libjuice'),
    ('  libsrtp', '2.8.0', 'BSD-3-Clause', 'pso_gfx.dll', [('libsrtp-LICENSE.txt', TP / 'libdatachannel/deps/libsrtp/LICENSE')],
     'https://github.com/cisco/libsrtp'),
    ('  usrsctp', 'libdatachannel 0.24.6 submodule', 'BSD-3-Clause', 'pso_gfx.dll',
     [('usrsctp-LICENSE.md', TP / 'libdatachannel/deps/usrsctp/LICENSE.md')], 'https://github.com/sctplab/usrsctp'),
    ('  plog', '1.1.10', 'MIT', 'pso_gfx.dll', [('plog-LICENSE.txt', TP / 'libdatachannel/deps/plog/LICENSE')],
     'https://github.com/SergiusTheBest/plog'),
    ('  nlohmann/json', 'libdatachannel 0.24.6 submodule', 'MIT', 'pso_gfx.dll',
     [('nlohmann-json-LICENSE.txt', TP / 'libdatachannel/deps/json/LICENSE.MIT')], 'https://github.com/nlohmann/json'),
    ('Mbed TLS', '3.6.8', 'Apache-2.0 (chosen of Apache-2.0 / GPL-2.0-or-later)', 'pso_gfx.dll',
     [('MbedTLS-LICENSE.txt', TP / 'mbedtls/LICENSE')], 'https://github.com/Mbed-TLS/mbedtls'),
    ('Opus', '1.5.2', 'BSD-3-Clause', 'pso_gfx.dll', [('Opus-COPYING.txt', TP / 'opus/COPYING')], 'https://opus-codec.org'),
    ('SpeexDSP', '1.2.1', 'BSD-3-Clause', 'pso_gfx.dll', [('SpeexDSP-COPYING.txt', TP / 'speexdsp/COPYING')],
     'https://github.com/xiph/speexdsp'),
    ('Noto Sans, Noto Sans JP (launcher fonts)', '', 'SIL Open Font License 1.1', 'launcher/font.ttf, font_ja.ttf',
     [('OFL-NotoSans.txt', R / 'caelum/launcher/OFL-NotoSans.txt'),
      ('OFL-NotoSansJP.txt', R / 'caelum/launcher/OFL-NotoSansJP.txt')], 'https://github.com/notofonts'),
    ('Python (the builder\'s private copy, incl. OpenSSL, libffi, bzip2, xz, zlib, mpdecimal, VC++ runtime)',
     '3.13', 'PSF-2.0 and the bundled components\' licences (in the file)', 'builder/python',
     [('Python-LICENSE.txt', Path(os.environ.get('CAELUM_WIN_PYTHON') or sys.base_prefix) / 'LICENSE.txt')], 'https://www.python.org'),
    ('GCC (gcc, cc1, collect2, lto-wrapper, liblto_plugin, libgcc_s)', '14.1.0 (WinLibs r3)',
     'GPL-3.0-or-later; libgcc with the GCC Runtime Library Exception 3.1', 'builder/toolchain',
     [('GCC-COPYING3.txt', F / 'GCC-COPYING3.txt'), ('GCC-COPYING3.LIB.txt', F / 'GCC-COPYING3.LIB.txt'),
      ('GCC-COPYING.RUNTIME.txt', F / 'GCC-COPYING.RUNTIME.txt')], 'exact source: ' + TOOLCHAIN_SOURCES),
    ('GNU Binutils (as, ld)', '2.42', 'GPL-3.0-or-later', 'builder/toolchain', [], 'exact source: ' + TOOLCHAIN_SOURCES),
    ('MinGW-w64 (CRT, headers, import libraries) and winpthreads', '12.0.0', 'ZPL-2.1 / public domain / MIT (see files)',
     'builder/toolchain',
     [('MinGW-w64-COPYING.txt', F / 'MinGW-w64-COPYING.txt'), ('MinGW-w64-COPYING.MinGW-w64.txt', F / 'MinGW-w64-COPYING.MinGW-w64.txt'),
      ('MinGW-w64-runtime-COPYING.txt', F / 'MinGW-w64-runtime-COPYING.txt'), ('winpthreads-COPYING.txt', F / 'winpthreads-COPYING.txt')],
     'exact source: ' + TOOLCHAIN_SOURCES),
    ('GMP', '6.3.0', 'LGPL-3.0-or-later OR GPL-2.0-or-later', 'builder/toolchain (libgmp-10.dll)', [],
     'exact source: ' + TOOLCHAIN_SOURCES),
    ('MPFR', '4.2.1', 'LGPL-3.0-or-later', 'builder/toolchain (libmpfr-6.dll)', [], 'exact source: ' + TOOLCHAIN_SOURCES),
    ('MPC', '1.3.1', 'LGPL-3.0-or-later', 'builder/toolchain (libmpc-3.dll)', [], 'exact source: ' + TOOLCHAIN_SOURCES),
    ('isl', '0.26', 'MIT', 'builder/toolchain (libisl-23.dll)', [('isl-LICENSE.txt', F / 'isl-LICENSE.txt')],
     'exact source: ' + TOOLCHAIN_SOURCES),
    ('GNU libiconv', '1.17', 'LGPL-2.1-or-later', 'builder/toolchain (libiconv-2.dll)', [],
     'exact source: ' + TOOLCHAIN_SOURCES),
    ('zlib (toolchain)', '1.3.1', 'Zlib', 'builder/toolchain (zlib1.dll)', [('zlib-ng-LICENSE.md', DEPS / 'zlib-src/LICENSE.md')],
     'exact source: ' + TOOLCHAIN_SOURCES),
]
COMMON = [('GPL-3.0.txt', F / 'GPL-3.0.txt'), ('GPL-2.0.txt', F / 'GPL-2.0.txt'), ('LGPL-3.0.txt', F / 'LGPL-3.0.txt'),
          ('LGPL-2.1.txt', F / 'LGPL-2.1.txt'), ('Apache-2.0.txt', F / 'Apache-2.0.txt')]

# The Linux release (--linux -> caelum/licenses_linux; tools/stage_release_linux.py). pso_gfx.so links Dawn, SDL3,
# nod, the C++ runtime and the rest statically; libpng, FreeType, zlib, brotli and glibc come from the player's
# distribution and are not shipped. Python: python-build-standalone (versions from its downloads.json, _fetched/linux);
# _dbm (Berkeley DB) and Tk are left out by the staging script. Toolchain: Bootlin x86-64 glibc stable 2024.05-1, its
# exact sources in a separate release (tools/fetch_toolchain_sources_linux.sh).
FL = F / 'linux'
TOOLCHAIN_SOURCES_LINUX = REPO + '/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1'
_GFX = 'pso_gfx.so'
C_LINUX = [
    ('Caelum (launcher, runtime, readable ports, builder tools)', 'this release', 'GPL-3.0',
     'Caelum, pso_gfx.so, builder/', [('GPL-3.0.txt', F / 'GPL-3.0.txt')], 'full source: ' + REPO),
    ('DolRecomp (recompiler; its CPU runtime is compiled into the game)', 'modified', 'GPL-3.0',
     'builder/DolRecomp/, the built CaelumGame', [('DolRecomp-LICENSE.txt', R / 'DolRecomp/LICENSE')],
     'source with our changes: ' + REPO),
    ('Aurora (GameCube SDK reimplementation, renderer)', 'modified', 'MIT', _GFX,
     [('Aurora-LICENSE.txt', R / 'aurora-source/LICENSE')], REPO),
    ('Dawn (WebGPU), linked in', 'encounter/dawn 1155e0ed', 'BSD-3-Clause', _GFX,
     [('Dawn-LICENSE.txt', F / 'Dawn-LICENSE.txt')], 'https://github.com/encounter/dawn'),
    ('  bundled in Dawn: Abseil', '20240722.0', 'Apache-2.0', _GFX,
     [('Abseil-LICENSE.txt', DEPS / 'abseil-cpp-src/LICENSE')], 'https://github.com/abseil/abseil-cpp'),
    ('  bundled in Dawn: SPIRV-Tools', '', 'Apache-2.0', _GFX,
     [('SPIRV-Tools-LICENSE.txt', F / 'SPIRV-Tools-LICENSE.txt')], 'https://github.com/KhronosGroup/SPIRV-Tools'),
    ('  bundled in Dawn: SPIRV-Headers', '', 'MIT (Khronos)', _GFX,
     [('SPIRV-Headers-LICENSE.txt', F / 'SPIRV-Headers-LICENSE.txt')], 'https://github.com/KhronosGroup/SPIRV-Headers'),
    ('  bundled in Dawn: Vulkan-Headers / Vulkan-Utility-Libraries', '', 'Apache-2.0 OR MIT', _GFX,
     [('Vulkan-Headers-LICENSE.md', F / 'Vulkan-Headers-LICENSE.md'),
      ('Vulkan-Utility-Libraries-LICENSE.md', F / 'Vulkan-Utility-Libraries-LICENSE.md')],
     'https://github.com/KhronosGroup'),
    ('SDL, linked in', '3.4.10', 'Zlib', _GFX, [('SDL3-LICENSE.txt', DEPS / 'sdl3_prebuilt-src/licenses/SDL3/LICENSE.txt')],
     'https://github.com/libsdl-org/SDL'),
    ('nod (disc image reader, Rust; with the Rust standard library), linked in', '2.0.0-alpha.12', 'MIT OR Apache-2.0',
     _GFX, [('nod-LICENSE-MIT.txt', F / 'nod-LICENSE-MIT.txt'), ('nod-LICENSE-APACHE.txt', F / 'nod-LICENSE-APACHE.txt')],
     'https://github.com/encounter/nod'),
    ('RmlUi (encounter fork)', '215513c5', 'MIT', _GFX, [('RmlUi-LICENSE.txt', DEPS / 'rmlui-src/LICENSE.txt')],
     'https://github.com/encounter/RmlUi'),
    ('Dear ImGui', '1.91.9b-docking', 'MIT', _GFX, [('ImGui-LICENSE.txt', DEPS / 'imgui-src/LICENSE.txt')],
     'https://github.com/ocornut/imgui'),
    ('Zstandard (Ubuntu 22.04 libzstd), linked in', '1.4.8', 'BSD-3-Clause (chosen of BSD / GPL-2.0)', _GFX,
     [('zstd-LICENSE.txt', DEPS / 'zstd-src/LICENSE')], 'https://github.com/facebook/zstd'),
    ('xxHash', '0.8.3', 'BSD-2-Clause', _GFX, [('xxHash-LICENSE.txt', DEPS / 'xxhash-src/LICENSE')],
     'https://github.com/Cyan4973/xxHash'),
    ('{fmt}', '12.1.0', 'MIT', _GFX, [('fmt-LICENSE.txt', DEPS / 'fmt-src/LICENSE')], 'https://github.com/fmtlib/fmt'),
    ('SQLite', '3.51.3', 'Public domain', _GFX, [], 'https://sqlite.org'),
    ('GCC runtime libraries (libstdc++, libgcc), linked in', '13.4.0', 'GPL-3.0-or-later with the GCC Runtime Library '
     'Exception 3.1', _GFX, [('GCC-COPYING3.txt', F / 'GCC-COPYING3.txt'), ('GCC-COPYING.RUNTIME.txt', F / 'GCC-COPYING.RUNTIME.txt')],
     'https://gcc.gnu.org'),
    ('libdatachannel (voice chat)', '0.24.6', 'MPL-2.0', _GFX,
     [('libdatachannel-LICENSE.txt', TP / 'libdatachannel/LICENSE')],
     'unmodified upstream: https://github.com/paullouisageneau/libdatachannel (also in ' + REPO + ')'),
    ('  libjuice', 'libdatachannel 0.24.6 submodule', 'MPL-2.0', _GFX,
     [('libjuice-LICENSE.txt', TP / 'libdatachannel/deps/libjuice/LICENSE')], 'https://github.com/paullouisageneau/libjuice'),
    ('  libsrtp', '2.8.0', 'BSD-3-Clause', _GFX, [('libsrtp-LICENSE.txt', TP / 'libdatachannel/deps/libsrtp/LICENSE')],
     'https://github.com/cisco/libsrtp'),
    ('  usrsctp', 'libdatachannel 0.24.6 submodule', 'BSD-3-Clause', _GFX,
     [('usrsctp-LICENSE.md', TP / 'libdatachannel/deps/usrsctp/LICENSE.md')], 'https://github.com/sctplab/usrsctp'),
    ('  plog', '1.1.10', 'MIT', _GFX, [('plog-LICENSE.txt', TP / 'libdatachannel/deps/plog/LICENSE')],
     'https://github.com/SergiusTheBest/plog'),
    ('  nlohmann/json', 'libdatachannel 0.24.6 submodule', 'MIT', _GFX,
     [('nlohmann-json-LICENSE.txt', TP / 'libdatachannel/deps/json/LICENSE.MIT')], 'https://github.com/nlohmann/json'),
    ('Mbed TLS', '3.6.8', 'Apache-2.0 (chosen of Apache-2.0 / GPL-2.0-or-later)', _GFX,
     [('MbedTLS-LICENSE.txt', TP / 'mbedtls/LICENSE')], 'https://github.com/Mbed-TLS/mbedtls'),
    ('Opus', '1.5.2', 'BSD-3-Clause', _GFX, [('Opus-COPYING.txt', TP / 'opus/COPYING')], 'https://opus-codec.org'),
    ('SpeexDSP', '1.2.1', 'BSD-3-Clause', _GFX, [('SpeexDSP-COPYING.txt', TP / 'speexdsp/COPYING')],
     'https://github.com/xiph/speexdsp'),
    ('Noto Sans, Noto Sans JP (launcher fonts)', '', 'SIL Open Font License 1.1', 'launcher/font.ttf, font_ja.ttf',
     [('OFL-NotoSans.txt', R / 'caelum/launcher/OFL-NotoSans.txt'),
      ('OFL-NotoSansJP.txt', R / 'caelum/launcher/OFL-NotoSansJP.txt')], 'https://github.com/notofonts'),
    ('Python (the builder\'s private copy, python-build-standalone 20261124)', '3.13.18', 'PSF-2.0',
     'builder/python', [('Python-LICENSE.txt', FL / 'Python-3.13-LICENSE.txt'),
                        ('CPython-3.13-license.rst', FL / 'CPython-3.13-license.rst')],
     'https://www.python.org; build: https://github.com/astral-sh/python-build-standalone/releases/tag/20261124'),
    ('  python-build-standalone (build configuration)', '20261124', 'MPL-2.0', 'builder/python',
     [('python-build-standalone-LICENSE.txt', FL / 'python-build-standalone-LICENSE.txt')],
     'https://github.com/astral-sh/python-build-standalone'),
    ('  in Python: OpenSSL', '3.5.9', 'Apache-2.0', 'builder/python', [], 'https://www.openssl.org'),
    ('  in Python: libffi, expat, zlib, libmpdec, mimalloc, HACL*', '3.8.1, 2.11.0, 1.4, 4.0.0', 'MIT / Zlib / BSD-2-Clause',
     'builder/python', [('CPython-3.13-license.rst', FL / 'CPython-3.13-license.rst')], 'texts in CPython-3.13-license.rst'),
    ('  in Python: bzip2', '1.0.8', 'bzip2-1.0.6', 'builder/python', [('bzip2-LICENSE.txt', FL / 'bzip2-LICENSE.txt')],
     'https://sourceware.org/bzip2'),
    ('  in Python: xz (liblzma)', '5.8.4', '0BSD', 'builder/python',
     [('xz-COPYING.txt', FL / 'xz-COPYING.txt'), ('xz-COPYING.0BSD.txt', FL / 'xz-COPYING.0BSD.txt')],
     'https://tukaani.org/xz'),
    ('  in Python: ncurses', '6.5', 'X11 (MIT)', 'builder/python', [('ncurses-COPYING.txt', FL / 'ncurses-COPYING.txt')],
     'https://invisible-island.net/ncurses'),
    ('  in Python: libedit (readline)', '20260512-3.1', 'BSD-3-Clause', 'builder/python',
     [('libedit-LICENSE.txt', FL / 'libedit-LICENSE.txt')], 'https://thrysoee.dk/editline'),
    ('  in Python: libuuid', '1.0.3', 'BSD-3-Clause', 'builder/python',
     [('libuuid-COPYING.BSD-3-Clause.txt', FL / 'util-linux-COPYING.BSD-3-Clause.txt')], 'https://sourceforge.net/projects/libuuid'),
    ('  in Python: SQLite', '3.54.1', 'Public domain', 'builder/python', [], 'https://sqlite.org'),
    ('GCC (gcc driver, cc1, collect2, liblto_plugin, libgcc, libgcc_s, crt files, headers)', '13.3.0 (Bootlin 2024.05-1)',
     'GPL-3.0-or-later; libgcc with the GCC Runtime Library Exception 3.1', 'builder/toolchain',
     [('GCC-COPYING3.txt', F / 'GCC-COPYING3.txt'), ('GCC-COPYING3.LIB.txt', F / 'GCC-COPYING3.LIB.txt'),
      ('GCC-COPYING.RUNTIME.txt', F / 'GCC-COPYING.RUNTIME.txt')], 'exact source: ' + TOOLCHAIN_SOURCES_LINUX),
    ('GNU Binutils (as, ld; BFD, libiberty)', '2.41', 'GPL-3.0-or-later; libiberty LGPL-2.1-or-later', 'builder/toolchain', [],
     'exact source: ' + TOOLCHAIN_SOURCES_LINUX),
    ('GNU C Library (crt files, libc_nonshared.a, link libraries, headers)', '2.39-74-g198632a',
     'LGPL-2.1-or-later and others (see glibc-LICENSES.txt)', 'builder/toolchain (sysroot)',
     [('glibc-COPYING.LIB.txt', FL / 'glibc-COPYING.LIB.txt'), ('glibc-COPYING.txt', FL / 'glibc-COPYING.txt'),
      ('glibc-LICENSES.txt', FL / 'glibc-LICENSES.txt')], 'exact source: ' + TOOLCHAIN_SOURCES_LINUX),
    ('Linux kernel user-space API headers', '4.19.315', 'GPL-2.0 WITH Linux-syscall-note', 'builder/toolchain (sysroot headers)',
     [('Linux-COPYING.txt', FL / 'Linux-COPYING.txt'), ('Linux-syscall-note.txt', FL / 'Linux-syscall-note.txt')],
     'exact source: ' + TOOLCHAIN_SOURCES_LINUX),
    ('GMP', '6.3.0', 'LGPL-3.0-or-later OR GPL-2.0-or-later', 'builder/toolchain (lib/libgmp.so.10)', [],
     'exact source: ' + TOOLCHAIN_SOURCES_LINUX),
    ('MPFR', '4.1.1', 'LGPL-3.0-or-later', 'builder/toolchain (lib/libmpfr.so.6)', [], 'exact source: ' + TOOLCHAIN_SOURCES_LINUX),
    ('MPC', '1.3.1', 'LGPL-3.0-or-later', 'builder/toolchain (lib/libmpc.so.3)', [], 'exact source: ' + TOOLCHAIN_SOURCES_LINUX),
    ('Buildroot toolchain-wrapper (gcc driver front end)', 'buildroot-toolchains toolchains.bootlin.com-2024.05.1',
     'GPL-2.0-or-later', 'builder/toolchain (bin/x86_64-linux-gcc)', [('Buildroot-COPYING.txt', FL / 'Buildroot-COPYING.txt')],
     'exact source: ' + TOOLCHAIN_SOURCES_LINUX),
]

# The Linux arm64 release (--linux --arch aarch64; pso_ep3_linux_arm64_plan.md Phase D): the same components, except
# pso_gfx.so links libstdc++ / libgcc from Bootlin's aarch64 GCC 13.3.0 and takes zstd from the distribution, and the
# builder's toolchain is GCC / Binutils built natively for arm64 (tools/linux_native_tc_a64.sh, no toolchain-wrapper,
# GMP / MPFR / MPC static in cc1) on Bootlin's aarch64 glibc sysroot - same source archives as the x86-64 one.
def _a64(c):
    comp, ver, lic, where, files, src = c
    if comp.startswith('Zstandard') or comp.startswith('Buildroot toolchain-wrapper'):
        return None
    if comp.startswith('GCC runtime libraries'):
        ver = '13.3.0 (Bootlin aarch64 2024.05-1)'
    elif comp.startswith('GCC (gcc driver'):
        comp, ver = 'GCC (gcc driver, cc1, collect2, libgcc, crt files, headers)', \
            '13.3.0, built for arm64 from the Bootlin 2024.05-1 sources'
    elif comp.startswith('GNU Binutils'):
        ver = '2.41, built for arm64 from the Bootlin 2024.05-1 sources'
    elif comp in ('GMP', 'MPFR', 'MPC'):
        where = 'builder/toolchain (linked statically into cc1)'
    elif comp.startswith('Python'):
        comp = comp.replace('python-build-standalone 20261124', 'python-build-standalone 20261124, aarch64')
    return comp, ver, lic, where, files, src


C_LINUX_A64 = [c for c in map(_a64, C_LINUX) if c]


def main():
    linux = '--linux' in sys.argv
    a64 = linux and '--arch' in sys.argv and sys.argv[sys.argv.index('--arch') + 1:][:1] == ['aarch64']
    comps, out = (C_LINUX, OUT.parent / 'licenses_linux') if linux else (C, OUT)
    if a64:
        comps, out = C_LINUX_A64, OUT.parent / 'licenses_linux_aarch64'
    sources = TOOLCHAIN_SOURCES_LINUX if linux else TOOLCHAIN_SOURCES
    want = {}
    for _, _, _, _, files, _ in comps:
        for name, src in files:
            want[name] = src
    for name, src in COMMON:
        want[name] = src
    missing = [f'{n} <- {s}' for n, s in want.items() if not Path(s).is_file()]
    if missing:
        print('make_licenses: missing sources:\n  ' + '\n  '.join(missing))
        return 2
    if '--check' in sys.argv:
        print(f'make_licenses: all {len(want)} sources present')
        return 0
    out.mkdir(exist_ok=True)
    for name, src in want.items():
        shutil.copyfile(src, out / name)
    lines = ['# Third-party notices' + (' (Linux arm64 release)' if a64 else ' (Linux release)' if linux else ''), '',
             'Caelum is free software under the GNU General Public License, version 3 (`GPL-3.0.txt`); its complete',
             f'source, including the modified DolRecomp and Aurora, is at {REPO}. A release also contains the',
             'components below, each under its own licence (texts in this folder).', '',
             'The builder\'s compiler (GCC and the GNU libraries in `builder/toolchain`) is distributed under the GPL /',
             'LGPL. Its exact corresponding source is published as a separate release:', f'{sources}', '']
    if linux:
        lines += ['Not shipped: the system libraries `pso_gfx.so` and the game use from your Linux distribution',
                  '(glibc, libpng, FreeType, zlib, ' + ('zstd, ' if a64 else '') + 'brotli) are not part of this release.', '']
    if a64:
        lines += ['The arm64 builder\'s compiler is GCC 13.3.0 / Binutils 2.41 built from that same source release to run',
                  'on arm64 (build script `tools/linux_native_tc_a64.sh` in the Caelum source; Bootlin\'s aarch64 glibc',
                  'stable 2024.05-1 sysroot, configuration `aarch64--glibc--stable-2024.05-1.defconfig` in the source release).',
                  'GMP, MPFR and MPC are linked statically into cc1; their source and the build script allow relinking.', '']
    lines += ['| Component | Version | Licence | Ships as | Licence files | Source |', '|---|---|---|---|---|---|']
    for comp, ver, lic, where, files, src in comps:
        fl = ', '.join(f'`{n}`' for n, _ in files) or ('`GPL-3.0.txt`' if 'GPL-3.0' in lic and 'LGPL' not in lic else
                                                      '`LGPL-3.0.txt`, `GPL-2.0.txt`' if 'GMP' in comp else
                                                      '`LGPL-3.0.txt`' if 'LGPL-3.0' in lic else
                                                      '`LGPL-2.1.txt`' if 'LGPL-2.1' in lic else
                                                      '`Apache-2.0.txt`' if 'Apache-2.0' in lic else '-')
        if linux and 'Binutils' in comp:   # libiberty (LGPL) is named in the Linux licence column
            fl = '`GPL-3.0.txt`, `LGPL-2.1.txt`'
        lines.append(f'| {comp} | {ver} | {lic} | {where} | {fl} | {src} |')
    lines += ['', 'The game data comes only from the player\'s own disc; no game code or assets are distributed.', '']
    (out / 'THIRD_PARTY_NOTICES.md').write_bytes(('\n' if linux else '\r\n').join(lines).encode('utf-8'))
    print(f'make_licenses: {len(want)} licence files + THIRD_PARTY_NOTICES.md ({len(comps)} components) in {out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
