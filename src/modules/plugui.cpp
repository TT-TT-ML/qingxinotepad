#include "plugui.h"
#include "core/globals.h"
#include "theme.h"
#include "textfit.h"

#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <map>
#include <string>

namespace
{
struct PanelState
{
    int mode = QNP_UI_NONE;
    int padding = 8;
    int gap = 6;
    int cols = 2;
};

bool g_classReady = false;
std::map<HWND, WNDPROC> g_plugins;

COLORREF BgColor() { return IsDarkMode() ? RGB(40, 42, 47) : RGB(246, 247, 250); }
COLORREF FgColor() { return IsDarkMode() ? RGB(226, 228, 233) : RGB(32, 34, 40); }

void ApplyFont(HWND h)
{
    HFONT f = UiFont();
    if (f)
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
}

void RelayoutPanel(HWND panel)
{
    PanelState *st = reinterpret_cast<PanelState *>(GetWindowLongPtrW(panel, GWLP_USERDATA));
    if (!st || st->mode == QNP_UI_NONE)
        return;
    RECT rc = {};
    GetClientRect(panel, &rc);
    const int pad = st->padding;
    const int availW = (std::max)(1, static_cast<int>(rc.right) - 2 * pad);
    const int availH = (std::max)(1, static_cast<int>(rc.bottom) - 2 * pad);

    int x = pad, y = pad, rowH = 0, idx = 0;
    for (HWND c = GetWindow(panel, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
    {
        if (!IsWindowVisible(c))
            continue;
        RECT cr = {};
        GetWindowRect(c, &cr);
        const int wantW = static_cast<int>(cr.right - cr.left);
        const int wantH = static_cast<int>(cr.bottom - cr.top);
        int w = wantW, h = wantH;
        if (st->mode == QNP_UI_COLUMN)
        {
            w = availW;
            MoveWindow(c, x, y, w, h, TRUE);
            y += h + st->gap;
        }
        else if (st->mode == QNP_UI_ROW)
        {
            MoveWindow(c, x, y, w, availH, TRUE);
            x += w + st->gap;
        }
        else // grid
        {
            const int cols = (std::max)(1, st->cols);
            const int cw = (availW - st->gap * (cols - 1)) / cols;
            const int rows = (std::max)(1, (static_cast<int>(rc.bottom) - 2 * pad + st->gap) / (wantH + st->gap));
            const int ch = (availH - st->gap * (rows - 1)) / rows;
            const int col = idx % cols;
            const int row = idx / cols;
            MoveWindow(c, pad + col * (cw + st->gap), pad + row * (ch + st->gap), cw, ch, TRUE);
            ++idx;
        }
    }
    (void)rowH;
}

void RelayoutPanel(HWND panel);
void FillPanels(HWND win);

LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_ERASEBKGND:
    {
        HDC dc = reinterpret_cast<HDC>(wParam);
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        HBRUSH b = CreateSolidBrush(BgColor());
        FillRect(dc, &rc, b);
        DeleteObject(b);
        return 1;
    }
    case WM_PAINT:
    {
        PAINTSTRUCT ps = {};
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        HBRUSH b = CreateSolidBrush(BgColor());
        FillRect(dc, &rc, b);
        DeleteObject(b);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetBkColor(dc, BgColor());
        SetTextColor(dc, FgColor());
        static HBRUSH s_brush = nullptr;
        if (!s_brush)
            s_brush = CreateSolidBrush(BgColor());
        return reinterpret_cast<LRESULT>(s_brush);
    }
    case WM_SIZE:
        RelayoutPanel(hwnd);
        return 0;
    case WM_COMMAND:
    {
        // 控件的通知先交给面板的父窗口（插件子窗口能收到自己的 WM_COMMAND），
        // 面板直接挂在主窗口时就是主窗口。
        HWND target = GetParent(hwnd);
        if (target && target != hwnd)
            SendMessageW(target, WM_COMMAND, wParam, lParam);
        else if (g_hwndMain)
            SendMessageW(g_hwndMain, WM_COMMAND, wParam, lParam);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK ChildProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_SIZE)
        FillPanels(hwnd);
    auto it = g_plugins.find(hwnd);
    if (it != g_plugins.end() && it->second)
    {
        LRESULT r = 0;
#ifdef _MSC_VER
        __try
        {
            r = it->second(hwnd, msg, wParam, lParam);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            r = 0;
        }
#else
        try
        {
            r = it->second(hwnd, msg, wParam, lParam);
        }
        catch (...)
        {
            r = 0;
        }
#endif
        if (r)
            return r;
    }
    if (msg == WM_DESTROY)
        g_plugins.erase(hwnd);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void MaybeRelayout(HWND parent)
{
    wchar_t cls[64] = {};
    if (parent && GetClassNameW(parent, cls, 64) && lstrcmpW(cls, L"QingxiUiPanel") == 0)
        RelayoutPanel(parent);
}

void FillPanels(HWND win)
{
    RECT rc = {};
    GetClientRect(win, &rc);
    for (HWND c = GetWindow(win, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
    {
        wchar_t cls[64] = {};
        GetClassNameW(c, cls, 64);
        if (lstrcmpW(cls, L"QingxiUiPanel") == 0)
            MoveWindow(c, 0, 0, rc.right, rc.bottom, TRUE);
    }
}

void EnsureClasses()
{
    if (g_classReady)
        return;
    g_classReady = true;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = PanelProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"QingxiUiPanel";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = ChildProc;
    wc.lpszClassName = L"QingxiPluginChild";
    wc.style = CS_DBLCLKS;
    RegisterClassExW(&wc);
}
} // namespace

HWND PlugUiPanel(HWND parent, int x, int y, int w, int h)
{
    EnsureClasses();
    // 子窗口里的面板直接铺满客户区，避免插件算错尺寸被裁掉
    wchar_t pcls[64] = {};
    if (parent && GetClassNameW(parent, pcls, 64) && lstrcmpW(pcls, L"QingxiPluginChild") == 0)
    {
        RECT rc = {};
        GetClientRect(parent, &rc);
        x = 0;
        y = 0;
        w = rc.right;
        h = rc.bottom;
    }
    HWND p = CreateWindowExW(0, L"QingxiUiPanel", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                             x, y, w, h, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (p)
        SetWindowLongPtrW(p, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(new PanelState()));
    return p;
}

void PlugUiSetLayout(HWND panel, int mode, int padding, int gap, int cols)
{
    PanelState *st = reinterpret_cast<PanelState *>(GetWindowLongPtrW(panel, GWLP_USERDATA));
    if (!st)
        return;
    st->mode = mode;
    if (padding >= 0)
        st->padding = padding;
    if (gap >= 0)
        st->gap = gap;
    if (cols > 0)
        st->cols = cols;
    RelayoutPanel(panel);
}

void PlugUiRelayout(HWND panel) { RelayoutPanel(panel); }

HWND PlugUiButton(HWND parent, const wchar_t *text, int id)
{
    HWND h = CreateWindowExW(0, L"BUTTON", text ? text : L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                             0, 0, 96, 26, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             GetModuleHandleW(nullptr), nullptr);
    ApplyFont(h);
    MaybeRelayout(parent);
    return h;
}

HWND PlugUiLabel(HWND parent, const wchar_t *text)
{
    HWND h = CreateWindowExW(0, L"STATIC", text ? text : L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
                             0, 0, 120, 20, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    ApplyFont(h);
    MaybeRelayout(parent);
    return h;
}

HWND PlugUiEdit(HWND parent, const wchar_t *text, int id, bool multiline)
{
    HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text ? text : L"",
                             WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL |
                                 (multiline ? (ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL) : 0),
                             0, 0, 160, multiline ? 80 : 24, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             GetModuleHandleW(nullptr), nullptr);
    ApplyFont(h);
    MaybeRelayout(parent);
    return h;
}

HWND PlugUiCheck(HWND parent, const wchar_t *text, int id)
{
    HWND h = CreateWindowExW(0, L"BUTTON", text ? text : L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                             0, 0, 140, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             GetModuleHandleW(nullptr), nullptr);
    ApplyFont(h);
    MaybeRelayout(parent);
    return h;
}

HWND PlugUiCombo(HWND parent, int id)
{
    HWND h = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                             0, 0, 160, 200, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             GetModuleHandleW(nullptr), nullptr);
    ApplyFont(h);
    MaybeRelayout(parent);
    return h;
}

HWND PlugUiList(HWND parent, int id)
{
    HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                             WS_CHILD | WS_VISIBLE | LBS_NOTIFY | WS_VSCROLL,
                             0, 0, 180, 120, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             GetModuleHandleW(nullptr), nullptr);
    ApplyFont(h);
    MaybeRelayout(parent);
    return h;
}

HWND PlugUiChildWindow(const wchar_t *title, int w, int h)
{
    EnsureClasses();
    RECT owner = {};
    if (g_hwndMain)
        GetWindowRect(g_hwndMain, &owner);
    const int cx = static_cast<int>((owner.left + owner.right) / 2 - w / 2);
    const int cy = static_cast<int>((owner.top + owner.bottom) / 2 - h / 2);
    return CreateWindowExW(WS_EX_TOOLWINDOW, L"QingxiPluginChild", title ? title : L"Plugin",
                           WS_OVERLAPPEDWINDOW | WS_VISIBLE, cx, cy, w, h, g_hwndMain, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
}

bool PlugUiSubclass(HWND hwnd, WNDPROC proc)
{
    if (!hwnd || !proc)
        return false;
    g_plugins[hwnd] = proc;
    return true;
}
