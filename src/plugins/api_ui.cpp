// 插件 API —— 方向三：类 Qt 的界面控件库（50 个）
// QNP_Ui*：面板/分组/按钮/勾选/单行多行编辑/数字框/滑条/进度/下拉/列表/
// 选项卡/树/布局/间距/分隔线/启用隐藏/文本/字体/颜色/主题色/消息框/颜色框/DPI。
#include "plugin.h"
#include "plugui.h"
#include "textfit.h"
#include "theme.h"
#include "core/globals.h"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <map>
#include <string>
#include <vector>

namespace
{
void ApplyFont(HWND h)
{
    const HFONT f = UiFont();
    if (f)
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
}

COLORREF ThemeColor(int which)
{
    const bool dark = IsDarkMode();
    switch (which)
    {
    case 0: return dark ? RGB(40, 42, 47) : RGB(246, 247, 250);   // 背景
    case 1: return dark ? RGB(226, 228, 233) : RGB(32, 34, 40);   // 文字
    case 2: return dark ? RGB(95, 98, 105) : RGB(200, 203, 210);  // 边框
    case 3: return dark ? RGB(86, 156, 214) : RGB(0, 120, 212);   // 强调
    case 4: return dark ? RGB(60, 63, 70) : RGB(220, 226, 236);   // 选中背景
    default: return dark ? RGB(140, 140, 140) : RGB(120, 120, 120);
    }
}

std::wstring GetTextW(HWND h)
{
    wchar_t b[1024] = {};
    GetWindowTextW(h, b, 1024);
    return b;
}

struct PageInfo
{
    HWND tab = nullptr;
    std::vector<HWND> pages;
};
std::map<HWND, PageInfo> g_tabs;

struct SpinInfo
{
    int lo = 0;
    int hi = 100;
};
std::map<HWND, SpinInfo> g_spins;

LRESULT CALLBACK SpinProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR idSub, DWORD_PTR ref)
{
    UNREFERENCED_PARAMETER(idSub);
    if (msg == WM_KILLFOCUS || msg == WM_KEYDOWN)
    {
        if (msg == WM_KEYDOWN && wParam != VK_RETURN)
            return DefSubclassProc(hwnd, msg, wParam, lParam);
        SpinInfo *si = reinterpret_cast<SpinInfo *>(ref);
        wchar_t buf[64] = {};
        GetWindowTextW(hwnd, buf, 64);
        int v = _wtoi(buf);
        if (si)
        {
            if (v < si->lo)
                v = si->lo;
            if (v > si->hi)
                v = si->hi;
        }
        wchar_t out[64] = {};
        swprintf_s(out, L"%d", v);
        SetWindowTextW(hwnd, out);
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

struct PromptState
{
    std::wstring title;
    std::wstring prompt;
    std::wstring value;
    bool ok = false;
    HFONT font = nullptr;
};

LRESULT CALLBACK PromptProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    PromptState *ps = reinterpret_cast<PromptState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg)
    {
    case WM_CREATE:
        return 0;
    case WM_COMMAND:
        if (ps)
        {
            if (LOWORD(wParam) == 1)
            {
                wchar_t b[512] = {};
                GetDlgItemTextW(hwnd, 101, b, 512);
                ps->value = b;
                ps->ok = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wParam) == 2)
            {
                DestroyWindow(hwnd);
                return 0;
            }
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool RunPrompt(HWND owner, const wchar_t *title, const wchar_t *prompt, const wchar_t *defVal,
               std::wstring *out)
{
    PromptState ps;
    ps.title = title ? title : L"输入";
    ps.prompt = prompt ? prompt : L"";
    ps.value = defVal ? defVal : L"";
    ps.font = UiFont();

    static bool clsDone = false;
    if (!clsDone)
    {
        clsDone = true;
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PromptProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"QnpApiPrompt";
        RegisterClassExW(&wc);
    }

    RECT rc = {0, 0, 420, 170};
    AdjustWindowRectEx(&rc, WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME, L"QnpApiPrompt", ps.title.c_str(),
                             WS_CAPTION | WS_SYSMENU | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                             rc.right - rc.left, rc.bottom - rc.top, owner, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
    if (!h)
        return false;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&ps));

    HWND lab = CreateWindowExW(0, L"STATIC", ps.prompt.c_str(), WS_CHILD | WS_VISIBLE,
                               16, 14, 380, 40, h, nullptr, nullptr, nullptr);
    HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", ps.value.c_str(),
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                16, 58, 380, 26, h, reinterpret_cast<HMENU>(101), nullptr, nullptr);
    HWND ok = CreateWindowExW(0, L"BUTTON", L"确定", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                              220, 104, 80, 28, h, reinterpret_cast<HMENU>(1), nullptr, nullptr);
    HWND cancel = CreateWindowExW(0, L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                  312, 104, 80, 28, h, reinterpret_cast<HMENU>(2), nullptr, nullptr);
    if (ps.font)
    {
        SendMessageW(lab, WM_SETFONT, reinterpret_cast<WPARAM>(ps.font), TRUE);
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(ps.font), TRUE);
        SendMessageW(ok, WM_SETFONT, reinterpret_cast<WPARAM>(ps.font), TRUE);
        SendMessageW(cancel, WM_SETFONT, reinterpret_cast<WPARAM>(ps.font), TRUE);
    }
    if (owner)
    {
        RECT r = {};
        RECT o = {};
        if (GetWindowRect(h, &r) && GetWindowRect(owner, &o))
            SetWindowPos(h, nullptr,
                         o.left + ((o.right - o.left) - (r.right - r.left)) / 2,
                         o.top + ((o.bottom - o.top) - (r.bottom - r.top)) / 3,
                         0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }
    SetFocus(edit);
    if (owner)
        EnableWindow(owner, FALSE); // 模态循环里禁用宿主窗口

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0))
    {
        if (msg.message == WM_QUIT)
            break;
        if (!IsDialogMessageW(h, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!IsWindow(h))
            break;
    }
    if (owner)
        EnableWindow(owner, TRUE);
    if (owner)
        SetForegroundWindow(owner);
    if (ps.ok)
        *out = ps.value;
    return ps.ok;
}

} // namespace
extern "C" __declspec(dllexport) HWND QNP_UiPanel(HWND parent, int x, int y, int w, int h)
{
    return PlugUiPanel(parent ? parent : g_hwndMain, x, y, w, h);
}

extern "C" __declspec(dllexport) void QNP_UiSetLayout(HWND panel, int mode, int padding, int gap, int cols)
{
    PlugUiSetLayout(panel, mode, padding, gap, cols);
}

extern "C" __declspec(dllexport) void QNP_UiRelayout(HWND panel)
{
    PlugUiRelayout(panel);
}

extern "C" __declspec(dllexport) HWND QNP_UiGroup(HWND parent, const wchar_t *text)
{
    HWND h = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                             0, 0, 200, 100, parent ? parent : g_hwndMain, nullptr, nullptr, nullptr);
    ApplyFont(h);
    return h;
}

extern "C" __declspec(dllexport) HWND QNP_UiLabel(HWND parent, const wchar_t *text)
{
    return PlugUiLabel(parent, text);
}

extern "C" __declspec(dllexport) HWND QNP_UiButton(HWND parent, const wchar_t *text, int id)
{
    return PlugUiButton(parent, text, id);
}

extern "C" __declspec(dllexport) HWND QNP_UiToolButton(HWND parent, const wchar_t *text, int id)
{
    HWND h = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_FLAT,
                             0, 0, 90, 26, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             nullptr, nullptr);
    ApplyFont(h);
    return h;
}

extern "C" __declspec(dllexport) HWND QNP_UiCheck(HWND parent, const wchar_t *text, int id)
{
    return PlugUiCheck(parent, text, id);
}

extern "C" __declspec(dllexport) HWND QNP_UiRadio(HWND parent, const wchar_t *text, int id)
{
    HWND h = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON,
                             0, 0, 140, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             nullptr, nullptr);
    ApplyFont(h);
    return h;
}

extern "C" __declspec(dllexport) HWND QNP_UiEdit(HWND parent, const wchar_t *text, int id, int multiline)
{
    return PlugUiEdit(parent, text, id, multiline != 0);
}

extern "C" __declspec(dllexport) HWND QNP_UiTextEdit(HWND parent, const wchar_t *text, int id)
{
    HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text,
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE |
                                 ES_AUTOVSCROLL | ES_WANTRETURN, 0, 0, 240, 140, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    ApplyFont(h);
    return h;
}

extern "C" __declspec(dllexport) HWND QNP_UiPassword(HWND parent, const wchar_t *text, int id)
{
    HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text,
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL,
                             0, 0, 180, 24, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             nullptr, nullptr);
    ApplyFont(h);
    return h;
}

extern "C" __declspec(dllexport) HWND QNP_UiSpin(HWND parent, int lo, int hi, int value, int id)
{
    wchar_t buf[32] = {};
    swprintf_s(buf, L"%d", value);
    HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", buf,
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_AUTOHSCROLL,
                             0, 0, 80, 24, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             nullptr, nullptr);
    ApplyFont(h);
    SpinInfo si;
    si.lo = lo;
    si.hi = hi;
    g_spins[h] = si;
    SetWindowSubclass(h, SpinProc, 1, reinterpret_cast<DWORD_PTR>(&g_spins[h]));
    return h;
}

extern "C" __declspec(dllexport) HWND QNP_UiSlider(HWND parent, int lo, int hi, int value, int id)
{
    HWND h = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ,
                             0, 0, 180, 30, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             nullptr, nullptr);
    SendMessageW(h, TBM_SETRANGEMIN, FALSE, static_cast<LPARAM>(lo));
    SendMessageW(h, TBM_SETRANGEMAX, FALSE, static_cast<LPARAM>(hi));
    SendMessageW(h, TBM_SETPOS, TRUE, static_cast<LPARAM>(value));
    return h;
}

extern "C" __declspec(dllexport) HWND QNP_UiProgress(HWND parent, int id)
{
    return CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                           0, 0, 200, 20, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                           nullptr, nullptr);
}

extern "C" __declspec(dllexport) void QNP_UiProgressSet(HWND progress, int percent)
{
    if (!progress)
        return;
    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    SendMessageW(progress, PBM_SETPOS, static_cast<WPARAM>(percent), 0);
}

extern "C" __declspec(dllexport) HWND QNP_UiCombo(HWND parent, int id)
{
    return PlugUiCombo(parent, id);
}

extern "C" __declspec(dllexport) int QNP_UiComboAdd(HWND combo, const wchar_t *text)
{
    if (!combo || !text)
        return -1;
    return static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text)));
}

extern "C" __declspec(dllexport) void QNP_UiComboClear(HWND combo)
{
    if (combo)
        SendMessageW(combo, CB_RESETCONTENT, 0, 0);
}

extern "C" __declspec(dllexport) int QNP_UiComboCount(HWND combo)
{
    return combo ? static_cast<int>(SendMessageW(combo, CB_GETCOUNT, 0, 0)) : 0;
}

extern "C" __declspec(dllexport) int QNP_UiComboSelected(HWND combo)
{
    return combo ? static_cast<int>(SendMessageW(combo, CB_GETCURSEL, 0, 0)) : -1;
}

extern "C" __declspec(dllexport) int QNP_UiComboSetSelected(HWND combo, int index)
{
    if (!combo)
        return 0;
    SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(index), 0);
    return 1;
}

extern "C" __declspec(dllexport) HWND QNP_UiList(HWND parent, int id)
{
    return PlugUiList(parent, id);
}

extern "C" __declspec(dllexport) int QNP_UiListAdd(HWND list, const wchar_t *text)
{
    if (!list || !text)
        return -1;
    return static_cast<int>(SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text)));
}

extern "C" __declspec(dllexport) void QNP_UiListClear(HWND list)
{
    if (list)
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
}

extern "C" __declspec(dllexport) int QNP_UiListCount(HWND list)
{
    return list ? static_cast<int>(SendMessageW(list, LB_GETCOUNT, 0, 0)) : 0;
}

extern "C" __declspec(dllexport) int QNP_UiListSelected(HWND list)
{
    return list ? static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0)) : -1;
}

extern "C" __declspec(dllexport) int QNP_UiListSetSelected(HWND list, int index)
{
    if (!list)
        return 0;
    SendMessageW(list, LB_SETCURSEL, static_cast<WPARAM>(index), 0);
    return 1;
}

extern "C" __declspec(dllexport) HWND QNP_UiTab(HWND parent, int id)
{
    HWND h = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                             0, 0, 320, 220, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             nullptr, nullptr);
    ApplyFont(h);
    PageInfo pi;
    pi.tab = h;
    g_tabs[h] = pi;
    return h;
}

extern "C" __declspec(dllexport) HWND QNP_UiTabAdd(HWND tab, const wchar_t *title)
{
    if (!tab)
        return nullptr;
    TCITEMW it = {};
    it.mask = TCIF_TEXT;
    it.pszText = const_cast<wchar_t *>(title ? title : L"页面");
    const int idx = static_cast<int>(SendMessageW(tab, TCM_GETITEMCOUNT, 0, 0));
    SendMessageW(tab, TCM_INSERTITEMW, static_cast<WPARAM>(idx), reinterpret_cast<LPARAM>(&it));

    RECT rc = {};
    GetClientRect(tab, &rc);
    SendMessageW(tab, TCM_ADJUSTRECT, FALSE, reinterpret_cast<LPARAM>(&rc));
    HWND page = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_CLIPCHILDREN,
                                rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, tab,
                                nullptr, nullptr, nullptr);
    g_tabs[tab].pages.push_back(page);
    if (idx == 0)
        ShowWindow(page, SW_SHOW);
    return page;
}

extern "C" __declspec(dllexport) int QNP_UiTabCurrent(HWND tab)
{
    return tab ? static_cast<int>(SendMessageW(tab, TCM_GETCURSEL, 0, 0)) : -1;
}

extern "C" __declspec(dllexport) int QNP_UiTabSelect(HWND tab, int index)
{
    auto it = g_tabs.find(tab);
    if (it == g_tabs.end() || index < 0 || index >= static_cast<int>(it->second.pages.size()))
        return 0;
    SendMessageW(tab, TCM_SETCURSEL, static_cast<WPARAM>(index), 0);
    for (size_t i = 0; i < it->second.pages.size(); ++i)
        ShowWindow(it->second.pages[i], (static_cast<int>(i) == index) ? SW_SHOW : SW_HIDE);
    return 1;
}

extern "C" __declspec(dllexport) HWND QNP_UiTree(HWND parent, int id)
{
    HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASLINES | TVS_HASBUTTONS |
                                 TVS_LINESATROOT | TVS_SHOWSELALWAYS,
                             0, 0, 240, 200, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             nullptr, nullptr);
    ApplyFont(h);
    return h;
}

extern "C" __declspec(dllexport) int QNP_UiTreeAdd(HWND tree, const wchar_t *text, int parentItem)
{
    if (!tree)
        return -1;
    TVINSERTSTRUCTW is = {};
    is.hParent = (parentItem < 0) ? TVI_ROOT : reinterpret_cast<HTREEITEM>(static_cast<INT_PTR>(parentItem));
    is.hInsertAfter = TVI_LAST;
    is.item.mask = TVIF_TEXT;
    is.item.pszText = const_cast<wchar_t *>(text ? text : L"");
    const HTREEITEM h = reinterpret_cast<HTREEITEM>(SendMessageW(tree, TVM_INSERTITEMW, 0,
                                                                 reinterpret_cast<LPARAM>(&is)));
    return static_cast<int>(reinterpret_cast<INT_PTR>(h));
}

extern "C" __declspec(dllexport) void QNP_UiTreeClear(HWND tree)
{
    if (tree)
        SendMessageW(tree, TVM_DELETEITEM, 0, reinterpret_cast<LPARAM>(TVI_ROOT));
}

extern "C" __declspec(dllexport) int QNP_UiTreeSelected(HWND tree, wchar_t *buf, int cap)
{
    if (!tree || !buf || cap <= 0)
        return 0;
    const HTREEITEM h = reinterpret_cast<HTREEITEM>(SendMessageW(tree, TVM_GETNEXTITEM, TVGN_CARET, 0));
    if (!h)
        return 0;
    wchar_t tmp[512] = {};
    TVITEMW it = {};
    it.mask = TVIF_TEXT;
    it.hItem = h;
    it.pszText = tmp;
    it.cchTextMax = 512;
    if (!SendMessageW(tree, TVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&it)))
        return 0;
    const int n = (cap - 1 < static_cast<int>(wcslen(tmp))) ? cap - 1 : static_cast<int>(wcslen(tmp));
    memcpy(buf, tmp, static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n > 0 ? n : 0] = 0;
    return n;
}

extern "C" __declspec(dllexport) HWND QNP_UiSpacer(HWND parent, int w, int h)
{
    return CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0,
                           w > 0 ? w : 1, h > 0 ? h : 1, parent, nullptr, nullptr, nullptr);
}

extern "C" __declspec(dllexport) HWND QNP_UiSeparator(HWND parent)
{
    return CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ,
                           0, 0, 200, 2, parent, nullptr, nullptr, nullptr);
}

extern "C" __declspec(dllexport) void QNP_UiSetEnabled(HWND h, int enabled)
{
    if (h)
        EnableWindow(h, enabled ? TRUE : FALSE);
}

extern "C" __declspec(dllexport) void QNP_UiSetVisible(HWND h, int visible)
{
    if (h)
        ShowWindow(h, visible ? SW_SHOW : SW_HIDE);
}

extern "C" __declspec(dllexport) void QNP_UiSetText(HWND h, const wchar_t *text)
{
    if (h)
        SetWindowTextW(h, text ? text : L"");
}

extern "C" __declspec(dllexport) int QNP_UiGetText(HWND h, wchar_t *buf, int cap)
{
    if (!h || !buf || cap <= 0)
        return 0;
    const std::wstring s = GetTextW(h);
    const int n = (cap - 1 < static_cast<int>(s.size())) ? cap - 1 : static_cast<int>(s.size());
    if (n > 0)
        memcpy(buf, s.c_str(), static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n > 0 ? n : 0] = 0;
    return n;
}

extern "C" __declspec(dllexport) void QNP_UiSetFontSize(HWND h, int points)
{
    if (!h || points <= 0)
        return;
    HDC dc = GetDC(h);
    const int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc)
        ReleaseDC(h, dc);
    LOGFONTW lf = {};
    lf.lfHeight = -MulDiv(points, dpi, 72);
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(lf.lfFaceName, L"Microsoft YaHei UI");
    HFONT f = CreateFontIndirectW(&lf);
    if (!f)
        return;
    SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    InvalidateRect(h, nullptr, TRUE);
}

extern "C" __declspec(dllexport) int QNP_UiSetColors(HWND h, unsigned int fg, unsigned int bg)
{
    if (!h)
        return 0;
    SetPropW(h, L"QnpFg", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(
                              RGB((fg >> 16) & 0xFF, (fg >> 8) & 0xFF, fg & 0xFF))));
    SetPropW(h, L"QnpBg", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(
                              RGB((bg >> 16) & 0xFF, (bg >> 8) & 0xFF, bg & 0xFF))));
    InvalidateRect(h, nullptr, TRUE);
    return 1;
}

extern "C" __declspec(dllexport) void QNP_UiInvalidate(HWND h)
{
    if (h)
        InvalidateRect(h, nullptr, TRUE);
}

extern "C" __declspec(dllexport) unsigned int QNP_UiThemeColor(int which)
{
    const COLORREF c = ThemeColor(which);
    return (static_cast<unsigned int>(GetRValue(c)) << 16) |
           (static_cast<unsigned int>(GetGValue(c)) << 8) |
           static_cast<unsigned int>(GetBValue(c));
}

extern "C" __declspec(dllexport) int QNP_UiMessageBox(const wchar_t *title, const wchar_t *text, int flags)
{
    return static_cast<int>(MessageBoxW(g_hwndMain, text ? text : L"", title ? title : L"插件",
                                        static_cast<UINT>(flags)));
}


extern "C" __declspec(dllexport) int QNP_UiPrompt(const wchar_t *title, const wchar_t *prompt,
                                                  const wchar_t *defVal, wchar_t *buf, int cap)
{
    std::wstring out;
    if (!RunPrompt(g_hwndMain, title, prompt, defVal, &out))
        return 0;
    if (buf && cap > 0)
    {
        const int n = (cap - 1 < static_cast<int>(out.size())) ? cap - 1 : static_cast<int>(out.size());
        if (n > 0)
            memcpy(buf, out.c_str(), static_cast<size_t>(n) * sizeof(wchar_t));
        buf[n > 0 ? n : 0] = 0;
    }
    return 1;
}

extern "C" __declspec(dllexport) unsigned int QNP_UiColorDialog(unsigned int initial)
{
    CHOOSECOLORW cc = {};
    COLORREF custom[16] = {};
    COLORREF base = RGB((initial >> 16) & 0xFF, (initial >> 8) & 0xFF, initial & 0xFF);
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = g_hwndMain;
    cc.rgbResult = base;
    cc.lpCustColors = custom;
    cc.Flags = CC_ANYCOLOR | CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&cc))
        return 0xFFFFFFFFu;
    return (static_cast<unsigned int>(GetRValue(cc.rgbResult)) << 16) |
           (static_cast<unsigned int>(GetGValue(cc.rgbResult)) << 8) |
           static_cast<unsigned int>(GetBValue(cc.rgbResult));
}

extern "C" __declspec(dllexport) int QNP_UiDpiScale(HWND refWnd, int value)
{
    HDC dc = GetDC(refWnd ? refWnd : g_hwndMain);
    const int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc)
        ReleaseDC(refWnd ? refWnd : g_hwndMain, dc);
    return MulDiv(value, dpi, 96);
}
