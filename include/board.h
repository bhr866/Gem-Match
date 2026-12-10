#ifndef BOARD_H
#define BOARD_H
#include <vector>
#include <queue>
#include "match.h"

class board {
    int size;
    std::vector<std::vector<int> > B;
    eraser E; // 待消除队列，find_erase 负责装和清
    void formboard();

public:
    board(int n = 8);
    ~board() {}
    int swap(int a, int b, int a2, int b2);
    int get_size() const;
    int find_erase();
    void show() const;
};

#endif