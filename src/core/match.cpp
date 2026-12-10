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

// ---------------- 扫描 → 组入队 → 出队消除 ----------------
// 返回真正被消掉的格子数（0 表示没有三连）。
// 第一级：扫出「连续段」，每个段直接构成一组；
//         以后做 L/T，在这一级后面再加“合并共用格子的段”，队列和 eranode 都不用动。
// 第二级：出队消除。已经空的格子跳过，所以交叉格只算一次。
int board::find_erase() {
    E.clear();

    for (int i = 0; i < size; i++) {
        int start = 0;
        for (int j = 1; j <= size; j++) {
            if (j == size || B[i][j] == 0 || B[i][j] != B[i][start]) {
                int len = j - start;
                if (len >= 3 && B[i][start] != 0) {
                    groupe g;
                    g.color = B[i][start];
                    g.shape = (len >= 5 ? 2 : (len == 4 ? 1 : 0));
                    for (int k = start; k < j; k++) g.cells.push_back(eranode{B[i][k], i, k});
                    E.push(g);
                }
                start=j;
            }
        }
    }

    for (int j = 0; j < size; j++) {
        int start = 0;
        for (int i = 1; i <= size; i++) {
            if(i == size || B[i][j] == 0 || B[i][j] != B[start][j]) {
                int len = i - start;
                if (len >= 3 && B[start][j] != 0) {
                    groupe g;
                    g.color = B[start][j];
                    g.shape = (len >= 5 ? 2 : (len == 4 ? 1 : 0));
                    for (int k = start; k < i; k++) g.cells.push_back(eranode{B[k][j], k, j});
                    E.push(g);
                }
                start = i;
            }
        }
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
