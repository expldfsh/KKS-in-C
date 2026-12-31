# Source credits and licenses

**English** · [简体中文](SOURCES.zh-CN.md)

KKS-in-C's original code and documentation are licensed under the [Apache License, Version 2.0](LICENSE). Third-party components retain their respective licenses. The license covers no game or user assets.

## Code adapted from ZZZ-in-C

[ZZZ-in-C](https://github.com/expldfsh/ZZZ-in-C) is licensed under [Apache-2.0](licenses/ZZZ-in-C.txt). The following revisions have no separate NOTICE file.

| Upstream revision | What changed here |
| --- | --- |
| `4e59653ff6870ad135186b846c28371895bdc600` | `src/core/math3.h` became `src/math3.h`. The column-vector math now includes a reversed depth projection. The build script, CMake project and dependency setup were narrowed to this viewer's tools, static dependencies and tests. |
| `b0a6d3bd5a10d7ce2a71db4be0aebe62f37b8cc7` | `src/menu.c` adapts the layout, row metrics, palette and selection marks of `src/ui/menu.c` with local input handling, text drawing and GPU composition. |
| `3fecf4f079c62c5b1678ef6c613c9f17a28496db` | The same menu adapts `src/ui/color_panel.c` to 24-bit RGB and a double-resolution GDI bitmap. The viewer also follows the upstream distinction between a right click and a pan. |

## Build inputs

The source tree's `cmake/deps.cmake` pins the URLs and SHA-256 digests. Portable builds include the runtime dependency notices in `licenses/`.

| Component | Role | License |
| --- | --- | --- |
| [SDL 3.2.28](https://github.com/libsdl-org/SDL/tree/release-3.2.28) | Window, input, threads and GPU | zlib |
| [miniz 3.0.2](https://github.com/richgel999/miniz/tree/3.0.2) | ZIP archives and CRC checks | MIT |
| [stb_image f056911](https://github.com/nothings/stb/tree/f0569113c93ad095470c54bf34a17b36646bbbb5) | Image decoding | MIT or public domain |
| [DirectX Shader Compiler v1.8.2505.1](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.8.2505.1) | HLSL compilation at build time only | See the compiler distribution's licenses |

The build modifies a generated copy of SDL's Vulkan backend to disable relocation of live GPU resources. Allocation pooling and reuse remain enabled. The downloaded sources stay intact.

## Assets

This repository does **not** contain, host or distribute game models, textures, animations, character cards, mods or other proprietary game files. Users supply their own legally acquired assets and are responsible for their use. KKS-in-C is an independent project with no affiliation to the game publisher or mod authors.
