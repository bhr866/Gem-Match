// 核心测试：不引入第三方框架，一个 main + 两个断言宏。
// 用例按赛题「最低测试集」组织：无效交换、交叉匹配、连续级联、边界格。
// 摆盘用 board::from_string（棋盘字符串，'0'=空位，'1'..'6'=宝石）。
#include <cstdio>
#include <string>

#include "board.h"
#include "game.h"

namespace {

int g_failed = 0;

void report(const char* file, int line, const char* expr) {
    std::printf("  FAIL  %s:%d  %s\n", file, line, expr);
    ++g_failed;
}

// 无三连的基准盘：每格 (3r+c)%6+1 —— 行内颜色循环、列里两色交替，横竖都不会成三连。
const char* kBase =
    "12345612"
    "45612345"
    "12345612"
    "45612345"
    "12345612"
    "45612345"
    "12345612"
    "45612345";

// 用基准盘摆一个盘（可以逐行/逐格覆盖）。
board make_base() {
    board b;
    b.from_string(kBase);
    return b;
}

}  // namespace

#define CHECK(cond) \
    do { if (!(cond)) report(__FILE__, __LINE__, #cond); } while (false)

#define CHECK_EQ(a, b) \
    do { if (!((a) == (b))) report(__FILE__, __LINE__, #a " == " #b); } while (false)

// ---------- 1) 无效交换：棋盘原样不动、不记步、不计分 ----------
static void test_invalid_swap() {
    game g;
    board* b = g.get_board();
    b->from_string(kBase);

    std::string before = b->to_string();
    bool ok = g.try_swap(0, 0, 0, 1);   // 基准盘上换这两格不会出三连
    CHECK(!ok);
    CHECK_EQ(b->to_string(), before);
    CHECK_EQ(g.get_moves(), 0u);
    CHECK_EQ(g.get_score(), 100u);   // 等级 1：开局 100 分

    // 无效交换也要给出「换过去 + 换回来」两段 SWAP 事件，界面才能播动画
    game g2;
    g2.get_board()->from_string(kBase);
    MoveResult r = g2.try_swap_with_events(0, 0, 0, 1);
    CHECK(!r.valid);
    CHECK_EQ(r.stages.size(), (std::size_t)2);
    if (r.stages.size() == 2) {
        CHECK(r.stages[0].type == Stage::SWAP);
        CHECK(r.stages[1].type == Stage::SWAP);
    }
    CHECK_EQ(g2.get_board()->to_string(), before);
}

// ---------- 2) 交叉匹配：T 形 5 格只挤一次 ----------
//  行列 0  1  2
//  0   1  1  1     横段 (0,0)(0,1)(0,2)
//  1      1        竖段 (0,1)(1,1)(2,1)
//  2      1
static void test_cross_match() {
    board b = make_base();
    std::string s(kBase);
    // 直接覆盖成 T 形：行 0 的 0,1,2 = 1，列 1 的 0,1,2 = 1
    s[0] = '1';
    s[1] = '1';
    s[2] = '1';
    s[8 * 1 + 1] = '1';
    s[8 * 2 + 1] = '1';
    CHECK(b.from_string(s));
    CHECK_EQ(b.find_erase(), 5);   // 3+3-1，共用格只算一次
    // 形状：T（横段交点在其中间、竖段交点在端点）
    CHECK(b.from_string(s));
    auto gs = b.scan_groups();
    CHECK_EQ(gs.size(), (std::size_t)1);
    if (!gs.empty()) CHECK_EQ(gs[0].shape, 4);
}

// ---------- 形状：L / 十字（run 的组合） ----------
static void test_shape_L() {
    board b = make_base();
    std::string s(kBase);
    s[0] = s[1] = s[2] = '1';   // 横段 (0,0)-(0,2)
    s[8] = '1';                 // 竖段 (0,0)-(2,0)，交点在两条的端点
    CHECK(b.from_string(s));
    auto gs = b.scan_groups();
    CHECK_EQ(gs.size(), (std::size_t)1);
    if (!gs.empty()) {
        CHECK_EQ(gs[0].shape, 3);
        CHECK_EQ(gs[0].cells.size(), (std::size_t)5);
    }
}

static void test_shape_cross() {
    board b = make_base();
    std::string s(kBase);
    // 横段 row2 cols0-2，竖段 col1 rows0-4，交点在两条的中间 → 十字
    s[16] = s[17] = s[18] = '1';
    s[1] = '1';
    s[9] = '1';
    s[25] = '1';
    s[33] = '1';
    CHECK(b.from_string(s));
    auto gs = b.scan_groups();
    CHECK_EQ(gs.size(), (std::size_t)1);
    if (!gs.empty()) {
        CHECK_EQ(gs[0].shape, 5);
        CHECK_EQ(gs[0].cells.size(), (std::size_t)7);
    }
}

// ---------- 洪水宝石（7）：4 连通 >=3，形状任意 ----------
static void test_flood_group() {
    board b = make_base();
    std::string s(kBase);
    s[0] = s[1] = '7';
    s[8] = s[9] = '7';           // 2×2 方块，4 格
    CHECK(b.from_string(s));
    auto gs = b.scan_groups();
    CHECK_EQ(gs.size(), (std::size_t)1);
    if (!gs.empty()) {
        CHECK_EQ(gs[0].shape, 7);
        CHECK_EQ(gs[0].cells.size(), (std::size_t)4);
    }
}

static void test_flood_diagonal_no_match() {
    board b = make_base();
    std::string s(kBase);
    s[0] = '7';
    s[9] = '7';
    s[18] = '7';                 // 斜线三个 7：只认四邻接，不算连通
    CHECK(b.from_string(s));
    CHECK_EQ(b.scan_groups().size(), (std::size_t)0);
}

// L/T/十字 消除后，交点格里生成一个 7
static void test_flood_spawn() {
    board b = make_base();
    std::string s(kBase);
    s[0] = s[1] = s[2] = '1';
    s[9] = '1';
    s[17] = '1';                 // T 形，交点在 (0,1)
    CHECK(b.from_string(s));
    CHECK_EQ(b.find_erase(), 5);
    CHECK_EQ(b.gem_at(0, 1), 7); // 交点生成洪水宝石
    CHECK_EQ(b.gem_at(0, 0), 0); // 其余格子被消掉
    CHECK_EQ(b.gem_at(1, 1), 0);

    // 直线三连不生成 7
    board c = make_base();
    std::string t(kBase);
    t[0] = t[1] = t[2] = '1';
    CHECK(c.from_string(t));
    CHECK_EQ(c.find_erase(), 3);
    CHECK_EQ(c.gem_at(0, 1), 0);
}

// 洪水组计分：按格数 10 分/格，再 +100 洪水奖励（乘连击倍率）
static void test_flood_bonus() {
    game g;
    board* b = g.get_board();
    std::string s(kBase);
    s[0] = s[1] = '7';
    s[8] = '7';                  // 3 个 7 连通成 L 形
    CHECK(b->from_string(s));
    MoveResult r = g.try_swap_with_events(7, 6, 7, 7);   // 远处交换，洪水组仍在
    CHECK(r.valid);
    CHECK(r.score_delta >= 3 * 10 + 100);
}

// ---------- 3) 四连 ----------
static void test_four_in_row() {
    board b = make_base();
    std::string s(b.to_string());
    s[0] = s[1] = s[2] = s[3] = '1';
    CHECK(b.from_string(s));
    CHECK_EQ(b.find_erase(), 4);
}

// ---------- 4) 边界格：角/边上的交换不能越界 ----------
static void test_boundary() {
    board b = make_base();
    CHECK_EQ(b.swap(0, 0, 0, 1), 0);     // 顶边相邻
    CHECK_EQ(b.swap(0, 0, 0, 0), 2);     // 同一格
    CHECK_EQ(b.swap(-1, 0, 0, 0), 2);    // 越界
    CHECK_EQ(b.swap(0, 7, 1, 7), 0);     // 右边相邻
    CHECK_EQ(b.swap(7, 7, 7, 7), 2);     // 角落同一格
    CHECK_EQ(b.swap(7, 0, 7, 1), 0);     // 底边相邻
    CHECK_EQ(b.swap(0, 0, 1, 1), 1);     // 斜着不算相邻
}

// ---------- 5) 下落：非空宝石按列往下压实 ----------
static void test_drop() {
    board b = make_base();
    std::string s(kBase);
    // 第 0 列从顶到底改成：0 0 1 0 2 3 0 4
    const char col0[8] = {'0', '0', '1', '0', '2', '3', '0', '4'};
    for (int r = 0; r < 8; r++) s[r * 8] = col0[r];
    CHECK(b.from_string(s));
    b.drop();
    // 下落完第 0 列应为：0 0 0 0 1 2 3 4
    const char expect[8] = {'0', '0', '0', '0', '1', '2', '3', '4'};
    for (int r = 0; r < 8; r++) CHECK_EQ(b.gem_at(r, 0), expect[r] - '0');
}

// ---------- 6) 补充：补完后没有空洞，颜色都在 1..6 ----------
static void test_refill() {
    board b = make_base();
    std::string s(b.to_string());
    s[0] = s[1] = s[2] = s[3] = '1';
    CHECK(b.from_string(s));
    CHECK_EQ(b.find_erase(), 4);
    b.drop();
    b.refill();
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++) {
            int v = b.gem_at(r, c);
            CHECK(v >= 1 && v <= 6);
        }
}

// ---------- 7) 连续级联：消除 → 下落 → 恰好再成三连 ----------
// 竖线：行 0..7 为 2 4 4 1 4 4 3 5，第 3 行被一条横向三连消掉后，
// 上面两格 4 落下，与下面两格 4 连成四连 → 第二轮必然出现。
static void test_cascade() {
    board b = make_base();
    std::string s(kBase);
    auto setc = [&](int r, int c, char ch) { s[r * 8 + c] = ch; };
    // 横三连 (3,3)(3,4)(3,5) = 1
    setc(3, 3, '1'); setc(3, 4, '1'); setc(3, 5, '1');
    // 第 5 列
    const char col5[8] = {'2', '4', '4', '1', '4', '4', '3', '5'};
    for (int r = 0; r < 8; r++) setc(r, 5, col5[r]);
    CHECK(b.from_string(s));

    int first = b.find_erase();
    CHECK(first >= 3);
    b.drop();
    b.refill();
    CHECK(b.has_match());   // 第二轮匹配确实出现了
}

// ---------- 8) 有效交换：计分与步数 ----------
static void test_valid_swap_scores() {
    game g;
    board* b = g.get_board();
    // 让 (0,0)=2、(0,1)=(0,2)=(1,0)=1：交换 (0,0) 和 (1,0) 后行 0 前三个都是 1，得到三连
    std::string s(kBase);
    s[0] = '2';
    s[1] = '1';
    s[2] = '1';
    s[8] = '1';
    CHECK(b->from_string(s));

    MoveResult r = g.try_swap_with_events(0, 0, 1, 0);
    CHECK(r.valid);
    CHECK(r.score_delta >= 30);   // 3 格 × 10 分 × 第 1 轮
    CHECK(r.combo >= 1);
    CHECK_EQ(g.get_moves(), 1u);
    CHECK_EQ(g.get_score(), 100u + r.score_delta);   // 初始 100 + 本次得分
}

// ---------- 9) 序列化：解析失败不能改坏棋盘 ----------
static void test_from_string_rejects_bad_input() {
    board b = make_base();
    std::string before = b.to_string();
    CHECK(!b.from_string("123"));
    CHECK(!b.from_string(std::string(64, '9')));
    CHECK(!b.from_string(std::string(65, '1')));
    CHECK_EQ(b.to_string(), before);
    CHECK(b.from_string(before));
}

// ---------- 等级 1：开局 100 分，每秒 -10，低于 0 结束 ----------
static void test_level1_drain() {
    game g;
    CHECK_EQ(g.get_level(), 1);
    CHECK_EQ(g.get_score(), 100u);
    CHECK(!g.is_over());

    g.advance_time(999);
    CHECK_EQ(g.get_score(), 100u);   // 不足一秒不扣
    g.advance_time(1);
    CHECK_EQ(g.get_score(), 90u);

    g.advance_time(9000);            // 共满 10 秒 → 0
    CHECK_EQ(g.get_score(), 0u);
    CHECK(!g.is_over());             // 刚好 0，还没低于 0

    g.advance_time(1000);            // 再扣一次会变负 → 结束
    CHECK(g.is_over());
    CHECK_EQ(g.get_score(), 0u);

    // 结束后不再接受交换，棋盘不变
    std::string before = g.get_board()->to_string();
    CHECK(!g.try_swap(0, 0, 0, 1));
    CHECK_EQ(g.get_board()->to_string(), before);
}

int main() {
    std::printf("== core_tests ==\n");

    test_invalid_swap();
    test_cross_match();
    test_shape_L();
    test_shape_cross();
    test_flood_group();
    test_flood_diagonal_no_match();
    test_flood_spawn();
    test_flood_bonus();
    test_four_in_row();
    test_boundary();
    test_drop();
    test_refill();
    test_cascade();
    test_valid_swap_scores();
    test_level1_drain();
    test_from_string_rejects_bad_input();

    if (g_failed == 0) {
        std::printf("ALL PASSED\n");
        return 0;
    }
    std::printf("%d 项检查失败\n", g_failed);
    return 1;
}
