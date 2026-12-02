# Third-party notices

Caelum is free software under the GNU General Public License, version 3 (`GPL-3.0.txt`); its complete
source, including the modified DolRecomp and Aurora, is at https://github.com/theanine3d/caelum. A release also contains the
components below, each under its own licence (texts in this folder).

The builder's compiler (GCC and the GNU libraries in `builder/toolchain`) is distributed under the GPL /
LGPL. Its exact corresponding source is published as a separate release:
https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3

| Component | Version | Licence | Ships as | Licence files | Source |
|---|---|---|---|---|---|
| Caelum (launcher, runtime, readable ports, builder tools) | this release | GPL-3.0 | Caelum.exe, pso_gfx.dll, builder/ | `GPL-3.0.txt` | full source: https://github.com/theanine3d/caelum |
| DolRecomp (recompiler; its CPU runtime is compiled into the game) | modified | GPL-3.0 | builder/DolRecomp/, the built CaelumGame.exe | `DolRecomp-LICENSE.txt` | source with our changes: https://github.com/theanine3d/caelum |
| Aurora (GameCube SDK reimplementation, renderer) | modified | MIT | pso_gfx.dll | `Aurora-LICENSE.txt` | https://github.com/theanine3d/caelum |
| Dawn (WebGPU) | encounter/dawn 1155e0ed | BSD-3-Clause | webgpu_dawn.dll | `Dawn-LICENSE.txt` | https://github.com/encounter/dawn |
|   bundled in Dawn: Abseil | 20240722.0 | Apache-2.0 | webgpu_dawn.dll, pso_gfx.dll | `Abseil-LICENSE.txt` | https://github.com/abseil/abseil-cpp |
|   bundled in Dawn: SPIRV-Tools |  | Apache-2.0 | webgpu_dawn.dll | `SPIRV-Tools-LICENSE.txt` | https://github.com/KhronosGroup/SPIRV-Tools |
|   bundled in Dawn: SPIRV-Headers |  | MIT (Khronos) | webgpu_dawn.dll | `SPIRV-Headers-LICENSE.txt` | https://github.com/KhronosGroup/SPIRV-Headers |
|   bundled in Dawn: Vulkan-Headers / Vulkan-Utility-Libraries |  | Apache-2.0 OR MIT | webgpu_dawn.dll | `Vulkan-Headers-LICENSE.md`, `Vulkan-Utility-Libraries-LICENSE.md` | https://github.com/KhronosGroup |
| DirectX Shader Compiler (dxcompiler.dll) | Dawn prebuilt | NCSA (LLVM) and MIT | dxcompiler.dll | `DXC-LICENSE.txt`, `DXC-LICENSE-LLVM.txt`, `DXC-LICENCE-MIT.txt`, `DXC-ThirdPartyNotices.txt` | https://github.com/microsoft/DirectXShaderCompiler |
| DXIL signer (dxil.dll) | Dawn prebuilt | Microsoft Software License Terms (redistributable, binary only) | dxil.dll | `DXC-LICENSE-MS.txt` | closed source (Microsoft) |
| SDL | 3.4.10 | Zlib | SDL3.dll | `SDL3-LICENSE.txt` | https://github.com/libsdl-org/SDL |
| nod (disc image reader) | 2.0.0-alpha.12 | MIT OR Apache-2.0 | nod.dll | `nod-LICENSE-MIT.txt`, `nod-LICENSE-APACHE.txt` | https://github.com/encounter/nod |
| RmlUi (encounter fork) | 215513c5 | MIT | pso_gfx.dll | `RmlUi-LICENSE.txt` | https://github.com/encounter/RmlUi |
| FreeType | 2.14.3 | FreeType License (FTL) | pso_gfx.dll | `FreeType-LICENSE.txt`, `FreeType-FTL.txt` | https://freetype.org |
| Dear ImGui | 1.91.9b-docking | MIT | pso_gfx.dll | `ImGui-LICENSE.txt` | https://github.com/ocornut/imgui |
| libpng | 1.6.58 | libpng License | libpng16.dll | `libpng-LICENSE.txt` | https://github.com/pnggroup/libpng |
| zlib-ng | 2.3.3 | Zlib | zlib1.dll | `zlib-ng-LICENSE.md` | https://github.com/zlib-ng/zlib-ng |
| Zstandard | 1.5.7 (pso_gfx.dll), 1.5.6 (toolchain) | BSD-3-Clause (chosen of BSD / GPL-2.0) | pso_gfx.dll, builder/toolchain | `zstd-LICENSE.txt` | https://github.com/facebook/zstd |
| xxHash | 0.8.3 | BSD-2-Clause | pso_gfx.dll | `xxHash-LICENSE.txt` | https://github.com/Cyan4973/xxHash |
| {fmt} | 12.1.0 | MIT | pso_gfx.dll | `fmt-LICENSE.txt` | https://github.com/fmtlib/fmt |
| SQLite | 3.51.3 | Public domain | pso_gfx.dll | - | https://sqlite.org |
| libdatachannel (voice chat) | 0.24.6 | MPL-2.0 | pso_gfx.dll | `libdatachannel-LICENSE.txt` | unmodified upstream: https://github.com/paullouisageneau/libdatachannel (also in https://github.com/theanine3d/caelum) |
|   libjuice | libdatachannel 0.24.6 submodule | MPL-2.0 | pso_gfx.dll | `libjuice-LICENSE.txt` | https://github.com/paullouisageneau/libjuice |
|   libsrtp | 2.8.0 | BSD-3-Clause | pso_gfx.dll | `libsrtp-LICENSE.txt` | https://github.com/cisco/libsrtp |
|   usrsctp | libdatachannel 0.24.6 submodule | BSD-3-Clause | pso_gfx.dll | `usrsctp-LICENSE.md` | https://github.com/sctplab/usrsctp |
|   plog | 1.1.10 | MIT | pso_gfx.dll | `plog-LICENSE.txt` | https://github.com/SergiusTheBest/plog |
|   nlohmann/json | libdatachannel 0.24.6 submodule | MIT | pso_gfx.dll | `nlohmann-json-LICENSE.txt` | https://github.com/nlohmann/json |
| Mbed TLS | 3.6.8 | Apache-2.0 (chosen of Apache-2.0 / GPL-2.0-or-later) | pso_gfx.dll | `MbedTLS-LICENSE.txt` | https://github.com/Mbed-TLS/mbedtls |
| Opus | 1.5.2 | BSD-3-Clause | pso_gfx.dll | `Opus-COPYING.txt` | https://opus-codec.org |
| SpeexDSP | 1.2.1 | BSD-3-Clause | pso_gfx.dll | `SpeexDSP-COPYING.txt` | https://github.com/xiph/speexdsp |
| Noto Sans, Noto Sans JP (launcher fonts) |  | SIL Open Font License 1.1 | launcher/font.ttf, font_ja.ttf | `OFL-NotoSans.txt`, `OFL-NotoSansJP.txt` | https://github.com/notofonts |
| Python (the builder's private copy, incl. OpenSSL, libffi, bzip2, xz, zlib, mpdecimal, VC++ runtime) | 3.13 | PSF-2.0 and the bundled components' licences (in the file) | builder/python | `Python-LICENSE.txt` | https://www.python.org |
| GCC (gcc, cc1, collect2, lto-wrapper, liblto_plugin, libgcc_s) | 14.1.0 (WinLibs r3) | GPL-3.0-or-later; libgcc with the GCC Runtime Library Exception 3.1 | builder/toolchain | `GCC-COPYING3.txt`, `GCC-COPYING3.LIB.txt`, `GCC-COPYING.RUNTIME.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3 |
| GNU Binutils (as, ld) | 2.42 | GPL-3.0-or-later | builder/toolchain | `GPL-3.0.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3 |
| MinGW-w64 (CRT, headers, import libraries) and winpthreads | 12.0.0 | ZPL-2.1 / public domain / MIT (see files) | builder/toolchain | `MinGW-w64-COPYING.txt`, `MinGW-w64-COPYING.MinGW-w64.txt`, `MinGW-w64-runtime-COPYING.txt`, `winpthreads-COPYING.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3 |
| GMP | 6.3.0 | LGPL-3.0-or-later OR GPL-2.0-or-later | builder/toolchain (libgmp-10.dll) | `LGPL-3.0.txt`, `GPL-2.0.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3 |
| MPFR | 4.2.1 | LGPL-3.0-or-later | builder/toolchain (libmpfr-6.dll) | `LGPL-3.0.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3 |
| MPC | 1.3.1 | LGPL-3.0-or-later | builder/toolchain (libmpc-3.dll) | `LGPL-3.0.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3 |
| isl | 0.26 | MIT | builder/toolchain (libisl-23.dll) | `isl-LICENSE.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3 |
| GNU libiconv | 1.17 | LGPL-2.1-or-later | builder/toolchain (libiconv-2.dll) | `LGPL-2.1.txt` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3 |
| zlib (toolchain) | 1.3.1 | Zlib | builder/toolchain (zlib1.dll) | `zlib-ng-LICENSE.md` | exact source: https://github.com/theanine3d/caelum/releases/tag/toolchain-sources-gcc-14.1.0-winlibs-r3 |

The game data comes only from the player's own disc; no game code or assets are distributed.
