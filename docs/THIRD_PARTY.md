# Third-Party Code and Its Terms

What a ROM built with this engine contains that others wrote, on what terms, and what a game that distributes a ROM must carry with it. The engine's own code is under the MIT licence (the [README](../README.md#license)). Every quotation below is copied from the file it names, in this repository unless it says where else it was read; nothing is paraphrased. This page is not legal advice: read the files themselves before you distribute a ROM.

Checked on 2026-12-05 (Phase 4 T1; the tools' entries again in T3) against the linker maps of the demo's, `examples/minimal`'s and `examples/t3d`'s release builds: the "Linked" lines say which of them link a component.

## Libraries linked into a ROM

### libdragon (`libdragon/`, a git submodule)

Linked into every ROM. Its terms, from `libdragon/LICENSE.md`:

```text
This is free and unencumbered software released into the public domain.

Anyone is free to copy, modify, publish, use, compile, sell, or
distribute this software, either in source code form or as a compiled
binary, for any purpose, commercial or non-commercial, and by any
means.

In jurisdictions that recognize copyright laws, the author or authors
of this software dedicate any and all copyright interest in the
software to the public domain. We make this dedication for the benefit
of the public at large and to the detriment of our heirs and
successors. We intend this dedication to be an overt act of
relinquishment in perpetuity of all present and future rights to this
software under copyright law.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR
OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
OTHER DEALINGS IN THE SOFTWARE.

For more information, please refer to <http://unlicense.org>
```

Parts of libdragon carry notices of their own, in their source files:

- **Opus** (`libdragon/src/audio/opus/`, linked as `libopus.o`): linked into the demo, `examples/minimal` and `examples/t3d` (their maps list it, with `wav64_opus.o`): libdragon's `.wav64` support, which the engine's sound module links into every game, brings the Opus decoder with it, even in a game that turns audio off. Each of its source files names its copyright holders (CSIRO, the Xiph.Org Foundation, Gregory Maxwell, Timothy B. Terriberry, Jean-Marc Valin, Mark Borgerding and others). Their conditions, from `libdragon/src/audio/opus/celt.c`:

  ```text
     Redistribution and use in source and binary forms, with or without
     modification, are permitted provided that the following conditions
     are met:

     - Redistributions of source code must retain the above copyright
     notice, this list of conditions and the following disclaimer.

     - Redistributions in binary form must reproduce the above copyright
     notice, this list of conditions and the following disclaimer in the
     documentation and/or other materials provided with the distribution.
  ```

  The second condition covers a ROM. Which of the directory's files `libopus.o` is built from was not checked here.
- **FatFs** (`libdragon/src/fatfs/`, linked as `ff.o` and `ffunicode.o`): linked into all three. Its condition, from `libdragon/src/fatfs/License.md`:

  ```text
  / 1. Redistributions of source code must retain the above copyright notice,
  /    this condition and the following disclaimer.
  ```

- **libxm** (`libdragon/src/audio/libxm/`): linked only into a game that plays XM music (`xm64`); none of the three does. Its header says it may be redistributed and modified "under the terms of the Do What The Fuck You Want To Public License, Version 2" (`libdragon/src/audio/libxm/xm.h`).
- **The video decoders** (`libdragon/src/video/`): linked only into a game that plays video; none does.

### Tiny3D (`external/tiny3d`, a git submodule)

Linked only into a game that switches Tiny3D on (`make T3D=1`, `GAME_T3D_DEFAULT := 1`, `GAME_T3D := 1`; [RENDER_PATHS.md](RENDER_PATHS.md)), and then only what the game calls: the demo's default build (its valley, since 2026-12-06), `examples/t3d`, `examples/lighting` and `examples/materials` link it; the demo built with `T3D=0` and `examples/minimal` do not. Its terms, from `external/tiny3d/LICENSE`:

```text
Copyright (c) 2023 Max Bebök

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

**A ROM built with Tiny3D is a copy of a substantial portion of it**: a game that distributes such a ROM includes this notice with it (in its documentation, a credits screen, or a file beside the ROM).

### The toolchain's libraries

Every ROM also links parts of the toolchain's newlib (`libc.a`, `libm.a`) and GCC's `libgcc.a` (the maps list their members). Their terms are those of the toolchain image's newlib and GCC (`ghcr.io/dragonminded/libdragon:preview`). They are not reproduced here and were not checked in this stage.

## Tools that are not linked

These run on the developer's machine or in the build container. No byte of them is in a ROM; their licences govern their own use.

- **Fast64** ([Fast-64/fast64](https://github.com/Fast-64/fast64)), the Blender add-on used to author Tiny3D models' materials ([BLENDER_SETUP.md](BLENDER_SETUP.md)), is a tool, not linked. No file of Fast64's is committed here (the pipeline's batch runs used a clone under the ignored `build/`); `tools/model_check.py` and `tools/blender_model_export.py` list the names and the order of some of Fast64's settings (render-mode presets, texture formats, combiner inputs), so that they can read the files Fast64 writes. Its terms are in its repository's `LICENSE.txt`, read at commit `4851cd3` (not in this repository), which begins "GNU GENERAL PUBLIC LICENSE / Version 3, 29 June 2007". What a ROM receives from it: a model's `.glb` holds the material settings Fast64 stored on the developer's materials (as glTF custom properties), and the `.t3dm` the importer makes from them; no code of Fast64's. Its material library (`f3d_material_library.blend`, node groups that a `.blend` with Fast64 materials links to) is not in any file of this repository or a ROM: the template and the example's model are scripts that build their scenes in the developer's Blender, with the developer's Fast64. How the licence applies to files made with the tool is not interpreted here. **Blender** itself is a tool too.
- **`gltf_to_t3d`**, Tiny3D's model importer (`external/tiny3d/tools/gltf_importer/`; MIT, Tiny3D's licence above), runs at build time and writes `.t3dm` files. It bundles libraries of its own in `external/tiny3d/tools/gltf_importer/src/lib/` (meshoptimizer, cgltf, lodepng, nlohmann's JSON, a triangle stripper with its own `LICENSE` file, a BVH builder). They are part of the tool, not of a ROM.
- libdragon's asset tools (`mksprite`, `audioconv64`, `mkfont`, `mkdfs`, `n64tool`) and the engine's own Python tools write the ROM's data and container; they are not linked into it.
