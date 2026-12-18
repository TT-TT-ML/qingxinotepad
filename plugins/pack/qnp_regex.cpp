// 正则查找替换插件：面板输入表达式，一键替换
#include "qnp_api.h"
#include <regex>
#include <string>

static HWND g_panel = nullptr;
static HWND g_pattern = nullptr;
static HWND g_repl = nullptr;
static HWND g_selOnly = nullptr;
static HWND g_status = nullptr;

static void OnRun()
{
    wchar_t pat[512] = {};
    wchar_t rep[512] = {};
    if (g_pattern)
        GetWindowTextW(g_pattern, pat, 512);
    if (g_repl)
        GetWindowTextW(g_repl, rep, 512);
    if (!pat[0])
    {
        if (g_status)
            SetWindowTextW(g_status, L"请先填写正则表达式。");
        return;
    }
    bool onlySel = g_selOnly && SendMessageW(g_selOnly, BM_GETCHECK, 0, 0) == BST_CHECKED;
    std::wstring in;
    bool sel = false;
    if (onlySel)
    {
        in = QnpSelection();
        sel = true;
        if (in.empty())
        {
            if (g_status)
                SetWindowTextW(g_status, L"没有选区可处理。");
            return;
        }
    }
    else
        in = QnpAllText();

    try
    {
        const std::wregex re(pat, std::regex::ECMAScript);
        std::wstring out = std::regex_replace(in, re, rep);
        if (out == in)
        {
            if (g_status)
                SetWindowTextW(g_status, L"没有匹配到内容。");
            return;
        }
        QnpApply(out, sel);
        wchar_t msg[96] = {};
        _snwprintf_s(msg, 96, _TRUNCATE, L"完成：原文 %d 字符，结果 %d 字符。",
                     static_cast<int>(in.size()), static_cast<int>(out.size()));
        if (g_status)
            SetWindowTextW(g_status, msg);
    }
    catch (const std::regex_error &e)
    {
        wchar_t msg[256] = {};
        MultiByteToWideChar(CP_ACP, 0, e.what(), -1, msg, 255);
        if (g_status)
            SetWindowTextW(g_status, msg);
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)hwnd;
    (void)lp;
    if (msg == WM_DESTROY)
    {
        g_panel = g_pattern = g_repl = g_selOnly = g_status = nullptr;
        return 0;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == 104)
    {
        OnRun();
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
    HWND win = qnp.Child(L"正则替换", 520, 300);
    if (!win)
        return;
    if (qnp.Subclass)
        qnp.Subclass(win, WndProc);
    g_panel = qnp.Panel(win, 0, 0, 520, 300);
    if (qnp.Layout)
        qnp.Layout(g_panel, 2, 10, 6, 1);
    if (qnp.Label)
        qnp.Label(g_panel, L"正则表达式（ECMAScript 语法）：");
    g_pattern = qnp.Edit ? qnp.Edit(g_panel, L"\\d+", 101, 0) : nullptr;
    if (qnp.Label)
        qnp.Label(g_panel, L"替换为（可用 $1 $2 引用分组）：");
    g_repl = qnp.Edit ? qnp.Edit(g_panel, L"[数字]", 102, 0) : nullptr;
    g_selOnly = qnp.Check ? qnp.Check(g_panel, L"只处理当前选区（不勾选则处理全文）", 103) : nullptr;
    if (qnp.Button)
        qnp.Button(g_panel, L"执行替换", 104);
    g_status = qnp.Label ? qnp.Label(g_panel, L"等待执行…") : nullptr;
    if (g_pattern)
        SetFocus(g_pattern);
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;
    qnp.Menu(L"打开正则替换面板…", OnOpen, nullptr);
    return 1;
}
