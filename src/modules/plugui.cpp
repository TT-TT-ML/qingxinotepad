#include "plugui.h"
#include "core/globals.h"
#include "theme.h"
#include "textfit.h"

#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <map>
#include <string>
#include <set>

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
std::set<HWND> g_panels;
HBRUSH g_bkBrush = nullptr;
COLORREF g_bkColor = CLR_INVALID;

HBRUSH BkBrush()
{
    const COLORREF c = IsDarkMode() ? RGB(40, 42, 47) : RGB(246, 247, 250);
    if (!g_bkBrush || g_bkColor != c)
    {
        if (g_bkBrush)
            DeleteObject(g_bkBrush);
        g_bkBrush = CreateSolidBrush(c);
        g_bkColor = c;
    }
    return g_bkBrush;
}

COLORREF BgColor() { return IsDarkMode() ? RGB(40, 42, 47) : RGB(246, 247, 250); }
COLORREF Blend(COLORREF c) { return RGB((std::min)(255, GetRValue(c) + 18), (std::min)(255, GetGValue(c) + 18), (std::min)(255, GetBValue(c) + 18)); }
std::wstring GetText(HWND h) { wchar_t b[512] = {}; GetWindowTextW(h, b, 512); return b; }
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

    int x = pad, y = pad, idx = 0;
    if (st->mode == QNP_UI_GRID)
    {
        // 先统计行数和统一行高，避免每个控件按自己的原始高度算出不同布局
        int maxH = 1, count = 0;
        for (HWND c = GetWindow(panel, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
        {
            if (!IsWindowVisible(c))
                continue;
            RECT cr = {};
            GetWindowRect(c, &cr);
            maxH = (std::max)(maxH, static_cast<int>(cr.bottom - cr.top));
            ++count;
        }
        const int cols = (std::max)(1, st->cols);
        const int rows = (std::max)(1, (count + cols - 1) / cols);
        const int cw = (std::max)(1, (availW - st->gap * (cols - 1)) / cols);
        const int ch = (std::max)(1, (availH - st->gap * (rows - 1)) / rows);
        for (int i = 0; i < count; ++i)
        {
            const int col = i % cols;
            const int row = i / cols;
            HWND c = GetWindow(panel, GW_CHILD);
            for (int k = 0; k < i && c; ++k)
                c = GetWindow(c, GW_HWNDNEXT);
            while (c && !IsWindowVisible(c))
                c = GetWindow(c, GW_HWNDNEXT);
            if (!c)
                break;
            MoveWindow(c, pad + col * (cw + st->gap), pad + row * (ch + st->gap), cw, ch, TRUE);
        }
        return;
    }
    for (HWND c = GetWindow(panel, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
    {
        if (!IsWindowVisible(c))
            continue;
        RECT cr = {};
        GetWindowRect(c, &cr);
        const int w = static_cast<int>(cr.right - cr.left);
        const int h = static_cast<int>(cr.bottom - cr.top);
        if (st->mode == QNP_UI_COLUMN)
        {
            MoveWindow(c, x, y, availW, h, TRUE);
            y += h + st->gap;
        }
        else // ROW
        {
            MoveWindow(c, x, y, w, availH, TRUE);
            x += w + st->gap;
        }
        ++idx;
    }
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
        return reinterpret_cast<LRESULT>(BkBrush());
    }
    case WM_NCDESTROY:
    {
        PanelState *st = reinterpret_cast<PanelState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        delete st;
        g_panels.erase(hwnd);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        break;
    }
    case WM_CTLCOLORLISTBOX:
    {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetBkColor(dc, BgColor());
        SetTextColor(dc, FgColor());
        return reinterpret_cast<LRESULT>(BkBrush());
    }
    case WM_DRAWITEM:
    {
        const DRAWITEMSTRUCT *dis = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
        if (!dis || !dis->hwndItem)
            break;
        const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
        const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
        RECT rc = dis->rcItem;
        HBRUSH back = CreateSolidBrush(pressed && !disabled ? Blend(BgColor()) : BgColor());
        FillRect(dis->hDC, &rc, back);
        DeleteObject(back);
        if (dis->CtlType == ODT_BUTTON && ((GetWindowLongPtrW(dis->hwndItem, GWL_STYLE) & 0x0F) == BS_AUTOCHECKBOX))
        {
            // 复选框
            const int box = 16;
            RECT b = {rc.left + 2, rc.top + (rc.bottom - rc.top - box) / 2, rc.left + 2 + box,
                      rc.top + (rc.bottom - rc.top - box) / 2 + box};
            HBRUSH fill = CreateSolidBrush(pressed ? Blend(BgColor()) : RGB(255, 255, 255));
            FillRect(dis->hDC, &b, fill);
            DeleteObject(fill);
            FrameRect(dis->hDC, &b, disabled ? GetSysColorBrush(COLOR_GRAYTEXT) : GetSysColorBrush(COLOR_WINDOWTEXT));
            if (pressed)
            {
                HPEN pen = CreatePen(PS_SOLID, 2, RGB(60, 130, 220));
                HGDIOBJ old = SelectObject(dis->hDC, pen);
                MoveToEx(dis->hDC, b.left + 3, b.top + 8, nullptr);
                LineTo(dis->hDC, b.left + 6, b.top + 12);
                LineTo(dis->hDC, b.right - 3, b.top + 4);
                SelectObject(dis->hDC, old);
                DeleteObject(pen);
            }
            RECT tr = rc;
            tr.left = b.right + 6;
            SetBkMode(dis->hDC, TRANSPARENT);
            SetTextColor(dis->hDC, disabled ? GetSysColor(COLOR_GRAYTEXT) : FgColor());
            DrawTextW(dis->hDC, GetText(dis->hwndItem).c_str(), -1, &tr,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        else
        {
            // 普通按钮
            RECT br = rc;
            InflateRect(&br, -1, -1);
            FrameRect(dis->hDC, &br, GetSysColorBrush(pressed ? COLOR_WINDOWTEXT : COLOR_3DSHADOW));
            SetBkMode(dis->hDC, TRANSPARENT);
            SetTextColor(dis->hDC, FgColor());
            HFONT fnt = reinterpret_cast<HFONT>(SendMessageW(dis->hwndItem, WM_GETFONT, 0, 0));
            HGDIOBJ oldFont = fnt ? SelectObject(dis->hDC, fnt) : nullptr;
            DrawTextW(dis->hDC, GetText(dis->hwndItem).c_str(), -1, &br,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (oldFont && oldFont != HGDI_ERROR)
                SelectObject(dis->hDC, oldFont);
            if (dis->itemState & ODS_FOCUS)
            {
                RECT fr = br;
                InflateRect(&fr, -2, -2);
                DrawFocusRect(dis->hDC, &fr);
            }
        }
        return 1;
    }
    case WM_MEASUREITEM:
    {
        MEASUREITEMSTRUCT *mis = reinterpret_cast<MEASUREITEMSTRUCT *>(lParam);
        if (mis && mis->CtlType == ODT_LISTBOX)
            mis->itemHeight = 22;
        return 1;
    }
    case WM_SIZE:
        RelayoutPanel(hwnd);
        return 0;
    case WM_COMMAND:
    {
        // 控件的通知交给面板的父窗口；只有当父窗口确实挂了插件的窗口过程时才转，
        // 否则面板直接挂在主窗口上时，插件控件的 id 会被主窗口当成自己的菜单命令。
        HWND target = GetParent(hwnd);
        if (target && target != hwnd && g_plugins.count(target))
            SendMessageW(target, WM_COMMAND, wParam, lParam);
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
    {
        SetWindowLongPtrW(p, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(new PanelState()));
        g_panels.insert(p);
    }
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
    HWND h = CreateWindowExW(0, L"BUTTON", text ? text : L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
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

void PlugUiRefresh()
{
    for (std::set<HWND>::iterator it = g_panels.begin(); it != g_panels.end(); ++it)
    {
        if (!IsWindow(*it))
            continue;
        InvalidateRect(*it, nullptr, TRUE);
        RelayoutPanel(*it);
        for (HWND c = GetWindow(*it, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
            InvalidateRect(c, nullptr, TRUE);
    }
}