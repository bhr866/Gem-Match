// src/ui/main.cpp
// Win32 GDI demo + 交互动画。
// 鼠标点两格交换，播放「交换滑动 → 消除缩小 → 下落 → 填充 → 级联」动画。
// 无第三方依赖；之后可整体替换成 raylib，核心接口不变。
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "game.h"
#include "events.h"

namespace {

constexpr int CELL = 64;      // 每格像素
constexpr int MARGIN = 16;    // 棋盘边距
constexpr int HUD_H = 60;     // 顶部信息条高度
constexpr UINT_PTR TIMER_ID = 1;
constexpr double FRAME_S = 0.016;   // 定时器周期，约 60fps

// 6 种宝石 RGB 颜色（红/橙/黄/绿/蓝/紫）+ 7=洪水宝石（银白）
COLORREF gem_color(int v) {
    static const COLORREF kMap[8] = {
        RGB(0x40, 0x40, 0x44),  // 0 空位
        RGB(0xA0, 0x28, 0x28),  // 1 深红
        RGB(0xE6, 0x78, 0x1E),  // 2 橙
        RGB(0xD8, 0xB0, 0x28),  // 3 土黄
        RGB(0x3C, 0xA0, 0x5A),  // 4 青绿
        RGB(0x28, 0x78, 0xDC),  // 5 天蓝
        RGB(0x8C, 0x50, 0xC8),  // 6 暗紫
        RGB(0xF0, 0xF0, 0xF5),  // 7 洪水宝石（银白）
    };
    if (v < 0 || v > 7) v = 0;
    return kMap[v];
}

void fill_rect(HDC hdc, int x0, int y0, int x1, int y1, COLORREF color) {
    HBRUSH br = CreateSolidBrush(color);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, GetStockObject(NULL_PEN));
    Rectangle(hdc, x0, y0, x1, y1);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
}

// 按像素中心画宝石。scale 缩放，alpha 淡出（0~1，向格子底色插值）。
void draw_gem_px(HDC hdc, int cx, int cy, int color, double scale, double alpha) {
    if (color == 0) return;
    int rad = (int)((CELL / 2.0 - 8.0) * scale);
    if (rad <= 0) return;
    COLORREF col = gem_color(color);
    if (alpha < 1.0) {
        int rr = GetRValue(col), gg = GetGValue(col), bb = GetBValue(col);
        rr = (int)(rr * alpha + 0x2A * (1.0 - alpha));
        gg = (int)(gg * alpha + 0x2A * (1.0 - alpha));
        bb = (int)(bb * alpha + 0x2A * (1.0 - alpha));
        col = RGB(rr, gg, bb);
    }
    HBRUSH br = CreateSolidBrush(col);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(0x20, 0x20, 0x24));
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    Ellipse(hdc, cx - rad, cy - rad, cx + rad, cy + rad);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

void cell_center(int r, int c, int& cx, int& cy) {
    cx = MARGIN + c * CELL + CELL / 2;
    cy = HUD_H + MARGIN + r * CELL + CELL / 2;
}

void draw_gem(HDC hdc, int r, int c, int color) {
    int cx, cy;
    cell_center(r, c, cx, cy);
    draw_gem_px(hdc, cx, cy, color, 1.0, 1.0);
}

void draw_cell_bg(HDC hdc, int r, int c) {
    int x = MARGIN + c * CELL;
    int y = HUD_H + MARGIN + r * CELL;
    fill_rect(hdc, x + 2, y + 2, x + CELL - 2, y + CELL - 2, RGB(0x2A, 0x2A, 0x32));
}

void draw_sel(HDC hdc, int r, int c) {
    int x = MARGIN + c * CELL;
    int y = HUD_H + MARGIN + r * CELL;
    HPEN hp = CreatePen(PS_SOLID, 3, RGB(0xFF, 0xD0, 0x40));
    HGDIOBJ op = SelectObject(hdc, hp);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, x + 3, y + 3, x + CELL - 3, y + CELL - 3);
    SelectObject(hdc, op);
    SelectObject(hdc, ob);
    DeleteObject(hp);
}

// ===== UI 状态 =====
struct Ui {
    game* g = nullptr;
    int sel_r = -1, sel_c = -1;
    bool animating = false;
    std::vector<Stage> stages;                 // 待播放的动画阶段
    size_t cur = 0;                            // 当前阶段下标
    double t = 0.0;                            // 当前阶段进度 0~1
    std::vector<std::vector<int>> from;        // 当前阶段起始棋盘
    std::vector<std::vector<int>> display;     // 静态显示棋盘（不动画时）
};
Ui ui;

std::vector<std::vector<int>> snap(const board& b) {
    int n = b.get_size();
    std::vector<std::vector<int>> g(n, std::vector<int>(n, 0));
    for (int r = 0; r < n; r++)
        for (int c = 0; c < n; c++)
            g[r][c] = b.gem_at(r, c);
    return g;
}

double stage_duration(Stage::Type type) {
    switch (type) {
        case Stage::SWAP:   return 0.15;
        case Stage::ERASE:  return 0.22;
        case Stage::DROP:   return 0.28;
        case Stage::REFILL: return 0.28;
        default:            return 0.20;
    }
}

struct Drop { int col, from_r, to_r; };

// 下落配对：每列从下往上，第 k 个非空宝石 from -> to。
std::vector<Drop> compute_drops(const std::vector<std::vector<int>>& from,
                                const std::vector<std::vector<int>>& to) {
    std::vector<Drop> drops;
    int n = (int)from.size();
    for (int col = 0; col < n; col++) {
        std::vector<int> fr, tr;
        for (int r = n - 1; r >= 0; r--) if (from[r][col] != 0) fr.push_back(r);
        for (int r = n - 1; r >= 0; r--) if (to[r][col] != 0) tr.push_back(r);
        for (size_t k = 0; k < fr.size() && k < tr.size(); k++)
            drops.push_back({col, fr[k], tr[k]});
    }
    return drops;
}

// ===== 渲染 =====
void render(HDC hdc) {
    int n = (int)ui.display.size();
    int width = n * CELL + 2 * MARGIN;
    int height = HUD_H + n * CELL + 2 * MARGIN;
    fill_rect(hdc, 0, 0, width, height, RGB(0x18, 0x18, 0x1E));

    // HUD
    char buf[160];
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0xE8, 0xE8, 0xE8));
    int len = sprintf(buf, "Lv.%d  Score: %u", ui.g->get_level(), ui.g->get_score());
    unsigned target = ui.g->get_target_score();
    int ml = ui.g->get_move_limit();
    int ul = ui.g->get_undo_limit();
    if (target > 0) len += sprintf(buf + len, "/%u", target);
    len += sprintf(buf + len, "  Moves: %u", ui.g->get_moves());
    if (ml > 0) len += sprintf(buf + len, "/%d", ml);
    if (ul < 0) len += sprintf(buf + len, "  Undo: inf");
    else len += sprintf(buf + len, "  Undo: %d", ui.g->get_undo_left());
    len += sprintf(buf + len, "  MaxCombo: x%u", ui.g->get_max_combo());
    TextOutA(hdc, MARGIN, 14, buf, len);

    const char* msg = nullptr;
    if (ui.g->is_won()) {
        msg = "LEVEL CLEAR - press N for next level";
    } else if (ui.g->is_over()) {
        msg = (ui.g->get_over_reason() == 2) ? "OUT OF MOVES - press R to restart"
                                             : "GAME OVER - press R to restart";
    } else if (ui.g->is_dead()) {
        msg = "No moves left - press R to restart";
    }
    if (msg) {
        SetTextColor(hdc, RGB(0xFF, 0x64, 0x64));
        TextOutA(hdc, MARGIN, 34, msg, (int)strlen(msg));
    }

    if (!ui.animating) {
        for (int r = 0; r < n; r++)
            for (int c = 0; c < n; c++) {
                draw_cell_bg(hdc, r, c);
                draw_gem(hdc, r, c, ui.display[r][c]);
            }
        if (ui.sel_r >= 0) draw_sel(hdc, ui.sel_r, ui.sel_c);
        return;
    }

    const Stage& s = ui.stages[ui.cur];
    double t = ui.t;

    if (s.type == Stage::SWAP) {
        for (int r = 0; r < n; r++)
            for (int c = 0; c < n; c++) {
                bool end = (r == s.r1 && c == s.c1) || (r == s.r2 && c == s.c2);
                draw_cell_bg(hdc, r, c);
                if (!end) draw_gem(hdc, r, c, ui.from[r][c]);
            }
        int ax, ay, bx, by;
        cell_center(s.r1, s.c1, ax, ay);
        cell_center(s.r2, s.c2, bx, by);
        double dx = (bx - ax) * t, dy = (by - ay) * t;
        draw_gem_px(hdc, ax + (int)dx, ay + (int)dy, ui.from[s.r1][s.c1], 1.0, 1.0);
        draw_gem_px(hdc, bx - (int)dx, by - (int)dy, ui.from[s.r2][s.c2], 1.0, 1.0);
    }
    else if (s.type == Stage::ERASE) {
        for (int r = 0; r < n; r++)
            for (int c = 0; c < n; c++) {
                draw_cell_bg(hdc, r, c);
                bool erased = false;
                for (const eranode& e : s.cells)
                    if (e.x == r && e.y == c) { erased = true; break; }
                if (erased) {
                    int cx, cy;
                    cell_center(r, c, cx, cy);
                    draw_gem_px(hdc, cx, cy, ui.from[r][c], 1.0 - t, 1.0 - t);
                } else {
                    draw_gem(hdc, r, c, ui.from[r][c]);
                }
            }
    }
    else if (s.type == Stage::DROP) {
        std::vector<Drop> drops = compute_drops(ui.from, s.grid);
        for (int r = 0; r < n; r++)
            for (int c = 0; c < n; c++)
                draw_cell_bg(hdc, r, c);
        for (const Drop& d : drops) {
            double cur_r = d.from_r + (d.to_r - d.from_r) * t;
            int cx = MARGIN + d.col * CELL + CELL / 2;
            int cy = HUD_H + MARGIN + (int)(cur_r * CELL + CELL / 2);
            draw_gem_px(hdc, cx, cy, ui.from[d.from_r][d.col], 1.0, 1.0);
        }
    }
    else {  // REFILL
        for (int r = 0; r < n; r++)
            for (int c = 0; c < n; c++) {
                draw_cell_bg(hdc, r, c);
                if (ui.from[r][c] != 0) draw_gem(hdc, r, c, ui.from[r][c]);
            }
        for (int c = 0; c < n; c++) {
            int top_empty = 0;
            while (top_empty < n && ui.from[top_empty][c] == 0) top_empty++;
            for (int r = 0; r < n; r++) {
                if (s.grid[r][c] != 0 && ui.from[r][c] == 0) {
                    double from_r = (double)(r - top_empty);
                    double cur_r = from_r + (r - from_r) * t;
                    int cx = MARGIN + c * CELL + CELL / 2;
                    int cy = HUD_H + MARGIN + (int)(cur_r * CELL + CELL / 2);
                    draw_gem_px(hdc, cx, cy, s.grid[r][c], 1.0, 1.0);
                }
            }
        }
    }
}

// ===== 动画推进（每帧调用）=====
void advance_anim() {
    if (!ui.animating) return;
    ui.t += FRAME_S / stage_duration(ui.stages[ui.cur].type);
    if (ui.t >= 1.0) {
        ui.t = 0.0;
        ui.from = ui.stages[ui.cur].grid;
        ui.cur++;
        if (ui.cur >= ui.stages.size()) {
            ui.animating = false;
            ui.display = ui.from;
        }
    }
}

// ===== 导出 BMP（--dump 用）=====
void dump_bmp(const char* path) {
    int n = (int)ui.display.size();
    int w = n * CELL + 2 * MARGIN;
    int h = HUD_H + n * CELL + 2 * MARGIN;
    HDC screen = GetDC(NULL);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);
    render(mem);

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    std::vector<unsigned char> px((size_t)w * h * 4);
    GetDIBits(mem, bmp, 0, h, px.data(), &bmi, DIB_RGB_COLORS);

    BITMAPFILEHEADER fh = {};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + (DWORD)px.size();

    FILE* fp = fopen(path, "wb");
    if (fp) {
        fwrite(&fh, 1, sizeof(fh), fp);
        fwrite(&bmi.bmiHeader, 1, sizeof(bmi.bmiHeader), fp);
        fwrite(px.data(), 1, px.size(), fp);
        fclose(fp);
    }

    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(NULL, screen);
}

// ===== 自检：找第一个有效交换，打印动画事件序列 =====
void selftest() {
    game g;
    board* b = g.get_board();
    int n = b->get_size();
    for (int r = 0; r < n; r++)
        for (int c = 0; c < n; c++)
            for (int dr = -1; dr <= 1; dr++)
                for (int dc = -1; dc <= 1; dc++) {
                    if (abs(dr) + abs(dc) != 1) continue;
                    int r2 = r + dr, c2 = c + dc;
                    if (r2 < 0 || r2 >= n || c2 < 0 || c2 >= n) continue;
                    MoveResult res = g.try_swap_with_events(r, c, r2, c2);
                    if (!res.valid) continue;
                    printf("valid swap (%d,%d)<->(%d,%d)\n", r, c, r2, c2);
                    printf("combo=%u score_delta=%u stages=%zu\n",
                           res.combo, res.score_delta, res.stages.size());
                    const char* names[] = {"SWAP", "ERASE", "DROP", "REFILL"};
                    for (size_t i = 0; i < res.stages.size(); i++) {
                        const Stage& s = res.stages[i];
                        printf("  stage %zu: %s cells=%zu\n",
                               i, names[s.type], s.cells.size());
                    }
                    return;
                }
    printf("no valid move found\n");
}

// ===== 窗口过程 =====
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;  // 跳过背景擦除，避免闪白（WM_PAINT 会整幅重画）
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT cr;
            GetClientRect(hwnd, &cr);
            int w = cr.right, h = cr.bottom;
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HBITMAP old = (HBITMAP)SelectObject(mem, bmp);
            render(mem);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wp == TIMER_ID) {
                static ULONGLONG last = GetTickCount64();
                ULONGLONG now = GetTickCount64();
                ui.g->advance_time((unsigned)(now - last));   // 按真实时间扣分
                last = now;
                advance_anim();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            if (ui.animating) return 0;
            if (ui.g->is_over() || ui.g->is_won()) return 0;
            int n = (int)ui.display.size();
            int mx = LOWORD(lp), my = HIWORD(lp);
            int c = (mx - MARGIN) / CELL;
            int r = (my - HUD_H - MARGIN) / CELL;
            if (r < 0 || r >= n || c < 0 || c >= n) return 0;
            if (ui.sel_r == -1) {
                ui.sel_r = r;
                ui.sel_c = c;
            } else {
                ui.from = snap(*ui.g->get_board());
                MoveResult res = ui.g->try_swap_with_events(ui.sel_r, ui.sel_c, r, c);
                ui.sel_r = ui.sel_c = -1;
                // 无效交换现在也会返回「换过去 + 换回来」两段 SWAP 事件，
                // 所以这里不再用 res.valid 判断，只要 stages 非空就播。
                if (!res.stages.empty()) {
                    ui.stages = res.stages;
                    ui.cur = 0;
                    ui.t = 0.0;
                    ui.animating = true;
                }
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                DestroyWindow(hwnd);
            } else if (wp == 'R') {
                // 重开本关
                ui.g->load_level(ui.g->get_level());
                ui.display = snap(*ui.g->get_board());
                ui.sel_r = ui.sel_c = -1;
                ui.animating = false;
                ui.stages.clear();
                ui.cur = 0;
                ui.t = 0.0;
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (wp == 'Z') {
                // 撤销（动画中不响应）
                if (!ui.animating && ui.g->undo()) {
                    ui.display = snap(*ui.g->get_board());
                    ui.sel_r = ui.sel_c = -1;
                    ui.animating = false;
                    ui.stages.clear();
                    ui.cur = 0;
                    ui.t = 0.0;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else if (wp == 'N') {
                // 过关后进入下一关
                if (ui.g->next_level()) {
                    ui.display = snap(*ui.g->get_board());
                    ui.sel_r = ui.sel_c = -1;
                    ui.animating = false;
                    ui.stages.clear();
                    ui.cur = 0;
                    ui.t = 0.0;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, TIMER_ID);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

}  // namespace

int main(int argc, char** argv) {
    ui.g = new game();
    ui.display = snap(*ui.g->get_board());
    int n = (int)ui.display.size();

    if (argc >= 2 && std::strcmp(argv[1], "--selftest") == 0) {
        selftest();
        delete ui.g;
        return 0;
    }
    if (argc >= 3 && std::strcmp(argv[1], "--dump") == 0) {
        dump_bmp(argv[2]);
        delete ui.g;
        return 0;
    }

    int win_w = n * CELL + 2 * MARGIN;
    int win_h = HUD_H + n * CELL + 2 * MARGIN;

    HINSTANCE hinst = GetModuleHandle(NULL);
    WNDCLASSA wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hinst;
    wc.lpszClassName = "Spring5UIWnd";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassA(&wc);

    RECT rc = {0, 0, win_w, win_h};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowA(
        "Spring5UIWnd", "spring5 - Gem Match (GDI demo)",
        WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        NULL, NULL, hinst, NULL);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    SetTimer(hwnd, TIMER_ID, 16, NULL);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    delete ui.g;
    return 0;
}
