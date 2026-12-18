// 文本统计插件：实时显示字符/词/行/字节数
#include "qnp_api.h"
#include <cwctype>

static HWND g_panel = nullptr;
static HWND g_l1 = nullptr;
static HWND g_l2 = nullptr;
static HWND g_l3 = nullptr;
static HWND g_l4 = nullptr;

static void Refresh()
{
    if (!g_panel || !IsWindow(g_panel))
        return;
    const std::wstring s = QnpAllText();
    const std::wstring sel = QnpSelection();

    size_t chars = s.size();
    size_t visible = 0;
    size_t words = 0;
    size_t lines = 1;
    bool inWord = false;
    for (wchar_t c : s)
    {
        if (c != L'\r' && c != L'\n' && c != L'\t' && c != L' ')
            ++visible;
        if (c == L'\n')
            ++lines;
        const bool wordChar = iswalnum(c) || c == L'_' || (c > 127 && !iswspace(c));
        if (wordChar)
        {
            if (!inWord)
                ++words;
            inWord = true;
        }
        else
            inWord = false;
    }
    const std::string bytes = QnpWideToUtf8(s);
    const size_t utf8 = bytes.size();

    wchar_t b1[96] = {};
    _snwprintf_s(b1, 96, _TRUNCATE, L"字符（含空白）：%d", static_cast<int>(chars));
    wchar_t b2[96] = {};
    _snwprintf_s(b2, 96, _TRUNCATE, L"字符（不含空白）：%d", static_cast<int>(visible));
    wchar_t b3[96] = {};
    _snwprintf_s(b3, 96, _TRUNCATE, L"单词：%d    行：%d", static_cast<int>(words), static_cast<int>(lines));
    wchar_t b4[128] = {};
    _snwprintf_s(b4, 128, _TRUNCATE, L"UTF-8 字节：%d    选区字符：%d", static_cast<int>(utf8),
                 static_cast<int>(sel.size()));
    if (g_l1)
        SetWindowTextW(g_l1, b1);
    if (g_l2)
        SetWindowTextW(g_l2, b2);
    if (g_l3)
        SetWindowTextW(g_l3, b3);
    if (g_l4)
        SetWindowTextW(g_l4, b4);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    if (msg == WM_DESTROY)
    {
        g_panel = g_l1 = g_l2 = g_l3 = g_l4 = nullptr;
        return 0;
    }
    if (msg == WM_TIMER && wp == 7)
    {
        Refresh();
        return 0;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == 201)
    {
        Refresh();
        return 1;
    }
    (void)hwnd;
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
        return;
    }
    HWND win = qnp.Child(L"文本统计", 420, 220);
    if (!win)
        return;
    if (qnp.Subclass)
        qnp.Subclass(win, WndProc);
    g_panel = qnp.Panel(win, 0, 0, 420, 220);
    if (qnp.Layout)
        qnp.Layout(g_panel, 2, 14, 10, 1);
    g_l1 = qnp.Label ? qnp.Label(g_panel, L"字符（含空白）：0") : nullptr;
    g_l2 = qnp.Label ? qnp.Label(g_panel, L"字符（不含空白）：0") : nullptr;
    g_l3 = qnp.Label ? qnp.Label(g_panel, L"单词：0    行：0") : nullptr;
    g_l4 = qnp.Label ? qnp.Label(g_panel, L"UTF-8 字节：0    选区字符：0") : nullptr;
    if (qnp.Button)
        qnp.Button(g_panel, L"立即刷新", 201);
    SetTimer(win, 7, 600, nullptr);
    Refresh();
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;
    qnp.Menu(L"打开文本统计面板…", OnOpen, nullptr);
    return 1;
}
