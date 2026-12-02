# Third-party notices (Linux release)

Caelum is free software under the GNU General Public License, version 3 (`GPL-3.0.txt`); its complete
source, including the modified DolRecomp and Aurora, is at https://github.com/theanine3d/caelum. A release also contains the
components below, each under its own licence (texts in this folder).

The builder's compiler (GCC and the GNU libraries in `builder/toolchain`) is distributed under the GPL /
LGPL. Its exact corresponding source is published as a separate release:
https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1

Not shipped: the system libraries `pso_gfx.so` and the game use from your Linux distribution
(glibc, libpng, FreeType, zlib, brotli) are not part of this release.

| Component | Version | Licence | Ships as | Licence files | Source |
|---|---|---|---|---|---|
| Caelum (launcher, runtime, readable ports, builder tools) | this release | GPL-3.0 | Caelum, pso_gfx.so, builder/ | `GPL-3.0.txt` | full source: https://github.com/theanine3d/caelum |
| DolRecomp (recompiler; its CPU runtime is compiled into the game) | modified | GPL-3.0 | builder/DolRecomp/, the built CaelumGame | `DolRecomp-LICENSE.txt` | source with our changes: https://github.com/theanine3d/caelum |
| Aurora (GameCube SDK reimplementation, renderer) | modified | MIT | pso_gfx.so | `Aurora-LICENSE.txt` | https://github.com/theanine3d/caelum |
| Dawn (WebGPU), linked in | encounter/dawn 1155e0ed | BSD-3-Clause | pso_gfx.so | `Dawn-LICENSE.txt` | https://github.com/encounter/dawn |
|   bundled in Dawn: Abseil | 20240722.0 | Apache-2.0 | pso_gfx.so | `Abseil-LICENSE.txt` | https://github.com/abseil/abseil-cpp |
|   bundled in Dawn: SPIRV-Tools |  | Apache-2.0 | pso_gfx.so | `SPIRV-Tools-LICENSE.txt` | https://github.com/KhronosGroup/SPIRV-Tools |
|   bundled in Dawn: SPIRV-Headers |  | MIT (Khronos) | pso_gfx.so | `SPIRV-Headers-LICENSE.txt` | https://github.com/KhronosGroup/SPIRV-Headers |
|   bundled in Dawn: Vulkan-Headers / Vulkan-Utility-Libraries |  | Apache-2.0 OR MIT | pso_gfx.so | `Vulkan-Headers-LICENSE.md`, `Vulkan-Utility-Libraries-LICENSE.md` | https://github.com/KhronosGroup |
| SDL, linked in | 3.4.10 | Zlib | pso_gfx.so | `SDL3-LICENSE.txt` | https://github.com/libsdl-org/SDL |
| nod (disc image reader, Rust; with the Rust standard library), linked in | 2.0.0-alpha.12 | MIT OR Apache-2.0 | pso_gfx.so | `nod-LICENSE-MIT.txt`, `nod-LICENSE-APACHE.txt` | https://github.com/encounter/nod |
| RmlUi (encounter fork) | 215513c5 | MIT | pso_gfx.so | `RmlUi-LICENSE.txt` | https://github.com/encounter/RmlUi |
| Dear ImGui | 1.91.9b-docking | MIT | pso_gfx.so | `ImGui-LICENSE.txt` | https://github.com/ocornut/imgui |
| Zstandard (Ubuntu 22.04 libzstd), linked in | 1.4.8 | BSD-3-Clause (chosen of BSD / GPL-2.0) | pso_gfx.so | `zstd-LICENSE.txt` | https://github.com/facebook/zstd |
| xxHash | 0.8.3 | BSD-2-Clause | pso_gfx.so | `xxHash-LICENSE.txt` | https://github.com/Cyan4973/xxHash |
| {fmt} | 12.1.0 | MIT | pso_gfx.so | `fmt-LICENSE.txt` | https://github.com/fmtlib/fmt |
| SQLite | 3.51.3 | Public domain | pso_gfx.so | - | https://sqlite.org |
| GCC runtime libraries (libstdc++, libgcc), linked in | 13.4.0 | GPL-3.0-or-later with the GCC Runtime Library Exception 3.1 | pso_gfx.so | `GCC-COPYING3.txt`, `GCC-COPYING.RUNTIME.txt` | https://gcc.gnu.org |
| libdatachannel (voice chat) | 0.24.6 | MPL-2.0 | pso_gfx.so | `libdatachannel-LICENSE.txt` | unmodified upstream: https://github.com/paullouisageneau/libdatachannel (also in https://github.com/theanine3d/caelum) |
|   libjuice | libdatachannel 0.24.6 submodule | MPL-2.0 | pso_gfx.so | `libjuice-LICENSE.txt` | https://github.com/paullouisageneau/libjuice |
|   libsrtp | 2.8.0 | BSD-3-Clause | pso_gfx.so | `libsrtp-LICENSE.txt` | https://github.com/cisco/libsrtp |
|   usrsctp | libdatachannel 0.24.6 submodule | BSD-3-Clause | pso_gfx.so | `usrsctp-LICENSE.md` | https://github.com/sctplab/usrsctp |
|   plog | 1.1.10 | MIT | pso_gfx.so | `plog-LICENSE.txt` | https://github.com/SergiusTheBest/plog |
|   nlohmann/json | libdatachannel 0.24.6 submodule | MIT | pso_gfx.so | `nlohmann-json-LICENSE.txt` | https://github.com/nlohmann/json |
| Mbed TLS | 3.6.8 | Apache-2.0 (chosen of Apache-2.0 / GPL-2.0-or-later) | pso_gfx.so | `MbedTLS-LICENSE.txt` | https://github.com/Mbed-TLS/mbedtls |
| Opus | 1.5.2 | BSD-3-Clause | pso_gfx.so | `Opus-COPYING.txt` | https://opus-codec.org |
| SpeexDSP | 1.2.1 | BSD-3-Clause | pso_gfx.so | `SpeexDSP-COPYING.txt` | https://github.com/xiph/speexdsp |
| Noto Sans, Noto Sans JP (launcher fonts) |  | SIL Open Font License 1.1 | launcher/font.ttf, font_ja.ttf | `OFL-NotoSans.txt`, `OFL-NotoSansJP.txt` | https://github.com/notofonts |
| Python (the builder's private copy, python-build-standalone 20261124) | 3.13.18 | PSF-2.0 | builder/python | `Python-LICENSE.txt`, `CPython-3.13-license.rst` | https://www.python.org; build: https://github.com/astral-sh/python-build-standalone/releases/tag/20261124 |
|   python-build-standalone (build configuration) | 20261124 | MPL-2.0 | builder/python | `python-build-standalone-LICENSE.txt` | https://github.com/astral-sh/python-build-standalone |
|   in Python: OpenSSL | 3.5.9 | Apache-2.0 | builder/python | `Apache-2.0.txt` | https://www.openssl.org |
|   in Python: libffi, expat, zlib, libmpdec, mimalloc, HACL* | 3.8.1, 2.11.0, 1.4, 4.0.0 | MIT / Zlib / BSD-2-Clause | builder/python | `CPython-3.13-license.rst` | texts in CPython-3.13-license.rst |
|   in Python: bzip2 | 1.0.8 | bzip2-1.0.6 | builder/python | `bzip2-LICENSE.txt` | https://sourceware.org/bzip2 |
|   in Python: xz (liblzma) | 5.8.4 | 0BSD | builder/python | `xz-COPYING.txt`, `xz-COPYING.0BSD.txt` | https://tukaani.org/xz |
|   in Python: ncurses | 6.5 | X11 (MIT) | builder/python | `ncurses-COPYING.txt` | https://invisible-island.net/ncurses |
|   in Python: libedit (readline) | 20260512-3.1 | BSD-3-Clause | builder/python | `libedit-LICENSE.txt` | https://thrysoee.dk/editline |
|   in Python: libuuid | 1.0.3 | BSD-3-Clause | builder/python | `libuuid-COPYING.BSD-3-Clause.txt` | https://sourceforge.net/projects/libuuid |
|   in Python: SQLite | 3.54.1 | Public domain | builder/python | - | https://sqlite.org |
| GCC (gcc driver, cc1, collect2, liblto_plugin, libgcc, libgcc_s, crt files, headers) | 13.3.0 (Bootlin 2024.05-1) | GPL-3.0-or-later; libgcc with the GCC Runtime Library Exception 3.1 | builder/toolchain | `GCC-COPYING3.txt`, `GCC-COPYING3.LIB.txt`, `GCC-COPYING.RUNTIME.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1 |
| GNU Binutils (as, ld; BFD, libiberty) | 2.41 | GPL-3.0-or-later; libiberty LGPL-2.1-or-later | builder/toolchain | `GPL-3.0.txt`, `LGPL-2.1.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1 |
| GNU C Library (crt files, libc_nonshared.a, link libraries, headers) | 2.39-74-g198632a | LGPL-2.1-or-later and others (see glibc-LICENSES.txt) | builder/toolchain (sysroot) | `glibc-COPYING.LIB.txt`, `glibc-COPYING.txt`, `glibc-LICENSES.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1 |
| Linux kernel user-space API headers | 4.19.315 | GPL-2.0 WITH Linux-syscall-note | builder/toolchain (sysroot headers) | `Linux-COPYING.txt`, `Linux-syscall-note.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1 |
| GMP | 6.3.0 | LGPL-3.0-or-later OR GPL-2.0-or-later | builder/toolchain (lib/libgmp.so.10) | `LGPL-3.0.txt`, `GPL-2.0.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1 |
| MPFR | 4.1.1 | LGPL-3.0-or-later | builder/toolchain (lib/libmpfr.so.6) | `LGPL-3.0.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1 |
| MPC | 1.3.1 | LGPL-3.0-or-later | builder/toolchain (lib/libmpc.so.3) | `LGPL-3.0.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1 |
| Buildroot toolchain-wrapper (gcc driver front end) | buildroot-toolchains toolchains.bootlin.com-2024.05.1 | GPL-2.0-or-later | builder/toolchain (bin/x86_64-linux-gcc) | `Buildroot-COPYING.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1 |

The game data comes only from the player's own disc; no game code or assets are distributed.
