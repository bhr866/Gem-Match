#include "board.h"
#include <vector>
#include <utility>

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
            // 洪水宝石(7)不参与横竖直线匹配，它由 scan_flood 单独处理
            if (j == size || B[i][j] == 0 || B[i][j] == kSpecialGem || B[i][j] != B[i][start]) {
                int len = j - start;
                if (len >= kMatchLen && B[i][start] != 0 && B[i][start] != kSpecialGem)
                    runs.push_back(run{0, i, start, len, B[i][start]});
                start = j;
            }
        }
    }

    for (int j = 0; j < size; j++) {
        int start = 0;
        for (int i = 1; i <= size; i++) {
            if (i == size || B[i][j] == 0 || B[i][j] == kSpecialGem || B[i][j] != B[start][j]) {
                int len = i - start;
                if (len >= kMatchLen && B[start][j] != 0 && B[start][j] != kSpecialGem)
                    runs.push_back(run{1, start, j, len, B[start][j]});
                start = i;
            }
        }
    }

    return runs;
}

// ---------------- 洪水宝石：DFS（显式栈）求 4 连通分量 ----------------
// 7 号宝石不按横竖直线规则，只看"上下左右连通"：分量 >= kMatchLen 即为一组，形状任意。
// 图是隐式的（格子=顶点，四邻接=边），不需要邻接表；visited 防止重复入栈。
std::vector<groupe> board::scan_flood() const {
    std::vector<groupe> out;
    std::vector<char> seen((std::size_t)size * size, 0);
    const int dr[4] = {-1, 1, 0, 0};
    const int dc[4] = {0, 0, -1, 1};

    for (int r = 0; r < size; r++) {
        for (int c = 0; c < size; c++) {
            if (B[r][c] != kSpecialGem || seen[r * size + c]) continue;

            std::vector<int> stack;          // 显式栈，DFS
            std::vector<eranode> cells;
            stack.push_back(r * size + c);
            seen[r * size + c] = 1;

            while (!stack.empty()) {
                int cur = stack.back();
                stack.pop_back();
                int x = cur / size;
                int y = cur % size;
                cells.push_back(eranode{kSpecialGem, x, y});
                for (int d = 0; d < 4; d++) {
                    int nx = x + dr[d];
                    int ny = y + dc[d];
                    if (nx < 0 || nx >= size || ny < 0 || ny >= size) continue;
                    int ni = nx * size + ny;
                    if (seen[ni] || B[nx][ny] != kSpecialGem) continue;
                    seen[ni] = 1;            // 入栈时就标记，避免同一格被重复压栈
                    stack.push_back(ni);
                }
            }

            if ((int)cells.size() >= kMatchLen) {
                groupe g;
                g.shape = 7;                 // 洪水组
                g.color = kSpecialGem;
                g.cells = cells;
                out.push_back(g);
            }
        }
    }
    return out;
}

// ---------------- 形状合并：run 的组合 ----------------
namespace {

// 并查集：节点是 run 的下标（不是格子）。横竖段最多共用一个格子，所以共用就连。
struct dsu {
    std::vector<int> parent;
    explicit dsu(int n) : parent(n) {
        for (int i = 0; i < n; i++) parent[i] = i;
    }
    int find(int x) {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    }
    void unite(int a, int b) {
        a = find(a);
        b = find(b);
        if (a != b) parent[a] = b;
    }
};

// 形状由「组里有几条段 + 交点落在端点还是中间」决定：
//   1 条  → 直线：0=三连 1=四连 2=五连及以上
//   2 条  → 横段和竖段相交：
//              两条都端点 = L(3)
//              一中间一端点 = T(4)
//              两条都中间 = 十字(5)
//   3 条以上 → 先归为复杂形状(6)；做「环」时从这里扩展。
int classify_shape(const std::vector<const run*>& rs) {
    if (rs.size() == 1) {
        int len = rs[0]->len;
        return len >= 5 ? 2 : (len == 4 ? 1 : 0);
    }
    if (rs.size() == 2) {
        const run* h = rs[0];
        const run* v = rs[1];
        if (h->dir == 1) {
            const run* t = h;
            h = v;
            v = t;
        }
        bool h_end = (v->col == h->col || v->col == h->col + h->len - 1);
        bool v_end = (h->row == v->row || h->row == v->row + v->len - 1);
        if (h_end && v_end) return 3;      // L
        if (!h_end && !v_end) return 5;    // 十字
        return 4;                           // T
    }
    return 6;                               // 复杂形状
}

}  // namespace

// 把 scan_runs() 的结果合并成组：共享格子的段用并查集连起来，
// 再按组的结构判形状。find_erase 和 UI 的事件都用它。
std::vector<groupe> board::scan_groups() const {
    std::vector<run> runs = scan_runs();
    int n = (int)runs.size();

    dsu d(n);
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            const run* h = &runs[i];
            const run* v = &runs[j];
            if (h->dir == v->dir) continue;   // 同向的段不可能共享格子
            if (h->dir == 1) {
                const run* t = h;
                h = v;
                v = t;
            }
            // 横段 h：行 h->row，列 [h->col, h->col+h->len)
            // 竖段 v：列 v->col，行 [v->row, v->row+v->len)
            bool hit = (v->col >= h->col && v->col < h->col + h->len) &&
                       (h->row >= v->row && h->row < v->row + v->len);
            if (hit) d.unite(i, j);
        }
    }

    std::vector<std::vector<int>> bucket(n);
    for (int i = 0; i < n; i++) bucket[d.find(i)].push_back(i);

    std::vector<groupe> out;
    for (int i = 0; i < n; i++) {
        if (bucket[i].empty()) continue;

        groupe g;
        g.color = runs[bucket[i][0]].color;
        std::vector<const run*> members;
        for (int idx : bucket[i]) {
            members.push_back(&runs[idx]);
            const run& r = runs[idx];
            for (int k = 0; k < r.len; k++) {
                int x = r.row + (r.dir == 1 ? k : 0);
                int y = r.col + (r.dir == 0 ? k : 0);
                bool dup = false;
                for (std::size_t t = 0; t < g.cells.size(); t++) {
                    if (g.cells[t].x == x && g.cells[t].y == y) {
                        dup = true;
                        break;
                    }
                }
                if (!dup) g.cells.push_back(eranode{r.color, x, y});
            }
        }
        g.shape = classify_shape(members);
        // L/T/十字：记住交点（横段的行、竖段的列），消除后在这里生成洪水宝石
        if (g.shape >= 3 && g.shape <= 5 && members.size() == 2) {
            const run* h = members[0];
            const run* v = members[1];
            if (h->dir == 1) {
                const run* t = h;
                h = v;
                v = t;
            }
            g.pivot_r = h->row;
            g.pivot_c = v->col;
        }
        out.push_back(g);
    }

    // 洪水组的检测规则不同（图连通），但产出同样是 groupe，下游不需要区分
    std::vector<groupe> flood = scan_flood();
    for (std::size_t i = 0; i < flood.size(); i++) out.push_back(flood[i]);
    return out;
}

// 只读：有没有可消的组。规则统一走 scan_groups，横竖直线 + 洪水连通都算。
bool board::has_match() const {
    return !scan_groups().empty();
}

// ---------------- 扫描 → 组入队 → 出队消除 ----------------
// 返回真正被消掉的格子数（0 表示没有三连）。
int board::find_erase() {
    E.clear();

    std::vector<groupe> groups = scan_groups();
    std::vector<std::pair<int,int>> spawns;   // L/T/十字 的交点，消完要放洪水宝石
    for (std::size_t i = 0; i < groups.size(); i++) {
        E.push(groups[i]);
        if (groups[i].shape >= 3 && groups[i].shape <= 5 && groups[i].pivot_r >= 0)
            spawns.push_back(std::make_pair(groups[i].pivot_r, groups[i].pivot_c));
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

    // 消除完再放：放在循环里会被同一次消除抹掉
    for (std::size_t i = 0; i < spawns.size(); i++)
        B[spawns[i].first][spawns[i].second] = kSpecialGem;

    return cnt;
}
