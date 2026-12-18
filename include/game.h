#ifndef GAME_H
#define GAME_H
#include "board.h"
#include "events.h"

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

    // ===== 等级 / 计时 =====
    int level;             // 当前等级
    unsigned elapsed_ms;   // 当前这一秒已经过去的毫秒
    bool over;             // 游戏结束：分数被扣到低于 0

    public:
    game();
    ~game();
    board* get_board();
    bool update(); // 返回 true=继续运行, false=收到退出键
    void render();
    // 执行一次交换（含级联消除、计分、死局更新），返回 true=有效交换。
    // 这是「规则层」的入口：控制台按键和将来的鼠标点击都调它，不再各写一套。
    bool try_swap(int r1, int c1, int r2, int c2);
    // 带动画事件版：规则/计分与 try_swap 完全一致（try_swap 内部也复用它），
    // 额外返回每阶段（交换→消除→下落→填充）的棋盘快照，供 UI 播放动画。
    MoveResult try_swap_with_events(int r1, int c1, int r2, int c2);
    bool loop(); // 同步返回是否继续
    void run();
    void tick();
    unsigned long long get_tick();
    std::pair<unsigned, unsigned> get_pos();
    // 推进真实时间（毫秒）：按等级规则每秒扣分，分数 < 0 时结束游戏。
    // 控制台版在 run() 里按经过时间调用，GUI 在定时器里调用。
    void advance_time(unsigned ms);

    // ===== 只读状态（UI/HUD 用）=====
    unsigned get_score() const { return score; }
    unsigned get_moves() const { return moves; }
    unsigned get_max_combo() const { return max_combo; }
    unsigned get_last_combo() const { return last_combo; }
    bool is_dead() const { return dead; }
    bool is_over() const { return over; }
    int get_level() const { return level; }
};

void init();

game* get_main_game();

#endif
