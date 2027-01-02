# 在 Windows 上构建与测试

[English](BUILD.md) · **简体中文**

## 从源码构建

安装 Visual Studio 或 Build Tools，选择**使用 C++ 的桌面开发**，包含 x64 MSVC 工具链、Windows SDK、CMake 3.23 或更高版本以及 Ninja。在仓库根目录打开 PowerShell 并运行

```powershell
.\build.cmd
.\build\KKS-in-C.exe
```

[build.cmd](../build.cmd) 会定位 Visual Studio，用 Ninja 配置 C17 Release 构建，编译查看器，并运行 CTest 的 `core` 和 `mods` 两组测试。测试使用合成数据，构建和运行这两组测试均无需安装游戏。

| 命令 | 结果 |
| --- | --- |
| `.\build.cmd` | 在 `build\` 下增量构建并运行测试 |
| `.\build.cmd rebuild` | 先清理构建目标，再编译和测试 |
| `.\build.cmd dist` | 构建、测试、安装到 `dist\`，并生成 `dist\KKS-in-C-win-x64.zip` |

[打包清单](../cmake/portable.cmake) 只包含查看器、双语离线指南、项目许可和依赖声明。请分发生成的 ZIP。直接打包运行过程序的目录可能会带上个人设置。

### 首次构建与离线构建

[cmake/deps.cmake](../cmake/deps.cmake) 会下载缺失项并逐一校验 SHA-256。离线构建时，按该文件固定的地址取得原始文件，使用以下名称放到 `.local/downloads/`。

| 文件名 | 内容 |
| --- | --- |
| `SDL3-3.2.28.zip` | SDL 源码包 |
| `miniz.zip` | miniz 3.0.2 源码包 |
| `dxc.zip` | DirectX Shader Compiler v1.8.2505.1 Windows 发行包 |
| `stb_image.h` 和 `stb-LICENSE` | 工程指定版本的 stb 头文件和许可文件 |

校验失败时，按指定来源重新获取对应的缓存文件，保留哈希校验。[CMake](../CMakeLists.txt) 将 HLSL 同时编译为 DXIL 和 SPIR-V 并嵌入程序，查看器运行时无需着色器编译器或网络连接。

## 无卡 GPU 检查

```powershell
$test = Start-Process .\build\KKS-in-C.exe -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
$test.ExitCode
.\build\kks-visual.exe blocks
```

两条测试命令的预期退出码都为 **0**。第一条以隐藏窗口绘制启动页，在读取偏好前退出。第二条检查压缩贴图上传，并输出实际后端与采样数。

## 跟踪单张卡

请在本机使用自己合法取得的素材。测试工具中的装扮编号从 **0** 起算，查看器中的第一套显示为 **1**。

```powershell
$root = Read-Host 'KKS folder'
$card = Read-Host 'Character PNG'
.\build\kks-check.exe inspect $card
.\build\kks-check.exe actor $root $card 0
.\build\kks-check.exe pose $root $card Stand_01_00
.\build\kks-visual.exe $root $card 0 edges rest
```

`inspect` 检查卡片结构。`actor` 按从 0 开始的槽位编号组装角色卡内的指定装扮。末尾可追加服装卡 PNG 路径，在该槽位上测试试穿。`pose` 测试本地姿势片段。`edges rest` 从相邻角度检查 T 字姿势。每项检查覆盖不同的失败原因，解析成功还需要继续验证画面。

## 同批样本对比两个后端

建议使用单独的 PowerShell 会话，沿用上一步设置的 `$root`。测试变量也会影响该会话后续的命令。

```powershell
$cards = Read-Host 'Card directory'
$env:KKS_BATCH_TRACE = '1'
$env:KKS_TEST_GEOMETRY = '1'
$env:KKS_TEST_SETTLE = 'rest'
$env:KKS_TEST_PORTRAIT = 'both'
foreach ($driver in 'vulkan', 'direct3d12') {
    $env:SDL_GPU_DRIVER = $driver
    .\build\kks-visual.exe batch $root $cards 2 > ".local\$driver.log"
    if ($LASTEXITCODE) { throw "Failed on $driver" }
}
.\tests\compare.ps1 .local\vulkan.log .local\direct3d12.log -ReportCoverage -MaxMeanDelta 2
```

示例按装扮数量分组，每组最多取两张符合条件的卡，遍历每套装扮，检查几何范围、全身和近景，并在本机记录统计结果。容差 2 约束可见区域每个 RGB 通道的均值差，量程为 0–255。即使均值相同，衣物接缝也可能有明显差异。判断视觉变化时仍需在查看器中复核同一装扮和姿势。

<details>
<summary>更多专项检查</summary>

| 问题 | 检查方法 |
| --- | --- |
| 同一批装扮能否在 CPU 上组装？ | `kks-check batch <root> <cards> 2 all` |
| 从角色库打开时是否显示卡中保存的装扮？ | `kks-visual batch <root> <cards> 10 open` 和 [compare-open.ps1](../tests/compare-open.ps1) |
| 穿着状态与动态骨链能否工作？ | 在 `kks-check wear`、`physics` 或 `motion-trace` 后接 `<root> <card> <slot>` |
| 菜单能否连续切换衣物？ | 对至少有两件衣物成功加载的装扮运行 `kks-window <root> <card> wear [slot]`。省略槽位编号时使用卡内保存的装扮。 |
| 试穿能否保留头部？ | 从用户或默认服装目录选取服装卡 PNG，运行 `kks-window <root> <card> try-on <outfit>`。对比服装库选装、切换穿着状态及恢复原装前后的头部网格、材质与可见性。 |
| 拖动时是否暂停光标反馈？ | 对有动态头发或衣摆的卡运行 `kks-window <root> <card> hover` |
| 哪个材质通道改变了画面？ | `kks-visual <root> <card> <slot> channels Stand_05_00` |
| 是否涉及织物或叠层衣物？ | 对支持的装扮将 `edges` 换成 `fabric` 或 `layers`，叠层检查需要匹配的材质层。 |

测试程序位于 `build\`。实现见 [check.c](../tests/check.c)、[batch.h](../tests/batch.h)、[visual.c](../tests/visual.c) 和 [compare.ps1](../tests/compare.ps1)。

</details>

反馈问题时，请提供提交号、GPU 后端、采样数、失败阶段和最短复现步骤。提交和问题报告中不要包含私人路径、卡片、Mod、导出数据、截图或原始日志。建议用小型合成用例复现。
