#include "console_render.h"
#include "board.h"
#include <cstdio>

#ifdef _WIN32
#include <conio.h>
#include <windows.h>
#endif

// ============================================================
// 渲染层（保持原样）
// ============================================================
// DECTCEM：
//   \033[?25h = h = show   （显示系统光标）
//   \033[?25l = l = hide  （隐藏系统光标）
void set_cursor_display(int displayable) {
    if (displayable) {
        std::printf("\033[?25h");   // 显示
    } else {
        std::printf("\033[?25l");   // 隐藏
    }
}

void clear_screen() {
    std::printf("\033[2J\033[H");
}

void set_cursor_pos(int row, int col) { // start from 1，正好匹配 VT 序列约定
    std::printf("\033[%d;%dH", row, col);
}

// ============================================================
// 颜色映射：6 种宝石 → 6 种可辨识、不刺眼的 256 色
// 选色原则：
//   1. 六种色相差异明显（红/橙/黄/绿/蓝/紫均匀分布在色轮上）
//   2. 饱和度中等、亮度中等（避开荧光亮白和极暗），长时间盯着不累
//   3. 黑底高对比、白底也能看清
//   4. 集中维护一处，改配色只动这里
// ============================================================
//   gem 1  深红  160  （Medium Red）—— 红系中偏暗，不荧光
//   gem 2  橙黄  208  （Orange-Red）—— 暖调橙，和红/黄都拉开距离
//   gem 3  土黄  228  （Dark Goldenrod）—— 暗金色，代替刺眼的明黄
//   gem 4  青绿  78   （Dark Sea Green）—— 青绿色，比正绿柔和
//   gem 5  天蓝  39   （Deep Sky Blue）—— 天蓝不深蓝，和青绿不撞
//   gem 6  暗紫  135  （Medium Purple）—— 柔和紫色，和蓝/红都拉开
//   gem 0  灰    240  （Dark Gray）—— 空位用灰色显示数字或空格
void set_text_colour(int gem) {
    static const int kGemColour[] = { 0, 160, 208, 228, 78, 39, 135, 231 };
    //                                  ↑   ↑    ↑    ↑   ↑   ↑    ↑    ↑
    //                                  0  gem1 gem2 gem3 gem4 gem5 gem6 gem7(洪水)

    int colour;
    if (gem < 0 || gem > 7) {
        colour = 0;  // 越界 → 重置默认色
    } else if (gem == 0) {
        colour = 0;  // gem=0 也重置
    } else {
        colour = kGemColour[gem];
    }

    if (colour == 0) {
        // \033[0m = 重置所有属性（颜色、粗体等），回到控制台默认前景色
        std::printf("\033[0m");
    } else {
        // \033[38;5;Nm = 256 色前景 设置
        std::printf("\033[38;5;%dm", colour);
    }
}

void flush() {
    std::fflush(stdout);
}

// ============================================================
// 棋盘绘制
// 原来在 board::show()，搬到渲染层：数据层不该知道"颜色"和"转义序列"。
// board 只留 gem_at()/get_size() 这种只读接口，将来 GUI 直接照着画方块。
// ============================================================
void draw_board(const board& b) {
    int n = b.get_size();
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            // 每个格子独立上色：设置颜色 → 打印 → 立刻重置
            // 为什么立刻重置？防止颜色"泄漏"到空格或 \n
            int v = b.gem_at(i, j);
            set_text_colour(v);
            if (v == 0) std::printf(". ");   // 空位用点代替 0，更清晰
            else        std::printf("%d ", v);
        }
        set_text_colour(0);   // 行尾也重置一次
        std::printf("\n");
    }
    set_text_colour(0);       // 最后一行也要重置
}

// ============================================================
// 输入层
// ============================================================

void setup_console_input() {
    set_cursor_display(0);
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
        case 'r':
        case 'R':  return KEY_R;
        case 'z':
        case 'Z':  return KEY_Z;
        case 'n':
        case 'N':  return KEY_N;
    }
#endif
    return KEY_NONE;
}