// 插件 API —— 方向四：窗口 / 面板 / 停靠（50 个）
// QNP_Win*：主窗口与编辑器句柄、创建顶层/子窗口、显示隐藏、尺寸位置、置顶、
// 透明度、闪烁、深色标题栏、DPI、显示器、模态循环、子类化、定时器等。
#include "plugin.h"
#include "sidepanel.h"
#include "theme.h"
#include "core/globals.h"

#include <windows.h>
#include <map>
#include <string>
#include <vector>

extern "C" __declspec(dllexport) int QNP_UiPrompt(const wchar_t *title, const wchar_t *prompt,
                                                  const wchar_t *defVal, wchar_t *buf, int cap);

namespace
{
const wchar_t *kWinClass = L"QnpApiWindow";

struct WinExtra
{
    int minW = 0;
    int minH = 0;
    int maxW = 0;
    int maxH = 0;
};

std::map<HWND, WinExtra> g_winExtra;

void FillBg(HWND hwnd, HDC dc)
{
    COLORREF c = static_cast<COLORREF>(reinterpret_cast<INT_PTR>(GetPropW(hwnd, L"QnpBg")));
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    HBRUSH br = CreateSolidBrush(c);
    FillRect(dc, &rc, br);
    DeleteObject(br);
}

LRESULT CALLBACK WinProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_ERASEBKGND:
    {
        const COLORREF c = static_cast<COLORREF>(reinterpret_cast<INT_PTR>(GetPropW(hwnd, L"QnpBg")));
        if (c != 0)
        {
            FillBg(hwnd, reinterpret_cast<HDC>(wParam));
            return 1;
        }
        break;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    {
        const COLORREF bg = static_cast<COLORREF>(reinterpret_cast<INT_PTR>(GetPropW(hwnd, L"QnpBg")));
        const COLORREF fg = static_cast<COLORREF>(reinterpret_cast<INT_PTR>(GetPropW(hwnd, L"QnpFg")));
        if (bg != 0)
        {
            SetBkColor(reinterpret_cast<HDC>(wParam), bg);
            if (fg != 0)
                SetTextColor(reinterpret_cast<HDC>(wParam), fg);
            static HBRUSH brush = nullptr;
            static COLORREF brushColor = 0;
            if (!brush || brushColor != bg)
            {
                if (brush)
                    DeleteObject(brush);
                brush = CreateSolidBrush(bg);
                brushColor = bg;
            }
            return reinterpret_cast<LRESULT>(brush);
        }
        break;
    }
    case WM_GETMINMAXINFO:
    {
        auto it = g_winExtra.find(hwnd);
        if (it != g_winExtra.end())
        {
            MINMAXINFO *mm = reinterpret_cast<MINMAXINFO *>(lParam);
            if (it->second.minW > 0)
                mm->ptMinTrackSize.x = it->second.minW;
            if (it->second.minH > 0)
                mm->ptMinTrackSize.y = it->second.minH;
            if (it->second.maxW > 0)
                mm->ptMaxTrackSize.x = it->second.maxW;
            if (it->second.maxH > 0)
                mm->ptMaxTrackSize.y = it->second.maxH;
        }
        break;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool EnsureClass()
{
    static bool done = false;
    if (done)
        return true;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WinProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.style = CS_DBLCLKS;
    wc.lpszClassName = kWinClass;
    done = RegisterClassExW(&wc) != 0;
    return done;
}

std::wstring TitleOf(HWND hwnd)
{
    wchar_t b[512] = {};
    if (hwnd)
        GetWindowTextW(hwnd, b, 512);
    return b;
}

int CopyOut(const std::wstring &s, wchar_t *buf, int cap)
{
    if (!buf || cap <= 0)
        return 0;
    const int n = (cap - 1 < static_cast<int>(s.size())) ? cap - 1 : static_cast<int>(s.size());
    if (n > 0)
        memcpy(buf, s.c_str(), static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n > 0 ? n : 0] = 0;
    return n;
}

BOOL CALLBACK CountMonitor(HMONITOR, HDC, LPRECT, LPARAM data)
{
    int *n = reinterpret_cast<int *>(data);
    ++*n;
    return TRUE;
}

BOOL CALLBACK CollectMonitor(HMONITOR, HDC, LPRECT rc, LPARAM data)
{
    struct Collect
    {
        RECT *out;
        int want;
        int seen;
        bool found;
    };
    Collect *c = reinterpret_cast<Collect *>(data);
    if (c->seen == c->want && c->out)
    {
        *c->out = *rc;
        c->found = true;
    }
    ++c->seen;
    return TRUE;
}
} // namespace

extern "C" __declspec(dllexport) HWND QNP_WinMain()
{
    return g_hwndMain;
}

extern "C" __declspec(dllexport) HWND QNP_WinEditor()
{
    return g_hwndEditor;
}

extern "C" __declspec(dllexport) HWND QNP_WinStatus()
{
    return g_hwndStatus;
}

extern "C" __declspec(dllexport) HWND QNP_WinTabBar()
{
    return FindWindowExW(g_hwndMain, nullptr, L"LegacyTabBar", nullptr);
}

extern "C" __declspec(dllexport) HWND QNP_WinCreate(const wchar_t *title, int x, int y, int w, int h)
{
    if (!EnsureClass())
        return nullptr;
    if (w <= 0)
        w = 640;
    if (h <= 0)
        h = 480;
    return CreateWindowExW(WS_EX_TOOLWINDOW, kWinClass, title ? title : L"插件窗口",
                           WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, y, w, h, g_hwndMain, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
}

extern "C" __declspec(dllexport) HWND QNP_WinCreateChild(HWND parent, const wchar_t *title, int w, int h)
{
    if (!EnsureClass())
        return nullptr;
    return CreateWindowExW(0, kWinClass, title ? title : L"", WS_CHILD | WS_VISIBLE, 0, 0,
                           w > 0 ? w : 200, h > 0 ? h : 100, parent ? parent : g_hwndMain,
                           nullptr, GetModuleHandleW(nullptr), nullptr);
}

extern "C" __declspec(dllexport) void QNP_WinShow(HWND hwnd, int cmd)
{
    if (hwnd)
        ShowWindow(hwnd, cmd == 0 ? SW_SHOWNORMAL : cmd);
}

extern "C" __declspec(dllexport) void QNP_WinHide(HWND hwnd)
{
    if (hwnd)
        ShowWindow(hwnd, SW_HIDE);
}

extern "C" __declspec(dllexport) void QNP_WinClose(HWND hwnd)
{
    if (hwnd)
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

extern "C" __declspec(dllexport) void QNP_WinDestroy(HWND hwnd)
{
    if (hwnd)
        DestroyWindow(hwnd);
}

extern "C" __declspec(dllexport) void QNP_WinCenter(HWND hwnd)
{
    if (!hwnd)
        return;
    RECT r = {};
    RECT o = {};
    if (!GetWindowRect(hwnd, &r))
        return;
    if (!GetWindowRect(g_hwndMain, &o))
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &o, 0);
    SetWindowPos(hwnd, nullptr,
                 o.left + ((o.right - o.left) - (r.right - r.left)) / 2,
                 o.top + ((o.bottom - o.top) - (r.bottom - r.top)) / 2,
                 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

extern "C" __declspec(dllexport) void QNP_WinSetTitle(HWND hwnd, const wchar_t *title)
{
    if (hwnd)
        SetWindowTextW(hwnd, title ? title : L"");
}

extern "C" __declspec(dllexport) int QNP_WinGetTitle(HWND hwnd, wchar_t *buf, int cap)
{
    return CopyOut(TitleOf(hwnd), buf, cap);
}

extern "C" __declspec(dllexport) void QNP_WinSetSize(HWND hwnd, int w, int h)
{
    if (hwnd && w > 0 && h > 0)
        SetWindowPos(hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER);
}

extern "C" __declspec(dllexport) int QNP_WinGetSize(HWND hwnd, int *w, int *h)
{
    if (!hwnd || !w || !h)
        return 0;
    RECT r = {};
    if (!GetWindowRect(hwnd, &r))
        return 0;
    *w = static_cast<int>(r.right - r.left);
    *h = static_cast<int>(r.bottom - r.top);
    return 1;
}

extern "C" __declspec(dllexport) void QNP_WinSetPos(HWND hwnd, int x, int y)
{
    if (hwnd)
        SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

extern "C" __declspec(dllexport) int QNP_WinGetPos(HWND hwnd, int *x, int *y)
{
    if (!hwnd || !x || !y)
        return 0;
    RECT r = {};
    if (!GetWindowRect(hwnd, &r))
        return 0;
    *x = static_cast<int>(r.left);
    *y = static_cast<int>(r.top);
    return 1;
}

extern "C" __declspec(dllexport) int QNP_WinGetRect(HWND hwnd, RECT *out)
{
    if (!hwnd || !out)
        return 0;
    return GetWindowRect(hwnd, out) ? 1 : 0;
}

extern "C" __declspec(dllexport) void QNP_WinSetTopMost(HWND hwnd, int on)
{
    if (hwnd)
        SetWindowPos(hwnd, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE);
}

extern "C" __declspec(dllexport) int QNP_WinIsTopMost(HWND hwnd)
{
    if (!hwnd)
        return 0;
    return (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) ? 1 : 0;
}

extern "C" __declspec(dllexport) void QNP_WinSetResizable(HWND hwnd, int on)
{
    if (!hwnd)
        return;
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (on)
        style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
    else
        style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

extern "C" __declspec(dllexport) int QNP_WinSetOpacity(HWND hwnd, int alpha)
{
    if (!hwnd)
        return 0;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(ex & WS_EX_LAYERED))
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
    if (alpha < 0)
        alpha = 0;
    if (alpha > 255)
        alpha = 255;
    return SetLayeredWindowAttributes(hwnd, 0, static_cast<BYTE>(alpha), LWA_ALPHA) ? 1 : 0;
}

extern "C" __declspec(dllexport) void QNP_WinFlash(HWND hwnd, int count)
{
    if (!hwnd)
        return;
    FLASHWINFO fi = {};
    fi.cbSize = sizeof(fi);
    fi.hwnd = hwnd;
    fi.dwFlags = FLASHW_ALL;
    fi.uCount = static_cast<UINT>(count <= 0 ? 3 : count);
    fi.dwTimeout = 0;
    FlashWindowEx(&fi);
}

extern "C" __declspec(dllexport) void QNP_WinSetDarkTitle(HWND hwnd, int dark)
{
    if (hwnd)
        SetTitleBarDark(hwnd, dark ? TRUE : FALSE);
}

extern "C" __declspec(dllexport) int QNP_WinGetDpi(HWND hwnd)
{
    HDC dc = GetDC(hwnd ? hwnd : g_hwndMain);
    const int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc)
        ReleaseDC(hwnd ? hwnd : g_hwndMain, dc);
    return dpi;
}

extern "C" __declspec(dllexport) int QNP_WinScaleDpi(HWND hwnd, int value)
{
    return MulDiv(value, QNP_WinGetDpi(hwnd), 96);
}

extern "C" __declspec(dllexport) int QNP_WinScreenWidth()
{
    return GetSystemMetrics(SM_CXVIRTUALSCREEN) > 0 ? GetSystemMetrics(SM_CXVIRTUALSCREEN)
                                                    : GetSystemMetrics(SM_CXSCREEN);
}

extern "C" __declspec(dllexport) int QNP_WinScreenHeight()
{
    return GetSystemMetrics(SM_CYVIRTUALSCREEN) > 0 ? GetSystemMetrics(SM_CYVIRTUALSCREEN)
                                                    : GetSystemMetrics(SM_CYSCREEN);
}

extern "C" __declspec(dllexport) int QNP_WinWorkArea(RECT *out)
{
    if (!out)
        return 0;
    return SystemParametersInfoW(SPI_GETWORKAREA, 0, out, 0) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_WinMonitorCount()
{
    int n = 0;
    EnumDisplayMonitors(nullptr, nullptr, CountMonitor, reinterpret_cast<LPARAM>(&n));
    return n;
}

extern "C" __declspec(dllexport) int QNP_WinMonitorRect(int index, RECT *out)
{
    if (!out || index < 0)
        return 0;
    RECT rc = {};
    struct Collect
    {
        RECT *out;
        int want;
        int seen;
        bool found;
    };
    Collect c;
    c.out = &rc;
    c.want = index;
    c.seen = 0;
    c.found = false;
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, reinterpret_cast<LPARAM>(&c));
    if (!c.found)
        return 0;
    *out = rc;
    return 1;
}

extern "C" __declspec(dllexport) int QNP_WinRunModal(HWND hwnd)
{
    if (!hwnd)
        return 0;
    EnableWindow(g_hwndMain, FALSE);
    MSG msg = {};
    while (IsWindow(hwnd) && GetMessageW(&msg, nullptr, 0, 0))
    {
        if (msg.message == WM_QUIT)
        {
            PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        if (!IsDialogMessageW(hwnd, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(g_hwndMain, TRUE);
    SetForegroundWindow(g_hwndMain);
    return 1;
}

extern "C" __declspec(dllexport) void QNP_WinEndModal()
{
    EnableWindow(g_hwndMain, TRUE);
    SetForegroundWindow(g_hwndMain);
}

extern "C" __declspec(dllexport) int QNP_WinMessageBox(const wchar_t *title, const wchar_t *text, int flags)
{
    return static_cast<int>(MessageBoxW(g_hwndMain, text ? text : L"", title ? title : L"插件",
                                        static_cast<UINT>(flags)));
}

extern "C" __declspec(dllexport) int QNP_WinConfirm(const wchar_t *title, const wchar_t *text)
{
    return MessageBoxW(g_hwndMain, text ? text : L"", title ? title : L"插件",
                       MB_YESNO | MB_ICONQUESTION) == IDYES ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_WinPrompt(const wchar_t *title, const wchar_t *prompt,
                                                   const wchar_t *defVal, wchar_t *buf, int cap)
{
    return QNP_UiPrompt(title, prompt, defVal, buf, cap);
}

extern "C" __declspec(dllexport) int QNP_WinSubclass(HWND hwnd, WNDPROC proc)
{
    if (!hwnd || !proc)
        return 0;
    const LONG_PTR old = SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(proc));
    SetPropW(hwnd, L"QnpOldProc", reinterpret_cast<HANDLE>(old));
    return old != 0 ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_WinUnsubclass(HWND hwnd)
{
    if (!hwnd)
        return 0;
    const LONG_PTR old = reinterpret_cast<LONG_PTR>(GetPropW(hwnd, L"QnpOldProc"));
    if (!old)
        return 0;
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, old);
    RemovePropW(hwnd, L"QnpOldProc");
    return 1;
}

extern "C" __declspec(dllexport) void QNP_WinSetMinTrack(HWND hwnd, int w, int h)
{
    WinExtra &ex = g_winExtra[hwnd];
    ex.minW = w;
    ex.minH = h;
}

extern "C" __declspec(dllexport) void QNP_WinSetMaxTrack(HWND hwnd, int w, int h)
{
    WinExtra &ex = g_winExtra[hwnd];
    ex.maxW = w;
    ex.maxH = h;
}

extern "C" __declspec(dllexport) void QNP_WinBringToFront(HWND hwnd)
{
    if (hwnd)
        SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
}

extern "C" __declspec(dllexport) void QNP_WinSendToBack(HWND hwnd)
{
    if (hwnd)
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
}

extern "C" __declspec(dllexport) int QNP_WinIsAlive(HWND hwnd)
{
    return (hwnd && IsWindow(hwnd)) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_WinIsVisible(HWND hwnd)
{
    return (hwnd && IsWindowVisible(hwnd)) ? 1 : 0;
}

extern "C" __declspec(dllexport) HWND QNP_WinFindChild(HWND hwnd, int id)
{
    return hwnd ? GetDlgItem(hwnd, id) : nullptr;
}

extern "C" __declspec(dllexport) int QNP_WinChildCount(HWND hwnd)
{
    int n = 0;
    if (!hwnd)
        return 0;
    for (HWND c = GetWindow(hwnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
        ++n;
    return n;
}

extern "C" __declspec(dllexport) void QNP_WinSetBgColor(HWND hwnd, unsigned int rgb)
{
    if (!hwnd)
        return;
    SetPropW(hwnd, L"QnpBg", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(
                              RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF))));
    InvalidateRect(hwnd, nullptr, TRUE);
}

extern "C" __declspec(dllexport) int QNP_WinSetTimer(HWND hwnd, int id, int ms)
{
    if (!hwnd)
        return 0;
    return SetTimer(hwnd, static_cast<UINT_PTR>(id), static_cast<UINT>(ms > 0 ? ms : 100), nullptr)
                   ? 1
                   : 0;
}

extern "C" __declspec(dllexport) void QNP_WinKillTimer(HWND hwnd, int id)
{
    if (hwnd)
        KillTimer(hwnd, static_cast<UINT_PTR>(id));
}

extern "C" __declspec(dllexport) void QNP_WinInvalidate(HWND hwnd)
{
    if (hwnd)
        InvalidateRect(hwnd, nullptr, TRUE);
}
