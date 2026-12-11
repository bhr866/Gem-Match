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

// ===== 计分规则（想改数值只动这里）=====
static const unsigned kPerGem = 10;   // 每消掉一格的基础分
// 连击倍率：第 k 轮得分 = 格数 × kPerGem × k
// 级联保护上限：正常一局最多 2~3 轮，50 是防止极端情况卡死（赛题要求有保护上限）
static const unsigned kMaxCascade = 50;

game* get_main_game() {
    return &_game;
}

game::game() {
    game::cursor_x = game::cursor_y = 0;
    game::_tick = 0;
    game::score = 0;
    game::moves = 0;
    game::max_combo = 0;
    game::last_combo = 0;
    game::dead = !game::b.has_valid_move();   // 开局就该有解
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

bool game::update() {
    _game.tick();

    KeyCode k = poll_key();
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

        // -------- R 重开局 --------
        case KEY_R:
            game::b.reset();
            game::score = 0;
            game::moves = 0;
            game::max_combo = 0;
            game::last_combo = 0;
            game::dead = !game::b.has_valid_move();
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
bool game::try_swap(int r1, int c1, int r2, int c2) {
    if (game::b.swap(r1, c1, r2, c2) != 0) return false;   // 越界 / 不相邻 / 同格

    int n = game::b.find_erase();
    if (n == 0) {
        // 没三连 → 撤回交换，棋盘回到原样，不计步也不计分
        game::b.swap(r1, c1, r2, c2);
        game::last_combo = 0;
        return false;
    }

    ++game::moves;
    unsigned combo = 1;
    unsigned guard = 0;
    game::score += (unsigned)n * kPerGem;
    do {
        game::b.drop();
        game::b.refill();
        int m = game::b.find_erase();
        if (m == 0) break;
        ++combo;
        game::score += (unsigned)m * kPerGem * combo;
        if (++guard >= kMaxCascade) break;   // 保护上限，防止极端情况卡死
    } while (true);

    game::last_combo = combo;
    if (combo > game::max_combo) game::max_combo = combo;
    game::dead = !game::b.has_valid_move();
    return true;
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
    std::printf("方向键移动 · 空格选中/交换 · R 重开 · ESC 退出\n");
    std::printf("分数: %-6u 步数: %-4u 最高连击: x%-3u", game::score, game::moves, game::max_combo);
    if (game::last_combo > 1) std::printf(" 本轮连击: x%u", game::last_combo);
    std::printf("\n");
    if (game::dead)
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

    while (game::loop()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    // 退出前再渲染一次，确保光标位置和状态正确
    game::render();
}