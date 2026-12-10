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

game* get_main_game() {
    return &_game;
}

game::game() {
    game::cursor_x = game::cursor_y = 0;
    game::_tick = 0;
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
                int e = game::b.swap(sel_x, sel_y,
                                      game::cursor_x, game::cursor_y);
                if (e == 0) {
                    int n = game::b.find_erase();
                    if (n == 0) {
                        // 没三连 → 撤回交换，棋盘数据等价于没变
                        game::b.swap(sel_x, sel_y,
                                      game::cursor_x, game::cursor_y);
                    } else {
                        // ✅ 有三连 → 级联消除循环
                        do {
                            game::b.drop();
                            game::b.refill();
                        } while (game::b.find_erase() > 0);
                    }
                }
                sel_x = -1;
                sel_y = -1;
            }
            break;

        // -------- R 重开局 --------
        case KEY_R:
            game::b.reset();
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

void game::render() {
    auto pos = _game.get_pos();
    // 统一 0-based 内部索引：仅 set_cursor_pos 需 +1 转 ANSI 1-based 物理行
    int cx = (int)pos.first;   // 0-based 逻辑行
    int cy = (int)pos.second;  // 0-based 逻辑列

    std::printf("\033[2J");    // 清屏
    std::printf("\033[H");     // 光标回物理 (1,1)

    // ===== 第二步：画棋盘 =====
    game::b.show();

    // ===== 第三步：隐藏系统光标 =====
    set_cursor_display(0);

    // ===== 第四步：画光标标记（下划线，公式确认正确）=====
    set_cursor_pos(cx + 1, cy * 2 + 1);  // 物理坐标 1-based
    set_text_colour(game::b.gem_at(cx, cy));  // gem_at 接受 0-based，直接传
    std::printf("_");
    set_text_colour(0);

    // ===== 第五步：已选中格数字反向高亮（修复 BUG）=====
    // 高亮覆盖棋盘数字本身，物理行 = 0-based 行 + 1（不是 +2！）
    if (sel_x >= 0 && sel_y >= 0) {
        int v = game::b.gem_at(sel_x, sel_y);  // ✅ 修复 BUG1：去掉多余 +1（gem_at 要 0-based）
        set_cursor_pos(sel_x + 1, sel_y * 2 + 1);  // ✅ 修复 BUG2：+2 → +1（高亮在数字行）
        std::printf("\033[7m");                    // 开反向
        set_text_colour(v);                        // 保持宝石色
        if (v == 0) std::printf(". ");
        else        std::printf("%d ", v);
        std::printf("\033[27m");                   // 关反向
        set_text_colour(0);                        // 重置颜色
    }

    // ===== 第六步：把光标藏在角落，避免 conhost 绘制系统光标 =====
    // 然后 flush 一次——整帧全部输出攒在缓冲区里，一次性送给终端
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