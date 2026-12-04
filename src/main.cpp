// 控制台版入口。核心逻辑先用它验证，第 13 周再接图形界面。
// 下面 SetConsoleOutputCP 那一行是中文不乱码的关键，别删。
#include <cstdio>

#include "board.h"

#ifdef _WIN32
#include <windows.h>
#endif

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    std::printf("spring5 / 宝石消消乐 —— 骨架就绪\n");
    std::printf("  core    : src/core/*.cpp 自动编进静态库 core\n");
    std::printf("  console : 本文件，字符版入口\n");
    std::printf("  tests   : tests/*.cpp，用 ctest 运行\n");
    std::printf("\n下一步：在 include/ 与 src/core/ 里写棋盘，然后把这里换成一个循环——\n");
    std::printf("打印棋盘 -> 读两个坐标 -> 调 controller -> 重画。\n");
    return 0;
}
