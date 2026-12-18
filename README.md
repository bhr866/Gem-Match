# spring5 — 宝石消消乐（数据结构综合实训）

4 人小组项目。核心逻辑（`core`）与控制台版、图形界面版分层，界面可整层替换。

## 环境（本机实测）

| 组件 | 版本 |
|---|---|
| g++ | 15.2.0（MinGW-Builds，`x86_64-w64-mingw32`，SEH，Thread model **win32**） |
| CMake | 4.4.3 |
| 构建器 | `mingw32-make` |
| 编辑器 | VSCode |
| 版本管理 | git + GitHub |

全组必须用同一种 gcc 变体（win32 线程模型 + UCRT）。

## 三条命令

```bash
cmake --preset debug          # 配置（默认带 GUI）
cmake --build --preset debug  # 编译
ctest --preset debug          # 测试
```

产物：

| 程序 | 路径 | 说明 |
|---|---|---|
| 控制台版 | `build/debug/spring5.exe` | 方向键移动、空格选中/交换、R 重开、ESC 退出 |
| 图形界面 | `build/debug/src/ui/spring5_ui.exe` | 鼠标点两格交换，带滑动/消除/下落/填充动画；R 重开、ESC 退出 |
| 测试 | `build/debug/tests/core_tests.exe` | `ctest --preset debug` 同样会跑 |

图形界面还有两个命令行参数：`--selftest`（跑一次有效交换并打印动画阶段）、`--dump 文件名.bmp`（导出静帧，方便截图存档）。

只要核心（不编译 GUI）：`cmake --preset debug -DBUILD_GUI=OFF`。发布用 `--preset release`。

## 目录职责

```
include/            公共头文件：board / match / events / game / console_render
src/core/*.cpp      核心：棋盘、匹配、随机、控制器、事件、控制台渲染
src/main.cpp        控制台版入口
src/ui/             图形界面（Win32 GDI，一个 main.cpp）
tests/*.cpp         测试，ctest 跑
legacy/             旧作业留档，不参与编译
```

`src/core/` 和 `tests/` 的源文件是 GLOB 自动收录的：往里丢 `.cpp` 就会被编译，不用改任何 CMakeLists。

## 约定

- 棋盘 `8×8`；**`0` = 空位**，`1..6` = 六种宝石。
- 坐标 `(r, c)`：`r = 0` 在顶部，向下行号增大。
- 匹配规则只有一个地方定义：`match.h` 的 `kMatchLen = 3`。
- `board::scan_runs()` 是唯一扫描实现；`has_match()` 和 `find_erase()` 都从它拿结果。
- 一次有效交换（含其全部级联）算一步；无效交换不扣分不计步，棋盘原样撤回。
- 计分：每格 10 分，第 k 轮级联 × k；级联保护上限 50 轮。
- 随机源是 `board` 内的 `std::mt19937 gen_`；要做可复现时在这里加种子。

## 数据结构映射（答辩用）

| 需求 | 结构 |
|---|---|
| 棋盘 / 交换 / 下落 | 二维数组 `std::vector<std::vector<int>>` |
| 待消除组 | `std::deque<groupe>`（FIFO，可遍历、可在处理中追加） |
| 匹配段 | `run` 扫描 → `groupe` 合并（l 形/T 形时再加并查集合并） |
| 死局检测 | 试换 + 只读 `has_match()`，`O(N⁴)` 最坏，8×8 无压力 |
| 动画事件 | `std::vector<Stage>`，每阶段带棋盘快照 |

## 形状识别（L / T / 十字）

`scan_runs()` 扫出横/竖段后，`scan_groups()` 把共用格子的段合并成一组（并查集，节点是 run；横竖段最多交于 1 格），再看交点位置判形状：

| shape | 形状 | 判定 |
|---|---|---|
| 0 / 1 / 2 | 三连 / 四连 / 五连+ | 单条 run 的长度 |
| 3 | L | 横竖两条都在端点相交 |
| 4 | T | 一条在端点、一条在中间 |
| 5 | 十字 | 横竖两条都在中间相交 |
| 6 | 复杂形状 | 3 条以上（环等可从这里扩展） |

消除逻辑、`eranode`、队列都不用动；`groupe.cells` 直接是合并后的格子。L/T/十字 每组额外 +50 分（乘连击倍率），其余按每格 10 分。

用例见 `tests/test_main.cpp` 的 `test_cross_match` / `test_shape_L` / `test_shape_cross`。

## 测试

`tests/test_main.cpp` 按赛题最低测试集组织：无效交换、交叉匹配（T 形 5 格）、四连、边界格、下落、补充、连续级联、有效交换计分、序列化解析失败。摆盘用 `board::from_string`。

## 排期

| 时间 | 目标 |
|---|---|
| 第 12 周 | 骨架 + 接口 |
| 第 13 周 | 核心跑通，控制台版能玩 |
| 第 14 周 | 中期：核心 + 图形界面 |
| 第 15 周 | 扩展功能 + 文档 |
| 第 16 周 | 回归测试 + 答辩 |

## git

- `dev` 日常分支，`main` 只放可演示版本（走 PR）。
- 提交信息用 `feat: / fix: / test: / docs: / refactor:` 开头。
