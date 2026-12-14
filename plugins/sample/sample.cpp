/*
  晴溪记事本示例插件（sample）
  演示四类扩展：
    1. 菜单命令 + 事件钩子 + 单词高亮（4.2.0）
    2. 语言扩展：注册 .todo 文件的语言与高亮
    3. 文件操作扩展：.qd 文件用「倒序文本」格式读写（自家格式接管）
    4. UI 套件 + 子窗口：菜单里开一个插件自己的工具窗口，里面是自绘面板 + 控件 + 布局

  编译：见同目录 README.md，产物 sample.dll 放进 <程序目录>\plugins\
*/

#include <windows.h>

typedef void (*MenuFn)(void *);
typedef void (*EventFn)(const wchar_t *, void *);

typedef void (*AddMenuItemFn)(const wchar_t *, MenuFn, void *);
typedef void (*AddEventHookFn)(int, EventFn, void *);
typedef void (*AddHighlightFn)(const wchar_t *, const wchar_t *, unsigned int);
typedef void (*InsertTextFn)(const wchar_t *);
typedef const wchar_t *(*CurrentFileFn)();
typedef void (*LogFn)(const wchar_t *);

struct LangSpec
{
    const wchar_t *id;
    const wchar_t *display;
    const wchar_t *extensions;
    const wchar_t *keywords;
    const wchar_t *types;
    const wchar_t *literals;
    const wchar_t *lineComment;
    const wchar_t *blockStart;
    const wchar_t *blockEnd;
    int flags;
};

typedef int (*RegisterLanguageFn)(const LangSpec *);
typedef int (*AddFileHandlerFn)(const wchar_t *ext,
                                int (*load)(const wchar_t *, const unsigned char *, int, wchar_t *, int, void *),
                                int (*save)(const wchar_t *, const wchar_t *, void *), void *user);

typedef HWND (*UiPanelFn)(HWND, int, int, int, int);
typedef void (*UiLayoutFn)(HWND, int, int, int, int);
typedef HWND (*UiButtonFn)(HWND, const wchar_t *, int);
typedef HWND (*UiLabelFn)(HWND, const wchar_t *);
typedef HWND (*UiEditFn)(HWND, const wchar_t *, int, int);
typedef HWND (*UiCheckFn)(HWND, const wchar_t *, int);
typedef HWND (*ChildWindowFn)(const wchar_t *, int, int);
typedef int (*SubclassFn)(HWND, WNDPROC);

static AddMenuItemFn HostMenu = nullptr;
static AddEventHookFn HostHook = nullptr;
static InsertTextFn HostInsertText = nullptr;
static LogFn HostLog = nullptr;
static UiPanelFn UiPanel = nullptr;
static UiLayoutFn UiLayout = nullptr;
static UiButtonFn UiButton = nullptr;
static UiLabelFn UiLabel = nullptr;
static UiEditFn UiEdit = nullptr;
static UiCheckFn UiCheck = nullptr;
static ChildWindowFn ChildWindow = nullptr;
static SubclassFn Subclass = nullptr;

static HWND g_panel = nullptr;

static void OnInsertTime(void *)
{
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    wchar_t buf[64] = {};
    wsprintfW(buf, L"%04d-%02d-%02d %02d:%02d:%02d",
              st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    if (HostInsertText)
        HostInsertText(buf);
}

static void OnOpen(const wchar_t *path, void *)
{
    if (HostLog)
    {
        wchar_t buf[512] = {};
        wsprintfW(buf, L"打开了 %s", path ? path : L"");
        HostLog(buf);
    }
}

/* ---- 3. 文件操作扩展：.qd = 文本倒序存放 ---- */

static int QdLoad(const wchar_t *path, const unsigned char *data, int size, wchar_t *buf, int cap, void *)
{
    (void)path;
    if (!data || size <= 0 || !buf || cap <= 1)
        return 0;
    int n = 0;
    for (int i = size - 1; i >= 0 && n < cap - 1; --i)
    {
        unsigned char ch = data[i];
        // 跳过 BOM/换行差异，简单按字节倒序
        if (ch == 0)
            continue;
        buf[n++] = static_cast<wchar_t>(ch);
    }
    buf[n] = 0;
    return n;
}

static int QdSave(const wchar_t *path, const wchar_t *text, void *)
{
    if (!path || !text)
        return 0;
    const int len = lstrlenW(text);
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    for (int i = len - 1; i >= 0; --i)
    {
        char ch = static_cast<char>(text[i]);
        DWORD w = 0;
        WriteFile(f, &ch, 1, &w, nullptr);
    }
    CloseHandle(f);
    return 1;
}

/* ---- 4. UI 套件 + 子窗口 ---- */

static LRESULT CALLBACK WinProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)hwnd;
    (void)lParam;
    if (msg == WM_DESTROY)
    {
        g_panel = nullptr;
        return 0;
    }
    if (msg == WM_COMMAND)
    {
        if (LOWORD(wParam) == 100)
        {
            HWND edit = GetDlgItem(g_panel, 101);
            wchar_t text[128] = {};
            if (edit)
                GetWindowTextW(edit, text, 128);
            if (HostInsertText)
                HostInsertText(text);
        }
        return 1;
    }
    return 0;
}

static void OnOpenPanel(void *)
{
    if (!UiPanel)
        return;
    if (g_panel && IsWindow(g_panel))
    {
        ShowWindow(GetParent(g_panel), SW_SHOW);
        SetForegroundWindow(GetParent(g_panel));
        return;
    }
    HWND win = ChildWindow ? ChildWindow(L"示例插件面板", 420, 240) : nullptr;
    if (!win)
        return;
    if (Subclass)
        Subclass(win, WinProc);
    g_panel = UiPanel(win, 0, 0, 420, 240);
    if (UiLayout)
        UiLayout(g_panel, 2 /*纵向*/, 10, 8, 1);
    HWND lbl = UiLabel ? UiLabel(g_panel, L"输入要插入到编辑器的文字：") : nullptr;
    HWND ed = UiEdit ? UiEdit(g_panel, L"Hello from plugin", 101, 0) : nullptr;
    HWND chk = UiCheck ? UiCheck(g_panel, L"一个复选框（仅演示）", 102) : nullptr;
    HWND btn = UiButton ? UiButton(g_panel, L"插入到编辑器", 100) : nullptr;
    (void)lbl;
    (void)chk;
    (void)btn;
    if (ed)
        SetFocus(ed);
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    HMODULE host = GetModuleHandleW(nullptr);
    HostMenu = HostMenu ? HostMenu : reinterpret_cast<AddMenuItemFn>(GetProcAddress(host, "QNP_AddMenuItem"));
    HostHook = reinterpret_cast<AddEventHookFn>(GetProcAddress(host, "QNP_AddEventHook"));
    HostInsertText = reinterpret_cast<InsertTextFn>(GetProcAddress(host, "QNP_InsertText"));
    HostLog = reinterpret_cast<LogFn>(GetProcAddress(host, "QNP_Log"));
    UiPanel = reinterpret_cast<UiPanelFn>(GetProcAddress(host, "QNP_UiPanel"));
    UiLayout = reinterpret_cast<UiLayoutFn>(GetProcAddress(host, "QNP_UiSetLayout"));
    UiButton = reinterpret_cast<UiButtonFn>(GetProcAddress(host, "QNP_UiButton"));
    UiLabel = reinterpret_cast<UiLabelFn>(GetProcAddress(host, "QNP_UiLabel"));
    UiEdit = reinterpret_cast<UiEditFn>(GetProcAddress(host, "QNP_UiEdit"));
    UiCheck = reinterpret_cast<UiCheckFn>(GetProcAddress(host, "QNP_UiCheck"));
    ChildWindow = reinterpret_cast<ChildWindowFn>(GetProcAddress(host, "QNP_CreateChildWindow"));
    Subclass = reinterpret_cast<SubclassFn>(GetProcAddress(host, "QNP_SubclassChildWindow"));

    if (!HostMenu)
        return 0;

    HostMenu(L"插入当前时间", OnInsertTime, nullptr);
    if (UiPanel && ChildWindow)
        HostMenu(L"打开示例面板", OnOpenPanel, nullptr);
    if (HostHook)
        HostHook(0 /*打开*/, OnOpen, nullptr);

    AddHighlightFn hl = reinterpret_cast<AddHighlightFn>(GetProcAddress(host, "QNP_AddHighlight"));
    if (hl)
        hl(L"c", L"TODO", 0xFF4040); // C 语言里 TODO 显示为红色

    /* 语言扩展：注册 .todo 语言 */
    RegisterLanguageFn reg = reinterpret_cast<RegisterLanguageFn>(GetProcAddress(host, "QNP_RegisterLanguage"));
    if (reg)
    {
        LangSpec sp = {};
        sp.id = L"todo";
        sp.display = L"Todo";
        sp.extensions = L"todo";
        sp.keywords = L"TODO,DONE,WAIT";
        sp.types = L"";
        sp.literals = L"";
        sp.lineComment = L"#";
        sp.blockStart = L"";
        sp.blockEnd = L"";
        sp.flags = 0;
        reg(&sp);
    }

    /* 文件操作扩展：.qd 自定义格式 */
    AddFileHandlerFn fh = reinterpret_cast<AddFileHandlerFn>(GetProcAddress(host, "QNP_AddFileHandler"));
    if (fh)
        fh(L"qd", QdLoad, QdSave, nullptr);
    return 1;
}
