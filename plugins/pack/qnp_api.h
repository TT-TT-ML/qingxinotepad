#pragma once

// 晴溪notepad 插件通用头（4.10.0）
// 插件是普通 DLL：宿主从 exe 导出表拿 QNP_* 函数，插件导出 QNP_PluginInit。

#include <windows.h>
#include <string>

struct QnpApi
{
    int (*Menu)(const wchar_t *, void (*)(void *), void *);
    void (*Hook)(int, void (*)(const wchar_t *, void *), void *);
    void (*Highlight)(const wchar_t *, const wchar_t *, unsigned int);
    void (*Insert)(const wchar_t *);
    int (*GetSel)(wchar_t *, int);
    const wchar_t *(*CurFile)();
    void (*Log)(const wchar_t *);
    HWND (*Panel)(HWND, int, int, int, int);
    void (*Layout)(HWND, int, int, int, int);
    HWND (*Button)(HWND, const wchar_t *, int);
    HWND (*Label)(HWND, const wchar_t *);
    HWND (*Edit)(HWND, const wchar_t *, int, int);
    HWND (*Check)(HWND, const wchar_t *, int);
    HWND (*Combo)(HWND, int);
    HWND (*List)(HWND, int);
    HWND (*Child)(const wchar_t *, int, int);
    int (*Subclass)(HWND, WNDPROC);
    int (*GetTextLen)();
    int (*GetText)(wchar_t *, int);
    int (*SetText)(const wchar_t *);
    // 4.18.0：窗口/主题/侧栏面板
    HWND (*Main)();
    int (*Dark)();
    int (*RegPanel)(const wchar_t *, HWND, int);
    int (*TogglePanel)(const wchar_t *);
    int (*PanelVis)(const wchar_t *);
    int (*SetCheck)(int, int);
    void (*Relayout)();
    // 4.19.0：按名字取任意宿主导出（250 个扩展接口 QNP_Lang* / QNP_File* /
    // QNP_Ui* / QNP_Win* / QNP_Ed* 都从这里拿）
    // 4.20.0：另加宿主集成四组 QNP_Tab*（标签）/ QNP_Con*（控制台）/
    // QNP_Proj*（工程）/ QNP_App*（宿主命令、DPI、状态栏），同样走 Proc。
    void *(*Proc)(const char *);
};

static QnpApi qnp = {};

inline bool QnpLoad()
{
    HMODULE host = GetModuleHandleW(nullptr);
    qnp.Menu = reinterpret_cast<int (*)(const wchar_t *, void (*)(void *), void *)>(
        GetProcAddress(host, "QNP_AddMenuItem"));
    qnp.Hook = reinterpret_cast<void (*)(int, void (*)(const wchar_t *, void *), void *)>(
        GetProcAddress(host, "QNP_AddEventHook"));
    qnp.Highlight = reinterpret_cast<void (*)(const wchar_t *, const wchar_t *, unsigned int)>(
        GetProcAddress(host, "QNP_AddHighlight"));
    qnp.Insert = reinterpret_cast<void (*)(const wchar_t *)>(GetProcAddress(host, "QNP_InsertText"));
    qnp.GetSel = reinterpret_cast<int (*)(wchar_t *, int)>(GetProcAddress(host, "QNP_GetSelection"));
    qnp.CurFile = reinterpret_cast<const wchar_t *(*)()>(GetProcAddress(host, "QNP_CurrentFile"));
    qnp.Log = reinterpret_cast<void (*)(const wchar_t *)>(GetProcAddress(host, "QNP_Log"));
    qnp.Panel = reinterpret_cast<HWND (*)(HWND, int, int, int, int)>(GetProcAddress(host, "QNP_UiPanel"));
    qnp.Layout = reinterpret_cast<void (*)(HWND, int, int, int, int)>(GetProcAddress(host, "QNP_UiSetLayout"));
    qnp.Button = reinterpret_cast<HWND (*)(HWND, const wchar_t *, int)>(GetProcAddress(host, "QNP_UiButton"));
    qnp.Label = reinterpret_cast<HWND (*)(HWND, const wchar_t *)>(GetProcAddress(host, "QNP_UiLabel"));
    qnp.Edit = reinterpret_cast<HWND (*)(HWND, const wchar_t *, int, int)>(GetProcAddress(host, "QNP_UiEdit"));
    qnp.Check = reinterpret_cast<HWND (*)(HWND, const wchar_t *, int)>(GetProcAddress(host, "QNP_UiCheck"));
    qnp.Combo = reinterpret_cast<HWND (*)(HWND, int)>(GetProcAddress(host, "QNP_UiCombo"));
    qnp.List = reinterpret_cast<HWND (*)(HWND, int)>(GetProcAddress(host, "QNP_UiList"));
    qnp.Child = reinterpret_cast<HWND (*)(const wchar_t *, int, int)>(GetProcAddress(host, "QNP_CreateChildWindow"));
    qnp.Subclass = reinterpret_cast<int (*)(HWND, WNDPROC)>(GetProcAddress(host, "QNP_SubclassChildWindow"));
    qnp.GetTextLen = reinterpret_cast<int (*)()>(GetProcAddress(host, "QNP_GetEditorTextLen"));
    qnp.GetText = reinterpret_cast<int (*)(wchar_t *, int)>(GetProcAddress(host, "QNP_GetEditorText"));
    qnp.SetText = reinterpret_cast<int (*)(const wchar_t *)>(GetProcAddress(host, "QNP_SetEditorText"));
    qnp.Main = reinterpret_cast<HWND (*)()>(GetProcAddress(host, "QNP_GetMainWindow"));
    qnp.Dark = reinterpret_cast<int (*)()>(GetProcAddress(host, "QNP_IsDarkTheme"));
    qnp.RegPanel = reinterpret_cast<int (*)(const wchar_t *, HWND, int)>(
        GetProcAddress(host, "QNP_RegisterSidePanel"));
    qnp.TogglePanel = reinterpret_cast<int (*)(const wchar_t *)>(GetProcAddress(host, "QNP_ToggleSidePanel"));
    qnp.PanelVis = reinterpret_cast<int (*)(const wchar_t *)>(GetProcAddress(host, "QNP_SidePanelVisible"));
    qnp.SetCheck = reinterpret_cast<int (*)(int, int)>(GetProcAddress(host, "QNP_SetMenuCheck"));
    qnp.Relayout = reinterpret_cast<void (*)()>(GetProcAddress(host, "QNP_Relayout"));
    qnp.Proc = reinterpret_cast<void *(*)(const char *)>(GetProcAddress(host, "QNP_GetProc"));
    return qnp.Menu != nullptr && qnp.Insert != nullptr;
}

// ---- 通用文本读写：有选区就作用于选区，没有就作用于整篇 ----

// 取扩展接口：template <int(*)(const wchar_t*,int)> F = QnpFn<...>("QNP_EdTextLen");
template <typename T>
inline T QnpFn(const char *name)
{
    return reinterpret_cast<T>(qnp.Proc ? qnp.Proc(name) : nullptr);
}

inline bool QnpHasSelection()
{
    if (!qnp.GetSel)
        return false;
    wchar_t tmp[2] = {};
    return qnp.GetSel(tmp, 2) > 0;
}

inline std::wstring QnpSelection()
{
    if (!qnp.GetSel)
        return std::wstring();
    static wchar_t buf[1 << 20];
    const int got = qnp.GetSel(buf, 1 << 20);
    if (got <= 0)
        return std::wstring();
    return std::wstring(buf, static_cast<size_t>(got));
}

inline std::wstring QnpAllText()
{
    if (!qnp.GetText)
        return std::wstring();
    const int n = qnp.GetTextLen ? qnp.GetTextLen() : 0;
    if (n <= 0)
        return std::wstring();
    std::wstring s(static_cast<size_t>(n) + 1, L'\0');
    const int got = qnp.GetText(&s[0], n + 1);
    s.resize(static_cast<size_t>(got < 0 ? 0 : got));
    return s;
}

// 取要处理的文本；sel=true 表示来自选区（结果应替换选区）
inline std::wstring QnpTarget(bool &sel)
{
    std::wstring s = QnpSelection();
    sel = !s.empty();
    if (!sel)
        s = QnpAllText();
    return s;
}

inline void QnpApply(const std::wstring &s, bool sel)
{
    if (sel)
        qnp.Insert(s.c_str());
    else if (qnp.SetText)
        qnp.SetText(s.c_str());
    else
        qnp.Insert(s.c_str());
}

// ---- 小工具 ----

inline void QnpMsg(const wchar_t *text)
{
    MessageBoxW(GetActiveWindow(), text, L"晴溪插件", MB_ICONINFORMATION | MB_OK);
}

inline std::wstring QnpUtf8ToWide(const std::string &s)
{
    if (s.empty())
        return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0)
        return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

inline std::string QnpWideToUtf8(const std::wstring &w)
{
    if (w.empty())
        return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}
