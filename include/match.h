#ifndef MATCH_H
#define MATCH_H
#include <deque>
#include <vector>

// 「几连才算数」全项目只有这一个地方定义。
// 以后想改成 4 连、或者允许 2 连，只改这里，has_match / find_erase 同时生效。
constexpr int kMatchLen = 3;

// 一段连续同色（长度 >= kMatchLen）。扫描的唯一产物。
struct run {
    int dir;     // 0 = 横向, 1 = 纵向
    int row;     // 起点行
    int col;     // 起点列
    int len;     // 段长
    int color;   // 宝石种类（1..kGemTypes）
};

// 一个格子。x = 行下标, y = 列下标，和 board::swap 的参数顺序一致。
struct eranode {
    int color;
    int x, y;
};

// 一组匹配：由 1 条或多条共用格子的 run 组成，或者是一个洪水宝石的连通块。
// shape 由 run 的数量和交点位置决定：
//   0=三连 1=四连 2=五连及以上
//   3=L（横竖两条都交在端点） 4=T（一条中间、一条端点）
//   5=十字（横竖都交在中间）   6=复杂形状（3 条以上，环等可从这里扩展）
//   7=洪水（7 号宝石，4 连通 >=3，形状任意，由 DFS 求得）
struct groupe {
    int shape;
    int color;
    std::vector<eranode> cells;
    int pivot_r = -1;   // L/T/十字 的交点（消除后在这里生成一个洪水宝石）
    int pivot_c = -1;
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
