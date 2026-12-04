// 控制台版：字符棋盘 + 手输坐标交换。第 13 周接图形界面时，这一层整体替换，
// 核心逻辑一行都不用改。
#include <cstdio>

#include "board.h"

#ifdef _WIN32
#include <windows.h>
#endif

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);  // 中文不乱码，别删
#endif

    board b;
    std::printf("spring5 / 宝石消消乐 —— 字符版\n");
    std::printf("输入两个相邻格子：行 列 行 列（0~7），输入 q 退出\n");

    while (true) {
        std::printf("\n");
        b.show();
        std::printf("> ");

        int r1 = 0, c1 = 0, r2 = 0, c2 = 0;
        if (std::scanf("%d %d %d %d", &r1, &c1, &r2, &c2) != 4) {
            std::printf("退出。\n");
            break;
        }

        int rc = b.swap(r1, c1, r2, c2);
        if (rc == 1) {
            std::printf("这两格不相邻。\n");
            continue;
        }
        if (rc == 2) {
            std::printf("坐标越界，或选了同一格。\n");
            continue;
        }

        // 交换成功，看有没有三连
        int n = b.find_erase();
        if (n == 0) {
            b.swap(r1, c1, r2, c2);  // 没形成三连，撤回
            std::printf("没有形成三连，已撤回。\n");
        } else {
            std::printf("消掉 %d 格。\n", n);
            // drop() / refill() 写好之后，这里改成级联循环：
            //   while (b.find_erase() > 0) { b.drop(); b.refill(); }
        }
    }
    return 0;
}
