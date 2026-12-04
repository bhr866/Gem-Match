# spring5 — 宝石消消乐（数据结构综合实训）

4 人小组项目。核心逻辑与控制台版先行，图形界面第 13 周接入。

## 环境（本机实测）

| 组件 | 版本 |
|---|---|
| g++ | 15.2.0（MinGW-Builds，`x86_64-w64-mingw32`，SEH，Thread model **win32**） |
| CMake | 4.4.3 |
| 构建器 | `mingw32-make`（没有 ninja） |
| 编辑器 | VSCode |
| 版本管理 | git + GitHub |

**全组必须用同一种 gcc 变体**（win32 线程模型 + UCRT），否则后面接 GUI 库会碰到链接期错误。

## 三条命令

```bash
cmake --preset debug          # 配置
cmake --build --preset debug  # 编译
ctest --preset debug          # 测试
```

产物：`build/debug/spring5.exe`（控制台版）、`build/debug/tests/core_tests.exe`。
发布用 `--preset release`。

## 目录职责

```
include/            公共头文件（board.h 等），被 core 以 PUBLIC 方式导出
src/core/*.cpp      核心实现：棋盘、匹配、随机、控制器
src/main.cpp        控制台版入口
src/ui/             图形界面（第 13 周填）
tests/*.cpp         测试，ctest 跑
legacy/             旧作业留档，不参与编译
```

**`src/core/` 和 `tests/` 的源文件是 GLOB 自动收录的**：往里丢 `.cpp` 就会被编译，不需要改任何 CMakeLists。这是四个人并行时少冲突的关键。

## 三条硬约束（接口契约）

1. `MatchEngine` 的扫描函数**只读棋盘**，只返回匹配结果，不改棋盘 —— 写棋盘的人写棋盘，算匹配的人算匹配，才能并行。
2. **随机数只有一个来源**（`src/core` 里的 `Rng`），并且种子要能记录、能复现。别人不许调 `rand()` / `std::random_device`。
3. **界面层只读棋盘状态和事件列表**，不碰内部下标运算。界面将来整层替换，核心一行不用改。

## 约定（写代码前先统一，免得合并时打架）

- 棋盘 `8×8`，颜色 `0..5`，空格用 `-1`。
- 坐标压平成一维：`idx = r * 8 + c`，`r = 0` 在**顶部**，向下行号增大。
- 一次有效交换（含其全部级联）算**一步**，撤销回退到这一步之前。

## 排期

| 时间 | 目标 |
|---|---|
| 第 12 周 | 骨架 + 接口（本文件所在阶段） |
| 第 13 周 | 核心逻辑跑通，控制台版能玩；GUI 选型 spike |
| 第 14 周 | 中期：核心 + 最小图形界面，代码冻结 |
| 第 15 周 | 扩展功能 + 文档 |
| 第 16 周 | 回归测试 + 答辩 |

## git

```bash
git init
git add .
git commit -m "chore: 搭建 CMake 骨架"
git remote add origin <你的仓库地址>
git push -u origin main
```

`main` 只放可演示版本，中期和答辩各打一个 tag。
