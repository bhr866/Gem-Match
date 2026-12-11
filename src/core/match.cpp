#include "board.h"
#include <vector>

// ---------------- eraser：待消除队列 ----------------
eraser::eraser() {}
eraser::~eraser() {}

void eraser::push(const groupe& g) {
    should_erase.push_back(g);
}

bool eraser::empty() const {
    return should_erase.empty();
}

std::size_t eraser::size() const {
    return should_erase.size();
}

groupe eraser::pop_front() {
    groupe g=should_erase.front();
    should_erase.pop_front();
    return g;
}

void eraser::clear() {
    should_erase.clear();
}

const std::deque<groupe>& eraser::all() const {
    return should_erase;
}

// ---------------- 唯一的扫描实现 ----------------
// 按「连续段」扫，不按「相邻对」扫：横、竖各来一遍。
// 返回所有长度 >= kMatchLen 的段，空位(0)不参与匹配。
// 全项目只有这里定义"什么算匹配"，has_match / find_erase 都从这里拿结果。
std::vector<run> board::scan_runs() const {
    std::vector<run> runs;

    for (int i = 0; i < size; i++) {
        int start = 0;
        for (int j = 1; j <= size; j++) {
            if (j == size || B[i][j] == 0 || B[i][j] != B[i][start]) {
                int len = j - start;
                if (len >= kMatchLen && B[i][start] != 0)
                    runs.push_back(run{0, i, start, len, B[i][start]});
                start = j;
            }
        }
    }

    for (int j = 0; j < size; j++) {
        int start = 0;
        for (int i = 1; i <= size; i++) {
            if (i == size || B[i][j] == 0 || B[i][j] != B[start][j]) {
                int len = i - start;
                if (len >= kMatchLen && B[start][j] != 0)
                    runs.push_back(run{1, start, j, len, B[start][j]});
                start = i;
            }
        }
    }

    return runs;
}

// 只读：有没有三连。直接复用 scan_runs，规则永远和 find_erase 一致。
// 代价是每次建一个 vector，8×8 上只有几微秒；死局检测最多调 112 次，扛得住。
bool board::has_match() const {
    return !scan_runs().empty();
}

// ---------------- 扫描 → 组入队 → 出队消除 ----------------
// 返回真正被消掉的格子数（0 表示没有三连）。
// 以后做 L/T：在 scan_runs() 之后、入队之前，把共用格子的段合并成一个大组即可，
// 队列、eranode、消除逻辑都不用动。
int board::find_erase() {
    E.clear();

    std::vector<run> runs = scan_runs();
    for (std::size_t r = 0; r < runs.size(); r++) {
        groupe g;
        g.color = runs[r].color;
        g.shape = (runs[r].len >= 5 ? 2 : (runs[r].len == 4 ? 1 : 0));
        for (int k = 0; k < runs[r].len; k++) {
            int x = runs[r].row + (runs[r].dir == 1 ? k : 0);
            int y = runs[r].col + (runs[r].dir == 0 ? k : 0);
            g.cells.push_back(eranode{g.color, x, y});
        }
        E.push(g);
    }

    int cnt = 0;
    while (!E.empty()) {
        groupe g = E.pop_front();
        for (std::size_t k = 0; k < g.cells.size(); k++) {
            int x = g.cells[k].x;
            int y = g.cells[k].y;
            if (B[x][y] != 0) {
                B[x][y] = 0;
                cnt++;
            }
        }
    }
    return cnt;
}
