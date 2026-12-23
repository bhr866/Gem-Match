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
| 图形界面 | `build/debug/src/ui/spring5_ui.exe` | 菜单选 1~5 关；鼠标点击/拖动两格交换，带滑动/消除/下落/填充动画；撤销、提示、重新开始/下一关按钮；R 重开本关、N 下一关、ESC 返回菜单 |
| 测试 | `build/debug/tests/core_tests.exe` | `ctest --preset debug` 同样会跑 |

图形界面还有命令行参数 `--selftest`（跑一次有效交换并打印动画阶段）。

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

- 棋盘 `8×8`；**`0` = 空位**，`1..6` = 六种普通宝石，**`7` = 洪水宝石**（7 和其他宝石一样随机出现）。
- 坐标 `(r, c)`：`r = 0` 在顶部，向下行号增大。
- 匹配规则只有两处定义：`match.h` 的 `kMatchLen = 3`，以及「什么算普通宝石」。
- `board::scan_runs()` 扫横竖段；`scan_flood()` 用 DFS 扫洪水连通块；`scan_groups()` 是统一入口。
- 一次有效交换（含其全部级联）算一步；无效交换不扣分不计步，棋盘原样撤回。
- 计分：每格 10 分，第 k 轮级联 × k；L/T/十字 每组 +50，洪水组每组 +100；级联保护上限 50 轮。
- 开局生成（`rand_safe`）同时保证：没有横竖三连、也没有 7 的 4 连通 >= 3。
- 随机源是 `board` 内的 `std::mt19937 gen_`；要做可复现时在这里加种子。

## 等级系统

等级配置在 `src/core/game_loop.cpp` 的 `kLevels[]`，以后加等级往表里加一行：

| 等级 | 关卡名 | 开局分 | 每秒扣分 | 步数上限 | 过关分 | 撤销 |
|---|---|---|---|---|---|---|
| 1 | 第 1 关 | 100 | 10 | 不限 | 无（无限模式） | 无限 |
| 2 | 第 2 关 | 100 | 10 | 不限 | 800 | 3 次 |
| 3 | 第 3 关 | 100 | 10 | 45 | 1600 | 1 次 |
| 4 | 第 4 关 | 100 | 15 | 35 | 2600 | 不允许 |
| 5 | 第 5 关 | 100 | 20 | 30 | 6000 | 不允许 |

配置字段：`name / start_score / drain_per_sec / move_limit / target_score / undo_limit`（`undo_limit`：0=不允许，-1=无限）。

- **起名**：改 `kLevels[]` 每行第一列的字符串即可，界面菜单标题显示的就是它（名字太长会自动缩字号，建议 4~5 个汉字）。

- **扣的是分数本身**：开局 100，每秒 −10，消除照常加分（所以连消能续命）。
- 图形界面的关卡菜单、每秒扣分、计分、撤销次数、过关/失败判定全部直接读写 `game` 的接口（`get_level_cfg` / `load_level` / `advance_time` / `undo` / `is_won` / `is_over`），界面里没有自己的一套规则表。
- 时间推进统一由 `game::advance_time(ms)` 负责：控制台在 `run()` 里按真实经过时间调用，GUI 在 `WM_TIMER` 里调用（`GetTickCount64` 计时）。
- **过关**：`target_score > 0 && score >= target_score` → `won = true`，按 `N` 进入下一关（`next_level()`）；没有下一关则提示全部通关。
- **失败**：分数 < 0（`over_reason=1`）或 步数用完仍未达标（`over_reason=2`）→ `over = true`，不再接受交换，按 `R` 重开本关。
- **撤销**：每次有效交换前把快照压入 `std::vector<game_snapshot>`（栈）；`undo()` 弹栈恢复棋盘、分数、步数、连击；每撤一次 `undo_left--`（`-1` 表示无限）。结束或过关后不能撤；撤销不恢复计时（防止靠撤销刷时间）。
- 分数刚好到 0 不算结束；下一轮扣分变成负数才结束。

## 数据结构映射（答辩用）

| 需求 | 结构 |
|---|---|
| 棋盘 / 交换 / 下落 | 二维数组 `std::vector<std::vector<int>>` |
| 待消除组 | `std::deque<groupe>`（FIFO，可遍历、可在处理中追加） |
| 匹配段 | `run` 扫描 → `groupe` 合并（l 形/T 形时再加并查集合并） |
| 死局检测 | 试换 + 只读 `has_match()`，`O(N⁴)` 最坏，8×8 无压力 |
| 动画事件 | `std::vector<Stage>`，每阶段带棋盘快照 |
| 撤销 | `std::vector<game_snapshot>` 当栈用（LIFO，后进先出） |
| 洪水连通 | 隐式图 + DFS（显式栈 + visited） |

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

## 洪水宝石（7）

- **规则**：7 号宝石不按横竖直线匹配；只要是 **4 邻接**（上下左右）连通的 7，且一组 >= 3 格，不管什么形状（L、方块、锯齿...）整组消除。斜线不算。
- **检测**：`board::scan_flood()` 用 **DFS + 显式栈 + visited** 求连通分量（隐式图：格子=顶点，四邻接=边），复杂度 O(N²)。
- **产物**：同样是 `groupe`（`shape = 7`），所以队列、消除、事件、动画、计分全部复用，不需要区分。
- **生成**：7 号和其他宝石一样由 `rand_gem()` 随机生成（初始棋盘和 `refill` 都可能出现）。原先「L/T/十字 交点生成」已删掉（实测概率太低）。开局由 `rand_safe` 保证不会自带 7 连通 >= 3（放 7 时做一次小范围 DFS 检查）。
- **交互**：7 可以和普通宝石交换，跟普通宝石一样。
- **计分**：按格数 10 分/格，每组额外 +100 洪水奖励（乘连击倍率）。

`scan_runs()` 必须跳过 7（否则直线三连的 7 会被重复统计）；`has_match()` 统一走 `scan_groups()`。

用例：`test_flood_group`、`test_flood_diagonal_no_match`、`test_initial_boards`、`test_flood_bonus`。

配色：控制台 `test_render.cpp` 的 `kGemColour` 和 GUI `main.cpp` 的 `gem_color` 都加了 7 号（银白）。

## 给界面层的接口（选关 / 重绘 / 动画）

新界面（替换 `src/ui` 的 GDI demo）只需要这些：

| 需求 | 接口 |
|---|---|
| 画棋盘 | `board* b = game->get_board(); b->get_size(); b->gem_at(r,c)`（0=空，1..6 普通，7 洪水） |
| 选关：关卡总数 | `game->get_level_count()` |
| 选关：某关配置 | `game->get_level_cfg(lv)` → `level_cfg{name, start_score, drain_per_sec, move_limit, target_score, undo_limit}` |
| 载入某关 | `game->load_level(lv)`（重置棋盘 / 分数 / 步数 / 撤销栈） |
| 一次交换 | `game->try_swap_with_events(r1,c1,r2,c2)` → `MoveResult{valid, score_delta, combo, stages}`，每阶段带棋盘快照 `grid` |
| 计时 | `game->advance_time(ms)`（每秒按等级扣分） |
| 撤销 | `game->undo()`；剩余 `get_undo_left()`；本关次数 `get_undo_limit()` |
| 过关 / 失败 | `is_won()`、`is_over()`、`get_over_reason()`（1=分数耗尽，2=步数用完）、`is_dead()` |
| 下一关 / 重开本关 | `next_level()` / `load_level(game->get_level())` |
| 计分状态 | `get_score()`、`get_moves()`、`get_max_combo()`、`get_last_combo()` |

注意：

- `stages` 里每个 `Stage` 都带“该阶段结束后的完整棋盘快照”，动画只需插值，不用自己算下落。
- 无效交换也会返回两段 `SWAP` 事件（换过去 + 换回来），可以据此播“弹回”动画。
- `get_level_cfg(lv)` 的 `lv` 从 1 开始，越界会被夹到 `1..get_level_count()`。
- 选关界面想显示“目标分 / 步数 / 撤销次数 / 每秒扣分”，直接读 `get_level_cfg(v)` 的字段即可。

## 测试

`tests/test_main.cpp` 按赛题最低测试集组织：无效交换、交叉匹配（T 形 5 格）、四连、边界格、下落、补充、连续级联、有效交换计分、序列化解析失败、撤销恢复、过关、步数限制、撤销禁用、洪水宝石。摆盘用 `board::from_string`。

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
