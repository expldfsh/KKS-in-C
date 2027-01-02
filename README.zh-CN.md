<h1 align="center">KKS-in-C</h1>

<p align="center">
  <strong>用 C17 从一张 Koikatsu Sunshine 角色卡实时重建 3D 角色</strong>
</p>

<p align="center">
  <a href="README.md">English</a> · <strong>简体中文</strong>
</p>

<p align="center">
  <a href="docs/BUILD.zh-CN.md"><img alt="Windows x64" src="https://img.shields.io/badge/Platform-Windows_x64-1861a5?style=flat-square"></a>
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
  <a href="docs/README.zh-CN.md"><img alt="Offline viewer" src="https://img.shields.io/badge/Runtime-Offline-0b6c55?style=flat-square"></a>
</p>

<p align="center">
  <a href="docs/README.zh-CN.md">使用指南</a> ·
  <a href="docs/BUILD.zh-CN.md">构建与测试</a> ·
  <a href="docs/ARCHITECTURE.zh-CN.md">架构导读</a> ·
  <a href="SOURCES.zh-CN.md">来源与许可</a>
</p>

把角色 PNG 拖进 **KKS-in-C**，就能环绕查看 3D 角色、切换装扮、试用姿势。所有处理都在本机完成，无需启动游戏、运行 Unity 或插件，也无需提前导出模型。

> **请自备素材。** 本仓库**不包含、不托管、不分发**任何游戏模型、纹理、动画、角色卡、Mod 或其他专有游戏文件。用户需自行提供合法取得的素材，并对其使用负责。

## 快速开始

需要 Windows x64、支持 Vulkan 或 Direct3D 12 的显卡驱动，以及本机的 KKS 安装目录。有便携包时，解压并运行 `KKS-in-C.exe` 即可。从源码构建时，先安装 [Windows 构建工具](docs/BUILD.zh-CN.md)，再运行

```powershell
.\build.cmd
.\build\KKS-in-C.exe
```

1. 选择包含 `abdata` 的 KKS 文件夹。右上角可以切换中英文。
2. 拖入原始角色 PNG，或打开**角色库**。首次使用可以先试 `DefaultData/chara/female` 中的默认卡。
3. **左键拖动**环绕，**右键拖动**平移，**滚轮**缩放。**单击右键**展开或收起菜单。

## 查看角色

- **装扮与饰品**　切换卡内装扮，或在打开角色后拖入服装卡试穿。保留角色发型和头部饰品，支持逐件开关和恢复原装。两张卡都不会被改写。
- **姿势与动态**　从 T 字姿势开始，切换本地预设站姿、调整眼部表情，或用光标轻扫带动态骨骼的头发与衣摆。
- **材质与光照**　调整视场角、亮度和背景颜色，从各个角度观察细节。在**部件信息**中查看缺失部件与材质覆盖情况。

查看器主要支持标准女性 KKS 骨架。自定义着色器、zipmod 依赖和插件写入的数据仅部分兼容。具体差异见[使用指南](docs/README.zh-CN.md#常见问题)。

## 从卡片到画面

PNG 的图像在 `IEND` 块结束，描述角色的数据紧随其后。[卡片解析器](src/card.c) 读取这些数据，[资源解析器](src/resolve.c) 在本地资源包和 zipmod 中定位部件，[装配模块](src/actor.c) 将部件绑定到同一套骨架，最后由[渲染器](src/render.c) 在两种图形后端上用 HLSL 绘制角色。

[跟着一只衣袖，从卡片编号读到屏幕像素 →](docs/ARCHITECTURE.zh-CN.md)

## 开源许可

KKS-in-C 是采用 [Apache-2.0](LICENSE) 许可的独立项目。[第三方组件](SOURCES.zh-CN.md) 保留各自的许可证。项目许可不授予任何游戏或用户素材的使用权。
