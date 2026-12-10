#include "game.h"
#include "console_render.h"
#include <thread>
#include <chrono>
#include <cstdio>

game _game;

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
    static int last_x = -1, last_y = -1;  // 选中的第一格（-1 表示尚未选中）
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
            if (last_x == -1) {
                // 第一次确认：记录当前光标位置
                last_x = game::cursor_x;
                last_y = game::cursor_y;
            } else {
                // 第二次确认：尝试交换 last ↔ 当前光标
                int e = game::b.swap(last_x, last_y,
                                      game::cursor_x, game::cursor_y);
                if (e == 0) {
                    // 交换成功（相邻且不越界），检查有没有三连
                    int n = game::b.find_erase();
                    if (n == 0) {
                        // 没形成三连 → 撤回交换
                        game::b.swap(last_x, last_y,
                                      game::cursor_x, game::cursor_y);
                    }
                }
                last_x = -1;
                last_y = -1;
            }
            break;

        // -------- ESC / Q 退出 --------
        case KEY_ESC:
        case KEY_Q:
            return false;  // 让 run() 循环 break

        default:
            break;
    }
    return true;
}

void game::render() {
    std::printf("\033[H");
    game::b.show();

    // tick 驱动光标呼吸闪烁
    unsigned long long tick = _game.get_tick();
    set_cursor_display(tick % 30 < 15 ? 1 : 0);

    // 逻辑坐标 → ANSI 物理坐标转换：
    // - board 是 0-based 下标，ANSI 是 1-based：row = cursor_x + 1
    // - board 每格占 2 字符宽（"数字+空格"）：col = cursor_y * 2 + 1
    // 之前直接把 cursor_x/y 塞给 set_cursor_pos 是错的，cursor 在非
    // (0,0) 时会偏行偏列
    auto pos = _game.get_pos();
    set_cursor_pos(
        (int)pos.first + 1,           // row: 0-based → 1-based
        (int)pos.second * 2 + 1
    );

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
/*
void run() {
    board b;
    std::printf("spring5 / 宝石消消乐 —— 字符版\n");
    std::printf("输入两个相邻格子：行 列 行 列（0~7），输入 q 退出\n");

    while (true) {
        std::printf("\n");
        b.show();
        std::printf("> ");

        int r1 = 0, c1 = 0, r2 = 0, c2 = 0;
        if (std::scanf("%d %d %d %d", &r1, &c1, &r2, &c2) != 4) {
            std::printf("退出。\n");
            break;
        }

        int rc = b.swap(r1, c1, r2, c2);
        if (rc == 1) {
            std::printf("这两格不相邻。\n");
            continue;
        }
        if (rc == 2) {
            std::printf("坐标越界，或选了同一格。\n");
            continue;
        }

        // 交换成功，看有没有三连
        int n = b.find_erase();
        if (n == 0) {
            b.swap(r1, c1, r2, c2);  // 没形成三连，撤回
            std::printf("没有形成三连，已撤回。\n");
        } else {
            std::printf("消掉 %d 格。\n", n);
            // drop() / refill() 写好之后，这里改成级联循环：
            //   while (b.find_erase() > 0) { b.drop(); b.refill(); }
        }
    }
}
*/