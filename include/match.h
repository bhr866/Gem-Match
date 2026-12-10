#ifndef MATCH_H
#define MATCH_H
#include <deque>
#include <vector>

// 一个格子。x = 行下标, y = 列下标，和 board::swap 的参数顺序一致。
struct eranode {
    int color;
    int x, y;
};

// 一组匹配。现在只有直线，将来 L/T/十字 也是往 cells 里塞格子，只是 shape 不同。
struct groupe {
    int shape;                  // 0=三连 1=四连 2=五连及以上 3=L 4=T 5=十字
    int color;
    std::vector<eranode> cells;
};

class eraser {
    std::deque<groupe> should_erase;   // 待消除队列：FIFO，可遍历、可在处理中追加
public:
    eraser();
    ~eraser();

    void push(const groupe& g);        // 入队
    bool empty() const;
    std::size_t size() const;
    groupe pop_front();                // 出队
    void clear();
    const std::deque<groupe>& all() const;   // 调试 / 日志 / 动画用
};

#endif
