#ifndef GAME_H
#define GAME_H
#include "board.h"

class game {
    board b;
    unsigned cursor_x, cursor_y; // temp
    unsigned long long _tick;

    public:
    game();
    ~game();
    board* get_board();
    bool update(); // 返回 true=继续运行, false=收到退出键
    void render();
    bool loop(); // 同步返回是否继续
    void run();
    void tick();
    unsigned long long get_tick();
    std::pair<unsigned, unsigned> get_pos();
};

void init();

game* get_main_game();

#endif