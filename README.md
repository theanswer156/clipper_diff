# clipper_diff — `diff()` vs `diff_clipped()` 在 `ApplySafetyOffset::Yes` 下的差异用例

这个文件夹把 OrcaSlicer 里 `Slic3r::diff()` / `Slic3r::diff_clipped()` 的差异做成一个**可独立编译、可复跑**的最小工程：

- `src/diff_clipped.hpp/.cpp`：从 [`src/libslic3r/ClipperUtils.cpp`](../src/libslic3r/ClipperUtils.cpp) 逐行移植的
  `diff()`、`diff_clipped()`，以及它们依赖的 bbox 过滤器
  `clip_clipper_polygon_with_subject_bbox()` 和安全偏移（`c2_clip_paths` / `c2_offset_*`）。
  只把 Slic3r 的 `Point/Polygon/Polygons` 换成了本文件里的 `Pt/Path/Paths`，代码路径与仓库一致。
- `deps/clipper2/`：仓库 `deps_src/clipper2` 的同款 Clipper2，单独编成一个 `Clipper2` 静态库
  （`include/clipper2/*.h` + `src/clipper.engine.cpp`、`src/clipper.offset.cpp`）。
  `clipper.engine.cpp` 里 tbbmalloc 改成了“有 tbb 头就用 tbbmalloc，没有就用 malloc”，方便脱离 OrcaSlicer
  单独编译；几何行为不变。顶层 `CMakeLists.txt` 用 `add_subdirectory(deps/clipper2)` 引入它。
- `cases/*.case`：若干在 `ApplySafetyOffset::Yes` 下两个函数**确实得到不同结果**的用例（`case_00` 是手工最小化的）。
- `main.cpp`：读取 `cases/`，把两种实现重新算一遍，把结果写回 `out/`（每个用例的多边形、对比 SVG、汇总表）；
  直接 `#include <clipper2/clipper.h>` 并在输出里记录所链接的 Clipper2 版本。
- `out/`：已经生成好的结果（见下）。

## 构建与运行

CMake（会先构建 `deps/clipper2` 静态库，再链接可执行文件）：

```bash
cmake -S . -B build
cmake --build build --config Release
./build/clipper_diff cases out        # Windows(MinGW): .\build\clipper_diff.exe cases out
```

直接编译（g++ / MinGW，不使用 CMake 时把 `deps/clipper2` 的源文件一起编进来）：

```bash
g++ -O2 -std=c++17 -I deps/clipper2/include -I . \
    main.cpp src/diff_clipped.cpp \
    deps/clipper2/src/clipper.engine.cpp deps/clipper2/src/clipper.offset.cpp \
    -o clipper_diff
./clipper_diff cases out
```

参数：`clipper_diff [cases_dir] [out_dir]`，默认就是 `cases` 和 `out`。不带参数时如果当前目录没有 `cases/`，
会退回到可执行文件旁边的 `../cases`，所以直接在 `build/` 目录里运行也能找到用例。

## 用例格式

纯文本，整数坐标使用 Slic3r 的缩放单位（1 unit = 1e-6 mm = 1 nm）：

```
name   case_01
regime mm-scale
cause  group-offset-switch
note   safety=Yes area=... width=...
subject <路径数>
  <顶点数>
  x y
  ...
clip <路径数>
  ...
```

`cause` 是自动归因的结果，取值：`orientation-flip`（过滤后有向面积变号）、`chord-self-intersect`
（过滤用的弦让原本简单的路径自交）、`group-offset-switch`（`c2_offset_as_group()` 的 group / 逐路径分支翻转）、
`other`。

## 输出（`out/`）

| 文件 | 内容 |
|---|---|
| `summary.txt` | 全部用例的对照表（人读） |
| `results.csv` | 同样的数据（机器读） |
| `report.md` | Markdown 表格 |
| `<case>.txt` | 该用例的 subject / clip / 过滤后的 clip / 安全偏移后的 clip / 四种布尔结果 / 指标 |
| `<case>.svg` | 三联图：左 `diff(.., Yes)`，中 `diff_clipped(.., Yes)`，右只属于其中一个结果的区域（绿=只在 diff，橙=只在 diff_clipped） |

指标：两个结果**填充区域**的对称差面积，以及差异最宽处的宽度（面积 / (周长/2)）。
`fix` 列是把 `diff_clipped` 改成“先对完整 clip 做安全偏移、再按 bbox 过滤”（`diff_clipped_offset_first()`）
之后与 `diff(.., Yes)` 的差异。

## 结果

| 用例 | 来源 | 归因 | clip 路径数（过滤前→后） | safety=No 面积/宽度 | safety=Yes 面积/宽度 | offset-first 面积/宽度 |
|---|---|---|---|---|---|---|
| `case_00_minimal` | 手工最小化 | chord-self-intersect | 2 → 2 | **0 / 0** | 372650 / 1002.4 | 0 / 0 |
| `case_01` | mm 量级随机 | group-offset-switch | 2 → 2 | **0 / 0** | 1.96e11 / 93629 | 0 / 0 |
| `case_02` | mm 量级随机 | other | 1 → 1 | **0 / 0** | 3.27e5 / 82921 | 0 / 0 |
| `case_03` | 层几何（轮廓+孔） | other | 16 → 3 | **0 / 0** | 8.36e4 / 3753 | 0 / 0 |
| `case_04` | 自交 clip | group-offset-switch | 3 → 2 | **0 / 0** | 1.69e6 / 628.9 | 0 / 0 |
| `case_05` | 自交 clip | orientation-flip | 1 → 1 | **0 / 0** | 1.44e6 / 582.6 | 0 / 0 |
| `case_06` | 随机 | group-offset-switch | 4 → 3 | **0 / 0** | 9.13e4 / 113.7 | 0 / 0 |

单位：面积 unit²（1 unit² = 1e-12 mm²），宽度 unit（1 unit = 1 nm）。换算成毫米：

- `case_01`：面积约 **0.196 mm²**，最宽处约 **0.094 mm** —— 这是量级最大的一例；
- `case_02`：宽 0.083 mm 的细条；
- `case_03`（真实层几何、轮廓+孔）：最宽约 **3.8 µm**；
- `case_00`：1 µm 量级的差别（因为差异来自 1 个单位的取整，但输出环是自交的，取整会把一小块区域翻掉）。

## 结论

- `ApplySafetyOffset::No`：这些用例里两者**完全一致（面积差 0）**。过滤器只删“在 bbox 同一侧之外”的顶点，
  替换用的弦仍在该半平面内，所以 clip 在 subject bbox 内的填充区域不变；实测差异只剩 Clipper2 的 1 单位取整。
- `ApplySafetyOffset::Yes`：全部不一致。原因不是过滤器改变了 clip 的区域，而是**安全偏移作用在过滤后的 clip 上**：
  偏移方向由路径的 `C2::Area()` 符号决定（`c2_offset_closed_paths` 里 `areas[i] < 0 ? -delta : delta`），
  过滤器可能让符号翻转；过滤用的弦可能让简单路径变自交；`c2_offset_as_group()` 的分支也可能翻转。
  偏移不是逐路径局部的运算，所以结果会在 subject 内部产生真实差异。
- `fix` 列全 0：把顺序改成“先 `offset(clip)` 再按 bbox 过滤”，就能和 `diff(.., Yes)` 对齐
  （`diff_clipped_offset_first()` 就是这么实现的）。

## 说明

- 想看差异：`out/<case>.svg` 用浏览器打开，右侧第三幅把“只在 diff 里”和“只在 diff_clipped 里”的区域涂成
  绿色 / 橙色；`out/<case>.txt` 里有全部多边形坐标。
- 这 7 个用例只是从随机搜索里挑出来的代表（每个几何类别最多 2 个、按差异宽度排序）；用 `main.cpp` 换成自己的
  数据同样可以跑。
- `src/diff_clipped.*` 是从 `ClipperUtils.cpp` 移植的版本。若要直接验证仓库里的真函数，把这两个文件换成
  `#include "ClipperUtils.hpp"` 并链接 libslic3r 即可，`cases/*.case` 的格式不用变。
- 生成 `out/` 的命令就是 `./clipper_diff cases out`；`out/` 里的内容是当前用例的结果快照。

