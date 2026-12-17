#ifndef EVENTS_H
#define EVENTS_H
#include <vector>
#include "match.h"  // eranode

// 一个动画阶段：UI 按 stages 顺序逐段播放。
// grid 是该阶段结束后的完整棋盘快照（0=空，1..6=宝石）。
struct Stage {
    enum Type { SWAP, ERASE, DROP, REFILL } type;
    int r1 = 0, c1 = 0, r2 = 0, c2 = 0;   // SWAP 的两个端点
    std::vector<eranode> cells;            // ERASE 被消除的格子（x=行,y=列）
    std::vector<std::vector<int>> grid;    // 该阶段结束后的棋盘快照
};

// 一次交换的完整结果（含级联动画事件 + 计分变化）
struct MoveResult {
    bool valid = false;
    unsigned score_delta = 0;
    unsigned combo = 0;
    std::vector<Stage> stages;
};

#endif
