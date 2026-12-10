#include "console_render.h"
#include <cstdio>

#ifdef _WIN32
#include <conio.h>
#include <windows.h>
#endif

// ============================================================
// 渲染层（保持原样）
// ============================================================
void set_cursor_display(int displayable) {
    if(displayable) {
        std::printf("\033[?25l");
    } else {
        std::printf("\033[?25h");
    }
}

void clear_screen() {
    std::printf("\033[2J\033[H");
}

void set_cursor_pos(int row, int col) { // start from 1，正好匹配 VT 序列约定
    std::printf("\033[%d;%dH", row, col);
}

void flush() {
    std::fflush(stdout);
}

// ============================================================
// 输入层
// ============================================================

void setup_console_input() {
#ifdef _WIN32
    // Windows 默认是"行输入模式"——按键缓冲到按回车才送出，而且会回显到屏幕上。
    // 必须关掉这两个开关，否则 _getch() 要么读不到，要么方向键被打印成乱码。
    // Windows API 没有 ENABLE_KEYBOARD 这个 flag，关掉下面两个就够了。
    DWORD mode = 0;
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (hIn != INVALID_HANDLE_VALUE && GetConsoleMode(hIn, &mode)) {
        mode &= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
        SetConsoleMode(hIn, mode);
    }
#endif
}

KeyCode poll_key() {
#ifdef _WIN32
    if (!_kbhit()) return KEY_NONE;

    int ch = _getch();

    // 方向键会先发一个 0xE0（扩展码标记）或 0x00，再发实际码。
    // 这里读到标记码后再读一次拿到方向。
    if (ch == 0xE0 || ch == 0x00) {
        int dir = _getch();
        switch (dir) {
            case 0x48: return KEY_UP;     // ↑
            case 0x50: return KEY_DOWN;   // ↓
            case 0x4B: return KEY_LEFT;  // ←
            case 0x4D: return KEY_RIGHT; // →
        }
    }

    switch (ch) {
        case ' ':  return KEY_SPACE;
        case '\r': return KEY_ENTER;
        case 0x1B: return KEY_ESC;
        case 'q':
        case 'Q':  return KEY_Q;
    }
#endif
    return KEY_NONE;
}