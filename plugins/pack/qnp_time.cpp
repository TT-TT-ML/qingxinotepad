// 时间戳插件：多种格式插入当前时间 + 自定义格式面板
#include "qnp_api.h"
#include <cwchar>

static HWND g_panel = nullptr;
static HWND g_fmt = nullptr;

static void InsertWithFormat(const wchar_t *fmt)
{
    wchar_t buf[256] = {};
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    struct tm tv = {};
    tv.tm_year = st.wYear - 1900;
    tv.tm_mon = st.wMonth - 1;
    tv.tm_mday = st.wDay;
    tv.tm_hour = st.wHour;
    tv.tm_min = st.wMinute;
    tv.tm_sec = st.wSecond;
    tv.tm_wday = st.wDayOfWeek;
    tv.tm_isdst = -1;
    if (wcsftime(buf, 255, fmt, &tv) == 0)
        return;
    qnp.Insert(buf);
}

static void OnIso(void *) { InsertWithFormat(L"%Y-%m-%d %H:%M:%S"); }
static void OnDate(void *) { InsertWithFormat(L"%Y-%m-%d"); }
static void OnTime(void *) { InsertWithFormat(L"%H:%M:%S"); }
static void OnCn(void *) { InsertWithFormat(L"%Y年%m月%d日"); }

static void OnEpoch(void *)
{
    FILETIME ft = {};
    GetSystemTimeAsFileTime(&ft);
    unsigned __int64 t = (static_cast<unsigned __int64>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    t = t / 10000000ULL - 11644473600ULL;
    wchar_t buf[32] = {};
    swprintf(buf, 32, L"%llu", t);
    qnp.Insert(buf);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    if (msg == WM_DESTROY)
    {
        g_panel = nullptr;
        g_fmt = nullptr;
        return 0;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == 101)
    {
        wchar_t fmt[128] = {};
        if (g_fmt)
            GetWindowTextW(g_fmt, fmt, 128);
        if (fmt[0])
            InsertWithFormat(fmt);
        return 1;
    }
    (void)hwnd;
    return 0;
}

static void OnCustom(void *)
{
    if (!qnp.Child || !qnp.Panel)
        return;
    if (g_panel && IsWindow(g_panel))
    {
        ShowWindow(GetParent(g_panel), SW_SHOW);
        SetForegroundWindow(GetParent(g_panel));
        return;
    }
    HWND win = qnp.Child(L"时间格式", 460, 200);
    if (!win)
        return;
    if (qnp.Subclass)
        qnp.Subclass(win, WndProc);
    g_panel = qnp.Panel(win, 0, 0, 460, 200);
    if (qnp.Layout)
        qnp.Layout(g_panel, 2, 10, 8, 1);
    if (qnp.Label)
        qnp.Label(g_panel, L"strftime 格式，例如 %Y-%m-%d %H:%M:%S");
    g_fmt = qnp.Edit ? qnp.Edit(g_panel, L"%Y-%m-%d %H:%M:%S", 100, 0) : nullptr;
    if (qnp.Label)
        qnp.Label(g_panel, L"常用：%Y 年  %m 月  %d 日  %H 时  %M 分  %S 秒  %A 星期");
    if (qnp.Button)
        qnp.Button(g_panel, L"插入到光标处", 101);
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;
    qnp.Menu(L"插入日期时间 2026-12-18 09:30:00", OnIso, nullptr);
    qnp.Menu(L"插入日期 2026-12-18", OnDate, nullptr);
    qnp.Menu(L"插入时间 09:30:00", OnTime, nullptr);
    qnp.Menu(L"插入中文日期 2026年12月18日", OnCn, nullptr);
    qnp.Menu(L"插入 Unix 时间戳", OnEpoch, nullptr);
    qnp.Menu(L"自定义时间格式…", OnCustom, nullptr);
    return 1;
}
