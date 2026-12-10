#ifndef CONSOLE_RENDER_H
#define CONSOLE_RENDER_H

// ---------- 渲染 ----------
void set_cursor_display(int displayable);
void set_cursor_pos(int row, int col); // start from 1
void clear_screen();
void set_text_colour();
void flush();

// ---------- 输入 ----------
// 抽象按键码，屏蔽平台差异。核心逻辑只看这些常量。
// Windows 下 poll_key 内部映射 _getch() 原始码。
enum KeyCode {
    KEY_NONE = -1,
    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_SPACE,
    KEY_ENTER,
    KEY_ESC,
    KEY_Q
};

// 非阻塞读取按键：有按键返回 KeyCode，没按键返回 KEY_NONE。
// 内部处理了 Windows 方向键的 _getch 双码（先 0xE0 再实际码）。
// 调用前需先调用 setup_console_input() 关闭行缓冲和回显。
KeyCode poll_key();

// 配置控制台为「无缓冲输入 + 关闭回显」，必须在使用 poll_key 之前调用。
// Windows 下等价于：关闭 ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT，保留 ENABLE_KEYBOARD。
void setup_console_input();

#endif