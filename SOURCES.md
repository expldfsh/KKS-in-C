# 来源与许可

Windows 工程参考 ZZZ-in-C 的提交 `4e59653ff6870ad135186b846c28371895bdc600`。该版本无独立 NOTICE。

- `src/math3.h` 原样沿用 `src/core/math3.h` 的列向量矩阵与四元数运算。
- `build.cmd`、`CMakeLists.txt`、`cmake/deps.cmake` 改编自上游同名文件，仅保留本项目的工具链、静态依赖、缓存校验及测试流程。
- `src/menu.c` 参考 ZZZ-in-C 提交 `b0a6d3bd5a10d7ce2a71db4be0aebe62f37b8cc7` 的 `src/ui/menu.c`，沿用布局、行高、色板及选中标记。改用本项目的文字绘制、事件处理与独立 GPU 合成。该版本无独立 NOTICE。
- `src/menu.c` 的背景取色面板改编自 ZZZ-in-C 提交 `3fecf4f079c62c5b1678ef6c613c9f17a28496db` 的 `src/ui/color_panel.c`。改用 24 位 RGB、GDI 双倍分辨率位图和本项目的菜单输入。右键点击与拖动的区分参考该版本查看器。该版本无独立 NOTICE。
- 以上文件的上游部分遵循 [Apache-2.0](licenses/ZZZ-in-C.txt)。本清单不指定整个项目的许可证。

构建期从下列发行源校验 SHA-256，亦可将同名原包放在 `.local/downloads` 离线构建。具体 URL、版本及散列见 cmake/deps.cmake。

| 依赖 | 用途 | 许可 |
| --- | --- | --- |
| SDL 3.2.28 | 窗口、线程与 GPU。构建时修改 Vulkan 后端副本，禁用存活 GPU 资源的搬移，保留分配池，详见 `cmake/deps.cmake` | zlib |
| miniz 3.0.2 | ZIP、CRC | MIT |
| stb_image f056911 | 图像解码 | MIT 或公有领域 |
| DirectXShaderCompiler v1.8.2505.1 | 构建期 HLSL 编译，不随程序发行 | LLVM 等，见发行包内声明 |

运行时数据由用户自行提供。游戏文件、归档、卡片与派生产物均不随工程分发。
