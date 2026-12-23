#include "board.h"
#include <random>
#include <cstdlib>
#include <cstdio>

// -------- 构造 & 随机源初始化 --------
board::board(int n)
    : size(n),
      B(n, std::vector<int>(n, 0)),
      gen_(std::random_device{}()) {
    formboard();
}

// -------- 随机辅助 --------
int board::rand_gem() {
    // 7 号洪水宝石和普通宝石一样随机出现
    std::uniform_int_distribution<int> dist(1, kSpecialGem);
    return dist(gen_);
}

// 开局生成专用：确保不会和左边两格 / 上面两格形成原生三连，
// 并且不会让 7 号宝石一放下去就连成 >=3 个（否则开局自带一个可消的洪水组）。
// （消除级联时 refill 不用这个——新宝石可能自然形成三连，属正常游戏体验）
int board::rand_safe(int row, int col) {
    while (true) {
        int t = rand_gem();
        if ((col >= 2 && B[row][col - 1] == t && B[row][col - 2] == t)
            || (row >= 2 && B[row - 1][col] == t && B[row - 2][col] == t)) {
            continue;   // 会形成直线三连，重摇
        }
        B[row][col] = t;   // 先落子，洪水检查需要看到它
        if (t == kSpecialGem && flood_block_size(row, col) >= kMatchLen) {
            continue;      // 7 号连通块 >=3，重摇
        }
        return t;
    }
}

// 以 (row,col) 为起点、只走 7 号宝石的 4 连通块大小（DFS + 栈）
int board::flood_block_size(int row, int col) const {
    std::vector<char> seen((std::size_t)size * size, 0);
    std::vector<int> stack;
    stack.push_back(row * size + col);
    seen[row * size + col] = 1;

    const int dr[4] = {-1, 1, 0, 0};
    const int dc[4] = {0, 0, -1, 1};
    int cnt = 0;
    while (!stack.empty()) {
        int cur = stack.back();
        stack.pop_back();
        int x = cur / size;
        int y = cur % size;
        ++cnt;
        for (int d = 0; d < 4; d++) {
            int nx = x + dr[d];
            int ny = y + dc[d];
            if (nx < 0 || nx >= size || ny < 0 || ny >= size) continue;
            int ni = nx * size + ny;
            if (seen[ni] || B[nx][ny] != kSpecialGem) continue;
            seen[ni] = 1;
            stack.push_back(ni);
        }
    }
    return cnt;
}

// -------- 开局生成 & 重置 --------
void board::formboard() {
    for (int i = 0; i < size; i++)
        for (int j = 0; j < size; j++)
            B[i][j] = rand_safe(i, j);
}

void board::reset() {
    formboard();
}

int board::swap(int a1, int b1, int a2, int b2){
    if (a1 < 0 || b1 < 0 || a1 >= size || b1 >= size
            || a2 < 0 || b2 < 0 || a2 >= size || b2 >= size
            || (a1 == a2 && b1 == b2)) {
        return 2; // 报错2
    }
    if (std::abs(a1 - a2) + std::abs(b1 - b2) != 1) {
        return 1;
    }
    int t = B[a1][b1];
    B[a1][b1] = B[a2][b2];
    B[a2][b2] = t;
    
    return 0;
}

// -------- 下落：消除后上方宝石往下掉填补 0 --------
// 算法：每列单独处理，双指针——写指针从下往上，读指针从下往上扫
// 读指针遇到非0的就写到写指针位置，最后写指针上面全置0
// 时间 O(N²)，空间 O(1)，没有多余拷贝
void board::drop() {
    for (int col = 0; col < size; col++) {
        int write = size - 1;  // 写指针：往当前列底部写
        for (int read = size - 1; read >= 0; read--) {//双指针
            if (B[read][col] != 0) {
                B[write][col] = B[read][col];
                if (read != write) B[read][col] = 0;  // 原位置0（非0位覆盖的不用置，下面会自动补）
                write--;
            }
        }
        // 写指针上方全部清零（万一上面还有残留0）
        for (int i = write; i >= 0; i--)
            B[i][col] = 0;
    }
}

// -------- 顶部填充：把 drop 后最上面的 0 用新宝石补上 --------
void board::refill() {
    for (int col = 0; col < size; col++) {
        for (int row = 0; row < size; row++) {
            if (B[row][col] == 0)
                B[row][col] = rand_gem();  // 这里用普通随机——允许新宝石自然形成三连（级联）
        }
    }
}

// -------- 死局检测：有没有哪一对相邻交换能形成三连 --------
// 做法：每个相邻对都试着换一下，用只读的 has_match() 判断，再换回来。
// 最多 8*7*2 = 112 次交换，每次 O(N²)，整体不到 1 万次比较，够快。
bool board::has_valid_move() {
    for (int i = 0; i < size; i++) {
        for (int j = 0; j < size; j++) {
            if (j + 1 < size) {
                swap(i, j, i, j + 1);
                bool ok = has_match();
                swap(i, j, i, j + 1);   // 换回来，棋盘保持不变
                if (ok) return true;
            }
            if (i + 1 < size) {
                swap(i, j, i + 1, j);
                bool ok = has_match();
                swap(i, j, i + 1, j);
                if (ok) return true;
            }
        }
    }
    return false;
}

// -------- 序列化：测试摆盘 / 存档 / 复现 --------
std::string board::to_string() const {
    std::string s;
    s.reserve((std::size_t)size * (size + 1));
    for (int i = 0; i < size; i++) {
        for (int j = 0; j < size; j++) s.push_back((char)('0' + B[i][j]));
        s.push_back('\n');
    }
    return s;
}

bool board::from_string(const std::string& s) {
    // 先校验再写：校验失败时棋盘保持原样，不会出现"改了一半"的状态。
    std::vector<int> vals;
    vals.reserve((std::size_t)size * size);
    for (char ch : s) {
        if (ch == '\n' || ch == '\r' || ch == ' ' || ch == '\t') continue;
        if (ch < '0' || ch > (char)('0' + kSpecialGem)) return false;
        if ((int)vals.size() >= size * size) return false;   // 字符多了
        vals.push_back(ch - '0');
    }
    if ((int)vals.size() != size * size) return false;       // 字符少了

    for (int i = 0; i < size; i++)
        for (int j = 0; j < size; j++)
            B[i][j] = vals[(std::size_t)(i * size + j)];
    return true;
}
