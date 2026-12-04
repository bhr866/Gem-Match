// 最小测试壳：不引入任何第三方框架，一个 main + 两个断言宏就够了。
// 加用例：新建 tests/test_xxx.cpp，把 CHECK/CHECK_EQ 拷过去，在 main() 里调用它的函数。
#include <cstdio>

#include "board.h"

namespace {

int g_failed = 0;

void report(const char* file, int line, const char* expr) {
    std::printf("  FAIL  %s:%d  %s\n", file, line, expr);
    ++g_failed;
}

}  // namespace

#define CHECK(cond) \
    do { if (!(cond)) report(__FILE__, __LINE__, #cond); } while (false)

#define CHECK_EQ(a, b) \
    do { if (!((a) == (b))) report(__FILE__, __LINE__, #a " == " #b); } while (false)

// ---- 占位用例：src/core 有实现后换成真正的棋盘/匹配测试 ----
static void test_smoke() {
    CHECK_EQ(8 * 8, 64);  // 删掉这行，换成棋盘尺寸、相邻判定、交叉匹配等用例
}

int main() {
    std::printf("== core_tests ==\n");
    test_smoke();

    if (g_failed == 0) {
        std::printf("ALL PASSED\n");
        return 0;
    }
    std::printf("%d 项检查失败\n", g_failed);
    return 1;
}
