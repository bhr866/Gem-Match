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

// 开局生成：7 号会随机出现，但开局不能自带任何可消组（含 7 连通 >=3）
static void test_initial_boards() {
    int special_cells = 0;
    for (int t = 0; t < 200; t++) {
        board b;
        CHECK(!b.has_match());
        for (int r = 0; r < 8; r++)
            for (int c = 0; c < 8; c++)
                if (b.gem_at(r, c) == 7) ++special_cells;
    }
    CHECK(special_cells > 0);   // 7 现在和其他宝石一样随机出现
}

// 撤销：恢复到交换前的棋盘、分数、步数（栈空后不能再撤）
static void test_undo() {
    game g;
    std::string before = g.get_board()->to_string();
    CHECK_EQ(g.get_score(), 100u);

    bool moved = false;
    for (int r = 0; r < 8 && !moved; r++)
        for (int c = 0; c < 8 && !moved; c++) {
            if (c + 1 < 8 && g.try_swap(r, c, r, c + 1)) moved = true;
            else if (r + 1 < 8 && g.try_swap(r, c, r + 1, c)) moved = true;
        }
    CHECK(moved);
    CHECK_EQ(g.get_moves(), 1u);

    CHECK(g.undo());
    CHECK_EQ(g.get_board()->to_string(), before);
    CHECK_EQ(g.get_score(), 100u);
    CHECK_EQ(g.get_moves(), 0u);
    CHECK(!g.undo());          // 栈已空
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
            CHECK(v >= 1 && v <= 7);   // 7 号洪水宝石也会随机补出来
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

// ---------- 等级 2 过关：达标 → won；N 进入下一关 ----------
static void test_level_win() {
    game g;
    g.load_level(2);
    CHECK_EQ(g.get_level(), 2);
    CHECK_EQ(g.get_target_score(), 800u);
    CHECK_EQ(g.get_undo_left(), 3);

    // 全盘 7：交换相邻两格后仍是一个 64 格的洪水组 → 100 + 64×10 + 100 = 840 分
    CHECK(g.get_board()->from_string(std::string(64, '7')));
    MoveResult r = g.try_swap_with_events(0, 0, 0, 1);
    CHECK(r.valid);
    CHECK(g.is_won());
    CHECK(g.get_score() >= 800u);

    CHECK(!g.try_swap(0, 0, 0, 1));   // 过关后不再接受交换
    CHECK(g.next_level());
    CHECK_EQ(g.get_level(), 3);
    CHECK(!g.is_won());
    CHECK_EQ(g.get_score(), 100u);
    CHECK_EQ(g.get_moves(), 0u);
}

// ---------- 等级 4：不允许撤销 ----------
static void test_undo_disabled() {
    game g;
    g.load_level(4);
    CHECK_EQ(g.get_undo_limit(), 0);
    bool moved = false;
    for (int r = 0; r < 8 && !moved; r++)
        for (int c = 0; c < 8 && !moved; c++) {
            if (c + 1 < 8 && g.try_swap(r, c, r, c + 1)) moved = true;
            else if (r + 1 < 8 && g.try_swap(r, c, r + 1, c)) moved = true;
        }
    CHECK(moved);
    std::string after = g.get_board()->to_string();
    CHECK(!g.undo());
    CHECK_EQ(g.get_board()->to_string(), after);
}

// ---------- 等级 5：步数用完判负 ----------
static void test_move_limit() {
    // 随机盘面偶尔会死局或提前达标，多试几次直到走到步数上限；避免测试偶发失败
    for (int attempt = 0; attempt < 30; attempt++) {
        game g;
        g.load_level(5);
        int limit = g.get_move_limit();
        CHECK(limit > 0);

        int guard = 0;
        while (!g.is_over() && !g.is_won() && !g.is_dead() && guard++ < 1000) {
            bool moved = false;
            for (int r = 0; r < 8 && !moved; r++)
                for (int c = 0; c < 8 && !moved; c++) {
                    if (c + 1 < 8 && g.try_swap(r, c, r, c + 1)) moved = true;
                    else if (r + 1 < 8 && g.try_swap(r, c, r + 1, c)) moved = true;
                }
            if (!moved) break;
        }
        if (g.is_won() || g.is_dead()) continue;   // 运气原因，重来

        CHECK(g.is_over());
        CHECK_EQ(g.get_over_reason(), 2);
        CHECK_EQ((int)g.get_moves(), limit);
        return;
    }
    CHECK(false);   // 30 次都没走到步数上限，不正常
}

// ---------- 选关接口：关卡总数 / 每关配置 / load_level ----------
static void test_level_select_api() {
    game g;
    CHECK_EQ(g.get_level_count(), 5);

    const level_cfg& l2 = g.get_level_cfg(2);
    CHECK_EQ(l2.target_score, 800u);
    CHECK_EQ(l2.undo_limit, 3);
    CHECK(l2.name != nullptr && l2.name[0] != '\0');   // 每关都有名字，菜单拿来当标题
    CHECK(g.get_level_cfg(g.get_level_count()).name != nullptr);

    CHECK_EQ(g.get_level_cfg(0).target_score, 0u);        // 越界夹到第 1 关
    CHECK_EQ(g.get_level_cfg(99).target_score, 6000u);    // 越界夹到最后一关

    g.load_level(4);
    CHECK_EQ(g.get_level(), 4);
    CHECK_EQ(g.get_undo_left(), 0);
    CHECK_EQ(g.get_moves(), 0u);
    CHECK_EQ(g.get_score(), 100u);
}

// 死局检测要包含白色（7 号）宝石：只靠 7 连通能形成的交换也算“有解”
static void test_deadlock_includes_flood() {
    board b = make_base();
    std::string s(kBase);
    s[0] = s[1] = '7';   // (0,0)(0,1)
    s[10] = '7';         // (1,2)：把 (0,2) 和它交换就能连成 3 个 7
    CHECK(b.from_string(s));
    CHECK(!b.has_match());           // 初始没有可消组

    b.swap(0, 2, 1, 2);
    CHECK(b.has_match());            // 只靠 7 连通就判为有解
    b.swap(0, 2, 1, 2);
    CHECK(b.has_valid_move());       // 死局检测把 7 的情况也算进去
}

int main() {
    std::printf("== core_tests ==\n");

    test_invalid_swap();
    test_cross_match();
    test_shape_L();
    test_shape_cross();
    test_flood_group();
    test_flood_diagonal_no_match();
    test_initial_boards();
    test_deadlock_includes_flood();
    test_undo();
    test_flood_bonus();
    test_four_in_row();
    test_boundary();
    test_drop();
    test_refill();
    test_cascade();
    test_valid_swap_scores();
    test_level1_drain();
    test_undo_disabled();
    test_level_win();
    test_move_limit();
    test_level_select_api();
    test_from_string_rejects_bad_input();

    if (g_failed == 0) {
        std::printf("ALL PASSED\n");
        return 0;
    }
    std::printf("%d 项检查失败\n", g_failed);
    return 1;
}
