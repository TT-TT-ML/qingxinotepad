// TODO/FIXME 清单插件：扫描全文关键字，列表展示，双击跳到对应行
#include "qnp_api.h"
#include <vector>
#include <cwchar>

static HWND g_win = nullptr;
static HWND g_panel = nullptr;
static HWND g_list = nullptr;
static HWND g_status = nullptr;
static std::vector<size_t> g_offsets;

static HWND FindEditor(HWND parent)
{
    if (!parent)
    {
        parent = GetForegroundWindow();
        if (!parent)
            return nullptr;
    }
    HWND found = nullptr;
    struct Ctx
    {
        HWND *out;
    } ctx = {&found};
    EnumChildWindows(parent, [](HWND child, LPARAM lp) -> BOOL
    {
        wchar_t cls[64] = {};
        GetClassNameW(child, cls, 64);
        if (lstrcmpW(cls, L"LegacyCodeEdit") == 0)
        {
            *reinterpret_cast<Ctx *>(lp)->out = child;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return found;
}

static void Refresh()
{
    if (!g_list)
        return;
    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    g_offsets.clear();

    const std::wstring text = QnpAllText();
    size_t pos = 0;
    int line = 1;
    int hits = 0;
    while (pos <= text.size())
    {
        size_t e = text.find(L'\n', pos);
        if (e == std::wstring::npos)
            e = text.size();
        std::wstring ln = text.substr(pos, e - pos);
        if (!ln.empty() && ln.back() == L'\r')
            ln.pop_back();
        const wchar_t *keys[] = {L"TODO", L"FIXME", L"HACK", L"XXX", L"待办", L"待完成"};
        for (const wchar_t *k : keys)
        {
            size_t at = ln.find(k);
            if (at == std::wstring::npos)
                continue;
            wchar_t item[512] = {};
            _snwprintf_s(item, 512, _TRUNCATE, L"第 %d 行  %s", line, ln.c_str());
            SendMessageW(g_list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
            g_offsets.push_back(pos + at);
            ++hits;
            break;
        }
        pos = e + 1;
        ++line;
    }
    wchar_t msg[96] = {};
    _snwprintf_s(msg, 96, _TRUNCATE, L"共找到 %d 处，双击条目跳转到该行。", hits);
    if (g_status)
        SetWindowTextW(g_status, msg);
}

static void CopyList()
{
    if (!g_list)
        return;
    const int n = static_cast<int>(SendMessageW(g_list, LB_GETCOUNT, 0, 0));
    std::wstring all;
    for (int i = 0; i < n; ++i)
    {
        const int len = static_cast<int>(SendMessageW(g_list, LB_GETTEXTLEN, static_cast<WPARAM>(i), 0));
        if (len <= 0)
            continue;
        std::wstring s(static_cast<size_t>(len) + 1, L'\0');
        SendMessageW(g_list, LB_GETTEXT, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&s[0]));
        s.resize(static_cast<size_t>(len));
        all += s + L"\r\n";
    }
    if (all.empty())
    {
        QnpMsg(L"清单为空，没什么可复制的。");
        return;
    }
    if (OpenClipboard(g_win))
    {
        EmptyClipboard();
        const size_t bytes = (all.size() + 1) * sizeof(wchar_t);
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (h)
        {
            void *p = GlobalLock(h);
            if (p)
            {
                memcpy(p, all.c_str(), bytes);
                GlobalUnlock(h);
                SetClipboardData(CF_UNICODETEXT, h);
            }
        }
        CloseClipboard();
    }
}

static void JumpTo(int index)
{
    if (index < 0 || index >= static_cast<int>(g_offsets.size()))
        return;
    HWND ed = FindEditor(g_win);
    if (!ed)
    {
        QnpMsg(L"没找到编辑器窗口，无法跳转。");
        return;
    }
    const size_t at = g_offsets[static_cast<size_t>(index)];
    SendMessageW(ed, EM_SETSEL, static_cast<WPARAM>(at), static_cast<LPARAM>(at));
    SendMessageW(ed, EM_SCROLLCARET, 0, 0);
    SetFocus(ed);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)hwnd;
    (void)lp;
    if (msg == WM_DESTROY)
    {
        g_win = g_panel = g_list = g_status = nullptr;
        g_offsets.clear();
        return 0;
    }
    if (msg == WM_COMMAND)
    {
        const WORD id = LOWORD(wp);
        const WORD code = HIWORD(wp);
        if (id == 301 && code == 0)
        {
            Refresh();
            return 1;
        }
        if (id == 302 && code == 0)
        {
            CopyList();
            return 1;
        }
        if (id == 303 && code == LBN_DBLCLK)
        {
            const int idx = static_cast<int>(SendMessageW(g_list, LB_GETCURSEL, 0, 0));
            JumpTo(idx);
            return 1;
        }
    }
    return 0;
}

static void OnOpen(void *)
{
    if (!qnp.Child || !qnp.Panel)
        return;
    if (g_panel && IsWindow(g_panel))
    {
        ShowWindow(GetParent(g_panel), SW_SHOW);
        SetForegroundWindow(GetParent(g_panel));
        Refresh();
        return;
    }
    g_win = qnp.Child(L"待办清单", 520, 340);
    if (!g_win)
        return;
    if (qnp.Subclass)
        qnp.Subclass(g_win, WndProc);
    g_panel = qnp.Panel(g_win, 0, 0, 520, 340);
    if (qnp.Layout)
        qnp.Layout(g_panel, 2, 10, 8, 1);
    g_list = qnp.List ? qnp.List(g_panel, 303) : nullptr;
    if (qnp.Button)
        qnp.Button(g_panel, L"重新扫描", 301);
    if (qnp.Button)
        qnp.Button(g_panel, L"复制清单", 302);
    g_status = qnp.Label ? qnp.Label(g_panel, L"等待扫描…") : nullptr;
    Refresh();
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;
    qnp.Menu(L"打开待办清单面板…", OnOpen, nullptr);
    return 1;
}
