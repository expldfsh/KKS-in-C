# Build and test on Windows

**English** · [简体中文](BUILD.zh-CN.md)

## Build from source

Install Visual Studio or Build Tools with the **Desktop development with C++** workload. Include the x64 MSVC toolchain, Windows SDK, CMake 3.23 or later and Ninja. From PowerShell in the repository root, run

```powershell
.\build.cmd
.\build\KKS-in-C.exe
```

[build.cmd](../build.cmd) finds Visual Studio, configures a C17 Release build with Ninja, builds the viewer and runs the `core` and `mods` CTest suites. These tests use synthetic data. You can build and run them without a game installation.

| Command | Result |
| --- | --- |
| `.\build.cmd` | Incremental build and tests in `build\` |
| `.\build.cmd rebuild` | Clean the build targets first, then build and test |
| `.\build.cmd dist` | Build, test, install into `dist\` and create `dist\KKS-in-C-win-x64.zip` |

The [package list](../cmake/portable.cmake) includes the viewer, both offline guides, the project license and dependency notices. Share the ZIP. An install directory you have launched from can also contain personal settings.

### First build and offline builds

[cmake/deps.cmake](../cmake/deps.cmake) fetches missing inputs and checks every SHA-256 digest. For an offline build, put the original files under `.local/downloads/` with these exact names. Use the pinned URLs in that file.

| File | Contents |
| --- | --- |
| `SDL3-3.2.28.zip` | SDL source archive |
| `miniz.zip` | miniz 3.0.2 source archive |
| `dxc.zip` | DirectX Shader Compiler v1.8.2505.1 Windows archive |
| `stb_image.h` and `stb-LICENSE` | Header and license from the pinned stb revision |

If a digest fails, replace the named cache entry with the pinned download. Keep hash checking enabled. [CMake](../CMakeLists.txt) compiles HLSL to both DXIL and SPIR-V and embeds the results. The viewer runs without a shader compiler or network connection.

## Check the GPU without a card

```powershell
$test = Start-Process .\build\KKS-in-C.exe -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
$test.ExitCode
.\build\kks-visual.exe blocks
```

Expect exit code **0** from each command. The first opens a hidden window, draws the start panel and exits before loading preferences. The second tests compressed texture uploads and prints the selected backend and sample count.

## Trace one card

Use your own assets locally. Slot indices in the tools start at **0**. In the viewer the same first slot is labeled **1**.

```powershell
$root = Read-Host 'KKS folder'
$card = Read-Host 'Character PNG'
.\build\kks-check.exe inspect $card
.\build\kks-check.exe actor $root $card 0
.\build\kks-check.exe pose $root $card Stand_01_00
.\build\kks-visual.exe $root $card 0 edges rest
```

`inspect` checks the card structure. `actor` assembles a saved outfit by zero-based slot number. Append the path to an outfit PNG to test a temporary fitting on that slot. `pose` exercises a local pose clip. `edges rest` checks the T-pose from nearby angles. These checks cover different failure modes, so a successful parse alone says little about the final image.

## Compare backends on the same sample

Continue in a disposable PowerShell session with `$root` set above. The test variables apply to subsequent commands in that session.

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

The example selects up to two eligible cards per outfit-count group, visits every outfit and checks geometry, full-body and portrait views. It records statistics locally. The tolerance of 2 applies to each visible RGB channel mean on a 0–255 scale. Two images can have matching means and different seams. Inspect the same outfit and pose in the viewer before calling a visual change correct.

<details>
<summary>More targeted probes</summary>

| Question | Probe |
| --- | --- |
| Do the same slots assemble without GPU drawing? | `kks-check batch <root> <cards> 2 all` |
| Does the library open the saved outfit? | `kks-visual batch <root> <cards> 10 open` and [compare-open.ps1](../tests/compare-open.ps1) |
| Do clothing states and spring chains work? | `kks-check wear`, `physics` or `motion-trace`, followed by `<root> <card> <slot>` |
| Can the menu switch clothing layers rapidly? | `kks-window <root> <card> wear [slot]` on an outfit with at least two loaded layers. Omit the slot to use the saved selection. |
| Does a fitting preserve the head? | `kks-window <root> <card> try-on <outfit>` with an outfit PNG from either local coordinate directory. Compares head meshes, materials and visibility across library selection, layer changes and restoration. |
| Does hover stop while dragging? | `kks-window <root> <card> hover` on a card with dynamic hair or cloth |
| Which material channel changes the image? | `kks-visual <root> <card> <slot> channels Stand_05_00` |
| Is a fabric or overlapping garment involved? | Replace `edges` with `fabric` or `layers` on a compatible outfit. The layer check needs suitable surfaces. |

The test programs live in `build\`. For details see [check.c](../tests/check.c), [batch.h](../tests/batch.h), [visual.c](../tests/visual.c) and [compare.ps1](../tests/compare.ps1).

</details>

When reporting a problem, include the commit, GPU backend, sample count, failing stage and a minimal sequence of steps. Keep private paths, cards, mods, extracted data, screenshots and raw logs out of commits and reports. A small synthetic test case is ideal.
