// Markdown 表格生成插件：指定行列，一键生成表格骨架
#include "qnp_api.h"
#include <cwchar>

static HWND g_panel = nullptr;
static HWND g_cols = nullptr;
static HWND g_rows = nullptr;
static HWND g_header = nullptr;

static int ReadInt(HWND edit, int def)
{
    wchar_t buf[32] = {};
    if (edit)
        GetWindowTextW(edit, buf, 32);
    const int v = _wtoi(buf);
    return v > 0 ? v : def;
}

static void Build()
{
    const int cols = ReadInt(g_cols, 3) > 20 ? 20 : ReadInt(g_cols, 3);
    const int rows = ReadInt(g_rows, 3) > 50 ? 50 : ReadInt(g_rows, 3);
    const bool header = g_header && SendMessageW(g_header, BM_GETCHECK, 0, 0) == BST_CHECKED;

    std::wstring out;
    for (int c = 0; c < cols; ++c)
    {
        out += L"| ";
        out += header ? L"列" : L"";
        if (header)
        {
            wchar_t num[16] = {};
            _snwprintf_s(num, 16, _TRUNCATE, L"%d", c + 1);
            out += num;
        }
        out += L" ";
    }
    out += L"|\r\n";
    for (int c = 0; c < cols; ++c)
        out += L"|---";
    out += L"|\r\n";
    const int body = header ? rows : rows + 1;
    for (int r = 0; r < body; ++r)
    {
        for (int c = 0; c < cols; ++c)
            out += L"|   ";
        out += L"|\r\n";
    }
    qnp.Insert(out.c_str());
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)hwnd;
    (void)lp;
    if (msg == WM_DESTROY)
    {
        g_panel = g_cols = g_rows = g_header = nullptr;
        return 0;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == 401)
    {
        Build();
        return 1;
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
        return;
    }
    HWND win = qnp.Child(L"Markdown 表格", 420, 240);
    if (!win)
        return;
    if (qnp.Subclass)
        qnp.Subclass(win, WndProc);
    g_panel = qnp.Panel(win, 0, 0, 420, 240);
    if (qnp.Layout)
        qnp.Layout(g_panel, 2, 12, 10, 1);
    if (qnp.Label)
        qnp.Label(g_panel, L"列数（1~20）：");
    g_cols = qnp.Edit ? qnp.Edit(g_panel, L"3", 402, 0) : nullptr;
    if (qnp.Label)
        qnp.Label(g_panel, L"数据行数（1~50）：");
    g_rows = qnp.Edit ? qnp.Edit(g_panel, L"5", 403, 0) : nullptr;
    g_header = qnp.Check ? qnp.Check(g_panel, L"带表头（列1、列2…）", 404) : nullptr;
    if (g_header)
        SendMessageW(g_header, BM_SETCHECK, BST_CHECKED, 0);
    if (qnp.Button)
        qnp.Button(g_panel, L"插入到光标处", 401);
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;
    qnp.Menu(L"生成 Markdown 表格…", OnOpen, nullptr);
    return 1;
}
