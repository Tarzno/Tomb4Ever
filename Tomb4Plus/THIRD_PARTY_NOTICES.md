# Licences and third-party notices

This repository is **Tomb4Ever**: [Tomb4Plus](https://github.com/SaracenOne/Tomb4Plus) with a native macOS runtime and a compatibility layer for TRNG,
its plugins, FLEP and TREP, changed since 2026 under a name of its own. It is released under the **GNU General Public License, version 3** - the full text is
in [`LICENSE`](LICENSE).

This file lists everything in the source tree or in a build that is other people's work: who made it, its
licence, where it is, and what a binary release has to carry. It was checked on 2026-12-06 against the build's
link line and the symbol table of the engine binary, so it lists what is *linked*, not only what is compiled.
Re-check it before each release.

**Contents**

1. [This project](#1-this-project)
2. [Code from other projects in this repository](#2-code-from-other-projects-in-this-repository)
3. [Libraries fetched at build time and linked into the engine](#3-libraries-fetched-at-build-time-and-linked-into-the-engine)
4. [Libraries shipped beside the engine, and system libraries](#4-libraries-shipped-beside-the-engine-and-system-libraries)
5. [Behaviour reimplemented from programs that ship with the games](#5-behaviour-reimplemented-from-programs-that-ship-with-the-games)
6. [Not included: game data and trademarks](#6-not-included-game-data-and-trademarks)
7. [What a release has to carry](#7-what-a-release-has-to-carry)
8. [Licence texts](#8-licence-texts)

---

## 1. This project

| | |
|---|---|
| Licence | GPL-3.0 ([`LICENSE`](LICENSE)) |
| Based on | [Tomb4Plus](https://github.com/SaracenOne/Tomb4Plus) by SaracenOne (GPL-3.0), a fork of [TOMB4](https://github.com/Trxyebeep/TOMB4) by Troye (GPL-3.0), the open-source reimplementation of the *Tomb Raider: The Last Revelation* engine |
| This port's changes | Copyright (C) 2026 Tarzno and Anthropic Claude, released under GPL-3.0 so that they stay open source; they start from Tomb4Plus' branch `level_editor_v2` at commit `2aa15f6` (2025-10-24) |

Every component listed below is compatible with GPL-3.0: GPL-3.0 and GPL-3.0-or-later code is combined under
GPL-3.0, Apache-2.0 code may be included in a GPL-3.0 work, and BSD, MIT, zlib and public-domain code may be
included in any work.

---

## 2. Code from other projects in this repository

Compiled into the engine from this repository's own source tree.

| component | author / copyright | licence | where | how it came in |
|---|---|---|---|---|
| [Plugin_ParticleSystem](https://github.com/KrysB4k/Plugin_ParticleSystem) | Krys (KrysB4k), ChocolateFan (asasas9500) | GPL-3.0 | `TOMB4/game/trng/particlesystem/` (licence `LICENSE.Plugin_ParticleSystem`, changes `README.Tomb4Plus.md`) | its source, revision `d08f170`, compiled in |
| [Lua](https://www.lua.org) 5.4.8, as that plugin bundles it | Copyright (C) 1994-2025 Lua.org, PUC-Rio | MIT | `TOMB4/game/trng/particlesystem/lua/` | source |
| [Plugin_ClassicInventory](https://github.com/jacquesmn/trng_plugin_classicinventory) 1.2.0.0 | Copyright (C) 2018 Jacques Niemand | GPL-3.0-or-later | `TOMB4/game/newinv.cpp`, `TOMB4/game/trng/trng_classic_inventory.*`, the `CUST_CINV_*` reader in `trng_script_parser.cpp` | transcribed from its source; notice in each file |
| FLEP's C patches, as published by [FlexiblePatcher](https://github.com/FlexiblePatcher/FlexiblePatcher) (`Plugin_FlexiblePatcher/source/plugin_patcher/patches.cpp`) | the FlexiblePatcher project | GPL-3.0 | `TOMB4/game/objects/vehicles/minecart.cpp`, `TOMB4/game/objects/vehicles/quadbike.cpp`, `TOMB4/game/objects/vehicles/submarine.cpp`, `TOMB4/game/lara1gun.cpp`, `TOMB4/game/trng/trng_flep_weapons.*`, `TOMB4/game/traps.cpp`, `TOMB4/specific/drawroom.cpp`, `TOMB4/specific/specificfx.cpp`, `TOMB4/game/trng/trng_flep_horizon.*`, `TOMB4/game/trng/trng_flep_triggers.cpp`, `TOMB4/game/trng/trng_flep_objects.cpp`, `TOMB4/game/trng/trng_flep_patches.cpp` | transcribed from the C source a game's `patches.dll` carries; notice in each file |
| [Plugin_FreeClimbing](https://github.com/KrysB4k/Plugin_Freeclimbing) | Krys (KrysB4k) | GPL-3.0 | `TOMB4/game/trng/trng_freeclimbing.cpp` | reimplemented from the plugin's DLL; notice in the file |
| Plugin_Cranes, from the [TRNG Plugin SDK](http://www.trlevelmanager.eu/plugin_sdk.htm) | Paolone | **no formal licence** - see below | `TOMB4/game/trng/trng_cranes.cpp` | transcribed from the SDK's sample source; credit in the file |
| Plugin_Drones, from the same SDK | Paolone | **no formal licence** - see below | `TOMB4/game/trng/trng_drones.cpp` | transcribed from the SDK's source; credit in the file |
| Plugin_MechWarrior, from the same SDK | Paolone (the code), Psiko (the object) | **no formal licence** - see below | `TOMB4/game/trng/trng_mechwarrior.cpp` | transcribed from the SDK's source; credit in the file; no model or animation of the object is included |
| Plugin_SW_Robot, from the same SDK | Paolone | **no formal licence** - see below | `TOMB4/game/trng/trng_sw_robot.cpp` | transcribed from the SDK's source; credit in the file; no model or animation of the object is included |
| Plugin_Cleaner, from the same SDK | Paolone | **no formal licence** - see below | `TOMB4/game/trng/trng_cleaner_robot.cpp` | transcribed from the SDK's source; credit in the file; no model or animation of the object is included |
| I3DL2 reverb, from [OpenMPT](https://openmpt.org)'s `soundlib/plugins/dmo/I3DL2Reverb.cpp` | Copyright (c) 2004-2026, OpenMPT Project Developers and Contributors; Copyright (c) 1997-2003, Olivier Lapicque | BSD-3-Clause | `TOMB4/specific/i3dl2reverb.cpp` (licence reproduced in the file) | formulas and constants taken over |
| [stb_truetype](https://github.com/nothings/stb) 1.26 | Copyright (c) 2017 Sean Barrett | MIT or public domain (Unlicense), at your choice | `TOMB4/specific/thirdparty/stb_truetype.h` | source |
| stb_rect_pack 1.01, in Dear ImGui's slightly modified copy | Copyright (c) 2017 Sean Barrett | MIT or public domain (Unlicense), at your choice | `TOMB4/specific/thirdparty/stb_rect_pack.h` | source |
| bgfx's shader headers `bgfx_shader.sh`, `shaderlib.sh`, `common.sh` | Copyright 2011-2024 Branimir Karadzic | BSD-2-Clause | `TOMB4/shaders/` | copied by upstream; notices intact |

**Plugin_Cranes, Plugin_Drones, Plugin_MechWarrior, Plugin_SW_Robot and Plugin_Cleaner.** Paolone's Plugin SDK states no licence. Paolone gave its plugin sources out for others to build
on when he released TRNG 1.3.0.0 in 2017, and in March 2024 he published the sources of all his TRNG tools,
`Tomb_NextGeneration.dll` included, asking others to carry them on
([trlevelmanager.eu/trng_source.htm](http://www.trlevelmanager.eu/trng_source.htm): "Do a good action: adopt an
Engine!"). [TRNG - Community Edition](https://github.com/TombNextGeneration/TRNGCommunityEdition) builds on those
sources under GPL-3.0, and every GPL-3.0 plugin repository listed here redistributes the SDK's files. This port
treats all five the same way, with credit to Paolone. Should Paolone see it otherwise, please open an issue.

---

## 3. Libraries fetched at build time and linked into the engine

CMake downloads these when the project is configured (`TOMB4/CMakeLists.txt`); they are not part of this
repository. Every one is pinned there to the revision named here - change both together.

| component | revision | author / copyright | licence |
|---|---|---|---|
| [bgfx](https://github.com/bkaradzic/bgfx), [bx](https://github.com/bkaradzic/bx), [bimg](https://github.com/bkaradzic/bimg) | `befae614d`, `64dcc73`, `0d3cfc2` - the submodules of bgfx.cmake `v1.146.9299-547` | Copyright 2010-2026 Branimir Karadzic | BSD-2-Clause |
| [bgfx.cmake](https://github.com/bkaradzic/bgfx.cmake) (build scripts only) | `v1.146.9299-547` | | CC0-1.0 |
| from bimg's `3rdparty/`: [astc-encoder](https://github.com/ARM-software/astc-encoder) | as bimg | Copyright 2011-2024 Arm Limited | Apache-2.0 |
| from bgfx's `3rdparty/`: [metal-cpp](https://developer.apple.com/metal/cpp/) (headers; the Metal renderer) | as bgfx | Copyright 2020-2024 Apple Inc. | Apache-2.0 |
| from bgfx's `3rdparty/`: the [Vulkan headers](https://github.com/KhronosGroup/Vulkan-Headers) (`khronos/vulkan-local`) | as bgfx | Copyright 2015-2026 The Khronos Group Inc. | Apache-2.0 |
| from bgfx's `3rdparty/`: `webgpu.h` (`dawn/include/webgpu`) | as bgfx | Copyright (c) 2019, "WebGPU native" developers | BSD-3-Clause |
| from bgfx's `3rdparty/`: `h264.h` (a parser from [Wicked Engine](https://github.com/turanszkij/WickedEngine)) | as bgfx | Copyright (c) 2025 Turánszki János | MIT |
| [miniaudio](https://github.com/mackron/miniaudio) | 0.11.26 (`877ea4a`) | David Reid | public domain (Unlicense) or MIT No Attribution, at your choice |
| stb_vorbis 1.22, from miniaudio's `extras/` | as miniaudio | Copyright (c) 2017 Sean Barrett | MIT or public domain (Unlicense), at your choice |
| [SimpleIni](https://github.com/brofield/simpleini) | v4.28 (`2b09bcb`) | Copyright (c) 2006-2024 Brodie Thiesfield | MIT |
| [tiny-json](https://github.com/rafagafe/tiny-json) | `025cdde` (2021-06-18) | Copyright (c) 2018 Rafa Garcia | MIT |

**Built, but not in the engine binary:** the rest of bgfx's and bimg's `3rdparty/` folders (glslang, SPIRV-Cross,
SPIRV-Tools, glsl-optimizer, fcpp, meshoptimizer, Dear ImGui, nvtt, libsquish, dav1d, libavif and others) goes only
into `shaderc` and bgfx's other tools, which compile the shaders during the build and are not distributed - a
compiled shader is their output, not their code. miniz (in bimg) and bx's `ini.h` are compiled, but nothing of them
is linked into the engine.

---

## 4. Libraries shipped beside the engine, and system libraries

| component | version | author / copyright | licence | how |
|---|---|---|---|---|
| [SDL](https://www.libsdl.org) 3 | 3.4.22 | Copyright (C) 1997-2026 Sam Lantinga | zlib | dynamic library; a binary release ships it beside the engine |
| [sdl2-compat](https://github.com/libsdl-org/sdl2-compat) (the SDL2 interface over SDL 3) | 2.32.76 | Copyright (C) 2026 Sam Lantinga | zlib | dynamic library; a binary release ships it beside the engine |
| zlib, the C++ runtime and Apple's frameworks (Metal, OpenGL, Cocoa, CoreText, CoreGraphics, VideoToolbox and others) | | | | part of macOS; not distributed |

**The app (`manager/`, the game manager).** Besides the engine and the two libraries above, `Tomb4Ever.app` carries:

| component | author / copyright | licence | how |
|---|---|---|---|
| [Cinzel](https://github.com/NDISCOVER/Cinzel), the font of the words over the start-up picture | Copyright 2020 The Cinzel Project Authors | SIL Open Font License 1.1 | `Contents/Resources/fonts/Cinzel.ttf`, with its licence `Cinzel-OFL.txt` beside it |
| the start-up pictures | made for this project with Z-Image Turbo (Tongyi-MAI; the model is under the Apache License 2.0) | the model is not part of the app. The pictures are fan art that shows Lara Croft: free to share, **not for sale and not covered by the GPL**. Whoever sells copies of the program has to take them out; it runs without them | `Contents/Resources/splash/` |
| [tomb4_feature_extractor](https://github.com/SaracenOne/tomb4_feature_extractor), the manifest generator, with this port's changes | Copyright (c) 2023-4 Saracen | MIT | rewritten in Swift as part of the app's program (`manager/Sources/T4PCore/Extractor/`, log 1290; its three FURR syntax files and its tables are compiled in). No Python is in the app |
| the list of 153 known games (names, authors, dates), from [tomb4_manifest_directory](https://github.com/SaracenOne/tomb4_manifest_directory) | Copyright (c) 2024 Saracen | MIT | in `manager/Resources/manifests/index.json` |
| the app's icon | made for this project with Z-Image Turbo (as the start-up pictures), its figure cut out and set on a grey plate by `manager/tools/make_icon_silhouette.swift` | as the start-up pictures: fan art, not for sale, not covered by the GPL | `Contents/Resources/AppIcon.icns`, and in the engine's own bundle `Contents/Helpers/Tomb4Ever Game.app` |

The app shows these notices itself: "License" in its app menu (the GPL, a page of acknowledgements written for
players in `manager/Resources/licences/ACKNOWLEDGEMENTS.txt`, and this file).

---

## 5. Behaviour reimplemented from programs that ship with the games

To run the levels as their authors built them, the engine reimplements what the following programs do. They are
not part of this repository and **none of their code is copied** except where section 2 says so; their behaviour
was read from the files the games ship (DLLs, patched executables, scripts) and from their authors' documentation.
They are credited here with thanks.

| program | by |
|---|---|
| Tomb Raider Next Generation (TRNG), its Plugin SDK and NG_Center | Paolone |
| FLEP (FLExible Patcher) | Lwmte ([github.com/Lwmte/flep](https://github.com/Lwmte/flep), GPL-3.0) |
| TREP (Tomb Raider Engine Patcher) with FURR and eSSe | the TREP authors |
| Plugin_AkyVMix01, 02, 03 | AkyV |
| Plugin_TokyoSU, Plugin_ObjectHelper | TokyoSU |
| Plugin_AODfanChocolateFanTR1, Plugin_ChocolateFanFlareSFX | ChocolateFan |
| Plugin_Rollingball, Plugin_Blade, Plugin_AutomaticFov, Plugin_Kitten and the other plugins the installed games use | their authors |

---

## 6. Not included: game data and trademarks

This repository contains **no game data**. The custom levels, their scripts, textures, sounds and music, and the
executables and DLLs that come with them belong to their authors and are downloaded from their authors' release
pages; the engine runs a game from the player's own copy. Nothing of the original *Tomb Raider* games is included.

This is an **unofficial fan project**, free of charge. The original game, Tomb Raider: The Last Revelation, was
developed by Core Design Ltd. and published by Eidos Interactive. Today Tomb Raider and Lara Croft belong to Crystal
Dynamics or its affiliates. The studio is part of Embracer Group's Fellowship Entertainment. This project is not
affiliated with, sponsored by, or endorsed by any of these companies.

---

## 7. What a release has to carry

**A source release** (this repository): [`LICENSE`](LICENSE) and this file. The notices in sections 2 and 3 travel
with the source files that carry them; CMake fetches the libraries of section 3 with their own licence files.

**A binary release** (the engine built for macOS) must also include:

* [`LICENSE`](LICENSE) (GPL-3.0) and this file, whose section 8 holds the licence texts the BSD, MIT, Apache and
  zlib licences require to accompany a binary;
* the source, or a written offer of it: a link to this repository at the release's tag. As the libraries of
  sections 3 and 4 are part of the corresponding source, a release names their exact versions (with links to their
  public sources); those of section 3 are pinned in `TOMB4/CMakeLists.txt`;
* the SDL 3 and sdl2-compat dynamic libraries (section 4);
* the notice of section 6 (unofficial, not sponsored or endorsed, whose Tomb Raider is) where people meet the release: its page and the disk image.

None of the Apache-2.0 components ships a `NOTICE` file, so there is no further notice to reproduce.

---

## 8. Licence texts

The GNU General Public License, version 3, which covers this project and the GPL-3.0 components of section 2, is in
[`LICENSE`](LICENSE). The other licences follow, each copied from the component's own licence file.

### 8.1 BSD-2-Clause - bgfx, bx, bimg and bgfx's shader headers

The same text, with the same copyright line, is the licence of all three libraries.

```text
Copyright 2010-2026 Branimir Karadzic

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

   1. Redistributions of source code must retain the above copyright notice, this
      list of conditions and the following disclaimer.

   2. Redistributions in binary form must reproduce the above copyright notice,
      this list of conditions and the following disclaimer in the documentation
      and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT,
INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED
OF THE POSSIBILITY OF SUCH DAMAGE.
```

### 8.2 Apache License 2.0 - astc-encoder, metal-cpp, the Vulkan headers

Copyright 2011-2024 Arm Limited (astc-encoder); Copyright 2020-2024 Apple Inc. (metal-cpp); Copyright 2015-2026 The Khronos Group Inc. (Vulkan headers). The licence text, as astc-encoder ships it:

```text
Apache License
                           Version 2.0, January 2004
                        http://www.apache.org/licenses/

TERMS AND CONDITIONS FOR USE, REPRODUCTION, AND DISTRIBUTION

   1. Definitions.

      "License" shall mean the terms and conditions for use, reproduction,
      and distribution as defined by Sections 1 through 9 of this document.

      "Licensor" shall mean the copyright owner or entity authorized by
      the copyright owner that is granting the License.

      "Legal Entity" shall mean the union of the acting entity and all
      other entities that control, are controlled by, or are under common
      control with that entity. For the purposes of this definition,
      "control" means (i) the power, direct or indirect, to cause the
      direction or management of such entity, whether by contract or
      otherwise, or (ii) ownership of fifty percent (50%) or more of the
      outstanding shares, or (iii) beneficial ownership of such entity.

      "You" (or "Your") shall mean an individual or Legal Entity
      exercising permissions granted by this License.

      "Source" form shall mean the preferred form for making modifications,
      including but not limited to software source code, documentation
      source, and configuration files.

      "Object" form shall mean any form resulting from mechanical
      transformation or translation of a Source form, including but
      not limited to compiled object code, generated documentation,
      and conversions to other media types.

      "Work" shall mean the work of authorship, whether in Source or
      Object form, made available under the License, as indicated by a
      copyright notice that is included in or attached to the work
      (an example is provided in the Appendix below).

      "Derivative Works" shall mean any work, whether in Source or Object
      form, that is based on (or derived from) the Work and for which the
      editorial revisions, annotations, elaborations, or other modifications
      represent, as a whole, an original work of authorship. For the purposes
      of this License, Derivative Works shall not include works that remain
      separable from, or merely link (or bind by name) to the interfaces of,
      the Work and Derivative Works thereof.

      "Contribution" shall mean any work of authorship, including
      the original version of the Work and any modifications or additions
      to that Work or Derivative Works thereof, that is intentionally
      submitted to Licensor for inclusion in the Work by the copyright owner
      or by an individual or Legal Entity authorized to submit on behalf of
      the copyright owner. For the purposes of this definition, "submitted"
      means any form of electronic, verbal, or written communication sent
      to the Licensor or its representatives, including but not limited to
      communication on electronic mailing lists, source code control systems,
      and issue tracking systems that are managed by, or on behalf of, the
      Licensor for the purpose of discussing and improving the Work, but
      excluding communication that is conspicuously marked or otherwise
      designated in writing by the copyright owner as "Not a Contribution."

      "Contributor" shall mean Licensor and any individual or Legal Entity
      on behalf of whom a Contribution has been received by Licensor and
      subsequently incorporated within the Work.

   2. Grant of Copyright License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      copyright license to reproduce, prepare Derivative Works of,
      publicly display, publicly perform, sublicense, and distribute the
      Work and such Derivative Works in Source or Object form.

   3. Grant of Patent License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      (except as stated in this section) patent license to make, have made,
      use, offer to sell, sell, import, and otherwise transfer the Work,
      where such license applies only to those patent claims licensable
      by such Contributor that are necessarily infringed by their
      Contribution(s) alone or by combination of their Contribution(s)
      with the Work to which such Contribution(s) was submitted. If You
      institute patent litigation against any entity (including a
      cross-claim or counterclaim in a lawsuit) alleging that the Work
      or a Contribution incorporated within the Work constitutes direct
      or contributory patent infringement, then any patent licenses
      granted to You under this License for that Work shall terminate
      as of the date such litigation is filed.

   4. Redistribution. You may reproduce and distribute copies of the
      Work or Derivative Works thereof in any medium, with or without
      modifications, and in Source or Object form, provided that You
      meet the following conditions:

      (a) You must give any other recipients of the Work or
          Derivative Works a copy of this License; and

      (b) You must cause any modified files to carry prominent notices
          stating that You changed the files; and

      (c) You must retain, in the Source form of any Derivative Works
          that You distribute, all copyright, patent, trademark, and
          attribution notices from the Source form of the Work,
          excluding those notices that do not pertain to any part of
          the Derivative Works; and

      (d) If the Work includes a "NOTICE" text file as part of its
          distribution, then any Derivative Works that You distribute must
          include a readable copy of the attribution notices contained
          within such NOTICE file, excluding those notices that do not
          pertain to any part of the Derivative Works, in at least one
          of the following places: within a NOTICE text file distributed
          as part of the Derivative Works; within the Source form or
          documentation, if provided along with the Derivative Works; or,
          within a display generated by the Derivative Works, if and
          wherever such third-party notices normally appear. The contents
          of the NOTICE file are for informational purposes only and
          do not modify the License. You may add Your own attribution
          notices within Derivative Works that You distribute, alongside
          or as an addendum to the NOTICE text from the Work, provided
          that such additional attribution notices cannot be construed
          as modifying the License.

      You may add Your own copyright statement to Your modifications and
      may provide additional or different license terms and conditions
      for use, reproduction, or distribution of Your modifications, or
      for any such Derivative Works as a whole, provided Your use,
      reproduction, and distribution of the Work otherwise complies with
      the conditions stated in this License.

   5. Submission of Contributions. Unless You explicitly state otherwise,
      any Contribution intentionally submitted for inclusion in the Work
      by You to the Licensor shall be under the terms and conditions of
      this License, without any additional terms or conditions.
      Notwithstanding the above, nothing herein shall supersede or modify
      the terms of any separate license agreement you may have executed
      with Licensor regarding such Contributions.

   6. Trademarks. This License does not grant permission to use the trade
      names, trademarks, service marks, or product names of the Licensor,
      except as required for reasonable and customary use in describing the
      origin of the Work and reproducing the content of the NOTICE file.

   7. Disclaimer of Warranty. Unless required by applicable law or
      agreed to in writing, Licensor provides the Work (and each
      Contributor provides its Contributions) on an "AS IS" BASIS,
      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or
      implied, including, without limitation, any warranties or conditions
      of TITLE, NON-INFRINGEMENT, MERCHANTABILITY, or FITNESS FOR A
      PARTICULAR PURPOSE. You are solely responsible for determining the
      appropriateness of using or redistributing the Work and assume any
      risks associated with Your exercise of permissions under this License.

   8. Limitation of Liability. In no event and under no legal theory,
      whether in tort (including negligence), contract, or otherwise,
      unless required by applicable law (such as deliberate and grossly
      negligent acts) or agreed to in writing, shall any Contributor be
      liable to You for damages, including any direct, indirect, special,
      incidental, or consequential damages of any character arising as a
      result of this License or out of the use or inability to use the
      Work (including but not limited to damages for loss of goodwill,
      work stoppage, computer failure or malfunction, or any and all
      other commercial damages or losses), even if such Contributor
      has been advised of the possibility of such damages.

   9. Accepting Warranty or Additional Liability. While redistributing
      the Work or Derivative Works thereof, You may choose to offer,
      and charge a fee for, acceptance of support, warranty, indemnity,
      or other liability obligations and/or rights consistent with this
      License. However, in accepting such obligations, You may act only
      on Your own behalf and on Your sole responsibility, not on behalf
      of any other Contributor, and only if You agree to indemnify,
      defend, and hold each Contributor harmless for any liability
      incurred by, or claims asserted against, such Contributor by reason
      of your accepting any such warranty or additional liability.
```

### 8.3 BSD-3-Clause - webgpu.h

```text
BSD 3-Clause License

Copyright (c) 2019, "WebGPU native" developers
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### 8.4 BSD-3-Clause - OpenMPT's I3DL2 reverb

```text
Copyright (c) 2004-2026, OpenMPT Project Developers and Contributors
Copyright (c) 1997-2003, Olivier Lapicque
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the OpenMPT project nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### 8.5 MIT - h264.h

```text
Copyright(c) 2025 Turánszki János

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files(the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions :

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

### 8.6 MIT - SimpleIni

```text
The MIT License (MIT)

Copyright (c) 2006-2024 Brodie Thiesfield

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
the Software, and to permit persons to whom the Software is furnished to do so,
subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

### 8.7 MIT - tiny-json

```text
MIT License

Copyright (c) 2018 Rafa Garcia

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### 8.8 MIT - Lua

```text
Copyright (C) 1994-2025 Lua.org, PUC-Rio.

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

### 8.9 Public domain (Unlicense) or MIT No Attribution - miniaudio

```text
This software is available as a choice of the following licenses. Choose
whichever you prefer.

===============================================================================
ALTERNATIVE 1 - Public Domain (www.unlicense.org)
===============================================================================
This is free and unencumbered software released into the public domain.

Anyone is free to copy, modify, publish, use, compile, sell, or distribute this
software, either in source code form or as a compiled binary, for any purpose,
commercial or non-commercial, and by any means.

In jurisdictions that recognize copyright laws, the author or authors of this
software dedicate any and all copyright interest in the software to the public
domain. We make this dedication for the benefit of the public at large and to
the detriment of our heirs and successors. We intend this dedication to be an
overt act of relinquishment in perpetuity of all present and future rights to
this software under copyright law.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

For more information, please refer to <http://unlicense.org/>

===============================================================================
ALTERNATIVE 2 - MIT No Attribution
===============================================================================
Copyright 2025 David Reid

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### 8.10 MIT or public domain (Unlicense) - stb_truetype, stb_rect_pack, stb_vorbis

The same text in all three files.

```text
ALTERNATIVE A - MIT License
Copyright (c) 2017 Sean Barrett
Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
------------------------------------------------------------------------------
ALTERNATIVE B - Public Domain (www.unlicense.org)
This is free and unencumbered software released into the public domain.
Anyone is free to copy, modify, publish, use, compile, sell, or distribute this
software, either in source code form or as a compiled binary, for any purpose,
commercial or non-commercial, and by any means.
In jurisdictions that recognize copyright laws, the author or authors of this
software dedicate any and all copyright interest in the software to the public
domain. We make this dedication for the benefit of the public at large and to
the detriment of our heirs and successors. We intend this dedication to be an
overt act of relinquishment in perpetuity of all present and future rights to
this software under copyright law.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

### 8.11 zlib - SDL 3 and sdl2-compat

SDL 3:

```text
Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>
  
This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:
  
1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required. 
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

sdl2-compat:

```text
Copyright (C) 2026 Sam Lantinga <slouken@libsdl.org>

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required. 
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

bgfx.cmake's build scripts are under CC0-1.0, which asks for no notice; they are not part of a binary.
