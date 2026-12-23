#include "game.h"
#include "console_render.h"
#include <thread>
#include <chrono>
#include <cstdio>

game _game;

// ===== 文件作用域 static：交互层状态 =====
// 留在 game_loop.cpp 里，不进 class game，避免渲染/输入状态污染核心逻辑。
// 同文件的 update() 和 render() 都能访问，但对外完全隐藏。
static int sel_x = -1, sel_y = -1;

// ===== 计分规则常量在 game.h（kPerGem / kSpecialBonus / kFloodBonus）=====
// 级联保护上限：正常一局最多 2~3 轮，50 是防止极端情况卡死（赛题要求有保护上限）
static const unsigned kMaxCascade = 50;

// ===== 等级配置（以后加等级往表里加一行；结构见 game.h 的 level_cfg）=====
static const level_cfg kLevels[] = {
    //  关卡名         start  drain  步数  过关分  撤销
    { "第 1 关",        100,     10,    0,      0,      -1 },   // 等级 1：无限模式，可无限撤销
    { "第 2 关",        100,     10,    0,    800,       3 },   // 等级 2：达标 800，最多撤 3 次
    { "第 3 关",        100,     10,   45,   1600,       1 },   // 等级 3：限 45 步，可撤 1 次
    { "第 4 关",        100,     15,   35,   2600,       0 },   // 等级 4：禁止撤销，限 35 步
    { "第 5 关",        100,     20,   30,   6000,       0 },   // 等级 5：更难
};
static const int kLevelCount = (int)(sizeof(kLevels) / sizeof(kLevels[0]));

game* get_main_game() {
    return &_game;
}

game::game() {
    game::cursor_x = game::cursor_y = 0;
    game::_tick = 0;
    game::load_level(1);
}

game::~game() {}

void init() {
    _game = game();
}

board* game::get_board() {
    return &this->game::b;
}

void game::tick() {
    ++game::_tick;
}

unsigned long long game::get_tick() {
    return game::_tick;
}

std::pair<unsigned, unsigned> game::get_pos() {
    return {game::cursor_x, game::cursor_y};
}

// ===== 等级 / 撤销 =====
// 载入某个等级：重置棋盘、分数、计时、撤销栈
void game::load_level(int lv) {
    if (lv < 1) lv = 1;
    if (lv > kLevelCount) lv = kLevelCount;
    game::level = lv;

    const level_cfg& cfg = kLevels[lv - 1];
    game::b.reset();
    game::score = cfg.start_score;
    game::moves = 0;
    game::max_combo = 0;
    game::last_combo = 0;
    game::elapsed_ms = 0;
    game::over = false;
    game::won = false;
    game::over_reason = 0;
    game::undo_left = cfg.undo_limit;
    game::undo_stack.clear();
    game::dead = !game::b.has_valid_move();
}

// 撤销最近一次有效交换：从栈顶弹出快照并恢复。
// 撤销不恢复计时（elapsed_ms），否则可以靠反复撤销来刷时间。
bool game::undo() {
    if (game::over || game::won) return false;   // 结束或过关后不能撤
    if (game::undo_left == 0) return false;      // 本关不允许撤销
    if (game::undo_stack.empty()) return false;

    game_snapshot s = game::undo_stack.back();
    game::undo_stack.pop_back();

    game::b = s.b;
    game::score = s.score;
    game::moves = s.moves;
    game::max_combo = s.max_combo;
    game::last_combo = s.last_combo;
    game::dead = s.dead;
    if (game::undo_left > 0) --game::undo_left;   // -1 表示无限
    return true;
}

bool game::can_undo() const {
    if (game::over || game::won) return false;
    if (game::undo_left == 0) return false;
    return !game::undo_stack.empty();
}

// 过关后进入下一关；没有下一关返回 false
bool game::next_level() {
    if (!game::won) return false;
    if (game::level >= kLevelCount) return false;
    game::load_level(game::level + 1);
    return true;
}

int game::get_move_limit() const {
    return kLevels[game::level - 1].move_limit;
}

int game::get_undo_limit() const {
    return kLevels[game::level - 1].undo_limit;
}

unsigned game::get_target_score() const {
    return kLevels[game::level - 1].target_score;
}

int game::get_level_count() const {
    return kLevelCount;
}

const level_cfg& game::get_level_cfg(int lv) const {
    if (lv < 1) lv = 1;
    if (lv > kLevelCount) lv = kLevelCount;
    return kLevels[lv - 1];
}

bool game::update() {
    _game.tick();

    KeyCode k = poll_key();

    // 结束或过关后只接受 R（重开）、N（下一关，仅过关时有效）、Z（撤销，仅未结束时有效）和退出键
    if ((game::over || game::won)
        && k != KEY_R && k != KEY_ESC && k != KEY_Q && k != KEY_N && k != KEY_Z) {
        return true;
    }

    switch (k) {
        // -------- 方向键移动光标 + 越界检查 --------
        case KEY_UP:
            if (game::cursor_x > 0) --game::cursor_x;
            break;
        case KEY_DOWN:
            if ((int)game::cursor_x < game::b.get_size() - 1) ++game::cursor_x;
            break;
        case KEY_LEFT:
            if (game::cursor_y > 0) --game::cursor_y;
            break;
        case KEY_RIGHT:
            if ((int)game::cursor_y < game::b.get_size() - 1) ++game::cursor_y;
            break;

        // -------- 空格/回车：两次按下完成一次交换 --------
        case KEY_SPACE:
        case KEY_ENTER:
            if (sel_x == -1) {
                sel_x = game::cursor_x;
                sel_y = game::cursor_y;
            } else {
                // 规则全在 try_swap 里，这里只管按键
                game::try_swap(sel_x, sel_y, game::cursor_x, game::cursor_y);
                sel_x = -1;
                sel_y = -1;
            }
            break;

        // -------- Z 撤销 --------
        case KEY_Z:
            if (game::undo()) {
                sel_x = -1;
                sel_y = -1;
            }
            break;

        // -------- N 下一关（过关后）--------
        case KEY_N:
            if (game::next_level()) {
                sel_x = -1;
                sel_y = -1;
            }
            break;

        // -------- R 重开本关 --------
        case KEY_R:
            game::load_level(game::level);
            sel_x = -1;
            sel_y = -1;
            break;

        // -------- ESC / Q 退出 --------
        case KEY_ESC:
        case KEY_Q:
            return false;

        default:
            break;
    }
    return true;
}

// ===== 规则层：一次交换的完整处理 =====
// 控制台按键和将来的鼠标点击都调这里，界面层不再重复实现规则、计分和级联。

// 读取整块棋盘为快照（动画/事件用）。board 只暴露只读接口，这里逐格读出。
static std::vector<std::vector<int>> snapshot_board(const board& b) {
    int n = b.get_size();
    std::vector<std::vector<int>> g(n, std::vector<int>(n, 0));
    for (int r = 0; r < n; r++)
        for (int c = 0; c < n; c++)
            g[r][c] = b.gem_at(r, c);
    return g;
}

// 控制台版入口：只要结果，不要动画事件。
bool game::try_swap(int r1, int c1, int r2, int c2) {
    MoveResult res = try_swap_with_events(r1, c1, r2, c2);
    return res.valid;
}

// 推进真实时间：按等级规则每秒扣分；分数扣到 < 0 就结束游戏。
void game::advance_time(unsigned ms) {
    if (game::over || game::won) return;
    game::elapsed_ms += ms;

    const unsigned drain = kLevels[game::level - 1].drain_per_sec;
    while (game::elapsed_ms >= 1000) {
        game::elapsed_ms -= 1000;
        if (game::score >= drain) {
            game::score -= drain;
        } else {
            game::score = 0;   // 显示用；语义上这一秒已经扣到负数
            game::over = true;
            game::over_reason = 1;   // 分数耗尽
            break;
        }
    }
}

// 带动画事件版：规则/计分与 try_swap 完全一致，只是把每个阶段
// （交换→消除→下落→填充）的棋盘快照记录下来，返回给 UI 逐段播放动画。
MoveResult game::try_swap_with_events(int r1, int c1, int r2, int c2) {
    MoveResult res;
    if (game::over || game::won) return res;             // 结束 / 过关后不再接受操作

    // 撤销快照：记下交换前的完整状态，只有有效交换才压栈
    const bool keep_undo = (game::undo_left != 0);
    game_snapshot pre;
    if (keep_undo) {
        pre.b = game::b;
        pre.score = game::score;
        pre.moves = game::moves;
        pre.max_combo = game::max_combo;
        pre.last_combo = game::last_combo;
        pre.dead = game::dead;
    }

    if (game::b.swap(r1, c1, r2, c2) != 0) return res;   // 越界 / 不相邻 / 同格

    // 阶段 1：交换
    Stage sw;
    sw.type = Stage::SWAP;
    sw.r1 = r1; sw.c1 = c1; sw.r2 = r2; sw.c2 = c2;
    sw.grid = snapshot_board(game::b);
    res.stages.push_back(sw);

    auto groups = game::b.scan_groups();
    if (groups.empty()) {
        // 没三连 → 撤回交换，棋盘回到原样，不计步也不计分
        game::b.swap(r1, c1, r2, c2);
        game::last_combo = 0;

        // 回退也要发一段 SWAP 事件：界面先播「换过去」再播「换回来」，
        // 玩家能看见交换确实发生过了（只是无效），而不是点了没反应。
        Stage back;
        back.type = Stage::SWAP;
        back.r1 = r1; back.c1 = c1; back.r2 = r2; back.c2 = c2;
        back.grid = snapshot_board(game::b);
        res.stages.push_back(back);
        return res;
    }

    res.valid = true;
    if (keep_undo) game::undo_stack.push_back(pre);   // 有效交换才入栈
    ++game::moves;
    unsigned combo = 0;
    unsigned guard = 0;

    while (!groups.empty()) {
        ++combo;

        // 阶段：消除（记录被消掉的格子；L/T/十字 一组会包含多条 run 合并后的格子）
        Stage er;
        er.type = Stage::ERASE;
        unsigned special = 0;
        unsigned flood = 0;
        for (const auto& g : groups) {
            for (const auto& e : g.cells) er.cells.push_back(e);
            if (g.shape >= 3 && g.shape <= 5) ++special;   // 3=L 4=T 5=十字
            else if (g.shape == 7) ++flood;                // 7=洪水组
        }
        int m = game::b.find_erase();
        er.grid = snapshot_board(game::b);
        res.stages.push_back(er);
        res.score_delta += (unsigned)m * kPerGem * combo;
        res.score_delta += (special * kSpecialBonus + flood * kFloodBonus) * combo;   // 形状/洪水奖励

        // 阶段：下落 + 填充
        game::b.drop();
        Stage dp;
        dp.type = Stage::DROP;
        dp.grid = snapshot_board(game::b);
        res.stages.push_back(dp);

        game::b.refill();
        Stage rf;
        rf.type = Stage::REFILL;
        rf.grid = snapshot_board(game::b);
        res.stages.push_back(rf);

        if (++guard >= kMaxCascade) break;   // 保护上限，防止极端情况卡死
        groups = game::b.scan_groups();
    }

    res.combo = combo;
    game::last_combo = combo;
    if (combo > game::max_combo) game::max_combo = combo;
    game::score += res.score_delta;
    game::dead = !game::b.has_valid_move();

    // 过关 / 步数耗尽判定（过关优先）
    const level_cfg& cfg = kLevels[game::level - 1];
    if (cfg.target_score > 0 && game::score >= cfg.target_score) {
        game::won = true;
    } else if (cfg.move_limit > 0 && (int)game::moves >= cfg.move_limit) {
        game::over = true;
        game::over_reason = 2;   // 步数用完
    }
    return res;
}

// HUD 占最上面三行，棋盘从第 kBoardTop 行（1-based）开始
static const int kBoardTop = 4;

void game::render() {
    auto pos = _game.get_pos();
    // 统一 0-based 内部索引：仅 set_cursor_pos 需要 +kBoardTop 转 1-based 物理行
    int cx = (int)pos.first;   // 0-based 逻辑行
    int cy = (int)pos.second;  // 0-based 逻辑列

    std::printf("\033[2J\033[H");   // 清屏 + 光标回左上角
    set_text_colour(0);

    // ===== 第一步：HUD（三行，位置固定，棋盘才好算偏移）=====
    const level_cfg& cfg = kLevels[game::level - 1];
    std::printf("方向键移动 · 空格选中/交换 · Z 撤销 · N 下一关 · R 重开 · ESC 退出\n");
    std::printf("等级 %d %s  分数 %u", game::level, cfg.name, game::score);
    if (cfg.target_score > 0) std::printf("/%u", cfg.target_score);
    std::printf("  步数 %u", game::moves);
    if (cfg.move_limit > 0) std::printf("/%d", cfg.move_limit);
    std::printf("  撤销 ");
    if (cfg.undo_limit < 0) std::printf("∞");
    else std::printf("%d", game::undo_left);
    std::printf("  最高连击 x%u", game::max_combo);
    if (game::last_combo > 1) std::printf("  本轮连击 x%u", game::last_combo);
    std::printf("\n");
    if (game::won) {
        if (game::level < kLevelCount)
            std::printf("[状态] 过关！按 N 进入下一关，R 重开本关\n");
        else
            std::printf("[状态] 全部通关！按 R 重玩本关\n");
    } else if (game::over) {
        std::printf("[状态] %s，按 R 重开本关\n",
                    game::over_reason == 2 ? "步数用完" : "分数耗尽");
    } else if (game::dead)
        std::printf("[状态] 没有能消除的交换了，按 R 重新开局\n");
    else if (sel_x >= 0 && sel_y >= 0)
        std::printf("[状态] 已选中 (%d,%d)，移到相邻格按空格交换\n", sel_x, sel_y);
    else
        std::printf("[状态] 空格选中当前格\n");

    // ===== 第二步：画棋盘 =====
    draw_board(game::b);
    set_cursor_display(0);   // 隐藏系统光标，改由下面的反显格表示位置

    // ===== 第三步：先画「已选中格」——深色背景，数字仍然看得见 =====
    if (sel_x >= 0 && sel_y >= 0) {
        int v = game::b.gem_at(sel_x, sel_y);
        set_cursor_pos(sel_x + kBoardTop, sel_y * 2 + 1);
        std::printf("\033[48;5;238m");   // 深灰背景
        set_text_colour(v);
        if (v == 0) std::printf(". ");
        else        std::printf("%d ", v);
        std::printf("\033[49m");         // 关背景色（不能用 \033[0m，会把宝石颜色也清掉）
        set_text_colour(0);
    }

    // ===== 第四步：再画「光标格」——放最后，保证和选中格重合时以它为准 =====
    int cv = game::b.gem_at(cx, cy);
    set_cursor_pos(cx + kBoardTop, cy * 2 + 1);
    std::printf("\033[7m");              // 反显，但不遮挡数字
    set_text_colour(cv);
    if (cv == 0) std::printf(". ");
    else         std::printf("%d ", cv);
    std::printf("\033[27m");             // 关反显
    set_text_colour(0);

    // ===== 第五步：把系统光标藏到角落，整帧一次性 flush =====
    set_cursor_pos(1, 1);
    flush();
}

bool game::loop() {
    bool alive = game::update();
    game::render();
    return alive;
}

void game::run() {
    clear_screen();
    // 先渲染第一帧（显示棋盘 + 光标），再进入循环
    game::render();

    auto last = std::chrono::steady_clock::now();
    while (true) {
        auto now = std::chrono::steady_clock::now();
        unsigned ms = (unsigned)std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
        last = now;
        game::advance_time(ms);          // 用真实经过的时间扣分
        if (!game::loop()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    // 退出前再渲染一次，确保光标位置和状态正确
    game::render();
}