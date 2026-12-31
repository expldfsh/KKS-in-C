# 源码来源与许可

[English](SOURCES.md) · **简体中文**

KKS-in-C 的原创代码和文档采用 [Apache 许可证 2.0 版](LICENSE)，以英文原文为准。第三方组件保留各自的许可证。项目许可证不涵盖任何游戏或用户素材。

## 改编自 ZZZ-in-C 的代码

[ZZZ-in-C](https://github.com/expldfsh/ZZZ-in-C) 采用 [Apache-2.0](licenses/ZZZ-in-C.txt)。以下版本均无单独的 NOTICE 文件。

| 上游版本 | 本项目的改动 |
| --- | --- |
| `4e59653ff6870ad135186b846c28371895bdc600` | 将 `src/core/math3.h` 适配为 `src/math3.h`，在列向量运算基础上加入反向深度投影。构建脚本、CMake 工程和依赖配置精简为本查看器所需的工具链、静态依赖及测试。 |
| `b0a6d3bd5a10d7ce2a71db4be0aebe62f37b8cc7` | `src/menu.c` 沿用 `src/ui/menu.c` 的布局、行高、色板和选中标记，改用本项目的事件处理、文字绘制和 GPU 合成。 |
| `3fecf4f079c62c5b1678ef6c613c9f17a28496db` | 同一菜单的取色面板改编自 `src/ui/color_panel.c`，改用 24 位 RGB 和双倍分辨率 GDI 位图。右键单击和拖动平移的区分也参考了该版本查看器。 |

## 构建依赖

源码树中的 `cmake/deps.cmake` 固定下载地址和 SHA-256 校验值。便携包的 `licenses/` 目录附带运行时依赖的许可声明。

| 组件 | 用途 | 许可 |
| --- | --- | --- |
| [SDL 3.2.28](https://github.com/libsdl-org/SDL/tree/release-3.2.28) | 窗口、输入、线程和 GPU | zlib |
| [miniz 3.0.2](https://github.com/richgel999/miniz/tree/3.0.2) | ZIP 归档和 CRC 校验 | MIT |
| [stb_image f056911](https://github.com/nothings/stb/tree/f0569113c93ad095470c54bf34a17b36646bbbb5) | 图像解码 | MIT 或公有领域 |
| [DirectX Shader Compiler v1.8.2505.1](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.8.2505.1) | 仅在构建时编译 HLSL | 见编译器发行包内的许可声明 |

构建时会修改 SDL Vulkan 后端的构建副本，禁用存活 GPU 资源的搬移，保留分配池和空闲区域复用。下载的源码保持原样。

## 素材

本仓库**不包含、不托管、不分发**游戏模型、纹理、动画、角色卡、Mod 或其他专有游戏文件。用户需自行提供合法取得的素材，并对其使用负责。KKS-in-C 是独立项目，与游戏发行方及 Mod 作者无隶属关系。
