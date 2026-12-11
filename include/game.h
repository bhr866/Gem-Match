#ifndef GAME_H
#define GAME_H
#include "board.h"

class game {
    board b;
    unsigned cursor_x, cursor_y; // temp
    unsigned long long _tick;

    // ===== 计分状态 =====
    unsigned score;        // 累计分数
    unsigned moves;        // 有效交换次数（无效交换不计数）
    unsigned max_combo;    // 本局最高连击
    unsigned last_combo;   // 最近一次交换的连击数
    bool dead;             // 死局：没有任何能形成三连的交换

    public:
    game();
    ~game();
    board* get_board();
    bool update(); // 返回 true=继续运行, false=收到退出键
    void render();
    // 执行一次交换（含级联消除、计分、死局更新），返回 true=有效交换。
    // 这是「规则层」的入口：控制台按键和将来的鼠标点击都调它，不再各写一套。
    bool try_swap(int r1, int c1, int r2, int c2);
    bool loop(); // 同步返回是否继续
    void run();
    void tick();
    unsigned long long get_tick();
    std::pair<unsigned, unsigned> get_pos();
};

void init();

game* get_main_game();

#endif