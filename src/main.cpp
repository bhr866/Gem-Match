// 控制台版：字符棋盘 + 手输坐标交换。第 13 周接图形界面时，这一层整体替换，
// 核心逻辑一行都不用改。
#include "game.h"
#include "console_render.h"
#include <cstdio>
//E:\1\C\spring5\build\debug\spring5.exe
#ifdef _WIN32
#include <windows.h>
#endif

void cleanup() {
    set_text_colour(0);
    set_cursor_display(1);     // 恢复系统光标可见
    clear_screen();            // 清屏
}

int main() {
    std::setvbuf(stdout, nullptr, _IOFBF, 0);
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);  // 中文不乱码，别删
#endif
    setup_console_input();  // 关闭行缓冲+回显，方向键/空格等立即直达程序

    atexit(cleanup);
    init();
    get_main_game()->run();
    return 0;
}