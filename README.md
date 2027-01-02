<h1 align="center">KKS-in-C</h1>

<p align="center">
  <strong>A native C17 viewer for Koikatsu Sunshine character cards</strong>
</p>

<p align="center">
  <strong>English</strong> · <a href="README.zh-CN.md">简体中文</a>
</p>

<p align="center">
  <a href="docs/BUILD.md"><img alt="Windows x64" src="https://img.shields.io/badge/Platform-Windows_x64-1861a5?style=flat-square"></a>
  <a href="CMakeLists.txt"><img alt="C17" src="https://img.shields.io/badge/Language-C17-355b92?style=flat-square&amp;logo=c&amp;logoColor=white"></a>
  <a href="CMakeLists.txt"><img alt="CMake 3.23+" src="https://img.shields.io/badge/CMake-3.23%2B-155f63?style=flat-square&amp;logo=cmake&amp;logoColor=white"></a>
  <a href="LICENSE"><img alt="Apache License 2.0" src="https://img.shields.io/badge/License-Apache--2.0-b45614?style=flat-square"></a>
  <a href="https://github.com/expldfsh/KKS-in-C/stargazers"><img alt="GitHub stars" src="https://img.shields.io/github/stars/expldfsh/KKS-in-C?style=flat-square&amp;logo=github&amp;label=Stars&amp;color=7254ac"></a>
  <br>
  <a href="src/render.c"><img alt="SDL3 GPU" src="https://img.shields.io/badge/GPU-SDL3-036767?style=flat-square"></a>
  <a href="CMakeLists.txt"><img alt="Vulkan with SPIR-V" src="https://img.shields.io/badge/Vulkan-SPIR--V-9c2838?style=flat-square&amp;logo=vulkan&amp;logoColor=white"></a>
  <a href="CMakeLists.txt"><img alt="Direct3D 12 with DXIL" src="https://img.shields.io/badge/Direct3D_12-DXIL-266840?style=flat-square"></a>
  <a href="shaders/toon.hlsl"><img alt="HLSL toon shading" src="https://img.shields.io/badge/HLSL-Toon-674599?style=flat-square"></a>
  <a href="src/render.c"><img alt="Up to 4x MSAA" src="https://img.shields.io/badge/MSAA-up_to_4%C3%97-385a7d?style=flat-square"></a>
  <a href="docs/README.md"><img alt="Offline viewer" src="https://img.shields.io/badge/Runtime-Offline-0b6c55?style=flat-square"></a>
</p>

<p align="center">
  <a href="docs/README.md">Viewer guide</a> ·
  <a href="docs/BUILD.md">Build &amp; test</a> ·
  <a href="docs/ARCHITECTURE.md">Architecture</a> ·
  <a href="SOURCES.md">Source credits</a>
</p>

Drop a character PNG into **KKS-in-C** to explore the character in 3D. Orbit the camera, switch saved outfits and try a pose. Everything runs locally, with no Unity runtime, game process, plugin loader or model export step.

> **Bring your own assets.** This repository does **not** contain, host or distribute any game models, textures, animations, character cards, mods or other proprietary game files. You are responsible for supplying your own legally acquired assets.

## Quick start

You'll need Windows x64, a Vulkan or Direct3D 12 driver and a local KKS installation. If you have the portable ZIP, extract it and run `KKS-in-C.exe`. To build from source, install the [Windows build tools](docs/BUILD.md) and run

```powershell
.\build.cmd
.\build\KKS-in-C.exe
```

1. Choose the KKS folder containing `abdata`. Use **English** in the upper right to switch languages.
2. Drop an original character PNG or open **Library**. Try a stock card from `DefaultData/chara/female` first.
3. **Left drag** to orbit, **right drag** to pan and **scroll** to zoom. **Right click** to toggle the menu.

## What you can explore

- **Outfits and accessories.** Switch saved outfits or drop an outfit PNG onto a character to try it on. Keep the character’s hair and head accessories, toggle individual layers and restore the saved look. Both cards stay untouched.
- **Pose and motion.** Start in the T-pose, select a local standing preset, change eye expressions or move the pointer across dynamic hair and cloth.
- **Materials and light.** Inspect the result from any angle with adjustable field of view, brightness and background color. See missing parts and material overrides in **Part details**.

The viewer targets the standard female KKS rig. Custom shaders, zipmod dependencies and plugin-authored data have partial support. [Compatibility and troubleshooting](docs/README.md#troubleshooting) covers common differences.

## How a card becomes a frame

The picture ends at PNG’s `IEND` chunk. The data after it describes the character. [The card reader](src/card.c) decodes that data, [the resolver](src/resolve.c) finds parts in local bundles and zipmods, and [the assembler](src/actor.c) binds them to a shared rig. [The renderer](src/render.c) draws it with HLSL on either GPU backend.

[Follow a sleeve from its card entry to the screen →](docs/ARCHITECTURE.md)

## License

KKS-in-C is an independent project licensed under [Apache-2.0](LICENSE). [Third-party components](SOURCES.md) retain their own licenses. No rights to game or user assets are granted.
