#ifndef GAME_H
#define GAME_H
#include <vector>
#include "board.h"
#include "events.h"

// ===== 计分规则常量（core 与界面共用，改数值只动这里）=====
constexpr unsigned kPerGem = 10;        // 每消掉一格的基础分
constexpr unsigned kSpecialBonus = 50;  // L/T/十字 每组额外奖励
constexpr unsigned kFloodBonus = 100;   // 洪水组每组额外奖励
// 连击倍率：第 k 轮得分 = (格数 × kPerGem + 形状奖励) × k

// 撤销快照：一次有效交换之前的完整状态（压进撤销栈）
struct game_snapshot {
    board b;
    unsigned score;
    unsigned moves;
    unsigned max_combo;
    unsigned last_combo;
    bool dead;
};

// 一个等级的配置（数值在 src/core/game_loop.cpp 的 kLevels[] 里，改配置只动那张表）
struct level_cfg {
    const char* name;         // 关卡名（菜单卡片标题；起名字只改这里，建议 4 个汉字以内）
    unsigned start_score;     // 开局分数
    unsigned drain_per_sec;   // 每秒扣多少分（0 = 不扣）
    int move_limit;           // 步数上限（0 = 不限）
    unsigned target_score;    // 过关分数（0 = 无目标，无限模式）
    int undo_limit;           // 可撤销次数（0 = 不允许，-1 = 无限）
};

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
    bool over;             // 游戏结束（分数 < 0 或步数用完）
    bool won;              // 已过关
    int over_reason;       // 0=无 1=分数耗尽 2=步数用完
    int undo_left;         // 剩余撤销次数（-1 = 无限）
    std::vector<game_snapshot> undo_stack;   // 撤销栈：栈顶 = 上一次有效交换之前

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

    // ===== 等级 / 撤销 =====
    void load_level(int lv);   // 载入等级：重置棋盘、分数、撤销栈（UI 选关就调这个）
    bool undo();               // 撤销最近一次有效交换
    bool can_undo() const;     // 当前能不能撤销（界面用来决定按钮是否可点）
    bool next_level();         // 过关后进入下一关；没有下一关返回 false
    int get_level_count() const;                 // 一共有几关
    const level_cfg& get_level_cfg(int lv) const; // 第 lv 关的配置（lv 从 1 开始，越界会被夹住）

    // ===== 只读状态（UI/HUD 用）=====
    unsigned get_score() const { return score; }
    unsigned get_moves() const { return moves; }
    unsigned get_max_combo() const { return max_combo; }
    unsigned get_last_combo() const { return last_combo; }
    bool is_dead() const { return dead; }
    bool is_over() const { return over; }
    bool is_won() const { return won; }
    int get_over_reason() const { return over_reason; }
    int get_level() const { return level; }
    int get_move_limit() const;
    int get_undo_limit() const;
    int get_undo_left() const { return undo_left; }
    unsigned get_target_score() const;
};

void init();

game* get_main_game();

#endif
