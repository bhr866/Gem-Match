#ifndef BOARD_H
#define BOARD_H
#include <vector>
#include <queue>
#include <random>
#include <string>
#include "match.h"

class board {
private:
    int size;                          // 棋盘边长（构造后只读）
    std::vector<std::vector<int> > B;  // 棋盘数据：0=空，1~N=宝石种类
    eraser E;                          // 待消除队列

    // 统一随机源：开局生成、顶部填充、（将来洗牌）全部用这一个，
    // 避免每次临时 new 一个 mt19937，随机质量更好、也便于将来加种子做可复现调试
    std::mt19937 gen_;
    static constexpr int kGemTypes = 6;  // 普通宝石种类数：1~kGemTypes
    static constexpr int kSpecialGem = 7; // 洪水宝石：4 连通 >=3 就整组消除

    // 辅助方法：生成 1~kSpecialGem 的随机数（7 和其他宝石一样参与随机）
    int rand_gem();
    // 辅助方法：消除开局三连的安全生成（formboard 专用）
    int rand_safe(int row, int col);
    // 辅助方法：以 (row,col) 为起点的 7 连通块大小（开局防 7 连通三连用）
    int flood_block_size(int row, int col) const;

    void formboard();  // 用 formboard 重开局

public:
    board(int n = 8);
    ~board() = default;
    board(const board&) = default;            // 撤销快照要整块拷贝
    board& operator=(const board&) = default;

    // ===== 核心操作 =====
    int swap(int a, int b, int a2, int b2);  // 交换相邻格，返回 0=成功 1=不相邻 2=越界/同格
    int find_erase();     // 扫描三连并置0，返回消除格子总数
    void drop();          // 消除后让上方宝石下落填满空格
    void refill();        // 顶部空位填新的随机宝石
    void reset();         // 整体重新生成棋盘（相当于重开局）

    // ===== 辅助 =====
    int get_size() const { return size; }
    int gem_at(int row, int col) const { return B[row][col]; }  // 只读查询
    // ===== 序列化：测试摆盘 / 存档 / 复现用 =====
    // 每行 size 个字符，'0'=空位，'1'..'6'=宝石；行尾换行。
    std::string to_string() const;
    // 从字符串摆盘（空白字符忽略）。字符数不对或有非法字符返回 false，且不修改棋盘。
    bool from_string(const std::string& s);
    std::vector<run> scan_runs() const;      // 扫出所有 >= kMatchLen 的连续段
    std::vector<groupe> scan_flood() const;  // 洪水宝石的 4 连通分量（DFS/栈）
    std::vector<groupe> scan_groups() const; // 段合并成组并判定形状（L/T/十字）+ 洪水组
    bool has_match() const;     // 只读：当前棋盘有没有三连（不消除）
    bool has_valid_move();      // 有没有能形成三连的相邻交换（死局检测）
};

#endif