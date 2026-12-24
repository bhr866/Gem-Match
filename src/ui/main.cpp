// src/ui/main.cpp
// 海风宝石消消乐 · 界面层
// 纯 Win32 GDI 绘制，无第三方依赖；规则/计分/级联全部走 game 的 try_swap_with_events。
// 只负责：画得好看、动画顺滑、按钮能用。
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include <gdiplus.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <unordered_map>

#include "game.h"
#include "events.h"

namespace {

// ===================== 布局常量 =====================
constexpr int kCell   = 64;    // 单格边长
constexpr int kPadX   = 34;    // 左右留白
constexpr int kHudH   = 104;   // 顶部信息区高度
constexpr int kFootH  = 96;    // 底部按钮区高度
constexpr int kMenuW  = 720;   // 主菜单客户区宽
constexpr int kMenuH  = 780;   // 主菜单客户区高
constexpr int kGameW  = 660;   // 游戏客户区宽
constexpr int kGameH  = 800;   // 游戏客户区高
constexpr UINT_PTR kTimerId = 1;
UINT g_frameMs = 16;            // 动画帧间隔：启动时按显示器刷新率自动设置（60Hz→16ms≈62fps）
constexpr UINT kIdleMs = 100;   // 静止时的低频定时器（只用来检测每秒扣分）

// 系统显示缩放（如 200% 时为 2.0）。程序按逻辑坐标布局，
// 输出到屏幕时整体乘上该比例，避免被 Windows 位图拉伸导致发虚。
double g_scale = 1.0;
int sx(int v) { return (int)(v * g_scale + 0.5); }

void enableHighDpi() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    bool ok = false;
    if (user32 != nullptr) {
        // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = (HANDLE)-4
        FARPROC pCtx = GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        if (pCtx != nullptr) {
            typedef BOOL(WINAPI * SetCtxFn)(HANDLE);
            SetCtxFn fn = nullptr;
            std::memcpy(&fn, &pCtx, sizeof(fn));
            if (fn != nullptr && fn((HANDLE)-4)) ok = true;
        }
        if (!ok) {
            FARPROC pOld = GetProcAddress(user32, "SetProcessDPIAware");
            if (pOld != nullptr) {
                typedef BOOL(WINAPI * SetDpiFn)(void);
                SetDpiFn fn2 = nullptr;
                std::memcpy(&fn2, &pOld, sizeof(fn2));
                if (fn2 != nullptr) fn2();
            }
        }
    }
    HDC scr = GetDC(nullptr);
    if (scr != nullptr) {
        int dpi = GetDeviceCaps(scr, LOGPIXELSX);
        g_scale = dpi > 0 ? (double)dpi / 96.0 : 1.0;
        if (g_scale < 1.0) g_scale = 1.0;
        ReleaseDC(nullptr, scr);
    }
}

// 按显示器当前刷新率决定动画帧间隔：60Hz→16ms、120Hz→8ms、144Hz→6ms、240Hz→4ms。
// 渲染再快，屏幕每秒也只能显示刷新率那么多张，所以跟着刷新率走最合适。
// 注意：必须在 enableHighDpi() 之后调用，并且依赖 timeBeginPeriod(1) 的 1ms 定时精度。
void detectFrameInterval() {
    DEVMODEA dm;
    std::memset(&dm, 0, sizeof(dm));
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &dm) &&
        dm.dmDisplayFrequency > 1) {
        int ms = (int)(1000.0 / (double)dm.dmDisplayFrequency);
        if (ms < 4) ms = 4;    // 再高意义不大，封顶约 250 FPS
        if (ms > 16) ms = 16;  // 至少 60 FPS
        g_frameMs = (UINT)ms;
    }
}

// ===================== 基础类型 =====================
struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool has(int px, int py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

enum class AppState { Menu, Game };

struct Gull {
    double x = 0, y = 0, vx = 0, vy = 0;
    double phase = 0;
    double scale = 1;
};

struct FloatText {
    double x = 0, y = 0;
    std::string text;
    double life = 0;
    double maxLife = 1;
    COLORREF color = RGB(255, 255, 255);
    int size = 22;
};

struct BannerText {
    std::string title;
    std::string sub;
    COLORREF color = RGB(0xFF, 0xE2, 0x96);
    double life = 0.0;
    double maxLife = 1.25;
};

// 消除瞬间的宝石碎片 / 星芒粒子
struct Particle {
    double x = 0, y = 0;
    double vx = 0, vy = 0;
    double life = 0, maxLife = 1;
    double size = 4;
    COLORREF color = RGB(255, 255, 255);
    bool star = false;
};

// 消除格子向外扩散的柔和光环
struct ShockRing {
    double x = 0, y = 0;
    double life = 0, maxLife = 0.3;
    double r0 = 8, r1 = 34;
    COLORREF color = RGB(255, 255, 255);
};

// 关卡/难度数据统一来自 core：game::get_level_count() / get_level_cfg(lv) / load_level(lv)

// ===================== 配色 =====================
// 天空（清澈分层，不做大范围柔光）
const COLORREF kSkyTop   = RGB(0x5E, 0xAC, 0xD8);
const COLORREF kSkyDown  = RGB(0xC9, 0xE8, 0xF5);
// 海（远深近浅，三段）
const COLORREF kSeaTop   = RGB(0x2E, 0x86, 0xAC);
const COLORREF kSeaMid   = RGB(0x46, 0xA6, 0xBE);
const COLORREF kSeaDown  = RGB(0x7F, 0xCB, 0xCE);
// 沙滩
const COLORREF kSandTop  = RGB(0xEA, 0xD9, 0xB4);
const COLORREF kSandDown = RGB(0xF8, 0xEF, 0xDB);
// 纸卡
const COLORREF kCard     = RGB(0xFF, 0xFF, 0xFF);
const COLORREF kCardEdge = RGB(0xBF, 0xD6, 0xDD);
// 文字
const COLORREF kInkDeep  = RGB(0x0C, 0x40, 0x58);
const COLORREF kInk      = RGB(0x22, 0x5C, 0x74);
const COLORREF kInkSoft  = RGB(0x5B, 0x82, 0x8F);
const COLORREF kCoral    = RGB(0xE4, 0x6A, 0x4C);
const COLORREF kMint     = RGB(0x2E, 0x9B, 0x7C);
const COLORREF kSky      = RGB(0x3D, 0x8F, 0xC4);
const COLORREF kSun      = RGB(0xFF, 0xE0, 0x94);

// 按钮专用色（实心块，白字，远看清楚）
const COLORREF kBtnUndo    = RGB(0x34, 0x86, 0xBE);
const COLORREF kBtnRestart = RGB(0x2E, 0x96, 0x79);
const COLORREF kBtnHint    = RGB(0xD5, 0x84, 0x28);
const COLORREF kBtnMenu    = RGB(0x44, 0x62, 0x7C);

// 宝石：base 主体 / dark 暗面 / light 亮面（刻面用）
struct GemStyle { COLORREF base, dark, light; };

const GemStyle kGems[8] = {
    { RGB(0xC6, 0xD4, 0xD6), RGB(0xAC, 0xBC, 0xBE), RGB(0xE4, 0xEE, 0xEF) }, // 0 占位
    { RGB(0xC2, 0x3F, 0x3A), RGB(0x80, 0x1E, 0x1C), RGB(0xF2, 0x9C, 0x92) }, // 1 石榴红
    { RGB(0xD9, 0x82, 0x24), RGB(0x93, 0x4C, 0x0A), RGB(0xF7, 0xC3, 0x7E) }, // 2 琥珀橙
    { RGB(0xD4, 0xAF, 0x26), RGB(0x8D, 0x6C, 0x0A), RGB(0xF8, 0xE6, 0x8E) }, // 3 黄玉
    { RGB(0x25, 0x96, 0x5E), RGB(0x0C, 0x5E, 0x38), RGB(0x80, 0xD8, 0xA8) }, // 4 祖母绿
    { RGB(0x27, 0x69, 0xBF), RGB(0x10, 0x3F, 0x80), RGB(0x8A, 0xBC, 0xEE) }, // 5 蓝宝石
    { RGB(0x7A, 0x4C, 0xC0), RGB(0x49, 0x27, 0x82), RGB(0xBE, 0xA2, 0xEE) }, // 6 紫水晶
    { RGB(0x2B, 0x30, 0x3A), RGB(0x0E, 0x11, 0x16), RGB(0x76, 0x88, 0x9C) }  // 7 恶鬼·黑曜石
};

// ===================== 全局界面状态 =====================
struct UiState {
    game* g = nullptr;
    AppState state = AppState::Menu;
    int levelSel = 0;   // 菜单里选中的关卡下标（0 基）

    // 棋盘
    std::vector<std::vector<int>> dispBoard;
    std::vector<std::vector<int>> prevGrid;
    int sel_r = -1, sel_c = -1;

    // 动画
    MoveResult move;
    size_t curStage = 0;
    double tStage = 0.0;
    bool animating = false;
    double introT = 1.0;   // 开局宝石下落入场，1 = 已落定
    int comboIdx = 0;

    // 计分/结束状态：以 core 的 game 为准，这里只镜像方便绘制
    bool scoreDead = false;
    bool noMove = false;

    // 本局成长记录与失败鼓励
    int scorePeak = 0;
    int finalScore = 0;
    int bestGain = 0;
    int totalErased = 0;
    std::string endPraise;

    // 大连消时的轻微震屏
    double shakeTime = 0.0;
    double shakeMag = 0.0;
    double shakeX = 0.0;
    double shakeY = 0.0;

    // 中央鼓励横幅
    BannerText banner;

    // 提示
    int hint_r1 = -1, hint_c1 = -1, hint_r2 = -1, hint_c2 = -1;
    double hintTimer = 0.0;

    // 特效
    std::vector<FloatText> floats;
    std::vector<Particle> particles;
    std::vector<ShockRing> rings;
    size_t fxStage = (size_t)-1;
    std::string toast;
    double toastLife = 0.0;
    std::vector<Gull> gulls;

    double time = 0.0;
    int hoverMenu = -1;
    int hoverGame = -1;

    int cw = kGameW;
    int ch = kGameH;
};

UiState ui;

// ===================== 小工具 =====================
double clamp01(double v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

COLORREF mix(COLORREF a, COLORREF b, double t) {
    t = clamp01(t);
    int r = (int)(GetRValue(a) * (1 - t) + GetRValue(b) * t + 0.5);
    int g = (int)(GetGValue(a) * (1 - t) + GetGValue(b) * t + 0.5);
    int bl = (int)(GetBValue(a) * (1 - t) + GetBValue(b) * t + 0.5);
    return RGB(r, g, bl);
}

// UTF-8 源码字面量 → 宽字符，避免 A 接口在中文环境下乱码
std::wstring widen(const char* s) {
    if (s == nullptr || *s == '\0') return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1) return std::wstring();
    std::vector<wchar_t> buf((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, buf.data(), n);
    return std::wstring(buf.data());
}

// 静态文本每帧都会参与排版；缓存 UTF-8 → UTF-16 的结果，避免反复转换。
const std::wstring& widenCached(const char* s) {
    static std::wstring empty;
    if (s == nullptr || *s == '\0') return empty;
    static std::unordered_map<std::string, std::wstring> cache;
    auto it = cache.find(s);
    if (it != cache.end()) return it->second;
    return cache.emplace(s, widen(s)).first->second;
}

// ===================== GDI+ 平滑绘制通道 =====================
// 每帧 WM_PAINT 会把 t_gp 指向帧画布；所有封装图元/文字优先走这里，
// 从而在高 DPI 缩放下依然是抗锯齿矢量，而不是被放大的点阵。
Gdiplus::Graphics* t_gp = nullptr;

// 当前定时器周期（16=动画/高频，100=静止/低频），交互时同步成 16。
DWORD g_timerInterval = 16;

Gdiplus::Color gpColor(COLORREF c, BYTE a = 255) {
    return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
}

Gdiplus::StringFormat* gpTextFormat() {
    static Gdiplus::StringFormat* fmt = nullptr;
    if (fmt == nullptr) {
        fmt = Gdiplus::StringFormat::GenericTypographic()->Clone();
        fmt->SetFormatFlags(fmt->GetFormatFlags() |
                            Gdiplus::StringFormatFlagsNoWrap);
        fmt->SetAlignment(Gdiplus::StringAlignmentNear);
        fmt->SetLineAlignment(Gdiplus::StringAlignmentNear);
    }
    return fmt;
}

struct GpFontSlot { int size; bool bold; Gdiplus::Font* f; };
GpFontSlot g_gpFonts[24];
int g_gpFontCount = 0;

Gdiplus::Font* gpFont(int size, bool bold) {
    for (int i = 0; i < g_gpFontCount; ++i)
        if (g_gpFonts[i].size == size && g_gpFonts[i].bold == bold)
            return g_gpFonts[i].f;
    Gdiplus::Font* f = new Gdiplus::Font(
        L"Microsoft YaHei UI", (Gdiplus::REAL)size,
        bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
        Gdiplus::UnitPixel);
    if (g_gpFontCount < 24) {
        g_gpFonts[g_gpFontCount].size = size;
        g_gpFonts[g_gpFontCount].bold = bold;
        g_gpFonts[g_gpFontCount].f = f;
        ++g_gpFontCount;
    }
    return f;
}

Gdiplus::GraphicsPath* gpRoundRect(float x0, float y0, float x1, float y1,
                                  float r) {
    Gdiplus::GraphicsPath* p = new Gdiplus::GraphicsPath();
    float w = x1 - x0, h = y1 - y0;
    float d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    p->AddArc(x0, y0, d, d, 180.0f, 90.0f);
    p->AddArc(x1 - d, y0, d, d, 270.0f, 90.0f);
    p->AddArc(x1 - d, y1 - d, d, d, 0.0f, 90.0f);
    p->AddArc(x0, y1 - d, d, d, 90.0f, 90.0f);
    p->CloseFigure();
    return p;
}

int gpMeasureText(const std::wstring& w, int size, bool bold) {
    if (t_gp == nullptr || w.empty()) return 0;
    Gdiplus::RectF box;
    t_gp->MeasureString(w.c_str(), (INT)w.size(), gpFont(size, bold),
                        Gdiplus::PointF(0.0f, 0.0f), gpTextFormat(), &box);
    return (int)std::ceil(box.Width);
}

// 带缓存的文字宽度测量：GDI+ MeasureString 每帧做几十次很贵。
int textWidthCached(const char* s, int size, bool bold) {
    if (s == nullptr || *s == '\0') return 0;
    static std::unordered_map<std::string, int> cache;
    std::string key(s);
    key += '\x1f';
    key += std::to_string(size);
    key += bold ? 'B' : 'R';
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    int wd = gpMeasureText(widenCached(s), size, bold);
    cache.emplace(std::move(key), wd);
    return wd;
}

// ===================== 字体缓存 =====================
struct FontSlot { int size; bool bold; HFONT h; };
FontSlot g_fonts[20];
int g_fontCount = 0;

HFONT fontFor(int size, bool bold) {
    for (int i = 0; i < g_fontCount; ++i) {
        if (g_fonts[i].size == size && g_fonts[i].bold == bold)
            return g_fonts[i].h;
    }
    HFONT h = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    if (g_fontCount < 20) {
        std::wstring face = widen("微软雅黑");
        h = CreateFontW(size, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
                        FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                        face.c_str());
        g_fonts[g_fontCount].size = size;
        g_fonts[g_fontCount].bold = bold;
        g_fonts[g_fontCount].h = h;
        ++g_fontCount;
    }
    return h;
}

int textWidth(HDC dc, const char* s, int size, bool bold) {
    if (t_gp != nullptr) return textWidthCached(s, size, bold);
    HFONT f = fontFor(size, bold);
    HGDIOBJ old = SelectObject(dc, f);
    std::wstring w = widen(s);
    SIZE sz;
    sz.cx = 0;
    sz.cy = 0;
    if (!w.empty()) GetTextExtentPoint32W(dc, w.c_str(), (int)w.size(), &sz);
    SelectObject(dc, old);
    return sz.cx;
}

void drawTextAt(HDC dc, int x, int y, const char* s,
                COLORREF c, int size, bool bold = false) {
    if (s == nullptr || *s == '\0') return;
    const std::wstring& w = widenCached(s);
    if (t_gp != nullptr) {
        Gdiplus::SolidBrush br(gpColor(c));
        t_gp->DrawString(w.c_str(), (INT)w.size(), gpFont(size, bold),
                         Gdiplus::PointF((Gdiplus::REAL)x, (Gdiplus::REAL)y),
                         gpTextFormat(), &br);
        return;
    }
    HFONT f = fontFor(size, bold);
    HGDIOBJ old = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    TextOutW(dc, x, y, w.c_str(), (int)w.size());
    SelectObject(dc, old);
}

void drawTextC(HDC dc, int cx, int y, const char* s,
               COLORREF c, int size, bool bold = false) {
    drawTextAt(dc, cx - textWidth(dc, s, size, bold) / 2, y, s, c, size, bold);
}

// ===================== 图形封装 =====================
void fillRect(HDC dc, int x0, int y0, int x1, int y1, COLORREF c) {
    if (t_gp != nullptr) {
        Gdiplus::SolidBrush br(gpColor(c));
        t_gp->FillRectangle(&br, (Gdiplus::REAL)x0, (Gdiplus::REAL)y0,
                            (Gdiplus::REAL)(x1 - x0), (Gdiplus::REAL)(y1 - y0));
        return;
    }
    RECT r;
    r.left = x0;
    r.top = y0;
    r.right = x1;
    r.bottom = y1;
    HBRUSH br = CreateSolidBrush(c);
    FillRect(dc, &r, br);
    DeleteObject(br);
}

void fillRound(HDC dc, int x0, int y0, int x1, int y1, int radius, COLORREF c) {
    if (t_gp != nullptr) {
        Gdiplus::GraphicsPath* p = gpRoundRect(
            (Gdiplus::REAL)x0, (Gdiplus::REAL)y0,
            (Gdiplus::REAL)x1, (Gdiplus::REAL)y1, (Gdiplus::REAL)radius);
        Gdiplus::SolidBrush br(gpColor(c));
        t_gp->FillPath(&br, p);
        delete p;
        return;
    }
    HBRUSH br = CreateSolidBrush(c);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, x0, y0, x1, y1, radius * 2, radius * 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
}

void strokeRound(HDC dc, int x0, int y0, int x1, int y1,
                 int radius, COLORREF c, int thick) {
    if (t_gp != nullptr) {
        Gdiplus::GraphicsPath* p = gpRoundRect(
            (Gdiplus::REAL)x0, (Gdiplus::REAL)y0,
            (Gdiplus::REAL)x1, (Gdiplus::REAL)y1, (Gdiplus::REAL)radius);
        Gdiplus::Pen pen(gpColor(c), (Gdiplus::REAL)thick);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        t_gp->DrawPath(&pen, p);
        delete p;
        return;
    }
    HPEN pen = CreatePen(PS_SOLID, thick, c);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, x0, y0, x1, y1, radius * 2, radius * 2);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pen);
}

void fillEllipse(HDC dc, int x0, int y0, int x1, int y1, COLORREF c) {
    if (t_gp != nullptr) {
        Gdiplus::SolidBrush br(gpColor(c));
        t_gp->FillEllipse(&br, (Gdiplus::REAL)x0, (Gdiplus::REAL)y0,
                          (Gdiplus::REAL)(x1 - x0), (Gdiplus::REAL)(y1 - y0));
        return;
    }
    HBRUSH br = CreateSolidBrush(c);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, x0, y0, x1, y1);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
}

void drawLine(HDC dc, int x0, int y0, int x1, int y1, COLORREF c, int thick) {
    if (t_gp != nullptr) {
        Gdiplus::Pen pen(gpColor(c), (Gdiplus::REAL)thick);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        t_gp->DrawLine(&pen, x0, y0, x1, y1);
        return;
    }
    HPEN pen = CreatePen(PS_SOLID, thick, c);
    HGDIOBJ op = SelectObject(dc, pen);
    MoveToEx(dc, x0, y0, nullptr);
    LineTo(dc, x1, y1);
    SelectObject(dc, op);
    DeleteObject(pen);
}

void drawPolyline(HDC dc, const POINT* pts, int n, COLORREF c, int thick) {
    if (n < 2) return;
    if (t_gp != nullptr) {
        std::vector<Gdiplus::PointF> pf((size_t)n);
        for (int i = 0; i < n; ++i)
            pf[(size_t)i] = Gdiplus::PointF((Gdiplus::REAL)pts[i].x,
                                            (Gdiplus::REAL)pts[i].y);
        Gdiplus::Pen pen(gpColor(c), (Gdiplus::REAL)thick);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        t_gp->DrawLines(&pen, pf.data(), n);
        return;
    }
    HPEN pen = CreatePen(PS_SOLID, thick, c);
    HGDIOBJ op = SelectObject(dc, pen);
    Polyline(dc, pts, n);
    SelectObject(dc, op);
    DeleteObject(pen);
}

// ===================== 背景（静态部分缓存成位图） =====================
struct Backdrop {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HBITMAP old = nullptr;
    int w = 0, h = 0;       // 逻辑尺寸
    int pw = 0, ph = 0;    // 物理像素尺寸
};

Backdrop g_bg;

void drawAmbient(HDC dc, int w, int h);

int horizonY(int h) { return (int)(h * 0.44); }
int shoreY(int h)   { return (int)(h * 0.60); }

// ===================== 海边小装饰（扁平、低对比） =====================
void drawIsland(float cx, float baseY, float rw, float rh, COLORREF c) {
    if (t_gp == nullptr) return;
    Gdiplus::GraphicsPath arc;
    arc.AddArc(cx - rw, baseY - rh, rw * 2.0f, rh * 2.0f, 180.0f, 180.0f);
    arc.CloseFigure();
    Gdiplus::SolidBrush b(gpColor(c, 230));
    t_gp->FillPath(&b, &arc);
}

void drawSailboat(HDC dc, float x, float y, float s) {
    if (t_gp == nullptr) return;
    // 船身
    {
        Gdiplus::PointF hull[4] = {
            Gdiplus::PointF(x - 16 * s, y),
            Gdiplus::PointF(x + 16 * s, y),
            Gdiplus::PointF(x + 11 * s, y + 7 * s),
            Gdiplus::PointF(x - 11 * s, y + 7 * s)
        };
        Gdiplus::SolidBrush b(Gdiplus::Color(235, 0x8A, 0x5A, 0x3C));
        t_gp->FillPolygon(&b, hull, 4);
    }
    // 桅杆
    drawLine(dc, (int)x, (int)(y - 26 * s), (int)x, (int)y,
             RGB(0x7A, 0x56, 0x3C), (int)(2 * s));
    // 两片白帆
    {
        Gdiplus::PointF sail1[3] = {
            Gdiplus::PointF(x + 1 * s, y - 24 * s),
            Gdiplus::PointF(x + 1 * s, y - 3 * s),
            Gdiplus::PointF(x + 14 * s, y - 3 * s)
        };
        Gdiplus::PointF sail2[3] = {
            Gdiplus::PointF(x - 1 * s, y - 20 * s),
            Gdiplus::PointF(x - 1 * s, y - 3 * s),
            Gdiplus::PointF(x - 11 * s, y - 3 * s)
        };
        Gdiplus::SolidBrush w(Gdiplus::Color(245, 0xFF, 0xFF, 0xFF));
        t_gp->FillPolygon(&w, sail1, 3);
        t_gp->FillPolygon(&w, sail2, 3);
    }
}

void drawStarfish(float cx, float cy, float R, float deg, COLORREF c) {
    if (t_gp == nullptr) return;
    Gdiplus::GraphicsState st = t_gp->Save();
    t_gp->TranslateTransform(cx, cy);
    t_gp->RotateTransform(deg);

    Gdiplus::PointF p[10];
    const float PI = 3.14159265f;
    for (int i = 0; i < 10; ++i) {
        float rr = (i % 2 == 0) ? R : R * 0.48f;
        float a = (-90.0f + i * 36.0f) * PI / 180.0f;
        p[i] = Gdiplus::PointF(rr * std::cos(a), rr * std::sin(a));
    }
    Gdiplus::GraphicsPath path;
    path.AddPolygon(p, 10);
    Gdiplus::SolidBrush fill(gpColor(c));
    t_gp->FillPath(&fill, &path);
    Gdiplus::Pen edge(gpColor(mix(c, RGB(0x9C, 0x4E, 0x36), 0.40), 200), 1.6f);
    edge.SetLineJoin(Gdiplus::LineJoinRound);
    t_gp->DrawPath(&edge, &path);

    Gdiplus::SolidBrush dot(Gdiplus::Color(150, 0xFF, 0xF0, 0xDC));
    for (int i = 0; i < 5; ++i) {
        float a = (-90.0f + i * 72.0f) * PI / 180.0f;
        float dx = R * 0.42f * std::cos(a), dy = R * 0.42f * std::sin(a);
        t_gp->FillEllipse(&dot, dx - R * 0.08f, dy - R * 0.08f,
                          R * 0.16f, R * 0.16f);
    }
    t_gp->Restore(st);
}

void drawShell(float cx, float baseY, float R) {
    if (t_gp == nullptr) return;
    Gdiplus::GraphicsPath fan;
    fan.AddArc(cx - R, baseY - R, R * 2.0f, R * 2.0f, 180.0f, 180.0f);
    fan.CloseFigure();
    Gdiplus::SolidBrush fill(Gdiplus::Color(245, 0xF7, 0xE4, 0xDA));
    t_gp->FillPath(&fill, &fan);
    Gdiplus::Pen edge(Gdiplus::Color(220, 0xD8, 0xB3, 0xA4), 1.6f);
    t_gp->DrawPath(&edge, &fan);

    // 放射纹
    Gdiplus::Pen line(Gdiplus::Color(150, 0xDF, 0xBC, 0xAE), 1.3f);
    const float PI = 3.14159265f;
    for (int k = 1; k <= 4; ++k) {
        float a = (180.0f + k * 36.0f) * PI / 180.0f;
        float ex = cx + R * 0.92f * std::cos(a);
        float ey = baseY + R * 0.92f * std::sin(a);
        t_gp->DrawLine(&line, cx, baseY, ex, ey);
    }
}

void drawBeachBall(float cx, float cy, float R) {
    if (t_gp == nullptr) return;
    Gdiplus::SolidBrush base(Gdiplus::Color(255, 0xFF, 0xFB, 0xF2));
    t_gp->FillEllipse(&base, cx - R, cy - R, R * 2, R * 2);

    Gdiplus::Color cols[3] = {
        Gdiplus::Color(235, 0xE8, 0x7A, 0x5E),
        Gdiplus::Color(235, 0xF2, 0xC1, 0x4E),
        Gdiplus::Color(235, 0x5E, 0xA9, 0xC9)
    };
    for (int i = 0; i < 3; ++i) {
        Gdiplus::SolidBrush b(cols[i]);
        t_gp->FillPie(&b, cx - R, cy - R, R * 2, R * 2,
                      i * 120.0f + 12.0f, 52.0f);
    }
    Gdiplus::Pen rim(Gdiplus::Color(180, 0x8C, 0x9A, 0xA0), 1.5f);
    t_gp->DrawEllipse(&rim, cx - R, cy - R, R * 2, R * 2);
}

void paintBackdrop(HDC dc, int w, int h) {
    int hy = horizonY(h);
    int sy = shoreY(h);

    // 天空：干净的上下渐变
    for (int y = 0; y < hy; ++y) {
        double t = (double)y / (double)hy;
        fillRect(dc, 0, y, w, y + 1, mix(kSkyTop, kSkyDown, t));
    }

    // 太阳：实心圆盘 + 两圈淡光（边界干净，不做大光晕）
    int sunX = (int)(w * 0.16);
    int sunY = (int)(hy * 0.34);
    int sunR = 26;
    COLORREF skyHere = mix(kSkyTop, kSkyDown, (double)sunY / (double)hy);
    fillEllipse(dc, sunX - sunR - 22, sunY - sunR - 22, sunX + sunR + 22, sunY + sunR + 22,
                mix(skyHere, kSun, 0.10));
    fillEllipse(dc, sunX - sunR - 11, sunY - sunR - 11, sunX + sunR + 11, sunY + sunR + 11,
                mix(skyHere, kSun, 0.22));
    fillEllipse(dc, sunX - sunR, sunY - sunR, sunX + sunR, sunY + sunR, kSun);
    fillEllipse(dc, sunX - sunR + 5, sunY - sunR + 5, sunX + sunR - 7, sunY + sunR - 7,
                mix(kSun, RGB(0xFF, 0xFF, 0xFF), 0.40));

    // 海：远深近浅，三段清楚的分层
    int midY = hy + (sy - hy) / 2;
    for (int y = hy; y < midY; ++y) {
        double t = (double)(y - hy) / (double)(midY - hy);
        fillRect(dc, 0, y, w, y + 1, mix(kSeaTop, kSeaMid, t));
    }
    for (int y = midY; y < sy; ++y) {
        double t = (double)(y - midY) / (double)(sy - midY);
        fillRect(dc, 0, y, w, y + 1, mix(kSeaMid, kSeaDown, t));
    }

    // 远处的细浪（横向细线，越远越密）
    for (int i = 0; i < 6; ++i) {
        int yy = hy + 8 + i * (sy - hy) / 8;
        drawLine(dc, 0, yy, w, yy, mix(kSeaDown, RGB(0xFF, 0xFF, 0xFF), 0.50), 1);
    }
    // 海平线：一条清楚的浅线
    drawLine(dc, 0, hy, w, hy, mix(kSeaTop, RGB(0xFF, 0xFF, 0xFF), 0.78), 2);

    // 沙滩
    for (int y = sy; y < h; ++y) {
        double t = (double)(y - sy) / (double)(h - sy);
        fillRect(dc, 0, y, w, y + 1, mix(kSandTop, kSandDown, t));
    }
    // 沙纹：少量长而淡的弧线，避免密集短线在高 DPI 下显得发碎
    for (int i = 0; i < 5; ++i) {
        int y0 = sy + 26 + i * (h - sy - 40) / 5;
        int x0 = (i % 2 == 0) ? 40 : w / 2 + 30;
        int len = (i % 2 == 0) ? 150 : 120;
        drawLine(dc, x0, y0, x0 + len, y0 - 4,
                 mix(kSandTop, RGB(0xBF, 0xA8, 0x80), 0.14), 2);
    }
    // 岸边两条白浪（清晰的边）
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<POINT> pts;
        const int seg = 96;
        pts.resize((size_t)seg + 1);
        for (int i = 0; i <= seg; ++i) {
            double x = (double)i * w / seg;
            pts[(size_t)i].x = (LONG)x;
            pts[(size_t)i].y = (LONG)(sy + (pass == 0 ? 6 : 16) + 5 * std::sin(x * 0.02 + pass * 1.7));
        }
        drawPolyline(dc, pts.data(), (int)pts.size(), RGB(0xFF, 0xFF, 0xFF),
                     pass == 0 ? 4 : 2);
    }

    // 海平线两端的小岛 + 一艘小帆船（低对比，只作远景点缀）
    drawIsland(w * 0.90f, hy + 1, 50, 11,
               mix(kSeaTop, RGB(0x6E, 0x9E, 0x92), 0.55));
    drawIsland(w * 0.07f, hy + 2, 32, 7,
               mix(kSeaTop, RGB(0x6E, 0x9E, 0x92), 0.40));
    drawSailboat(dc, w * 0.22f, hy + (sy - hy) * 0.58f, 0.9f);

    // 沙滩装饰带：海星 / 贝壳 / 沙滩球，稀疏排开。
    // 位置偏上：菜单中落在面板下方，对局中会被棋盘卡片自然盖住。
    {
        float by = sy + (h - sy) * 0.52f;
        drawStarfish(w * 0.13f, by, 15.0f, -14.0f, RGB(0xEF, 0x8A, 0x6C));
        drawShell(w * 0.30f, by + 5.0f, 15.0f);
        drawBeachBall(w * 0.50f, by - 3.0f, 14.0f);
        drawShell(w * 0.69f, by + 4.0f, 13.0f);
        drawStarfish(w * 0.87f, by, 13.0f, 16.0f, RGB(0xF2, 0xA8, 0x5E));
    }
}

void ensureBackdrop(HDC ref, int w, int h, int pw, int ph) {
    if (g_bg.bmp != nullptr && g_bg.w == w && g_bg.h == h &&
        g_bg.pw == pw && g_bg.ph == ph)
        return;

    if (g_bg.dc != nullptr) {
        if (g_bg.old != nullptr) SelectObject(g_bg.dc, g_bg.old);
        DeleteDC(g_bg.dc);
        g_bg.dc = nullptr;
    }
    if (g_bg.bmp != nullptr) {
        DeleteObject(g_bg.bmp);
        g_bg.bmp = nullptr;
    }

    g_bg.dc = CreateCompatibleDC(ref);
    g_bg.bmp = CreateCompatibleBitmap(ref, pw, ph);
    g_bg.old = (HBITMAP)SelectObject(g_bg.dc, g_bg.bmp);
    g_bg.w = w;
    g_bg.h = h;
    g_bg.pw = pw;
    g_bg.ph = ph;

    // 直接按物理分辨率烘焙背景。以前每帧把逻辑背景 HALFTONE 放大到 200%，
    // 动画时会和最终 BitBlt 一起产生两次全屏带宽/缩放开销。
    {
        Gdiplus::Graphics bgGp(g_bg.dc);
        bgGp.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        bgGp.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        bgGp.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        bgGp.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        bgGp.ScaleTransform((Gdiplus::REAL)pw / (Gdiplus::REAL)w,
                            (Gdiplus::REAL)ph / (Gdiplus::REAL)h);

        Gdiplus::Graphics* saved = t_gp;
        t_gp = &bgGp;
        paintBackdrop(g_bg.dc, w, h);
        // 云、海浪、海鸥只在背景缓存时绘制一次，对局中不再做动态背景。
        drawAmbient(g_bg.dc, w, h);
        t_gp = saved;
    }
}

// ===================== 活动元素：云 / 浪 / 海鸥 =====================
void drawCloud(HDC dc, int x, int y, double s) {
    COLORREF c1 = RGB(0xF6, 0xFC, 0xFF);
    COLORREF c2 = RGB(0xFF, 0xFF, 0xFF);
    fillEllipse(dc, x - (int)(46 * s), y - (int)(16 * s), x + (int)(46 * s), y + (int)(18 * s), c1);
    fillEllipse(dc, x - (int)(20 * s), y - (int)(32 * s), x + (int)(24 * s), y + (int)(10 * s), c2);
    fillEllipse(dc, x - (int)(66 * s), y - (int)(4 * s),  x - (int)(8 * s),  y + (int)(24 * s), c1);
    fillEllipse(dc, x + (int)(2 * s),  y - (int)(6 * s),  x + (int)(60 * s), y + (int)(22 * s), c2);
}

void strokeCurve(HDC dc, const POINT* pts, int n, int dx, int dy, COLORREF c, int width) {
    std::vector<POINT> q((size_t)n);
    for (int i = 0; i < n; ++i) {
        q[(size_t)i].x = pts[i].x + dx;
        q[(size_t)i].y = pts[i].y + dy;
    }
    drawPolyline(dc, q.data(), n, c, width);
}

void drawGull(HDC dc, const Gull& g) {
    int x = (int)g.x;
    int y = (int)g.y;
    double ph = std::sin(g.phase);
    int wing = (int)(12 * g.scale * ph);
    int span = (int)(21 * g.scale);

    POINT pts[7];
    pts[0].x = x - span;                  pts[0].y = y - wing;
    pts[1].x = x - span * 2 / 3;          pts[1].y = y - (int)(wing * 0.45);
    pts[2].x = x - span / 3;              pts[2].y = y - (int)(wing * 0.05);
    pts[3].x = x;                         pts[3].y = y + 2;
    pts[4].x = x + span / 3;              pts[4].y = y - (int)(wing * 0.05);
    pts[5].x = x + span * 2 / 3;          pts[5].y = y - (int)(wing * 0.45);
    pts[6].x = x + span;                  pts[6].y = y - wing;

    // 先画一层淡蓝灰阴影，再叠白色羽毛，浅色天空下也能看清轮廓
    strokeCurve(dc, pts, 7, 1, 2, mix(kSky, RGB(0x60, 0x84, 0x9C), 0.45), 4);
    strokeCurve(dc, pts, 7, 0, 0, RGB(0xFF, 0xFF, 0xFF), 3);

    fillEllipse(dc, x - 2, y, x + 3, y + 5, RGB(0xFF, 0xFF, 0xFF));
}

void drawAmbient(HDC dc, int w, int h) {
    double t = ui.time;

    // 云：横向漂移，出界回绕
    for (int i = 0; i < 3; ++i) {
        double span = w + 340.0;
        double speed = 7.0 + i * 3.2;
        double x = std::fmod(i * 271.0 + t * speed, span) - 170.0;
        double y = 24.0 + i * 22.0;
        drawCloud(dc, (int)x, (int)y, 0.64 + 0.12 * i);
    }

    // 海面波纹：三条错相位正弦线
    int hy = horizonY(h);
    int sy = shoreY(h);
    for (int k = 0; k < 3; ++k) {
        double baseY = hy + (sy - hy) * (0.30 + 0.28 * k);
        double amp = 1.5 + k * 0.55;
        double phase = t * (0.55 + 0.20 * k) + k * 1.7;
        std::vector<POINT> pts;
        const int seg = 72;
        pts.resize((size_t)seg + 1);
        for (int i = 0; i <= seg; ++i) {
            double x = (double)i * w / seg;
            pts[(size_t)i].x = (LONG)x;
            pts[(size_t)i].y = (LONG)(baseY + amp * std::sin(x * 0.021 + phase));
        }
        drawPolyline(dc, pts.data(), (int)pts.size(),
                     mix(kSeaDown, RGB(0xFF, 0xFF, 0xFF), 0.55), 2);
    }

    // 岸边涌浪：一条慢慢起伏的白线
    {
        double phase = t * 0.72;
        std::vector<POINT> pts;
        const int seg = 96;
        pts.resize((size_t)seg + 1);
        for (int i = 0; i <= seg; ++i) {
            double x = (double)i * w / seg;
            pts[(size_t)i].x = (LONG)x;
            pts[(size_t)i].y = (LONG)(sy + 11 * std::sin(x * 0.012 + phase) + 4 * std::sin(x * 0.031 - phase * 0.7));
        }
        drawPolyline(dc, pts.data(), (int)pts.size(), RGB(0xFF, 0xFF, 0xFF), 3);
    }

    // 海鸥
    for (size_t i = 0; i < ui.gulls.size(); ++i) drawGull(dc, ui.gulls[i]);
}

// ===================== 几何布局 =====================
int levelCount() {
    return (ui.g != nullptr) ? ui.g->get_level_count() : 1;
}

struct MenuChrome {
    Rect panel;
    Rect diff[8];
    Rect start;
    Rect volSlider;
};

MenuChrome menuChrome(int w, int h) {
    (void)h;
    MenuChrome m;
    const int panelW = 564;
    const int panelH = 384;
    m.panel.x = (w - panelW) / 2;
    m.panel.y = 196;
    m.panel.w = panelW;
    m.panel.h = panelH;

    int n = levelCount();
    if (n < 1) n = 1;
    if (n > 8) n = 8;
    const int gap = 10;
    const int avail = panelW - 44;
    const int tileW = (avail - gap * (n - 1)) / n;
    const int tileH = 108;
    int total = tileW * n + gap * (n - 1);
    int tx = m.panel.x + (panelW - total) / 2;
    int ty = m.panel.y + 64;
    for (int i = 0; i < n; ++i) {
        m.diff[i].x = tx + i * (tileW + gap);
        m.diff[i].y = ty;
        m.diff[i].w = tileW;
        m.diff[i].h = tileH;
    }

    const int bw = 288, bh = 58;
    m.start.x = m.panel.x + (panelW - bw) / 2;
    m.start.y = m.panel.y + 196;
    m.start.w = bw;
    m.start.h = bh;

    // 音量滑块（菜单底部）
    m.volSlider.w = 320;
    m.volSlider.h = 26;
    m.volSlider.x = (w - m.volSlider.w) / 2;
    m.volSlider.y = 610;
    return m;
}

struct GameChrome {
    int ox = 0, oy = 0, n = 8;
    Rect menu;
    Rect scoreCard;
    Rect statCard;
    Rect undo, restart, hint;
    Rect volSlider;
};

GameChrome gameChrome(int w, int h) {
    GameChrome g;
    int n = (int)ui.dispBoard.size();
    if (n <= 0) n = 8;
    g.n = n;
    g.ox = (w - n * kCell) / 2;
    g.oy = kHudH + (h - kHudH - kFootH - n * kCell) / 2;

    // 左侧：「退出」实心按钮，一眼能看到
    g.menu.x = kPadX;
    g.menu.y = 30;
    g.menu.w = 96;
    g.menu.h = 46;

    g.scoreCard.x = kPadX + 108;
    g.scoreCard.y = 18;
    g.scoreCard.w = 246;
    g.scoreCard.h = 70;

    g.statCard.x = g.scoreCard.x + g.scoreCard.w + 12;
    g.statCard.y = 18;
    g.statCard.w = 208;
    g.statCard.h = 70;

    const int bw = 150, bh = 50, gap = 14;
    int total = bw * 3 + gap * 2;
    int bx = (w - total) / 2;
    int by = h - kFootH + 14;
    g.undo.x = bx;
    g.undo.y = by;
    g.undo.w = bw;
    g.undo.h = bh;

    g.restart = g.undo;
    g.restart.x = bx + bw + gap;

    g.hint = g.undo;
    g.hint.x = bx + 2 * (bw + gap);

    // 音量滑块（底部按钮上方）
    g.volSlider.w = 200;
    g.volSlider.h = 24;
    g.volSlider.x = (w - g.volSlider.w) / 2;
    g.volSlider.y = h - kFootH - 40;
    return g;
}

void cellCenter(const GameChrome& gc, int r, int c, int& cx, int& cy) {
    cx = gc.ox + c * kCell + kCell / 2;
    cy = gc.oy + r * kCell + kCell / 2;
}

COLORREF tileColor(int r, int c) {
    return ((r + c) & 1) ? RGB(0xF1, 0xEC, 0xDF) : RGB(0xF8, 0xF4, 0xEA);
}

// ===================== 宝石（GDI+ 高清预渲染：抗锯齿 + 柔和光泽） =====================
constexpr int kSpriteS = 256;  // 高清原图缓存（内部按 128 坐标 2x 绘制）
Gdiplus::Bitmap* g_gemBmp[8] = {nullptr};
Gdiplus::Bitmap* g_gemFastBmp[8] = {nullptr};  // 缩放到实际棋盘像素，动画时少做缩放
int g_gemFastSize = 0;
IStream* g_gemStream[8] = {nullptr};
Gdiplus::GraphicsPath* g_bodyPath[8] = {nullptr};
Gdiplus::Bitmap* g_sparkBmp = nullptr;
Gdiplus::Bitmap* g_cellBmp[2] = {nullptr, nullptr};
Gdiplus::Bitmap* g_boardLayer = nullptr;
int g_boardLayerW = 0;
int g_boardLayerH = 0;
double g_boardLayerScale = 0.0;
ULONG_PTR g_gdiplusToken = 0;

void octPointsF(Gdiplus::PointF* p, float cx, float cy, float r, float cut) {
    float q = r * cut;
    if (q < 1.0f) q = 1.0f;
    p[0] = Gdiplus::PointF(cx + q, cy - r);
    p[1] = Gdiplus::PointF(cx + r, cy - q);
    p[2] = Gdiplus::PointF(cx + r, cy + q);
    p[3] = Gdiplus::PointF(cx + q, cy + r);
    p[4] = Gdiplus::PointF(cx - q, cy + r);
    p[5] = Gdiplus::PointF(cx - r, cy + q);
    p[6] = Gdiplus::PointF(cx - r, cy - q);
    p[7] = Gdiplus::PointF(cx - q, cy - r);
}

// 把多边形的每个尖角用二次贝塞尔磨成圆角；radius 为期望圆角半径，
// 会自动限制在相邻边长以内，避免切点交叉。
void addRoundedPolygon(Gdiplus::GraphicsPath* path,
                       const Gdiplus::PointF* p, int n, float radius) {
    if (n < 3 || radius <= 0.5f) {
        path->AddPolygon(p, n);
        return;
    }

    std::vector<Gdiplus::PointF> in((size_t)n), out((size_t)n);
    for (int i = 0; i < n; ++i) {
        const Gdiplus::PointF& prev = p[(i - 1 + n) % n];
        const Gdiplus::PointF& cur = p[i];
        const Gdiplus::PointF& next = p[(i + 1) % n];

        float ax = cur.X - prev.X, ay = cur.Y - prev.Y;
        float bx = next.X - cur.X, by = next.Y - cur.Y;
        float la = std::sqrt(ax * ax + ay * ay);
        float lb = std::sqrt(bx * bx + by * by);
        float r = (std::min)(radius, (std::min)(la, lb) * 0.42f);

        if (la < 1e-4f || lb < 1e-4f) {
            in[i] = out[i] = cur;
            continue;
        }
        in[i]  = Gdiplus::PointF(cur.X - ax / la * r, cur.Y - ay / la * r);
        out[i] = Gdiplus::PointF(cur.X + bx / lb * r, cur.Y + by / lb * r);
    }

    path->StartFigure();
    for (int i = 0; i < n; ++i) {
        int pv = (i - 1 + n) % n;
        path->AddLine(out[pv], in[i]);

        // 二次贝塞尔（控制点为原顶点）转三次贝塞尔
        Gdiplus::PointF c1(
            in[i].X + (p[i].X - in[i].X) * (2.0f / 3.0f),
            in[i].Y + (p[i].Y - in[i].Y) * (2.0f / 3.0f));
        Gdiplus::PointF c2(
            out[i].X + (p[i].X - out[i].X) * (2.0f / 3.0f),
            out[i].Y + (p[i].Y - out[i].Y) * (2.0f / 3.0f));
        path->AddBezier(in[i], c1, c2, out[i]);
    }
    path->CloseFigure();
}

// 每种宝石一种切割外形：1 圆钻 / 2 椭圆 / 3 菱形 / 4 圆角长方 /
// 5 圆角三角 / 6 圆角六边 / 7 金边五角星
Gdiplus::GraphicsPath* makeGemPath(int type, float cx, float cy, float R) {
    Gdiplus::GraphicsPath* path = new Gdiplus::GraphicsPath();
    const float PI = 3.14159265358979f;

    if (type == 2) {
        path->AddEllipse(cx - R * 0.92f, cy - R * 0.84f,
                         R * 1.84f, R * 1.68f);
    } else if (type == 3) {
        Gdiplus::PointF p[4] = {
            Gdiplus::PointF(cx, cy - R),
            Gdiplus::PointF(cx + R * 0.86f, cy),
            Gdiplus::PointF(cx, cy + R),
            Gdiplus::PointF(cx - R * 0.86f, cy)
        };
        addRoundedPolygon(path, p, 4, R * 0.30f);
    } else if (type == 4) {
        float hw = R * 0.78f, hh = R * 0.98f, q = R * 0.24f;
        Gdiplus::PointF p[8] = {
            Gdiplus::PointF(cx - hw + q, cy - hh),
            Gdiplus::PointF(cx + hw - q, cy - hh),
            Gdiplus::PointF(cx + hw, cy - hh + q),
            Gdiplus::PointF(cx + hw, cy + hh - q),
            Gdiplus::PointF(cx + hw - q, cy + hh),
            Gdiplus::PointF(cx - hw + q, cy + hh),
            Gdiplus::PointF(cx - hw, cy + hh - q),
            Gdiplus::PointF(cx - hw, cy - hh + q)
        };
        addRoundedPolygon(path, p, 8, R * 0.20f);
    } else if (type == 5) {
        Gdiplus::PointF p[3] = {
            Gdiplus::PointF(cx, cy - R),
            Gdiplus::PointF(cx + R * 0.94f, cy + R * 0.84f),
            Gdiplus::PointF(cx - R * 0.94f, cy + R * 0.84f)
        };
        addRoundedPolygon(path, p, 3, R * 0.38f);
    } else if (type == 6) {
        Gdiplus::PointF p[6];
        for (int i = 0; i < 6; ++i) {
            float a = (-90.0f + i * 60.0f) * PI / 180.0f;
            p[i] = Gdiplus::PointF(cx + R * 0.96f * std::cos(a),
                                   cy + R * 0.96f * std::sin(a));
        }
        addRoundedPolygon(path, p, 6, R * 0.26f);
    } else if (type == 7) {
        // 恶鬼宝石：饱满的五角星，只把极尖的角轻微磨圆，保持高辨识度
        Gdiplus::PointF p[10];
        for (int i = 0; i < 10; ++i) {
            float rr = (i % 2 == 0) ? R * 1.02f : R * 0.45f;
            float a = (-90.0f + i * 36.0f) * PI / 180.0f;
            p[i] = Gdiplus::PointF(cx + rr * std::cos(a),
                                   cy + rr * std::sin(a));
        }
        addRoundedPolygon(path, p, 10, R * 0.08f);
    } else {
        Gdiplus::PointF p[8];
        octPointsF(p, cx, cy, R * 0.98f, 0.32f);
        addRoundedPolygon(path, p, 8, R * 0.24f);
    }
    return path;
}

// 边缘自然消散的椭圆形柔光（宝石高光/透光用）
void fillSoftGlow(Gdiplus::Graphics& g, float cx, float cy,
                  float rx, float ry,
                  Gdiplus::Color center, Gdiplus::Color edge) {
    Gdiplus::GraphicsPath ep;
    ep.AddEllipse(cx - rx, cy - ry, rx * 2.0f, ry * 2.0f);
    Gdiplus::PathGradientBrush b(&ep);
    b.SetCenterPoint(Gdiplus::PointF(cx, cy));
    b.SetCenterColor(center);
    Gdiplus::Color es[1] = { edge };
    INT cnt = 1;
    b.SetSurroundColors(es, &cnt);
    g.FillPath(&b, &ep);
}

// 小四芒星高光：中心带一点柔光晕，用来表现宝石表面的闪亮反射
void drawSparkle(Gdiplus::Graphics& g, float x, float y, float s,
                 Gdiplus::Color c) {
    BYTE auraA = (BYTE)(c.GetA() / 3);
    fillSoftGlow(g, x, y, s * 2.0f, s * 2.0f,
                 Gdiplus::Color(auraA, c.GetR(), c.GetG(), c.GetB()),
                 Gdiplus::Color(0, c.GetR(), c.GetG(), c.GetB()));

    Gdiplus::PointF pts[8];
    for (int i = 0; i < 8; ++i) {
        float a = (-90.0f + i * 45.0f) * 3.14159265358979f / 180.0f;
        float rr = (i % 2 == 0) ? s : s * 0.20f;
        pts[i] = Gdiplus::PointF(x + rr * std::cos(a),
                                y + rr * std::sin(a));
    }
    Gdiplus::GraphicsPath star;
    star.AddPolygon(pts, 8);
    Gdiplus::SolidBrush br(c);
    g.FillPath(&br, &star);
}

// PNG 字节由 gem_assets_embedded.cpp 提供，直接编译进 exe。
extern "C" const unsigned char* GemMatchPngData(int type,
                                               unsigned long long* size);

// 从内嵌 PNG 加载实拍风格宝石。流必须在位图存活期间保持有效，
// 因此缓存到 g_gemStream，程序退出时统一释放。
Gdiplus::Bitmap* loadEmbeddedGem(int type) {
    if (type < 1 || type > 7) return nullptr;

    unsigned long long resSize = 0;
    const unsigned char* resPtr = GemMatchPngData(type, &resSize);
    if (resPtr == nullptr || resSize == 0) return nullptr;

    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE,
                                    reinterpret_cast<LPSTREAM*>(&stream))) ||
        stream == nullptr) {
        return nullptr;
    }

    ULONG written = 0;
    HRESULT hr = stream->Write(resPtr, resSize, &written);
    if (FAILED(hr) || written != resSize) {
        stream->Release();
        return nullptr;
    }

    LARGE_INTEGER seekPos;
    seekPos.QuadPart = 0;
    stream->Seek(seekPos, STREAM_SEEK_SET, nullptr);

    Gdiplus::Bitmap* bitmap = Gdiplus::Bitmap::FromStream(stream);
    if (bitmap == nullptr || bitmap->GetLastStatus() != Gdiplus::Ok) {
        delete bitmap;
        stream->Release();
        return nullptr;
    }

    if (g_gemStream[type] != nullptr) {
        g_gemStream[type]->Release();
        g_gemStream[type] = nullptr;
    }
    g_gemStream[type] = stream;
    return bitmap;
}

// 音量图标 PNG（内嵌，菜单音量滑块旁显示）。
extern "C" const unsigned char* VolumeIconData(unsigned long long* size);
Gdiplus::Bitmap* g_volumeIcon = nullptr;
IStream* g_volumeIconStream = nullptr;

Gdiplus::Bitmap* loadVolumeIcon() {
    if (g_volumeIcon != nullptr) return g_volumeIcon;

    unsigned long long resSize = 0;
    const unsigned char* resPtr = VolumeIconData(&resSize);
    if (resPtr == nullptr || resSize == 0) return nullptr;

    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE,
                                    reinterpret_cast<LPSTREAM*>(&stream))) ||
        stream == nullptr) {
        return nullptr;
    }
    ULONG written = 0;
    HRESULT hr = stream->Write(resPtr, resSize, &written);
    if (FAILED(hr) || written != resSize) {
        stream->Release();
        return nullptr;
    }
    LARGE_INTEGER seekPos;
    seekPos.QuadPart = 0;
    stream->Seek(seekPos, STREAM_SEEK_SET, nullptr);
    Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromStream(stream);
    if (bmp == nullptr || bmp->GetLastStatus() != Gdiplus::Ok) {
        delete bmp;
        stream->Release();
        return nullptr;
    }
    g_volumeIconStream = stream;
    g_volumeIcon = bmp;
    return bmp;
}

void buildGemSprite(int type) {
    if (type <= 0 || type > 7 || g_gemBmp[type] != nullptr) return;

    // 优先使用设计好的真实切面 PNG；资源异常时才回退到代码绘制版本。
    if (Gdiplus::Bitmap* embedded = loadEmbeddedGem(type)) {
        g_gemBmp[type] = embedded;
        return;
    }

    const GemStyle& gs = kGems[type];
    Gdiplus::Bitmap* bmp = new Gdiplus::Bitmap(kSpriteS, kSpriteS, PixelFormat32bppARGB);
    Gdiplus::Graphics g(bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.ScaleTransform(2.0f, 2.0f);  // 下面沿用 128 坐标系，输出 256 高清图

    const float cx = 64.0f, cy = 64.0f, R = 56.0f;
    const bool special = (type == 7);

    Gdiplus::GraphicsPath* body = makeGemPath(type, cx, cy, R);

    // 1) 主体渐变：左上清亮、中部饱和、右下沉稳，保留 A 方案的果冻色感
    {
        Gdiplus::RectF gr(cx - R * 1.08f, cy - R * 1.08f,
                          R * 2.16f, R * 2.16f);
        Gdiplus::LinearGradientBrush baseBrush(
            gr, gpColor(gs.light), gpColor(gs.dark),
            Gdiplus::LinearGradientModeForwardDiagonal);

        Gdiplus::Color stops[5] = {
            gpColor(mix(gs.base, gs.light, special ? 0.48 : 0.72)),
            gpColor(mix(gs.base, gs.light, 0.24)),
            gpColor(gs.base),
            gpColor(mix(gs.base, gs.dark, 0.20)),
            gpColor(mix(gs.base, gs.dark, special ? 0.52 : 0.42))
        };
        Gdiplus::REAL pos[5] = { 0.0f, 0.25f, 0.50f, 0.76f, 1.0f };
        baseBrush.SetInterpolationColors(stops, pos, 5);
        g.FillPath(&baseBrush, body);
    }

    // 1.5) 左上到右下的柔和体积过渡，让渐变不只是一条直线
    {
        Gdiplus::PathGradientBrush volume(body);
        volume.SetCenterPoint(Gdiplus::PointF(cx - R * 0.24f, cy - R * 0.30f));
        volume.SetCenterColor(Gdiplus::Color(special ? 42 : 34, 255, 255, 255));
        Gdiplus::Color edge[1] = { Gdiplus::Color(0, 255, 255, 255) };
        INT cnt = 1;
        volume.SetSurroundColors(edge, &cnt);
        g.FillPath(&volume, body);
    }

    // 2) 只保留很轻的受光面和底部反光，不使用扫光/星芒
    {
        Gdiplus::GraphicsState st = g.Save();
        g.SetClip(body);

        fillSoftGlow(g, cx + R * 0.10f, cy + R * 0.78f, R * 0.92f, R * 0.58f,
                      gpColor(gs.light, special ? 24 : 20),
                      gpColor(gs.light, 0));

        {
            Gdiplus::LinearGradientBrush top(
                Gdiplus::RectF(cx - R, cy - R, 2 * R, R * 1.45f),
                Gdiplus::Color(special ? 28 : 34, 255, 255, 255),
                Gdiplus::Color(0, 255, 255, 255),
                Gdiplus::LinearGradientModeVertical);
            g.FillPath(&top, body);
        }

        // 轻切面：左上亮面、右下暗面，中间保留饱和主色带
        {
            Gdiplus::PointF lightFace[3] = {
                Gdiplus::PointF(cx - R * 1.15f, cy - R * 1.15f),
                Gdiplus::PointF(cx + R * 0.42f, cy - R * 1.15f),
                Gdiplus::PointF(cx - R * 1.15f, cy + R * 0.42f)
            };
            Gdiplus::SolidBrush lightBrush(
                Gdiplus::Color(special ? 34 : 30, 255, 255, 255));
            g.FillPolygon(&lightBrush, lightFace, 3);

            Gdiplus::PointF darkFace[3] = {
                Gdiplus::PointF(cx + R * 1.15f, cy - R * 0.20f),
                Gdiplus::PointF(cx + R * 1.15f, cy + R * 1.15f),
                Gdiplus::PointF(cx - R * 0.20f, cy + R * 1.15f)
            };
            Gdiplus::SolidBrush darkBrush(gpColor(gs.dark, special ? 46 : 38));
            g.FillPolygon(&darkBrush, darkFace, 3);
        }

        // 小而柔的主高光，避免明显白点
        fillSoftGlow(g, cx - R * 0.31f, cy - R * 0.45f,
                     R * 0.42f, R * 0.25f,
                     Gdiplus::Color(special ? 58 : 64, 255, 255, 255),
                     Gdiplus::Color(0, 255, 255, 255));

        if (special) {
            fillSoftGlow(g, cx + R * 0.20f, cy + R * 0.42f,
                          R * 0.40f, R * 0.28f,
                          Gdiplus::Color(34, 140, 172, 214),
                          Gdiplus::Color(0, 140, 172, 214));
        }
        g.Restore(st);
    }

    // 3) 内部切面：上浅下透的小渐变面 + 极淡轮廓，强化宝石结构
    {
        Gdiplus::GraphicsPath* table =
            makeGemPath(type, cx, cy - R * 0.05f, R * 0.47f);

        Gdiplus::RectF tr(cx - R * 0.52f, cy - R * 0.58f,
                          R * 1.04f, R * 1.04f);
        Gdiplus::LinearGradientBrush tb(
            tr,
            special ? Gdiplus::Color(42, 255, 244, 210)
                    : Gdiplus::Color(38, 255, 255, 255),
            Gdiplus::Color(0, 255, 255, 255),
            Gdiplus::LinearGradientModeForwardDiagonal);
        g.FillPath(&tb, table);

        Gdiplus::Pen tp(special ? Gdiplus::Color(64, 255, 236, 170)
                                : Gdiplus::Color(40, 255, 255, 255),
                        1.35f);
        g.DrawPath(&tp, table);
        delete table;
    }

    // 4) 外轮廓：以颜色深浅建立边界，不做霓虹外发光
    if (special) {
        Gdiplus::Pen softGold(Gdiplus::Color(54, 247, 201, 96), 6.0f);
        softGold.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&softGold, body);

        Gdiplus::Pen gold(Gdiplus::Color(210, 244, 206, 128), 2.4f);
        gold.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&gold, body);

        Gdiplus::Pen core(Gdiplus::Color(120, 255, 250, 220), 1.0f);
        core.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&core, body);
    } else {
        Gdiplus::Pen rim(gpColor(mix(gs.dark, RGB(0, 0, 0), 0.10), 128), 1.55f);
        rim.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&rim, body);

        Gdiplus::Pen edge(Gdiplus::Color(24, 255, 255, 255), 1.0f);
        edge.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&edge, body);
    }

    delete body;
    g_gemBmp[type] = bmp;
}

int gemFastSize() {
    int s = sx(kCell - 4);  // 普通宝石直径对应的物理像素
    return s < 24 ? 24 : s;
}

// 高清 PNG 只在加载时缩小一次。交换/下落每帧直接使用接近最终尺寸的贴图，
// 避免 64 个宝石在动画期间反复做高质量缩放。
void buildGemFastSprite(int type) {
    if (type <= 0 || type > 7) return;
    if (g_gemBmp[type] == nullptr) buildGemSprite(type);
    if (g_gemBmp[type] == nullptr) return;

    int s = gemFastSize();
    if (g_gemFastBmp[type] != nullptr && g_gemFastSize == s) return;

    if (g_gemFastBmp[type] != nullptr) {
        delete g_gemFastBmp[type];
        g_gemFastBmp[type] = nullptr;
    }

    Gdiplus::Bitmap* out =
        new Gdiplus::Bitmap(s, s, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g(out);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.DrawImage(g_gemBmp[type], 0, 0, s, s);
    }
    g_gemFastBmp[type] = out;
    g_gemFastSize = s;
}

// 动态星芒只预渲染一张白色贴图，运行时用颜色矩阵染色/调透明度
void buildSparkSprite() {
    if (g_sparkBmp != nullptr) return;
    g_sparkBmp = new Gdiplus::Bitmap(128, 128, PixelFormat32bppARGB);
    Gdiplus::Graphics g(g_sparkBmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    drawSparkle(g, 64.0f, 64.0f, 30.0f, Gdiplus::Color(255, 255, 255, 255));
}

void drawTintedSprite(Gdiplus::Bitmap* bmp, float cx, float cy, float size,
                      Gdiplus::Color tint, float alpha) {
    if (bmp == nullptr || alpha <= 0.01f || size < 2.0f || t_gp == nullptr) return;

    Gdiplus::ColorMatrix cm;
    std::memset(&cm, 0, sizeof(cm));
    cm.m[0][0] = tint.GetR() / 255.0f;
    cm.m[1][1] = tint.GetG() / 255.0f;
    cm.m[2][2] = tint.GetB() / 255.0f;
    cm.m[3][3] = alpha;
    cm.m[4][4] = 1.0f;

    Gdiplus::ImageAttributes attr;
    attr.SetColorMatrix(&cm, Gdiplus::ColorMatrixFlagsDefault,
                        Gdiplus::ColorAdjustTypeBitmap);
    Gdiplus::RectF dest(cx - size * 0.5f, cy - size * 0.5f, size, size);
    t_gp->DrawImage(bmp, dest, 0.0f, 0.0f,
                    (Gdiplus::REAL)bmp->GetWidth(),
                    (Gdiplus::REAL)bmp->GetHeight(),
                    Gdiplus::UnitPixel, &attr);
}

// 待机动态特效：错峰扫光 + 星芒闪烁。只在宝石完全静止时叠加，
// 消除/交换/下落动画期间自动跳过，避免和核心动画抢视觉。
void drawGemIdleFx(int cx, int cy, int type, int rad) {
    // 当前版本以静态渐变和造型为主，关闭待机扫光/星芒，避免“闪光感”过重。
    return;
    if (t_gp == nullptr || type < 1 || type > 7 || rad < 10) return;

    const bool special = (type == 7);
    const float bodyR = rad * 0.875f;  // 与宝石位图中 R=56/128 的实际占比一致
    const float k = rad / 64.0f;       // 缓存路径 R=56 缩放到当前尺寸
    const float now = GetTickCount() / 1000.0f;

    // 用坐标生成稳定的错峰相位，避免满盘宝石同时闪
    unsigned int hx = (unsigned int)cx * 73856093u;
    unsigned int hy = (unsigned int)cy * 19349663u;
    float seed = (float)((hx ^ hy) & 0xffffu) / 65535.0f * 3.8f;

    // 1) 周期性斜向扫光：一个周期内只有一小段时间在扫
    const float sweepPeriod = 3.2f;
    float sp = std::fmod(now + seed, sweepPeriod);
    if (sp < 0.92f) {
        float q = sp / 0.92f;
        float ease = q * q * (3.0f - 2.0f * q);
        float env = std::sin(3.14159265f * q);
        BYTE peak = special ? 112 : 82;
        BYTE a = (BYTE)(peak * env);

        if (g_bodyPath[type] == nullptr)
            g_bodyPath[type] = makeGemPath(type, 0.0f, 0.0f, 56.0f);

        Gdiplus::GraphicsState st = t_gp->Save();
        t_gp->TranslateTransform((Gdiplus::REAL)cx, (Gdiplus::REAL)cy);
        t_gp->ScaleTransform(k, k);
        t_gp->SetClip(g_bodyPath[type], Gdiplus::CombineModeIntersect);
        t_gp->RotateTransform(-24.0f);

        const float R = 56.0f;
        float y = -R * 1.55f + 3.10f * R * ease;
        float len = R * 3.5f;
        float bw = R * 0.56f;
        Gdiplus::RectF rect(-len * 0.5f, y - bw * 0.5f, len, bw);
        Gdiplus::Color c0(0, 255, 255, 255);
        Gdiplus::Color c1(a, 255, 255, 255);
        Gdiplus::LinearGradientBrush band(rect, c0, c0,
                                          Gdiplus::LinearGradientModeVertical);
        Gdiplus::Color cols[3] = { c0, c1, c0 };
        Gdiplus::REAL pos[3] = { 0.0f, 0.50f, 1.0f };
        band.SetInterpolationColors(cols, pos, 3);
        t_gp->FillRectangle(&band, rect);
        t_gp->Restore(st);
    }

    // 2) 两颗小星芒错峰闪烁
    if (g_sparkBmp == nullptr) buildSparkSprite();

    Gdiplus::Color tint = special ? Gdiplus::Color(255, 255, 244, 205)
                                  : Gdiplus::Color(255, 255, 255, 255);
    float positions[2][2] = {
        { 0.34f, -0.48f },
        { -0.34f, 0.34f }
    };
    for (int i = 0; i < 2; ++i) {
        float freq = (i == 0 ? 0.58f : 0.46f);
        float phase = std::fmod(now * freq + seed * (i == 0 ? 1.31f : 0.73f), 1.0f);
        float flash = std::pow(std::sin(3.14159265f * phase), 6.0f);
        float alpha = (special ? 235.0f : 185.0f) * flash;
        float size = bodyR * (i == 0 ? (special ? 0.38f : 0.30f)
                                     : (special ? 0.27f : 0.21f)) *
                      (0.82f + 0.28f * flash);
        drawTintedSprite(g_sparkBmp,
                         cx + bodyR * positions[i][0],
                         cy + bodyR * positions[i][1],
                         size, tint, alpha / 255.0f);
    }

    // 3) 恶鬼宝石额外有缓慢呼吸的金色光晕
    if (special) {
        float pulse = 0.5f + 0.5f * std::sin(now * 2.4f + seed);
        BYTE ga = (BYTE)(16 + 24 * pulse);
        fillSoftGlow(*t_gp, (Gdiplus::REAL)cx, (Gdiplus::REAL)cy,
                     bodyR * 1.12f, bodyR * 1.12f,
                     Gdiplus::Color(ga, 255, 218, 128),
                     Gdiplus::Color(0, 255, 218, 128));
    }
}

void drawGem(HDC dc, int cx, int cy, int type, double scale,
             double alpha, COLORREF under) {
    (void)dc;
    (void)under;
    if (type <= 0 || type > 7) return;
    if (g_gdiplusToken == 0) return;
    if (g_gemBmp[type] == nullptr) buildGemSprite(type);
    buildGemFastSprite(type);

    Gdiplus::Bitmap* src = g_gemFastBmp[type] != nullptr
                               ? g_gemFastBmp[type]
                               : g_gemBmp[type];
    const int srcSize = g_gemFastBmp[type] != nullptr ? g_gemFastSize : kSpriteS;

    int rad = (int)((kCell / 2.0 - 2.0) * scale);
    if (rad < 3) return;
    int d = rad * 2;
    Gdiplus::Rect dest(cx - rad, cy - rad, d, d);

    if (alpha >= 0.999) {
        t_gp->DrawImage(src, dest, 0.0f, 0.0f, (float)srcSize, (float)srcSize,
                        Gdiplus::UnitPixel);
        if (scale > 0.97 && scale < 1.03)
            drawGemIdleFx(cx, cy, type, rad);
        return;
    }

    // 消除动画：整体淡出
    Gdiplus::ImageAttributes attr;
    Gdiplus::ColorMatrix cm;
    std::memset(&cm, 0, sizeof(cm));
    cm.m[0][0] = 1.0f;
    cm.m[1][1] = 1.0f;
    cm.m[2][2] = 1.0f;
    cm.m[3][3] = (float)alpha;
    cm.m[4][4] = 1.0f;
    attr.SetColorMatrix(&cm, Gdiplus::ColorMatrixFlagsDefault,
                        Gdiplus::ColorAdjustTypeBitmap);
    t_gp->DrawImage(src, dest,
                    0.0f, 0.0f, (float)srcSize, (float)srcSize,
                    Gdiplus::UnitPixel, &attr);
}

void drawCellGem(HDC dc, const GameChrome& gc, int r, int c,
                 int type, double scale, double alpha) {
    int cx, cy;
    cellCenter(gc, r, c, cx, cy);
    drawGem(dc, cx, cy, type, scale, alpha, tileColor(r, c));
}

void initGemRender() {
    Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&g_gdiplusToken, &input, nullptr);
    for (int t = 1; t <= 7; ++t) {
        buildGemSprite(t);
        buildGemFastSprite(t);
    }
    buildSparkSprite();
    loadVolumeIcon();
}

void shutdownGemRender() {
    for (int t = 1; t <= 7; ++t) {
        delete g_gemFastBmp[t];
        g_gemFastBmp[t] = nullptr;
        delete g_gemBmp[t];
        g_gemBmp[t] = nullptr;
        if (g_gemStream[t] != nullptr) {
            g_gemStream[t]->Release();
            g_gemStream[t] = nullptr;
        }
        delete g_bodyPath[t];
        g_bodyPath[t] = nullptr;
    }
    delete g_sparkBmp;
    g_sparkBmp = nullptr;
    for (int t = 0; t < 2; ++t) {
        delete g_cellBmp[t];
        g_cellBmp[t] = nullptr;
    }
    delete g_boardLayer;
    g_boardLayer = nullptr;
    g_boardLayerW = g_boardLayerH = 0;
    g_boardLayerScale = 0.0;
    delete g_volumeIcon;
    g_volumeIcon = nullptr;
    if (g_volumeIconStream != nullptr) {
        g_volumeIconStream->Release();
        g_volumeIconStream = nullptr;
    }
    if (g_gdiplusToken != 0) {
        Gdiplus::GdiplusShutdown(g_gdiplusToken);
        g_gdiplusToken = 0;
    }
}

// ===================== 音效（内嵌 MP3，MCI 播放） =====================
// MP3 字节由 sfx_assets_embedded.cpp 提供，直接编译进 exe。
extern "C" const unsigned char* CoinSfxData(unsigned long long* size);
extern "C" const unsigned char* ButtonSfxData(unsigned long long* size);

typedef const unsigned char* (*SfxDataFn)(unsigned long long*);

struct SfxHandle {
    wchar_t path[MAX_PATH] = L"";
    bool ready = false;
};

SfxHandle g_coinSfx;
SfxHandle g_buttonSfx;
SfxHandle g_bgm;

// 全局音量（百分比 0~100）。
int g_volumePct = 80;

// 把 MP3 字节写到 exe 同目录并用 MCI 打开，返回是否就绪。
bool initSfxFromData(SfxHandle& h, const unsigned char* data,
                     unsigned long long size, const wchar_t* filename,
                     const wchar_t* alias) {
    if (data == nullptr || size == 0) return false;

    // 写到 exe 同目录（临时目录可能被沙箱/权限拒绝）。
    wchar_t exePath[MAX_PATH];
    DWORD exeLen = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (exeLen == 0 || exeLen >= MAX_PATH) return false;
    wchar_t* slash = wcsrchr(exePath, L'\\');
    if (slash != nullptr) *(slash + 1) = L'\0';
    wsprintfW(h.path, L"%s%s", exePath, filename);

    HANDLE fh = CreateFileW(h.path, GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (fh == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(fh, data, (DWORD)size, &written, nullptr);
    CloseHandle(fh);
    if (!ok || written != (DWORD)size) {
        DeleteFileW(h.path);
        h.path[0] = L'\0';
        return false;
    }

    std::wstring cmd = L"open \"";
    cmd += h.path;
    cmd += L"\" type mpegvideo alias ";
    cmd += alias;
    MCIERROR err = mciSendStringW(cmd.c_str(), nullptr, 0, nullptr);
    if (err != 0) {
        cmd = L"open \"";
        cmd += h.path;
        cmd += L"\" alias ";
        cmd += alias;
        err = mciSendStringW(cmd.c_str(), nullptr, 0, nullptr);
    }
    if (err != 0) {
        DeleteFileW(h.path);
        h.path[0] = L'\0';
        return false;
    }
    h.ready = true;
    return true;
}

// 从 C 数组取字节后走上面的初始化。
bool initSfx(SfxHandle& h, SfxDataFn getter, const wchar_t* filename,
             const wchar_t* alias) {
    unsigned long long size = 0;
    const unsigned char* data = getter(&size);
    return initSfxFromData(h, data, size, filename, alias);
}

void playSfx(const SfxHandle& h, const wchar_t* alias) {
    if (!h.ready) return;
    std::wstring stop = L"stop ";
    stop += alias;
    std::wstring seek = L"seek ";
    seek += alias;
    seek += L" to start";
    std::wstring play = L"play ";
    play += alias;
    mciSendStringW(stop.c_str(), nullptr, 0, nullptr);
    mciSendStringW(seek.c_str(), nullptr, 0, nullptr);
    mciSendStringW(play.c_str(), nullptr, 0, nullptr);
}

void shutdownSfx(SfxHandle& h, const wchar_t* alias) {
    if (h.ready) {
        std::wstring close = L"close ";
        close += alias;
        mciSendStringW(close.c_str(), nullptr, 0, nullptr);
        h.ready = false;
    }
    if (h.path[0] != L'\0') {
        DeleteFileW(h.path);
        h.path[0] = L'\0';
    }
}

void initCoinSfx() { initSfx(g_coinSfx, CoinSfxData, L"spring5_coin_sfx.mp3", L"coin_sfx"); }
void playCoinSfx() { playSfx(g_coinSfx, L"coin_sfx"); }
void shutdownCoinSfx() { shutdownSfx(g_coinSfx, L"coin_sfx"); }

void initButtonSfx() { initSfx(g_buttonSfx, ButtonSfxData, L"spring5_button_sfx.mp3", L"button_sfx"); }
void playButtonSfx() { playSfx(g_buttonSfx, L"button_sfx"); }
void shutdownButtonSfx() { shutdownSfx(g_buttonSfx, L"button_sfx"); }

// ===================== 背景音乐（RCDATA 资源，循环播放） =====================
// 背景音乐 7.67MB，用 bgm.rc 的 RCDATA 资源内嵌（windres 编译，避免超大 C++ 数组）。
const unsigned char* loadBgmResource(unsigned long long* size) {
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(101), MAKEINTRESOURCEW(10));
    if (res == nullptr) return nullptr;
    HGLOBAL hg = LoadResource(nullptr, res);
    if (hg == nullptr) return nullptr;
    if (size != nullptr) *size = (unsigned long long)SizeofResource(nullptr, res);
    return (const unsigned char*)LockResource(hg);
}

void initBgm() {
    unsigned long long size = 0;
    const unsigned char* data = loadBgmResource(&size);
    initSfxFromData(g_bgm, data, size, L"spring5_bgm.mp3", L"bgm");
}

void playBgm() {
    if (!g_bgm.ready) return;
    mciSendStringW(L"play bgm repeat", nullptr, 0, nullptr);
}

void shutdownBgm() { shutdownSfx(g_bgm, L"bgm"); }

// ===================== 音量（MCI setaudio，0~1000） =====================
void setVolume(int pct) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    g_volumePct = pct;
    int mciVol = pct * 10;
    wchar_t cmd[64];
    wsprintfW(cmd, L"setaudio coin_sfx volume to %d", mciVol);
    mciSendStringW(cmd, nullptr, 0, nullptr);
    wsprintfW(cmd, L"setaudio button_sfx volume to %d", mciVol);
    mciSendStringW(cmd, nullptr, 0, nullptr);
    wsprintfW(cmd, L"setaudio bgm volume to %d", mciVol);
    mciSendStringW(cmd, nullptr, 0, nullptr);
}

// ===================== 动画阶段工具 =====================
double stageDuration(Stage::Type t) {
    switch (t) {
    case Stage::SWAP:   return 0.15;
    case Stage::ERASE:  return 0.16;
    case Stage::DROP:   return 0.20;
    case Stage::REFILL: return 0.20;
    }
    return 0.15;
}

struct Drop { int col, fromR, toR; };

std::vector<Drop> computeDrops(const std::vector<std::vector<int>>& from,
                               const std::vector<std::vector<int>>& to) {
    std::vector<Drop> out;
    int n = (int)from.size();
    for (int col = 0; col < n; ++col) {
        std::vector<int> fr, tr;
        for (int r = n - 1; r >= 0; --r) if (from[r][col] != 0) fr.push_back(r);
        for (int r = n - 1; r >= 0; --r) if (to[r][col] != 0) tr.push_back(r);
        int k = (int)std::min(fr.size(), tr.size());
        for (int i = 0; i < k; ++i) {
            Drop d;
            d.col = col;
            d.fromR = fr[(size_t)i];
            d.toR = tr[(size_t)i];
            out.push_back(d);
        }
    }
    return out;
}

// ===================== 主菜单 =====================
void drawButtonBase(HDC dc, const Rect& r, const char* label,
                    bool hover, bool disabled, COLORREF accent, bool solid) {
    COLORREF bg, edge, txt;
    if (disabled) {
        bg = RGB(0xC9, 0xD5, 0xD7);
        edge = RGB(0xA3, 0xB3, 0xB6);
        txt = RGB(0x4E, 0x63, 0x68);
    } else if (solid) {
        bg = hover ? mix(accent, RGB(0xFF, 0xFF, 0xFF), 0.14) : accent;
        edge = mix(accent, RGB(0x00, 0x00, 0x00), 0.36);
        txt = RGB(0xFF, 0xFF, 0xFF);
    } else {
        bg = mix(RGB(0xFF, 0xFF, 0xFF), accent, hover ? 0.42 : 0.24);
        edge = mix(accent, RGB(0xFF, 0xFF, 0xFF), hover ? 0.0 : 0.25);
        txt = mix(accent, RGB(0x08, 0x22, 0x2C), 0.62);
    }

    int x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
    // 投影：让按钮「浮」起来，边界更清楚
    fillRound(dc, x0, y0 + 4, x1, y1 + 5, r.h / 2,
              mix(bg, RGB(0x3A, 0x4A, 0x4A), disabled ? 0.10 : 0.35));
    fillRound(dc, x0, y0, x1, y1, r.h / 2, bg);
    if (solid && !disabled) {
        // 上亮下暗，做出一点厚度
        fillRound(dc, x0 + 3, y0 + 3, x1 - 3, y0 + r.h / 2 - 2, (r.h / 2) - 4,
                  mix(bg, RGB(0xFF, 0xFF, 0xFF), 0.22));
    }
    strokeRound(dc, x0, y0, x1, y1, r.h / 2, edge, 2);

    drawTextC(dc, (x0 + x1) / 2, (y0 + y1) / 2 - 14,
              label, txt, solid ? 22 : 18, true);
}

// 音量滑块（菜单和游戏共用）：图标 + 轨道 + 圆点 + 百分比。
void drawVolumeSlider(HDC dc, const Rect& vs) {
    if (t_gp != nullptr && g_volumeIcon != nullptr) {
        const int isz = 22;
        Gdiplus::Rect dest(vs.x - 34, vs.y + 1, isz, isz);
        t_gp->DrawImage(g_volumeIcon, dest, 0, 0,
                        (Gdiplus::REAL)g_volumeIcon->GetWidth(),
                        (Gdiplus::REAL)g_volumeIcon->GetHeight(),
                        Gdiplus::UnitPixel);
    } else {
        drawTextC(dc, vs.x - 34, vs.y + 4, "音量", kInkSoft, 14);
    }
    fillRound(dc, vs.x, vs.y + 9, vs.x + vs.w, vs.y + 17, 4, RGB(0xD8, 0xE4, 0xE6));
    int fw = (int)(vs.w * g_volumePct / 100.0);
    if (fw > 4)
        fillRound(dc, vs.x, vs.y + 9, vs.x + fw, vs.y + 17, 4, kCoral);
    int kx = vs.x + (int)(vs.w * g_volumePct / 100.0);
    fillEllipse(dc, kx - 9, vs.y + 4, kx + 9, vs.y + 22, RGB(0xFF, 0xFF, 0xFF));
    strokeRound(dc, kx - 9, vs.y + 4, kx + 9, vs.y + 22, 9, kCoral, 2);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d%%", g_volumePct);
    drawTextC(dc, vs.x + vs.w + 34, vs.y + 4, buf, kInkSoft, 14);
}

void drawMenu(HDC dc, int w, int h) {
    MenuChrome mc = menuChrome(w, h);

    // 标题
    drawTextC(dc, w / 2, 74, "海风宝石", kInkDeep, 60, true);
    drawTextC(dc, w / 2, 154, "数据结构综合实训 · 三消小游戏", kInk, 18);

    // 面板
    fillRound(dc, mc.panel.x - 2, mc.panel.y + 6,
              mc.panel.x + mc.panel.w + 2, mc.panel.y + mc.panel.h + 10,
              22, RGB(0xE7, 0xDE, 0xC8));
    fillRound(dc, mc.panel.x, mc.panel.y,
              mc.panel.x + mc.panel.w, mc.panel.y + mc.panel.h,
              22, kCard);
    strokeRound(dc, mc.panel.x, mc.panel.y,
                mc.panel.x + mc.panel.w, mc.panel.y + mc.panel.h,
                22, kCardEdge, 2);

    drawTextC(dc, w / 2, mc.panel.y + 24, "选 择 关 卡", kInkDeep, 21, true);

    // 关卡卡片：数值全部来自 core 的 get_level_cfg()
    char buf[128];
    const int n = levelCount();
    for (int i = 0; i < n; ++i) {
        const Rect& r = mc.diff[i];
        bool on = (ui.levelSel == i);
        bool hover = (ui.hoverMenu == i);

        COLORREF bg = on ? RGB(0xFF, 0xF2, 0xEA)
                         : (hover ? RGB(0xF4, 0xFB, 0xFC) : RGB(0xF8, 0xFC, 0xFD));
        COLORREF edge = on ? kCoral : (hover ? mix(kCardEdge, kSky, 0.4) : kCardEdge);

        fillRound(dc, r.x, r.y + 2, r.x + r.w, r.y + r.h + 4, 16,
                  RGB(0xE9, 0xE2, 0xD0));
        fillRound(dc, r.x, r.y, r.x + r.w, r.y + r.h, 16, bg);
        strokeRound(dc, r.x, r.y, r.x + r.w, r.y + r.h, 16, edge, on ? 3 : 2);

        const level_cfg& c = ui.g->get_level_cfg(i + 1);

        // 关卡名：太长就自动缩字号，保证不超出卡片
        int nameSize = 19;
        while (nameSize > 12 && textWidth(dc, c.name, nameSize, true) > r.w - 12) --nameSize;
        drawTextC(dc, r.x + r.w / 2, r.y + 10, c.name,
                  on ? RGB(0xC2, 0x55, 0x3B) : kInkDeep, nameSize, true);

        if (c.target_score > 0)
            std::snprintf(buf, sizeof(buf), "第%d关·过关%u", i + 1, c.target_score);
        else
            std::snprintf(buf, sizeof(buf), "第%d关·无限模式", i + 1);
        drawTextC(dc, r.x + r.w / 2, r.y + 38, buf,
                  on ? RGB(0xA8, 0x5C, 0x44) : RGB(0x6C, 0x8E, 0x9A), 11, true);

        std::snprintf(buf, sizeof(buf), "每秒 -%u", c.drain_per_sec);
        drawTextC(dc, r.x + r.w / 2, r.y + 56, buf, kInkSoft, 11);

        if (c.move_limit > 0) std::snprintf(buf, sizeof(buf), "步数 %d", c.move_limit);
        else std::snprintf(buf, sizeof(buf), "步数不限");
        drawTextC(dc, r.x + r.w / 2, r.y + 72, buf, kInkSoft, 11);

        if (c.undo_limit < 0) std::snprintf(buf, sizeof(buf), "撤销无限");
        else if (c.undo_limit == 0) std::snprintf(buf, sizeof(buf), "禁止撤销");
        else std::snprintf(buf, sizeof(buf), "撤销 %d 次", c.undo_limit);
        drawTextC(dc, r.x + r.w / 2, r.y + 88, buf, kInkSoft, 11);

        if (on) {
            // 选中角标
            fillRound(dc, r.x + r.w - 34, r.y + 6, r.x + r.w - 12, r.y + 28, 11, kCoral);
            drawTextC(dc, r.x + r.w - 23, r.y + 8, "✓", RGB(0xFF, 0xFF, 0xFF), 12, true);
        }
    }

    // 开始按钮
    bool startHover = (ui.hoverMenu == n);
    drawButtonBase(dc, mc.start, "开 始 游 戏", startHover, false, kCoral, true);

    // 规则说明（和 core 实现保持一致）
    int ry = mc.panel.y + 278;
    drawTextC(dc, w / 2, ry, "横、竖连成 3 颗以上必消除；相交的横竖段合并结算（L / T / 十字）",
              RGB(0x3C, 0x6E, 0x7C), 14);
    drawTextC(dc, w / 2, ry + 23, "黑色「洪水宝石」：上下左右连成 3 颗即整组消除（任意形状）",
              RGB(0x2E, 0x3A, 0x46), 14, true);
    std::snprintf(buf, sizeof(buf), "每颗 %u 分 × 连击轮次；L/T/十字 每组 +%u，洪水组 +%u",
                  kPerGem, kSpecialBonus, kFloodBonus);
    drawTextC(dc, w / 2, ry + 46, buf, RGB(0x3C, 0x6E, 0x7C), 14);
    drawTextC(dc, w / 2, ry + 69, "每秒按关卡扣分，归零即结束；游戏内可撤销、可提示",
              RGB(0x6C, 0x96, 0xA0), 13);

    // 音量滑块
    drawVolumeSlider(dc, mc.volSlider);

    // 底部操作提示
    drawTextC(dc, w / 2, h - 62, "鼠标点击操作 · R 重开 · ESC 返回",
              RGB(0x5C, 0x86, 0x92), 14);
}

// ===================== 棋盘 =====================
void drawBoardCard(HDC dc, const GameChrome& gc) {
    int x0 = gc.ox - 18, y0 = gc.oy - 18;
    int x1 = gc.ox + gc.n * kCell + 18;
    int y1 = gc.oy + gc.n * kCell + 18;

    if (t_gp == nullptr) {
        fillRound(dc, x0 - 3, y0 + 5, x1 + 3, y1 + 9, 24,
                  RGB(0xEC, 0xE3, 0xCD));
        fillRound(dc, x0, y0, x1, y1, 24, kCard);
        strokeRound(dc, x0, y0, x1, y1, 24, kCardEdge, 2);
        return;
    }

    Gdiplus::Graphics& g = *t_gp;
    const float w = (float)(x1 - x0);
    const float h = (float)(y1 - y0);

    // 1) 柔和投影：多层低透明度阴影叠出悬浮感
    struct ShadowLayer { int expand; int dy; BYTE alpha; };
    const ShadowLayer shadows[3] = {
        { 5, 7, 24 }, { 9, 12, 14 }, { 14, 17, 8 }
    };
    for (const ShadowLayer& s : shadows) {
        Gdiplus::GraphicsPath* sp = gpRoundRect(
            (Gdiplus::REAL)(x0 - s.expand),
            (Gdiplus::REAL)(y0 - s.expand + s.dy),
            (Gdiplus::REAL)(x1 + s.expand),
            (Gdiplus::REAL)(y1 + s.expand + s.dy),
            30.0f + s.expand * 0.4f);
        Gdiplus::SolidBrush sb(Gdiplus::Color(s.alpha, 28, 74, 88));
        g.FillPath(&sb, sp);
        delete sp;
    }

    // 2) 珍珠海玻璃外框：暖白、浅青、细金过渡
    Gdiplus::GraphicsPath* frame = gpRoundRect(
        (Gdiplus::REAL)x0, (Gdiplus::REAL)y0,
        (Gdiplus::REAL)x1, (Gdiplus::REAL)y1, 27.0f);
    {
        Gdiplus::RectF fr((Gdiplus::REAL)x0, (Gdiplus::REAL)y0, w, h);
        Gdiplus::LinearGradientBrush baseBrush(
            fr, Gdiplus::Color(255, 255, 253, 248),
            Gdiplus::Color(255, 214, 239, 238),
            Gdiplus::LinearGradientModeForwardDiagonal);

        Gdiplus::Color stops[5] = {
            Gdiplus::Color(255, 255, 255, 252),
            Gdiplus::Color(255, 244, 250, 247),
            Gdiplus::Color(255, 226, 244, 242),
            Gdiplus::Color(255, 211, 235, 235),
            Gdiplus::Color(255, 246, 232, 202)
        };
        Gdiplus::REAL pos[5] = { 0.0f, 0.28f, 0.56f, 0.80f, 1.0f };
        baseBrush.SetInterpolationColors(stops, pos, 5);
        g.FillPath(&baseBrush, frame);

        Gdiplus::GraphicsState glossState = g.Save();
        g.SetClip(frame, Gdiplus::CombineModeReplace);
        Gdiplus::LinearGradientBrush topGloss(
            Gdiplus::RectF((Gdiplus::REAL)x0, (Gdiplus::REAL)y0,
                           w, h * 0.46f),
            Gdiplus::Color(82, 255, 255, 255),
            Gdiplus::Color(0, 255, 255, 255),
            Gdiplus::LinearGradientModeVertical);
        g.FillRectangle(&topGloss, (Gdiplus::REAL)x0, (Gdiplus::REAL)y0,
                        w, h * 0.46f);
        g.Restore(glossState);

        Gdiplus::LinearGradientBrush edgeBrush(
            fr, Gdiplus::Color(220, 255, 255, 255),
            Gdiplus::Color(210, 126, 198, 202),
            Gdiplus::LinearGradientModeForwardDiagonal);
        Gdiplus::Color edgeStops[3] = {
            Gdiplus::Color(230, 255, 255, 255),
            Gdiplus::Color(170, 116, 196, 202),
            Gdiplus::Color(210, 226, 198, 132)
        };
        Gdiplus::REAL edgePos[3] = { 0.0f, 0.58f, 1.0f };
        edgeBrush.SetInterpolationColors(edgeStops, edgePos, 3);
        Gdiplus::Pen edgePen(&edgeBrush, 2.2f);
        edgePen.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&edgePen, frame);
    }

    // 3) 内部海玻璃托盘：格子间隙会呈现为柔和的青绿色“嵌缝”
    const int ix0 = x0 + 11, iy0 = y0 + 11;
    const int ix1 = x1 - 11, iy1 = y1 - 11;
    Gdiplus::GraphicsPath* inner = gpRoundRect(
        (Gdiplus::REAL)ix0, (Gdiplus::REAL)iy0,
        (Gdiplus::REAL)ix1, (Gdiplus::REAL)iy1, 18.0f);
    {
        Gdiplus::RectF ir((Gdiplus::REAL)ix0, (Gdiplus::REAL)iy0,
                          (Gdiplus::REAL)(ix1 - ix0),
                          (Gdiplus::REAL)(iy1 - iy0));
        Gdiplus::LinearGradientBrush trayBrush(
            ir, Gdiplus::Color(255, 178, 214, 209),
            Gdiplus::Color(255, 226, 241, 234),
            Gdiplus::LinearGradientModeVertical);
        g.FillPath(&trayBrush, inner);

        Gdiplus::GraphicsState innerState = g.Save();
        g.SetClip(inner, Gdiplus::CombineModeReplace);

        Gdiplus::Pen innerShadow(Gdiplus::Color(42, 20, 76, 82), 9.0f);
        innerShadow.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&innerShadow, inner);

        Gdiplus::GraphicsPath* highlight = gpRoundRect(
            (Gdiplus::REAL)(ix0 + 2), (Gdiplus::REAL)(iy0 + 2),
            (Gdiplus::REAL)(ix1 - 2), (Gdiplus::REAL)(iy1 - 2), 16.0f);
        Gdiplus::Pen innerLight(Gdiplus::Color(92, 255, 255, 255), 1.6f);
        innerLight.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&innerLight, highlight);
        delete highlight;

        g.Restore(innerState);
    }

    // 4) 外框上缓慢流动的柔光，只在 18px 边框区域内显示，不遮挡宝石
    {
        Gdiplus::GraphicsPath ring;
        ring.AddPath(frame, FALSE);
        ring.AddPath(inner, FALSE);
        ring.SetFillMode(Gdiplus::FillModeAlternate);

        Gdiplus::GraphicsState ringState = g.Save();
        g.SetClip(&ring, Gdiplus::CombineModeReplace);

        const float period = 6.2f;
        float q = std::fmod((float)ui.time / period, 1.0f);
        float travel = w + 260.0f;
        float cxTop = (float)x0 - 130.0f + q * travel;
        float slope = h * 0.24f;
        float bandW = 62.0f;

        Gdiplus::PointF band[4] = {
            Gdiplus::PointF(cxTop, (Gdiplus::REAL)(y0 - 30)),
            Gdiplus::PointF(cxTop + bandW, (Gdiplus::REAL)(y0 - 30)),
            Gdiplus::PointF(cxTop + bandW + slope, (Gdiplus::REAL)(y1 + 30)),
            Gdiplus::PointF(cxTop + slope, (Gdiplus::REAL)(y1 + 30))
        };
        Gdiplus::GraphicsPath bandPath;
        bandPath.AddPolygon(band, 4);

        Gdiplus::PathGradientBrush shimmer(&bandPath);
        shimmer.SetCenterColor(Gdiplus::Color(30, 255, 255, 255));
        Gdiplus::Color shimmerEdge[1] = { Gdiplus::Color(0, 255, 255, 255) };
        INT edgeCount = 1;
        shimmer.SetSurroundColors(shimmerEdge, &edgeCount);
        g.FillPath(&shimmer, &bandPath);

        g.Restore(ringState);
    }

    delete inner;
    delete frame;
}

void drawSelectRing(HDC dc, const GameChrome& gc, int r, int c, COLORREF accent) {
    int x = gc.ox + c * kCell;
    int y = gc.oy + r * kCell;
    double pulse = 0.5 + 0.5 * std::sin(ui.time * 6.0);
    strokeRound(dc, x + 3, y + 3, x + kCell - 3, y + kCell - 3, 12,
                mix(accent, RGB(0xFF, 0xFF, 0xFF), 0.25 * pulse), 3);
    strokeRound(dc, x + 1, y + 1, x + kCell - 1, y + kCell - 1, 14,
                mix(accent, RGB(0xFF, 0xFF, 0xFF), 0.55), 1);
}

void drawHint(HDC dc, const GameChrome& gc) {
    if (ui.hintTimer <= 0.0) return;
    if (ui.hint_r1 < 0 || ui.hint_r2 < 0) return;
    double a = clamp01(ui.hintTimer / 3.0);
    COLORREF c = mix(RGB(0xEF, 0xF8, 0xF7), kMint, a);
    drawSelectRing(dc, gc, ui.hint_r1, ui.hint_c1, c);
    drawSelectRing(dc, gc, ui.hint_r2, ui.hint_c2, c);

    int ax, ay, bx, by;
    cellCenter(gc, ui.hint_r1, ui.hint_c1, ax, ay);
    cellCenter(gc, ui.hint_r2, ui.hint_c2, bx, by);
    drawLine(dc, ax, ay, bx, by, mix(RGB(0xF2, 0xFA, 0xF9), c, a), 2);
}

void buildCellSprites() {
    if (g_cellBmp[0] != nullptr) return;

    for (int variant = 0; variant < 2; ++variant) {
        Gdiplus::Bitmap* bmp =
            new Gdiplus::Bitmap(128, 128, PixelFormat32bppARGB);
        Gdiplus::Graphics g(bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.ScaleTransform(2.0f, 2.0f);

        Gdiplus::GraphicsPath* tile = gpRoundRect(3.0f, 3.0f, 61.0f, 61.0f, 13.0f);

        Gdiplus::Color top = variant == 0
            ? Gdiplus::Color(255, 255, 253, 247)
            : Gdiplus::Color(255, 251, 246, 235);
        Gdiplus::Color mid = variant == 0
            ? Gdiplus::Color(255, 246, 239, 226)
            : Gdiplus::Color(255, 239, 230, 214);
        Gdiplus::Color bottom = variant == 0
            ? Gdiplus::Color(255, 232, 221, 201)
            : Gdiplus::Color(255, 224, 211, 190);

        Gdiplus::LinearGradientBrush body(
            Gdiplus::RectF(3.0f, 3.0f, 58.0f, 58.0f),
            top, bottom, Gdiplus::LinearGradientModeVertical);
        Gdiplus::Color stops[3] = { top, mid, bottom };
        Gdiplus::REAL positions[3] = { 0.0f, 0.52f, 1.0f };
        body.SetInterpolationColors(stops, positions, 3);
        g.FillPath(&body, tile);

        Gdiplus::GraphicsState st = g.Save();
        g.SetClip(tile, Gdiplus::CombineModeReplace);

        Gdiplus::LinearGradientBrush gloss(
            Gdiplus::RectF(3.0f, 3.0f, 58.0f, 27.0f),
            Gdiplus::Color(72, 255, 255, 255),
            Gdiplus::Color(0, 255, 255, 255),
            Gdiplus::LinearGradientModeVertical);
        g.FillRectangle(&gloss, 3.0f, 3.0f, 58.0f, 27.0f);

        Gdiplus::LinearGradientBrush bottomWarmth(
            Gdiplus::RectF(3.0f, 42.0f, 58.0f, 19.0f),
            Gdiplus::Color(0, 176, 139, 88),
            Gdiplus::Color(24, 176, 139, 88),
            Gdiplus::LinearGradientModeVertical);
        g.FillRectangle(&bottomWarmth, 3.0f, 42.0f, 58.0f, 19.0f);
        g.Restore(st);

        Gdiplus::Pen rim(Gdiplus::Color(variant == 0 ? 58 : 72, 150, 132, 102),
                         1.15f);
        rim.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&rim, tile);

        Gdiplus::Pen innerLight(Gdiplus::Color(120, 255, 255, 255), 0.8f);
        innerLight.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&innerLight, tile);

        delete tile;
        g_cellBmp[variant] = bmp;
    }
}

void drawBoardTiles(HDC dc, const GameChrome& gc) {
    const int n = gc.n;
    if (t_gp != nullptr) buildCellSprites();

    // 格子底：使用预渲染的珍珠渐变贴片；GDI 回退时使用纯色圆角块。
    for (int r = 0; r < n; ++r) {
        for (int c = 0; c < n; ++c) {
            int x = gc.ox + c * kCell;
            int y = gc.oy + r * kCell;
            if (t_gp != nullptr && g_cellBmp[(r + c) & 1] != nullptr) {
                Gdiplus::Rect dest(x, y, kCell, kCell);
                t_gp->DrawImage(g_cellBmp[(r + c) & 1], dest,
                                0.0f, 0.0f, 128.0f, 128.0f,
                                Gdiplus::UnitPixel);
            } else {
                fillRound(dc, x + 3, y + 3, x + kCell - 3, y + kCell - 3, 12,
                          tileColor(r, c));
            }
        }
    }
}

void drawGrid(HDC dc, const GameChrome& gc) {
    const int n = gc.n;
    if (t_gp != nullptr) buildCellSprites();

    if (!ui.animating) {
        bool falling = ui.introT < 1.0;
        if (falling && t_gp) {
            // 入场下落时裁掉棋盘上方，宝石像是从棋盘外掉进来
            t_gp->SetClip(Gdiplus::Rect(gc.ox - 4, gc.oy - 4,
                                        n * kCell + 8, n * kCell + 8));
        }
        for (int r = 0; r < n; ++r) {
            for (int c = 0; c < n; ++c) {
                int type = ui.dispBoard[(size_t)r][(size_t)c];
                bool selected = (r == ui.sel_r && c == ui.sel_c);
                double sc = selected ? 1.045 + 0.012 * std::sin(ui.time * 6.0)
                                     : 1.0;
                if (!falling) {
                    drawCellGem(dc, gc, r, c, type, sc, 1.0);
                    continue;
                }
                int cx, cy;
                cellCenter(gc, r, c, cx, cy);
                // 所有宝石保持行列间距，从棋盘上方一起加速滑落
                double p = clamp01(ui.introT);
                double e = p * p;  // easeInQuad
                int startOff = (r + 2) * kCell;
                cy -= (int)((1.0 - e) * startOff);
                drawGem(dc, cx, cy, type, sc, 1.0, tileColor(r, c));
            }
        }
        if (falling && t_gp) t_gp->ResetClip();

        if (!falling) {
            if (ui.sel_r >= 0) drawSelectRing(dc, gc, ui.sel_r, ui.sel_c, kCoral);
            drawHint(dc, gc);
        }
        return;
    }

    const Stage& st = ui.move.stages[ui.curStage];
    double t = clamp01(ui.tStage);
    double e = t * t * (3 - 2 * t);

    if (st.type == Stage::SWAP) {
        for (int r = 0; r < n; ++r) {
            for (int c = 0; c < n; ++c) {
                bool end = (r == st.r1 && c == st.c1) || (r == st.r2 && c == st.c2);
                if (!end)
                    drawCellGem(dc, gc, r, c, ui.prevGrid[(size_t)r][(size_t)c], 1.0, 1.0);
            }
        }
        int ax, ay, bx, by;
        cellCenter(gc, st.r1, st.c1, ax, ay);
        cellCenter(gc, st.r2, st.c2, bx, by);
        int dx = (int)((bx - ax) * e);
        int dy = (int)((by - ay) * e);
        drawGem(dc, ax + dx, ay + dy, ui.prevGrid[(size_t)st.r1][(size_t)st.c1], 1.0, 1.0,
                tileColor(st.r1, st.c1));
        drawGem(dc, bx - dx, by - dy, ui.prevGrid[(size_t)st.r2][(size_t)st.c2], 1.0, 1.0,
                tileColor(st.r2, st.c2));
        return;
    }

    if (st.type == Stage::ERASE) {
        for (int r = 0; r < n; ++r) {
            for (int c = 0; c < n; ++c) {
                bool erased = false;
                for (size_t i = 0; i < st.cells.size(); ++i) {
                    if (st.cells[i].x == r && st.cells[i].y == c) {
                        erased = true;
                        break;
                    }
                }
                if (erased) {
                    // 缩小 + 淡出（往格子底色上叠）
                    drawCellGem(dc, gc, r, c, ui.prevGrid[(size_t)r][(size_t)c],
                                1.0 - 0.45 * t, 1.0 - t);
                } else {
                    drawCellGem(dc, gc, r, c, ui.prevGrid[(size_t)r][(size_t)c], 1.0, 1.0);
                }
            }
        }
        return;
    }

    if (st.type == Stage::DROP) {
        std::vector<Drop> drops = computeDrops(ui.prevGrid, st.grid);
        std::vector<char> moving((size_t)(n * n), 0);
        for (size_t i = 0; i < drops.size(); ++i) {
            if (drops[i].fromR != drops[i].toR)
                moving[(size_t)(drops[i].fromR * n + drops[i].col)] = 1;
        }
        for (int r = 0; r < n; ++r) {
            for (int c = 0; c < n; ++c) {
                if (!moving[(size_t)(r * n + c)])
                    drawCellGem(dc, gc, r, c, ui.prevGrid[(size_t)r][(size_t)c], 1.0, 1.0);
            }
        }
        double ge = t * t;  // 重力：越落越快
        for (size_t i = 0; i < drops.size(); ++i) {
            const Drop& d = drops[i];
            if (d.fromR == d.toR) continue;
            int cx = gc.ox + d.col * kCell + kCell / 2;
            double yr = d.fromR + (d.toR - d.fromR) * ge;
            int cy = gc.oy + (int)(yr * kCell) + kCell / 2;
            drawGem(dc, cx, cy, ui.prevGrid[(size_t)d.fromR][(size_t)d.col], 1.0, 1.0,
                    tileColor(d.toR, d.col));
        }
        return;
    }

    // REFILL：新宝石从棋盘顶部成排滑落（不再原地突然冒出来）
    std::vector<int> emptyTop((size_t)n, 0);
    for (int c = 0; c < n; ++c) {
        int cnt = 0;
        for (int r = 0; r < n; ++r) {
            if (ui.prevGrid[(size_t)r][(size_t)c] == 0) ++cnt;
            else break;  // 下落压缩后空格一定在每列最上方
        }
        emptyTop[(size_t)c] = cnt;
    }

    for (int r = 0; r < n; ++r) {
        for (int c = 0; c < n; ++c) {
            int oldType = ui.prevGrid[(size_t)r][(size_t)c];
            if (oldType != 0) drawCellGem(dc, gc, r, c, oldType, 1.0, 1.0);
        }
    }

    if (t_gp) {
        t_gp->SetClip(Gdiplus::Rect(gc.ox - 4, gc.oy - 4,
                                    n * kCell + 8, n * kCell + 8));
    }
    {
        double ge = t * t;  // 加速下落
        for (int c = 0; c < n; ++c) {
            int eCnt = emptyTop[(size_t)c];
            if (eCnt <= 0) continue;
            for (int r = 0; r < eCnt; ++r) {
                int type = st.grid[(size_t)r][(size_t)c];
                if (type == 0) continue;
                // 第 r 行的新宝石起始位置在棋盘外，整排保持间距一起落下
                double startRow = (double)(r - eCnt);
                double yr = startRow + (r - startRow) * ge;
                int cx = gc.ox + c * kCell + kCell / 2;
                int cy = gc.oy + (int)(yr * kCell) + kCell / 2;
                drawGem(dc, cx, cy, type, 1.0, 1.0, tileColor(r, c));
            }
        }
    }
    if (t_gp) t_gp->ResetClip();
}

// 棋盘外框、托盘和 64 个格子底纹都是静态内容。
// 预渲染成一张高清贴图，避免每帧重复创建大量渐变画刷和圆角路径。
void drawBoardLayer(HDC dc, const GameChrome& gc) {
    const int x0 = gc.ox - 18;
    const int y0 = gc.oy - 18;
    const int cw = gc.n * kCell + 36;
    const int ch = gc.n * kCell + 36;

    if (t_gp == nullptr) {
        drawBoardCard(dc, gc);
        drawBoardTiles(dc, gc);
        return;
    }

    const int pw = sx(cw);
    const int ph = sx(ch);
    if (g_boardLayer != nullptr &&
        (g_boardLayerW != pw || g_boardLayerH != ph ||
         g_boardLayerScale != g_scale)) {
        delete g_boardLayer;
        g_boardLayer = nullptr;
    }

    if (g_boardLayer == nullptr) {
        g_boardLayer = new Gdiplus::Bitmap(pw, ph, PixelFormat32bppARGB);
        Gdiplus::Graphics cacheG(g_boardLayer);
        cacheG.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        cacheG.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        cacheG.SetTextRenderingHint(
            Gdiplus::TextRenderingHintClearTypeGridFit);
        cacheG.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
        cacheG.ScaleTransform((Gdiplus::REAL)g_scale,
                              (Gdiplus::REAL)g_scale);

        Gdiplus::Graphics* oldGp = t_gp;
        t_gp = &cacheG;

        // 缓存图从卡片左上角 (0,0) 开始；格子相对卡片的位置保持不变。
        GameChrome localGc = gc;
        localGc.ox = 18;
        localGc.oy = 18;
        drawBoardCard(dc, localGc);
        drawBoardTiles(dc, localGc);

        t_gp = oldGp;
        g_boardLayerW = pw;
        g_boardLayerH = ph;
        g_boardLayerScale = g_scale;
    }

    Gdiplus::Rect dest(x0, y0, cw, ch);
    t_gp->DrawImage(g_boardLayer, dest, 0, 0, pw, ph,
                    Gdiplus::UnitPixel);
}

// ===================== HUD =====================
void drawHud(HDC dc, const GameChrome& gc, int h) {
    (void)h;
    char buf[128];
    const int curScore = ui.g ? (int)ui.g->get_score() : 0;
    const level_cfg* cfg = ui.g ? &ui.g->get_level_cfg(ui.g->get_level()) : nullptr;
    const int startScore = (cfg && cfg->start_score > 0) ? (int)cfg->start_score : 1;

    // 退出按钮（回主菜单）：实心深蓝，比小字清楚多了
    drawButtonBase(dc, gc.menu, "退出", ui.hoverGame == 3, false, kBtnMenu, true);

    // 积分卡
    Rect sc = gc.scoreCard;
    fillRound(dc, sc.x, sc.y + 4, sc.x + sc.w, sc.y + sc.h + 4, 18, RGB(0xD3, 0xDF, 0xDC));
    fillRound(dc, sc.x, sc.y, sc.x + sc.w, sc.y + sc.h, 18, kCard);
    strokeRound(dc, sc.x, sc.y, sc.x + sc.w, sc.y + sc.h, 18, kCardEdge, 2);

    drawTextAt(dc, sc.x + 18, sc.y + 8, "积分", kInkSoft, 14);
    if (cfg && cfg->target_score > 0) {
        char tb[32];
        std::snprintf(tb, sizeof(tb), "目标 %u", cfg->target_score);
        drawTextAt(dc, sc.x + sc.w - 18 - textWidth(dc, tb, 13, false), sc.y + 8,
                   tb, kInkSoft, 13);
    }

    std::snprintf(buf, sizeof(buf), "%d", curScore);
    COLORREF numColor = ui.scoreDead ? RGB(0xC2, 0x2F, 0x2F)
                                     : (curScore < startScore / 3 ? RGB(0xC8, 0x55, 0x2E)
                                                                  : kInkDeep);
    drawTextAt(dc, sc.x + 62, sc.y + 6, buf, numColor, 30, true);

    // 剩余积分进度条：直观表现「时间在流失」
    int bx0 = sc.x + 18;
    int bx1 = sc.x + sc.w - 18;
    int by0 = sc.y + 54;
    int by1 = sc.y + 61;
    fillRound(dc, bx0, by0, bx1, by1, 4, RGB(0xE4, 0xEC, 0xEC));
    double ratio = clamp01((double)curScore / (double)startScore);
    int fw = (int)((bx1 - bx0) * ratio);
    if (fw > 4) {
        bool lowScore = curScore < startScore / 3;
        COLORREF bar = RGB(0x3E, 0xA8, 0x8A);
        if (lowScore) {
            // 不再使用正弦呼吸动画：低积分时它会强制整个游戏画面持续重绘。
            bar = ui.scoreDead ? RGB(0xC8, 0x55, 0x2E)
                               : RGB(0xE3, 0x6A, 0x43);
        }
        fillRound(dc, bx0, by0, bx0 + fw, by1, 4, bar);
    }

    // 步数 / 连击卡
    Rect tc = gc.statCard;
    fillRound(dc, tc.x, tc.y + 4, tc.x + tc.w, tc.y + tc.h + 4, 18, RGB(0xD3, 0xDF, 0xDC));
    fillRound(dc, tc.x, tc.y, tc.x + tc.w, tc.y + tc.h, 18, kCard);
    strokeRound(dc, tc.x, tc.y, tc.x + tc.w, tc.y + tc.h, 18, kCardEdge, 2);

    drawTextAt(dc, tc.x + 18, tc.y + 10, "步数", kInkSoft, 13);
    unsigned mv = ui.g ? ui.g->get_moves() : 0u;
    int ml = ui.g ? ui.g->get_move_limit() : 0;
    if (ml > 0) std::snprintf(buf, sizeof(buf), "%u/%d", mv, ml);
    else std::snprintf(buf, sizeof(buf), "%u", mv);
    drawTextAt(dc, tc.x + 18, tc.y + 32, buf, kInkDeep, 24, true);

    drawTextAt(dc, tc.x + 108, tc.y + 10, "最高连击", kInkSoft, 13);
    std::snprintf(buf, sizeof(buf), "x%u", ui.g ? ui.g->get_max_combo() : 0u);
    drawTextAt(dc, tc.x + 108, tc.y + 32, buf, kInkDeep, 24, true);
}

void drawFootButtons(HDC dc, const GameChrome& gc) {
    char buf[64];

    int ulimit = ui.g ? ui.g->get_undo_limit() : 0;
    int uleft = ui.g ? ui.g->get_undo_left() : 0;
    if (ulimit < 0) std::snprintf(buf, sizeof(buf), "撤销 ∞");
    else std::snprintf(buf, sizeof(buf), "撤销 %d", uleft);
    bool undoDisabled = !(ui.g && ui.g->can_undo());
    drawButtonBase(dc, gc.undo, buf, ui.hoverGame == 0, undoDisabled, kBtnUndo, true);

    const char* restartLabel =
        (ui.g && ui.g->is_won() && ui.g->get_level() < ui.g->get_level_count())
            ? "下一关" : "重新开始";
    drawButtonBase(dc, gc.restart, restartLabel, ui.hoverGame == 1, false, kBtnRestart, true);
    drawButtonBase(dc, gc.hint, "提示", ui.hoverGame == 2, false, kBtnHint, true);

    // 底部一行小字：键位说明（放在按钮上方，不会被窗口裁掉）
    drawTextC(dc, (gc.undo.x + gc.hint.x + gc.hint.w) / 2, gc.undo.y - 21,
              "R 重开 · ESC 返回菜单", RGB(0x2F, 0x55, 0x64), 13, true);
}

// ===================== 特效 =====================
void drawFloats(HDC dc) {
    (void)dc;
    if (t_gp == nullptr) return;

    for (size_t i = 0; i < ui.floats.size(); ++i) {
        const FloatText& f = ui.floats[i];
        if (f.life <= 0) continue;

        double remain = clamp01(f.life / f.maxLife);
        double age = 1.0 - remain;
        double alpha = remain < 0.35 ? remain / 0.35 : 1.0;
        double pop = 1.0;
        if (age < 0.22) {
            double x = age / 0.22;
            const double c1 = 1.70158;
            const double c3 = c1 + 1.0;
            double ease = 1.0 + c3 * std::pow(x - 1.0, 3)
                              + c1 * std::pow(x - 1.0, 2);
            pop = 0.72 + 0.28 * ease;
        }

        int wd = textWidthCached(f.text.c_str(), f.size, true);
        const std::wstring& text = widenCached(f.text.c_str());
        BYTE a = (BYTE)(255.0 * alpha);
        BYTE shadowA = (BYTE)(150.0 * alpha);

        Gdiplus::GraphicsState st = t_gp->Save();
        t_gp->TranslateTransform((Gdiplus::REAL)f.x, (Gdiplus::REAL)f.y);
        t_gp->ScaleTransform((Gdiplus::REAL)pop, (Gdiplus::REAL)pop);

        Gdiplus::SolidBrush shadow(
            Gdiplus::Color(shadowA, 18, 55, 66));
        t_gp->DrawString(text.c_str(), (INT)text.size(), gpFont(f.size, true),
                         Gdiplus::PointF((Gdiplus::REAL)(-wd / 2 + 1.4f), 1.6f),
                         gpTextFormat(), &shadow);

        Gdiplus::SolidBrush brush(
            Gdiplus::Color(a, GetRValue(f.color), GetGValue(f.color),
                           GetBValue(f.color)));
        t_gp->DrawString(text.c_str(), (INT)text.size(), gpFont(f.size, true),
                         Gdiplus::PointF((Gdiplus::REAL)(-wd / 2.0f), 0.0f),
                         gpTextFormat(), &brush);
        t_gp->Restore(st);
    }
}

void drawToast(HDC dc, const GameChrome& gc) {
    if (ui.toastLife <= 0.0 || ui.toast.empty()) return;
    double a = clamp01(ui.toastLife / 0.9);
    int cx = gc.ox + gc.n * kCell / 2;
    int y = gc.oy - 50;
    int wd = textWidth(dc, ui.toast.c_str(), 16, true) + 32;
    fillRound(dc, cx - wd / 2, y - 8, cx + wd / 2, y + 26, 16,
              mix(kCard, kSky, 0.20));
    strokeRound(dc, cx - wd / 2, y - 8, cx + wd / 2, y + 26, 16,
                mix(kCardEdge, kSky, 0.5), 1);
    drawTextC(dc, cx, y - 4, ui.toast.c_str(), mix(kInk, kSky, 1.0 - a), 16, true);
}

void drawBanner(const GameChrome& gc) {
    if (t_gp == nullptr || ui.banner.life <= 0.0 || ui.banner.title.empty()) return;

    BannerText& b = ui.banner;
    double remain = clamp01(b.life / b.maxLife);
    double age = 1.0 - remain;
    double alpha = remain < 0.22 ? remain / 0.22 : 1.0;
    double pop = 1.0;
    if (age < 0.20) {
        double x = age / 0.20;
        const double c1 = 1.55;
        const double c3 = c1 + 1.0;
        double ease = 1.0 + c3 * std::pow(x - 1.0, 3)
                          + c1 * std::pow(x - 1.0, 2);
        pop = 0.76 + 0.24 * ease;
    }

    int cx = gc.ox + gc.n * kCell / 2;
    int cy = gc.oy + gc.n * kCell / 2 - 8;
    int titleW = textWidthCached(b.title.c_str(), 30, true);
    int subW = b.sub.empty() ? 0 : textWidthCached(b.sub.c_str(), 14, true);
    int pw = (std::max)(260, (std::max)(titleW, subW) + 72);
    int ph = b.sub.empty() ? 78 : 96;

    Gdiplus::GraphicsState st = t_gp->Save();
    t_gp->TranslateTransform((Gdiplus::REAL)cx, (Gdiplus::REAL)cy);
    t_gp->ScaleTransform((Gdiplus::REAL)pop, (Gdiplus::REAL)pop);

    Gdiplus::GraphicsPath* panel = gpRoundRect(
        (Gdiplus::REAL)(-pw / 2), (Gdiplus::REAL)(-ph / 2),
        (Gdiplus::REAL)(pw / 2), (Gdiplus::REAL)(ph / 2), 22.0f);

    Gdiplus::SolidBrush bg(Gdiplus::Color((BYTE)(214 * alpha), 13, 61, 82));
    t_gp->FillPath(&bg, panel);

    Gdiplus::Pen border(Gdiplus::Color((BYTE)(220 * alpha),
                                      GetRValue(b.color), GetGValue(b.color),
                                      GetBValue(b.color)), 2.0f);
    border.SetLineJoin(Gdiplus::LineJoinRound);
    t_gp->DrawPath(&border, panel);
    delete panel;

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    Gdiplus::RectF titleRect(-pw / 2.0f, b.sub.empty() ? -ph / 2.0f : -ph / 2.0f + 10,
                            (Gdiplus::REAL)pw, 42.0f);
    Gdiplus::SolidBrush titleBrush(
        Gdiplus::Color((BYTE)(255 * alpha), GetRValue(b.color),
                       GetGValue(b.color), GetBValue(b.color)));
    std::wstring title = widen(b.title.c_str());
    t_gp->DrawString(title.c_str(), (INT)title.size(), gpFont(30, true),
                     titleRect, &fmt, &titleBrush);

    if (!b.sub.empty()) {
        Gdiplus::RectF subRect(-pw / 2.0f, -ph / 2.0f + 52,
                               (Gdiplus::REAL)pw, 28.0f);
        Gdiplus::SolidBrush subBrush(Gdiplus::Color((BYTE)(232 * alpha),
                                                    244, 251, 252));
        std::wstring sub = widen(b.sub.c_str());
        t_gp->DrawString(sub.c_str(), (INT)sub.size(), gpFont(14, false),
                         subRect, &fmt, &subBrush);
    }

    t_gp->Restore(st);
}

void drawParticles() {
    if (t_gp == nullptr) return;

    for (size_t i = 0; i < ui.rings.size(); ++i) {
        const ShockRing& r = ui.rings[i];
        double p = 1.0 - clamp01(r.life / r.maxLife);
        double e = 1.0 - (1.0 - p) * (1.0 - p);
        float rad = (float)(r.r0 + (r.r1 - r.r0) * e);
        BYTE a = (BYTE)(78.0 * (1.0 - p));
        Gdiplus::Pen pen(Gdiplus::Color(a, GetRValue(r.color),
                                        GetGValue(r.color), GetBValue(r.color)),
                         (Gdiplus::REAL)(3.2 * (1.0 - p) + 0.7));
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        t_gp->DrawEllipse(&pen, (Gdiplus::REAL)(r.x - rad),
                          (Gdiplus::REAL)(r.y - rad),
                          rad * 2.0f, rad * 2.0f);
    }

    for (size_t i = 0; i < ui.particles.size(); ++i) {
        const Particle& p = ui.particles[i];
        double a = clamp01(p.life / p.maxLife);
        BYTE alpha = (BYTE)(145.0 * a);
        Gdiplus::Color c(alpha, GetRValue(p.color),
                         GetGValue(p.color), GetBValue(p.color));

        if (p.star) {
            drawTintedSprite(g_sparkBmp, (float)p.x, (float)p.y,
                             (float)(p.size * 3.2), c, a);
        } else {
            float s = (float)(p.size * (0.55 + 0.45 * a));
            Gdiplus::SolidBrush br(c);
            t_gp->FillEllipse(&br, (Gdiplus::REAL)(p.x - s * 0.5),
                              (Gdiplus::REAL)(p.y - s * 0.5), s, s);

            Gdiplus::Color core((BYTE)(alpha * 0.75), 255, 255, 255);
            Gdiplus::SolidBrush wb(core);
            float ws = s * 0.38f;
            t_gp->FillEllipse(&wb, (Gdiplus::REAL)(p.x - ws * 0.5),
                              (Gdiplus::REAL)(p.y - ws * 0.5), ws, ws);
        }
    }
}

void drawOverlay(HDC dc, const GameChrome& gc) {
    if (ui.g == nullptr) return;
    const bool won = ui.g->is_won();
    const bool over = ui.g->is_over();
    const bool stuck = ui.g->is_dead() && !won && !over;
    if (!won && !over && !stuck) return;

    int cx = gc.ox + gc.n * kCell / 2;
    int cy = gc.oy + gc.n * kCell / 2;
    char num[32];

    if (won || over) {
        const int pw = 430, ph = 226;
        int x0 = cx - pw / 2, y0 = cy - ph / 2;

        fillRound(dc, x0 - 3, y0 + 6, x0 + pw + 3, y0 + ph + 10, 24,
                  RGB(0xD8, 0xCE, 0xB6));
        fillRound(dc, x0, y0, x0 + pw, y0 + ph, 24, RGB(0xFF, 0xFC, 0xF5));
        strokeRound(dc, x0, y0, x0 + pw, y0 + ph, 24,
                    mix(kCardEdge, kCoral, 0.28), 2);

        const bool lastLevel = ui.g->get_level() >= ui.g->get_level_count();
        if (won) {
            drawTextC(dc, cx, y0 + 22,
                      lastLevel ? "全部通关 · 太棒了" : "过关 · 太棒了",
                      RGB(0xB9, 0x57, 0x3E), 24, true);
            std::snprintf(num, sizeof(num), "达到目标 %u 分", ui.g->get_target_score());
            drawTextC(dc, cx, y0 + 58, num, kInk, 14);
        } else {
            drawTextC(dc, cx, y0 + 22, "本局结束 · 你已经很棒了",
                      RGB(0xB9, 0x57, 0x3E), 24, true);
            const char* sub =
                (ui.g->get_over_reason() == 2)
                    ? "步数用完了，换一关或再来一次。"
                    : (ui.endPraise.empty() ? "休息一下，下一局会更顺手。"
                                            : ui.endPraise.c_str());
            drawTextC(dc, cx, y0 + 58, sub, kInk, 14);
        }

        struct StatItem { const char* label; int value; };
        StatItem items[4] = {
            { "最高积分", ui.finalScore },
            { "最高连击", (int)(ui.g ? ui.g->get_max_combo() : 0u) },
            { "单次得分", ui.bestGain },
            { "消除宝石", ui.totalErased }
        };

        const int cardW = 88, cardH = 58, gap = 10;
        int totalW = 4 * cardW + 3 * gap;
        int sx0 = cx - totalW / 2;
        for (int i = 0; i < 4; ++i) {
            int ix = sx0 + i * (cardW + gap);
            int iy = y0 + 90;
            fillRound(dc, ix, iy, ix + cardW, iy + cardH, 14,
                      RGB(0xED, 0xF6, 0xF3));
            strokeRound(dc, ix, iy, ix + cardW, iy + cardH, 14,
                        RGB(0xCF, 0xE3, 0xDE), 1);
            drawTextC(dc, ix + cardW / 2, iy + 9, items[i].label, kInkSoft, 11);
            std::snprintf(num, sizeof(num), "%d", items[i].value);
            drawTextC(dc, ix + cardW / 2, iy + 28, num, kInkDeep, 20, true);
        }

        if (won && !lastLevel)
            drawTextC(dc, cx, y0 + 170, "点下方绿色「下一关」，或按 N 继续",
                      RGB(0x4F, 0x7E, 0x78), 14, true);
        else
            drawTextC(dc, cx, y0 + 170, "点下方绿色「重新开始」，或按 R 再来一局",
                      RGB(0x4F, 0x7E, 0x78), 14, true);
        drawTextC(dc, cx, y0 + 195, "ESC 返回菜单", RGB(0x8F, 0xAB, 0xB2), 12);
        return;
    }

    const char* title = "没有可消的步了";
    const char* subA = "试试「撤销」回退一步";
    const char* subB = "或点「重新开始」";
    const int pw = 344, ph = 152;

    fillRound(dc, cx - pw / 2 - 3, cy - ph / 2 + 5, cx + pw / 2 + 3, cy + ph / 2 + 9,
              22, RGB(0xD8, 0xCE, 0xB6));
    fillRound(dc, cx - pw / 2, cy - ph / 2, cx + pw / 2, cy + ph / 2, 22, kCard);
    strokeRound(dc, cx - pw / 2, cy - ph / 2, cx + pw / 2, cy + ph / 2, 22,
                mix(kCardEdge, kSky, 0.45), 2);

    drawTextC(dc, cx, cy - ph / 2 + 26, title, kInkDeep, 25, true);
    drawTextC(dc, cx, cy - 6, subA, kInk, 15);
    drawTextC(dc, cx, cy + 20, subB, kInkSoft, 14);
    drawTextC(dc, cx, cy + 52, "R 重开 · ESC 返回菜单", RGB(0x8F, 0xAB, 0xB2), 12);
}

// ===================== 游戏静态层缓存 =====================
// 背景 + 棋盘底板 + HUD + 底部按钮在对局中很少变化（只有分数/步数/撤销/
// 悬停等状态变化时重建）。把它们一次性烘焙进物理分辨率位图，动画期间
// 每帧只需要一次 BitBlt + 画宝石/特效，而不是几十个 GDI+ 圆角、渐变和文字。
uint64_t sceneHashAdd(uint64_t h, uint64_t v) {
    h ^= v;
    h *= 1099511628211ull;
    return h;
}

struct SceneCache {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ oldBmp = nullptr;
    int w = 0, h = 0, pw = 0, ph = 0;
    double scale = 0.0;
    uint64_t key = 0;
    bool built = false;
};
SceneCache g_scene;

void destroySceneCache() {
    if (g_scene.dc != nullptr) {
        if (g_scene.oldBmp != nullptr) SelectObject(g_scene.dc, g_scene.oldBmp);
        DeleteDC(g_scene.dc);
        g_scene.dc = nullptr;
    }
    if (g_scene.bmp != nullptr) {
        DeleteObject(g_scene.bmp);
        g_scene.bmp = nullptr;
    }
    g_scene.oldBmp = nullptr;
    g_scene.built = false;
}

uint64_t gameSceneKey(int w, int h, int pw, int ph) {
    uint64_t k = 1469598103934665603ull;
    k = sceneHashAdd(k, (uint64_t)(uint32_t)w);
    k = sceneHashAdd(k, (uint64_t)(uint32_t)h);
    k = sceneHashAdd(k, (uint64_t)(uint32_t)pw);
    k = sceneHashAdd(k, (uint64_t)(uint32_t)ph);
    k = sceneHashAdd(k, (uint64_t)(long long)(g_scale * 1000.0 + 0.5));
    k = sceneHashAdd(k, (uint64_t)(uint32_t)(ui.hoverGame + 2));
    k = sceneHashAdd(k, (uint64_t)(uint32_t)(ui.g ? (int)ui.g->get_score() : 0));
    k = sceneHashAdd(k, (uint64_t)(uint32_t)(ui.g ? (int)ui.g->get_level_cfg(ui.g->get_level()).start_score : 0));
    k = sceneHashAdd(k, (uint64_t)(ui.scoreDead ? 1 : 0));
    k = sceneHashAdd(k, (uint64_t)(ui.g ? ui.g->get_moves() : 0u));
    k = sceneHashAdd(k, (uint64_t)(ui.g ? ui.g->get_max_combo() : 0u));
    k = sceneHashAdd(k, (uint64_t)(uint32_t)(ui.g ? ui.g->get_undo_left() : 0));
    k = sceneHashAdd(k, (uint64_t)(ui.g && ui.g->can_undo() ? 1 : 0));
    k = sceneHashAdd(k, (uint64_t)(uintptr_t)ui.g);
    return k;
}

void ensureGameScene(HDC ref, int w, int h, int pw, int ph) {
    uint64_t key = gameSceneKey(w, h, pw, ph);
    if (g_scene.built && g_scene.key == key &&
        g_scene.w == w && g_scene.h == h &&
        g_scene.pw == pw && g_scene.ph == ph &&
        g_scene.scale == g_scale) {
        return;
    }

    if (g_scene.dc == nullptr || g_scene.pw != pw || g_scene.ph != ph) {
        destroySceneCache();
        g_scene.dc = CreateCompatibleDC(ref);
        g_scene.bmp = CreateCompatibleBitmap(ref, pw, ph);
        g_scene.oldBmp = SelectObject(g_scene.dc, g_scene.bmp);
        g_scene.pw = pw;
        g_scene.ph = ph;
    }

    ensureBackdrop(ref, w, h, pw, ph);
    BitBlt(g_scene.dc, 0, 0, pw, ph, g_bg.dc, 0, 0, SRCCOPY);

    SetMapMode(g_scene.dc, MM_ANISOTROPIC);
    SetWindowExtEx(g_scene.dc, w, h, nullptr);
    SetViewportExtEx(g_scene.dc, pw, ph, nullptr);

    {
        Gdiplus::Graphics sceneGp(g_scene.dc);
        sceneGp.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        sceneGp.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        sceneGp.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        sceneGp.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);

        Gdiplus::Graphics* saved = t_gp;
        t_gp = &sceneGp;

        GameChrome gc = gameChrome(w, h);
        drawBoardLayer(g_scene.dc, gc);
        drawHud(g_scene.dc, gc, h);
        drawFootButtons(g_scene.dc, gc);

        t_gp = saved;
    }
    SetMapMode(g_scene.dc, MM_TEXT);

    g_scene.w = w;
    g_scene.h = h;
    g_scene.scale = g_scale;
    g_scene.key = key;
    g_scene.built = true;
}

void drawGame(HDC dc, int w, int h) {
    // 静态层（背景+棋盘底板+HUD+底部按钮）已由 ensureGameScene 画好并
    // BitBlt 到帧缓冲；这里只画会动的宝石、特效和浮层。
    GameChrome gc = gameChrome(w, h);
    drawGrid(dc, gc);
    drawParticles();
    drawBanner(gc);
    drawToast(dc, gc);
    drawFloats(dc);
    drawOverlay(dc, gc);
    drawVolumeSlider(dc, gc.volSlider);
}

// ===================== 帧合成 =====================
void buildFrame(HDC dc, int w, int h) {
    ui.cw = w;
    ui.ch = h;
    // 物理背景已在 WM_PAINT 设置映射模式前直接 BitBlt 到帧缓冲。

    if (ui.state == AppState::Menu) drawMenu(dc, w, h);
    else drawGame(dc, w, h);
}

// ===================== 逻辑更新 =====================
std::vector<std::vector<int>> snapBoard(const board& b) {
    int n = b.get_size();
    std::vector<std::vector<int>> res((size_t)n, std::vector<int>((size_t)n, 0));
    for (int r = 0; r < n; ++r)
        for (int c = 0; c < n; ++c)
            res[(size_t)r][(size_t)c] = b.gem_at(r, c);
    return res;
}

void pushFloat(double x, double y, const char* text, COLORREF color, int size) {
    FloatText f;
    f.x = x;
    f.y = y;
    f.text = text;
    f.life = 1.1;
    f.maxLife = 1.1;
    f.color = color;
    f.size = size;
    ui.floats.push_back(f);
}

void showToast(const char* text) {
    ui.toast = text;
    ui.toastLife = 0.9;
}

void triggerBanner(const char* title, const char* sub, COLORREF color,
                   double duration = 1.25) {
    ui.banner.title = title ? title : "";
    ui.banner.sub = sub ? sub : "";
    ui.banner.color = color;
    ui.banner.maxLife = duration;
    ui.banner.life = duration;
}

void startShake(double magnitude, double duration) {
    ui.shakeMag = (std::max)(ui.shakeMag, magnitude);
    ui.shakeTime = (std::max)(ui.shakeTime, duration);
}

void awardErase(const Stage& st) {
    ++ui.comboIdx;
    int cells = (int)st.cells.size();
    if (cells <= 0) return;

    // 分数由 core 统一结算；这里只用 core 的基础分公式算一个飘字显示值
    int gain = cells * (int)kPerGem * ui.comboIdx;
    ui.bestGain = (std::max)(ui.bestGain, gain);
    ui.totalErased += cells;
    playCoinSfx();

    bool specialClear = false;
    for (const auto& p : st.cells) {
        int r = p.x, c = p.y;
        if (r >= 0 && r < (int)ui.prevGrid.size() &&
            c >= 0 && c < (int)ui.prevGrid[(size_t)r].size() &&
            ui.prevGrid[(size_t)r][(size_t)c] == 7) {
            specialClear = true;
        }
    }

    // 飘字位置：被消除格子的中心平均点
    double sx = 0, sy = 0;
    for (size_t i = 0; i < st.cells.size(); ++i) {
        sx += st.cells[i].y;
        sy += st.cells[i].x;
    }
    sx /= (double)st.cells.size();
    sy /= (double)st.cells.size();

    GameChrome gc = gameChrome(ui.cw, ui.ch);

    char buf[64];
    std::snprintf(buf, sizeof(buf), "+%d", gain);
    double px = gc.ox + sx * kCell + kCell / 2.0;
    double py = gc.oy + sy * kCell + kCell / 2.0 - 16;
    int floatSize = cells >= 8 ? 31 : (ui.comboIdx >= 2 ? 27 : 24);
    COLORREF gainColor = cells >= 8 ? RGB(0xE4, 0x7A, 0x24)
                                    : RGB(0xD9, 0x84, 0x3F);
    pushFloat(px, py, buf, gainColor, floatSize);

    const char* title = nullptr;
    const char* sub = nullptr;
    COLORREF bannerColor = RGB(0xFF, 0xE2, 0x96);

    if (cells >= 12) {
        title = "海风狂欢！";
        sub = "一大片宝石同时爆开，太爽了！";
        bannerColor = RGB(0xFF, 0xD7, 0x72);
        startShake(5.2, 0.24);
    } else if (cells >= 8) {
        title = "连环爽消！";
        sub = "消除越多，奖励越高！";
        bannerColor = RGB(0xFF, 0xC4, 0x7A);
        startShake(3.6, 0.18);
    } else if (cells >= 5) {
        title = "漂亮多消！";
        sub = "这一步的布局非常漂亮";
        bannerColor = RGB(0xFF, 0xE2, 0x96);
        startShake(2.2, 0.12);
    }

    if (specialClear) {
        title = "恶鬼爆发！";
        sub = "特殊宝石打破僵局，连接成功！";
        bannerColor = RGB(0xF2, 0xD0, 0x8A);
        startShake(4.2, 0.20);
    }

    if (ui.comboIdx >= 3) {
        std::snprintf(buf, sizeof(buf), "连击 x%d", ui.comboIdx);
        title = buf;
        sub = "连锁反应停不下来，乘势追击！";
        bannerColor = RGB(0xFF, 0xB8, 0x86);
        startShake(3.0 + ui.comboIdx * 0.35, 0.18);
    } else if (ui.comboIdx == 2 && title == nullptr) {
        title = "二连击！";
        sub = "节奏起来了，继续保持";
        bannerColor = RGB(0xFF, 0xD9, 0xA0);
    }

    if (title != nullptr) triggerBanner(title, sub, bannerColor);
}

// 消除开始瞬间生成碎片、星芒和扩散光环（纯表现层，不改棋盘数据）
void spawnEraseFx(const Stage& st) {
    if (st.cells.empty()) return;
    GameChrome gc = gameChrome(ui.cw, ui.ch);

    double sx = 0.0, sy = 0.0;
    for (size_t i = 0; i < st.cells.size(); ++i) {
        int r = st.cells[i].x;
        int c = st.cells[i].y;
        sx += c;
        sy += r;

        int cx = gc.ox + c * kCell + kCell / 2;
        int cy = gc.oy + r * kCell + kCell / 2;
        int type = (r >= 0 && r < (int)ui.prevGrid.size() &&
                    c >= 0 && c < (int)ui.prevGrid[(size_t)r].size())
                       ? ui.prevGrid[(size_t)r][(size_t)c] : 1;
        bool special = (type == 7);
        COLORREF light = special ? RGB(0xFF, 0xE0, 0x9A)
                                 : kGems[(type >= 1 && type <= 7) ? type : 1].light;

        ShockRing ring;
        ring.x = cx;
        ring.y = cy;
        ring.maxLife = special ? 0.42 : 0.32;
        ring.life = ring.maxLife;
        ring.r0 = kCell * 0.18;
        ring.r1 = kCell * (special ? 0.62 : 0.50);
        ring.color = light;
        ui.rings.push_back(ring);

        int count = special ? 8 : 5;
        for (int k = 0; k < count; ++k) {
            double ang = (double)(rand() % 360) * 3.14159265 / 180.0;
            double speed = 58.0 + (double)(rand() % 118);
            Particle p;
            p.x = cx + (double)(rand() % 10 - 5);
            p.y = cy + (double)(rand() % 10 - 5);
            p.vx = std::cos(ang) * speed;
            p.vy = std::sin(ang) * speed - 42.0;
            p.maxLife = p.life = 0.34 + (double)(rand() % 26) / 100.0;
            p.size = 3.0 + (double)(rand() % 32) / 10.0;
            p.star = (rand() % 8 == 0);
            p.color = (rand() % 3 == 0) ? RGB(0xFF, 0xFF, 0xFF) : light;
            ui.particles.push_back(p);
        }
    }

    // 一次消很多颗时，在中心再补一个大冲击波
    if (st.cells.size() >= 5) {
        sx /= (double)st.cells.size();
        sy /= (double)st.cells.size();
        ShockRing big;
        big.x = gc.ox + sx * kCell + kCell / 2.0;
        big.y = gc.oy + sy * kCell + kCell / 2.0;
        big.maxLife = 0.48;
        big.life = big.maxLife;
        big.r0 = kCell * 0.35;
        big.r1 = kCell * (0.95 + std::min(1.2, st.cells.size() * 0.05));
        big.color = (ui.comboIdx > 1) ? RGB(0xFF, 0xB8, 0x6B)
                                      : RGB(0xFF, 0xF2, 0xC8);
        ui.rings.push_back(big);
    }

    // 极端情况下限制粒子数量，避免一次清屏造成卡顿
    if (ui.particles.size() > 700)
        ui.particles.erase(ui.particles.begin(),
                           ui.particles.begin() + (ui.particles.size() - 700));
}

const char* randomEndPraise() {
    unsigned maxCombo = ui.g ? ui.g->get_max_combo() : 0u;
    if (ui.bestGain >= 500 || maxCombo >= 3)
        return "刚才的连锁非常精彩，下一局一定能刷新纪录！";
    if (ui.totalErased >= 30)
        return "你已经找到节奏了，再来一局会坚持得更久！";

    static const char* kGentle[3] = {
        "海风只是暂时停了，你的思路正在越来越快。",
        "没关系，每一次重开都是一次新的高分机会。",
        "这局先熟悉手感，下一局就能打出漂亮连锁。"
    };
    return kGentle[rand() % 3];
}

// 把 core 的分数/结束状态同步成界面镜像（每帧以及走子结束时调用）
void syncCoreState() {
    if (ui.g == nullptr) return;
    int sc = (int)ui.g->get_score();
    if (sc > ui.scorePeak) ui.scorePeak = sc;

    bool overNow = ui.g->is_over();
    if (overNow && !ui.scoreDead) {
        ui.finalScore = ui.scorePeak;
        ui.endPraise = randomEndPraise();
    }
    ui.scoreDead = overNow;
    ui.noMove = ui.g->is_dead() && !ui.g->is_won() && !overNow;
}

void finishMove() {
    syncCoreState();
}

void advanceFrame(double dt) {
    if (dt < 0) dt = 0;
    if (dt > 0.1) dt = 0.1;   // 拖窗口/切后台回来别跳帧
    ui.time += dt;

    // 海鸥
    for (size_t i = 0; i < ui.gulls.size(); ++i) {
        Gull& g = ui.gulls[i];
        g.x += g.vx * dt;
        g.y += g.vy * dt;
        g.phase += dt * 5.4;
        if (g.x > (double)ui.cw + 80.0) {
            g.x = -80.0;
            g.y = 40.0 + (double)(rand() % 40);
            g.vx = 26.0 + (double)(rand() % 30);
            g.vy = (double)(rand() % 20 - 10) * 0.3;
        }
        if (g.y < 40.0) g.vy = std::fabs(g.vy);
        if (g.y > 80.0) g.vy = -std::fabs(g.vy);
    }

    // 开局下落入场
    if (ui.introT < 1.0) {
        ui.introT = std::min(1.0, ui.introT + dt / 0.42);
    }

    // 计时扣分交给 core（按等级配置每秒扣分；入场动画期间不扣）
    if (ui.state == AppState::Game && ui.introT >= 1.0 &&
        !ui.animating && ui.g != nullptr &&
        !ui.g->is_over() && !ui.g->is_won()) {
        ui.g->advance_time((unsigned)(dt * 1000.0 + 0.5));
    }
    syncCoreState();

    // 提示倒计时
    if (ui.hintTimer > 0.0) {
        ui.hintTimer -= dt;
        if (ui.hintTimer <= 0.0) {
            ui.hintTimer = 0.0;
            ui.hint_r1 = ui.hint_r2 = -1;
        }
    }

    // 飘字
    for (size_t i = 0; i < ui.floats.size(); ++i) {
        ui.floats[i].y -= dt * 46.0;
        ui.floats[i].life -= dt;
    }
    {
        size_t w = 0;
        for (size_t i = 0; i < ui.floats.size(); ++i)
            if (ui.floats[i].life > 0) ui.floats[w++] = ui.floats[i];
        ui.floats.resize(w);
    }
    if (ui.toastLife > 0.0) ui.toastLife -= dt;
    if (ui.banner.life > 0.0) ui.banner.life -= dt;

    if (ui.shakeTime > 0.0) {
        ui.shakeTime -= dt;
        double k = clamp01(ui.shakeTime / 0.24);
        ui.shakeX = std::sin(ui.time * 92.0) * ui.shakeMag * k;
        ui.shakeY = std::cos(ui.time * 78.0) * ui.shakeMag * 0.72 * k;
        if (ui.shakeTime <= 0.0) {
            ui.shakeTime = 0.0;
            ui.shakeMag = 0.0;
            ui.shakeX = ui.shakeY = 0.0;
        }
    }

    // 消除碎片与光环
    for (size_t i = 0; i < ui.particles.size(); ++i) {
        Particle& p = ui.particles[i];
        p.life -= dt;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.vy += 330.0 * dt;
        p.vx *= (1.0 - 1.8 * dt);
    }
    {
        size_t w = 0;
        for (size_t i = 0; i < ui.particles.size(); ++i)
            if (ui.particles[i].life > 0.0) ui.particles[w++] = ui.particles[i];
        ui.particles.resize(w);
    }
    for (size_t i = 0; i < ui.rings.size(); ++i)
        ui.rings[i].life -= dt;
    {
        size_t w = 0;
        for (size_t i = 0; i < ui.rings.size(); ++i)
            if (ui.rings[i].life > 0.0) ui.rings[w++] = ui.rings[i];
        ui.rings.resize(w);
    }

    // 阶段动画
    if (!ui.animating) return;
    if (ui.curStage >= ui.move.stages.size()) {
        ui.animating = false;
        return;
    }
    const Stage& st = ui.move.stages[ui.curStage];

    // 每个阶段只在进入时触发一次：消除一开始就计分、飘字、爆粒子
    if (ui.fxStage != ui.curStage) {
        ui.fxStage = ui.curStage;
        if (st.type == Stage::ERASE) {
            awardErase(st);
            spawnEraseFx(st);
        }
    }

    ui.tStage += dt / stageDuration(st.type);
    if (ui.tStage < 1.0) return;

    ui.prevGrid = st.grid;

    ++ui.curStage;
    ui.tStage = 0.0;
    if (ui.curStage >= ui.move.stages.size()) {
        ui.animating = false;
        ui.curStage = 0;
        ui.dispBoard = ui.prevGrid;
        finishMove();
    }
}

// 只有动画、特效、提示和低积分呼吸警示需要连续重绘；
// 普通静止棋盘不再由定时器反复整窗绘制。
bool needsContinuousRepaint() {
    if (ui.animating || ui.introT < 1.0) return true;
    if (ui.hintTimer > 0.0 || ui.toastLife > 0.0 || ui.banner.life > 0.0)
        return true;
    if (ui.shakeTime > 0.0 || !ui.particles.empty() || !ui.rings.empty() ||
        !ui.floats.empty())
        return true;
    return false;
}

// ===================== 交互动作 =====================
bool findMove(int& r1, int& c1, int& r2, int& c2) {
    if (ui.g == nullptr) return false;
    board* b = ui.g->get_board();
    int n = b->get_size();
    for (int r = 0; r < n; ++r) {
        for (int c = 0; c < n; ++c) {
            if (c + 1 < n) {
                b->swap(r, c, r, c + 1);
                bool ok = b->has_match();
                b->swap(r, c, r, c + 1);
                if (ok) { r1 = r; c1 = c; r2 = r; c2 = c + 1; return true; }
            }
            if (r + 1 < n) {
                b->swap(r, c, r + 1, c);
                bool ok = b->has_match();
                b->swap(r, c, r + 1, c);
                if (ok) { r1 = r; c1 = c; r2 = r + 1; c2 = c; return true; }
            }
        }
    }
    return false;
}

// 把界面状态重置为「刚载入当前关卡」；core 已经在 load_level/next_level 里重置好数据
void resetViewForLevel() {
    ui.dispBoard = snapBoard(*ui.g->get_board());
    ui.prevGrid = ui.dispBoard;
    ui.sel_r = -1;
    ui.sel_c = -1;

    ui.animating = false;
    ui.curStage = 0;
    ui.tStage = 0.0;
    ui.fxStage = (size_t)-1;
    ui.introT = 0.0;
    ui.comboIdx = 0;
    ui.particles.clear();
    ui.rings.clear();

    ui.scoreDead = false;
    ui.noMove = false;

    ui.scorePeak = (int)ui.g->get_score();
    ui.finalScore = ui.scorePeak;
    ui.bestGain = 0;
    ui.totalErased = 0;
    ui.endPraise.clear();
    ui.shakeTime = ui.shakeMag = ui.shakeX = ui.shakeY = 0.0;
    ui.banner = BannerText();

    ui.hint_r1 = ui.hint_r2 = -1;
    ui.hintTimer = 0.0;
    ui.floats.clear();
    ui.toast.clear();
    ui.toastLife = 0.0;
    ui.hoverGame = -1;
}

void startGame() {
    if (ui.g == nullptr) ui.g = new game();
    ui.g->load_level(ui.levelSel + 1);
    resetViewForLevel();
}

// 过关后进入下一关（由 core 的 next_level 载入）
bool startNextLevel() {
    if (ui.g == nullptr || !ui.g->next_level()) return false;
    ui.levelSel = ui.g->get_level() - 1;
    resetViewForLevel();
    return true;
}

void doUndo() {
    if (ui.g == nullptr || ui.animating) return;
    if (!ui.g->undo()) return;

    ui.endPraise.clear();
    ui.banner.life = 0.0;

    ui.dispBoard = snapBoard(*ui.g->get_board());
    ui.prevGrid = ui.dispBoard;
    ui.animating = false;
    ui.curStage = 0;
    ui.tStage = 0.0;
    ui.fxStage = (size_t)-1;
    ui.particles.clear();
    ui.rings.clear();
    ui.sel_r = -1;
    ui.sel_c = -1;
    ui.hintTimer = 0.0;
    ui.hint_r1 = ui.hint_r2 = -1;
    syncCoreState();
    showToast("已回退一步");
}

void doHint() {
    if (ui.g == nullptr || ui.animating || ui.g->is_over() || ui.g->is_won()) return;
    int r1 = -1, c1 = -1, r2 = -1, c2 = -1;
    if (findMove(r1, c1, r2, c2)) {
        ui.hint_r1 = r1;
        ui.hint_c1 = c1;
        ui.hint_r2 = r2;
        ui.hint_c2 = c2;
        ui.hintTimer = 3.0;
        showToast("这两颗可以换");
    } else {
        ui.noMove = true;
        showToast("没有可消的步了");
    }
}

// 点击交换和拖拽交换共用同一入口；计分/撤销/结束判定全部由 core 完成
bool startPlayerSwap(int r1, int c1, int r2, int c2) {
    if (ui.g == nullptr) return false;
    if (ui.animating || ui.introT < 1.0 || ui.g->is_over() || ui.g->is_won())
        return false;

    int n = (int)ui.g->get_board()->get_size();
    if (r1 < 0 || r1 >= n || c1 < 0 || c1 >= n ||
        r2 < 0 || r2 >= n || c2 < 0 || c2 >= n)
        return false;
    if (std::abs(r1 - r2) + std::abs(c1 - c2) != 1)
        return false;

    ui.prevGrid = snapBoard(*ui.g->get_board());

    MoveResult res = ui.g->try_swap_with_events(r1, c1, r2, c2);
    ui.sel_r = -1;
    ui.sel_c = -1;

    if (res.stages.empty()) return false;

    // 交换动作发生（无论是否形成消除）就播放按钮音效。
    playButtonSfx();

    ui.move = res;
    ui.curStage = 0;
    ui.tStage = 0.0;
    ui.fxStage = (size_t)-1;
    ui.comboIdx = 0;
    ui.animating = true;
    ui.particles.clear();
    ui.rings.clear();
    ui.hintTimer = 0.0;
    ui.hint_r1 = ui.hint_r2 = -1;
    return true;
}

// ===================== 窗口 =====================
void setClientSize(HWND hwnd, int w, int h) {
    RECT rc;
    rc.left = 0;
    rc.top = 0;
    rc.right = sx(w);
    rc.bottom = sx(h);
    AdjustWindowRect(&rc, (DWORD)(WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX), FALSE);
    SetWindowPos(hwnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top,
                 SWP_NOMOVE | SWP_NOZORDER);
}

void initGulls() {
    ui.gulls.clear();
    for (int i = 0; i < 4; ++i) {
        Gull g;
        g.x = 40.0 + i * 170.0;
        g.y = 32.0 + (double)(i * 12);
        g.vx = 26.0 + (double)(i * 7);
        g.vy = (double)((i % 2 == 0) ? 4 : -4);
        g.phase = (double)(i * 37);
        g.scale = 0.85 + 0.12 * i;
        ui.gulls.push_back(g);
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    static DWORD prevTick = 0;
    static bool dragArmed = false;
    static bool dragFired = false;
    static int dragR = -1;
    static int dragC = -1;

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT cr;
        GetClientRect(hwnd, &cr);
        int pw = (int)cr.right;   // 物理像素
        int ph = (int)cr.bottom;
        int w = (int)(pw / g_scale + 0.5);  // 逻辑坐标
        int h = (int)(ph / g_scale + 0.5);

        // 复用整帧位图，避免每帧重新申请/释放约 8MB 显存内存。
        static HDC memDC = nullptr;
        static HBITMAP memBmp = nullptr;
        static HGDIOBJ oldBmp = nullptr;
        static int bufferW = 0;
        static int bufferH = 0;
        if (memDC == nullptr || bufferW != pw || bufferH != ph) {
            if (memBmp != nullptr) {
                SelectObject(memDC, oldBmp);
                DeleteObject(memBmp);
                memBmp = nullptr;
            }
            if (memDC != nullptr) DeleteDC(memDC);

            memDC = CreateCompatibleDC(hdc);
            memBmp = CreateCompatibleBitmap(hdc, pw, ph);
            oldBmp = SelectObject(memDC, memBmp);
            bufferW = pw;
            bufferH = ph;
        }

        // 游戏状态用「静态场景缓存」：背景 + 棋盘底板 + HUD + 底部按钮一次性
        // 烘焙；动画时只重新绘制宝石和特效，避免每帧几十个 GDI+ 路径和文字测量。
        if (ui.state == AppState::Game) {
            ensureGameScene(memDC, w, h, pw, ph);
            BitBlt(memDC, 0, 0, pw, ph, g_scene.dc, 0, 0, SRCCOPY);
        } else {
            ensureBackdrop(memDC, w, h, pw, ph);
            BitBlt(memDC, 0, 0, pw, ph, g_bg.dc, 0, 0, SRCCOPY);
        }

        // 之后所有 GDI 绘制都用逻辑坐标，由映射模式放大到物理分辨率。
        // 不用世界变换：FillRect 等矩形函数对世界变换支持不一致。
        SetMapMode(memDC, MM_ANISOTROPIC);
        SetWindowExtEx(memDC, w, h, nullptr);
        SetViewportExtEx(memDC, pw, ph, nullptr);
        SetStretchBltMode(memDC, HALFTONE);

        {
            // 整帧 GDI+ 抗锯齿：文字、圆角、线条、宝石全部平滑输出。
            // GDI+ 会继承上面的 MM_ANISOTROPIC 缩放，这里不再额外乘比例。
            Gdiplus::Graphics frameGp(memDC);
            frameGp.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            frameGp.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            frameGp.SetTextRenderingHint(
                Gdiplus::TextRenderingHintClearTypeGridFit);
            frameGp.SetInterpolationMode(
                Gdiplus::InterpolationModeBilinear);
            t_gp = &frameGp;

            if (ui.shakeTime > 0.0)
                frameGp.TranslateTransform((Gdiplus::REAL)ui.shakeX,
                                          (Gdiplus::REAL)ui.shakeY);
            buildFrame(memDC, w, h);

            t_gp = nullptr;
        }

        // 回到 1:1 像素映射，把物理画布拷到屏幕
        SetMapMode(memDC, MM_TEXT);
        BitBlt(hdc, 0, 0, pw, ph, memDC, 0, 0, SRCCOPY);

        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_TIMER:
        if (wp == kTimerId) {
            DWORD now = GetTickCount();
            double dt = (prevTick == 0)
                            ? (double)g_frameMs / 1000.0
                            : (double)(now - prevTick) / 1000.0;
            // 空闲定时器为 100ms；只限制极端卡顿后的动画跳变，
            // 不能把正常的空闲计时间隔截断，否则积分衰减会变慢。
            if (dt > 0.12) dt = 0.12;
            prevTick = now;

            int oldScore = ui.g ? (int)ui.g->get_score() : 0;
            bool oldDead = ui.scoreDead;
            bool oldNoMove = ui.noMove;
            bool oldMotion = needsContinuousRepaint();

            advanceFrame(dt);

            bool newMotion = needsContinuousRepaint();
            int newScore = ui.g ? (int)ui.g->get_score() : 0;
            if (oldMotion || newMotion || oldScore != newScore ||
                oldDead != ui.scoreDead || oldNoMove != ui.noMove) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }

            // 有动画/特效时 60Hz；静止对局只保留低频积分衰减检测。
            DWORD wantInterval = (oldMotion || newMotion) ? g_frameMs : kIdleMs;
            if (wantInterval != g_timerInterval) {
                g_timerInterval = wantInterval;
                SetTimer(hwnd, kTimerId, g_timerInterval, nullptr);
                if (g_timerInterval == g_frameMs) prevTick = 0;
            }
        }
        return 0;

    case WM_MOUSEMOVE: {
        int mx = (int)((short)LOWORD(lp) / g_scale + 0.5);
        int my = (int)((short)HIWORD(lp) / g_scale + 0.5);

        // 菜单里按住左键拖动音量滑块。
        if (ui.state == AppState::Menu && (wp & MK_LBUTTON)) {
            MenuChrome mc = menuChrome(kMenuW, kMenuH);
            if (mc.volSlider.has(mx, my)) {
                int pct = (int)((mx - mc.volSlider.x) * 100 / mc.volSlider.w);
                setVolume(pct);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        // 游戏里按住左键拖动音量滑块。
        if (ui.state == AppState::Game && (wp & MK_LBUTTON)) {
            RECT cr;
            GetClientRect(hwnd, &cr);
            GameChrome gc = gameChrome((int)(cr.right / g_scale + 0.5),
                                       (int)(cr.bottom / g_scale + 0.5));
            if (gc.volSlider.has(mx, my)) {
                int pct = (int)((mx - gc.volSlider.x) * 100 / gc.volSlider.w);
                setVolume(pct);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }

        // 按住宝石向相邻方向拖动超过阈值时直接交换，不必严格点中第二颗。
        if (dragArmed && ui.state == AppState::Game) {
            if ((wp & MK_LBUTTON) == 0) {
                dragArmed = false;
            } else if (!dragFired && !ui.animating && ui.g != nullptr &&
                       ui.introT >= 1.0 && !ui.g->is_over() && !ui.g->is_won() &&
                       !ui.g->is_dead()) {
                RECT dcr;
                GetClientRect(hwnd, &dcr);
                GameChrome dgc = gameChrome(
                    (int)(dcr.right / g_scale + 0.5),
                    (int)(dcr.bottom / g_scale + 0.5));
                int cx = dgc.ox + dragC * kCell + kCell / 2;
                int cy = dgc.oy + dragR * kCell + kCell / 2;
                int dx = mx - cx;
                int dy = my - cy;

                if (std::abs(dx) > 20 || std::abs(dy) > 20) {
                    int tr = dragR;
                    int tc = dragC;
                    if (std::abs(dx) > std::abs(dy))
                        tc += (dx > 0 ? 1 : -1);
                    else
                        tr += (dy > 0 ? 1 : -1);

                    dragFired = true;
                    if (startPlayerSwap(dragR, dragC, tr, tc)) {
                        prevTick = 0;
                        g_timerInterval = g_frameMs;
                        SetTimer(hwnd, kTimerId, g_frameMs, nullptr);
                        InvalidateRect(hwnd, nullptr, FALSE);
                        UpdateWindow(hwnd);
                    }
                }
            }
        }

        bool hoverChanged = false;
        if (ui.state == AppState::Menu) {
            MenuChrome mc = menuChrome(kMenuW, kMenuH);
            int hover = -1;
            int lc = levelCount();
            for (int i = 0; i < lc; ++i)
                if (mc.diff[i].has(mx, my)) hover = i;
            if (mc.start.has(mx, my)) hover = lc;
            if (hover != ui.hoverMenu) {
                ui.hoverMenu = hover;
                hoverChanged = true;
                SetCursor(LoadCursorA(nullptr, hover >= 0 ? IDC_HAND : IDC_ARROW));
            }
        } else {
            RECT cr;
            GetClientRect(hwnd, &cr);
            GameChrome gc = gameChrome((int)(cr.right / g_scale + 0.5),
                                       (int)(cr.bottom / g_scale + 0.5));
            int hover = -1;
            if (gc.menu.has(mx, my)) hover = 3;
            else if (gc.undo.has(mx, my)) hover = 0;
            else if (gc.restart.has(mx, my)) hover = 1;
            else if (gc.hint.has(mx, my)) hover = 2;
            if (hover != ui.hoverGame) {
                ui.hoverGame = hover;
                hoverChanged = true;
                SetCursor(LoadCursorA(nullptr, hover >= 0 ? IDC_HAND : IDC_ARROW));
            }
        }
        if (hoverChanged) {
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);
        }
        return 0;
    }

    case WM_LBUTTONDOWN: {
        int mx = (int)((short)LOWORD(lp) / g_scale + 0.5);
        int my = (int)((short)HIWORD(lp) / g_scale + 0.5);

        // 任何点击都立即恢复高频计时，并重置帧时间基准，避免空闲降频后
        // 动画第一帧拿到过大的 dt 而跳帧。
        prevTick = 0;
        if (g_timerInterval != g_frameMs) {
            g_timerInterval = g_frameMs;
            SetTimer(hwnd, kTimerId, g_frameMs, nullptr);
        }

        if (ui.state == AppState::Menu) {
            MenuChrome mc = menuChrome(kMenuW, kMenuH);
            int lc = levelCount();
            bool diffChanged = false;
            for (int i = 0; i < lc; ++i)
                if (mc.diff[i].has(mx, my) && ui.levelSel != i) {
                    ui.levelSel = i;
                    diffChanged = true;
                }
            if (diffChanged) {
                InvalidateRect(hwnd, nullptr, FALSE);
                UpdateWindow(hwnd);
            }

            if (mc.volSlider.has(mx, my)) {
                int pct = (int)((mx - mc.volSlider.x) * 100 / mc.volSlider.w);
                setVolume(pct);
                InvalidateRect(hwnd, nullptr, FALSE);
                UpdateWindow(hwnd);
                return 0;
            }

            if (mc.start.has(mx, my)) {
                startGame();
                ui.state = AppState::Game;
                setClientSize(hwnd, kGameW, kGameH);
                InvalidateRect(hwnd, nullptr, FALSE);
                UpdateWindow(hwnd);
            }
            return 0;
        }

        RECT cr;
        GetClientRect(hwnd, &cr);
        int cw = (int)(cr.right / g_scale + 0.5);
        int ch = (int)(cr.bottom / g_scale + 0.5);
        GameChrome gc = gameChrome(cw, ch);

        if (gc.menu.has(mx, my)) {
            // 退出：回到主菜单
            ui.state = AppState::Menu;
            ui.sel_r = -1;
            ui.sel_c = -1;
            ui.hoverGame = -1;
            setClientSize(hwnd, kMenuW, kMenuH);
            SetCursor(LoadCursorA(nullptr, IDC_ARROW));
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);
            return 0;
        }
        if (gc.undo.has(mx, my)) { doUndo(); InvalidateRect(hwnd, nullptr, FALSE); UpdateWindow(hwnd); return 0; }
        if (gc.restart.has(mx, my)) {
            if (ui.g && ui.g->is_won() && ui.g->get_level() < ui.g->get_level_count())
                startNextLevel();
            else
                startGame();
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);
            return 0;
        }
        if (gc.hint.has(mx, my)) { doHint(); InvalidateRect(hwnd, nullptr, FALSE); UpdateWindow(hwnd); return 0; }
        if (gc.volSlider.has(mx, my)) {
            int pct = (int)((mx - gc.volSlider.x) * 100 / gc.volSlider.w);
            setVolume(pct);
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);
            return 0;
        }

        if (ui.animating || ui.introT < 1.0 || ui.g == nullptr ||
            ui.g->is_over() || ui.g->is_won() || ui.g->is_dead()) return 0;

        int c = (mx - gc.ox) / kCell;
        int r = (my - gc.oy) / kCell;
        if (r < 0 || r >= gc.n || c < 0 || c >= gc.n) return 0;

        dragR = r;
        dragC = c;
        dragArmed = true;
        dragFired = false;
        SetCapture(hwnd);

        if (ui.sel_r < 0) {
            ui.sel_r = r;
            ui.sel_c = c;
        } else if (ui.sel_r == r && ui.sel_c == c) {
            ui.sel_r = -1;
            ui.sel_c = -1;
        } else if (std::abs(ui.sel_r - r) + std::abs(ui.sel_c - c) == 1) {
            startPlayerSwap(ui.sel_r, ui.sel_c, r, c);
        } else {
            ui.sel_r = r;
            ui.sel_c = c;
        }

        // 点击后立即恢复高频定时器并立刻重绘；若没有动画，下一帧会自动降回低频。
        prevTick = 0;
        if (g_timerInterval != g_frameMs) {
            g_timerInterval = g_frameMs;
            SetTimer(hwnd, kTimerId, g_frameMs, nullptr);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        UpdateWindow(hwnd);
        return 0;
    }

    case WM_LBUTTONUP:
        dragArmed = false;
        dragFired = false;
        dragR = dragC = -1;
        if (GetCapture() == hwnd) ReleaseCapture();
        return 0;

    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            if (ui.state == AppState::Game) {
                ui.state = AppState::Menu;
                ui.hoverMenu = -1;
                setClientSize(hwnd, kMenuW, kMenuH);
                InvalidateRect(hwnd, nullptr, FALSE);
                UpdateWindow(hwnd);
            } else {
                DestroyWindow(hwnd);
            }
            return 0;
        }
        if (wp == 'R' || wp == 'r') {
            if (ui.state == AppState::Game) {
                startGame();
                prevTick = 0;
                if (g_timerInterval != g_frameMs) {
                    g_timerInterval = g_frameMs;
                    SetTimer(hwnd, kTimerId, g_frameMs, nullptr);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                UpdateWindow(hwnd);
            }
            return 0;
        }
        if (wp == VK_PRIOR || wp == VK_NEXT) {   // PageUp / PageDown 调音量
            setVolume(g_volumePct + (wp == VK_PRIOR ? 10 : -10));
            char volBuf[32];
            std::snprintf(volBuf, sizeof(volBuf), "音量 %d%%", g_volumePct);
            showToast(volBuf);
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);
            return 0;
        }
        if (wp == 'N' || wp == 'n') {
            if (ui.state == AppState::Game && ui.g != nullptr && ui.g->is_won()) {
                startNextLevel();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, kTimerId);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

int runSelfTest() {
    game g;
    board* b = g.get_board();
    int n = b->get_size();
    for (int r = 0; r < n; ++r) {
        for (int c = 0; c < n; ++c) {
            for (int dr = -1; dr <= 1; ++dr) {
                for (int dc = -1; dc <= 1; ++dc) {
                    if (std::abs(dr) + std::abs(dc) != 1) continue;
                    int r2 = r + dr;
                    int c2 = c + dc;
                    if (r2 < 0 || r2 >= n || c2 < 0 || c2 >= n) continue;
                    MoveResult res = g.try_swap_with_events(r, c, r2, c2);
                    if (!res.valid) continue;
                    std::printf("valid swap (%d,%d)<->(%d,%d)\n", r, c, r2, c2);
                    std::printf("combo=%u score_delta=%u stages=%d\n",
                                res.combo, res.score_delta, (int)res.stages.size());
                    return 0;
                }
            }
        }
    }
    std::printf("no valid move found\n");
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    enableHighDpi();
    detectFrameInterval();

    if (argc >= 2 && std::strcmp(argv[1], "--selftest") == 0)
        return runSelfTest();

    ui.g = new game();
    ui.dispBoard = snapBoard(*ui.g->get_board());
    ui.prevGrid = ui.dispBoard;
    initGulls();
    initGemRender();
    initCoinSfx();
    initButtonSfx();
    initBgm();
    setVolume(g_volumePct);   // 应用默认音量
    playBgm();

    HINSTANCE hinst = GetModuleHandleW(nullptr);

    WNDCLASSW wc;
    std::memset(&wc, 0, sizeof(wc));
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"SeaGemWnd";
    RegisterClassW(&wc);

    RECT rc;
    rc.left = 0;
    rc.top = 0;
    rc.right = sx(kMenuW);
    rc.bottom = sx(kMenuH);
    AdjustWindowRect(&rc, (DWORD)(WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX), FALSE);

    std::wstring title = widen("海风宝石消消乐");
    HWND hwnd = CreateWindowExW(
        0, L"SeaGemWnd", title.c_str(),
        (DWORD)(WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX),
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hinst, nullptr);

    if (hwnd == nullptr) return 1;

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    timeBeginPeriod(1);
    SetTimer(hwnd, kTimerId, g_frameMs, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    KillTimer(hwnd, kTimerId);
    timeEndPeriod(1);
    delete ui.g;
    ui.g = nullptr;
    shutdownCoinSfx();
    shutdownButtonSfx();
    shutdownBgm();
    shutdownGemRender();
    return 0;
}
