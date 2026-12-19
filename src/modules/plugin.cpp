#include "plugin.h"
#include "core/globals.h"
#include "core/storage.h"
#include "lang/lang.h"
#include "syntax.h"
#include "plugui.h"
#include "codeeditor.h"
#include "langpack.h"
#include "sidepanel.h"
#include "theme.h"
#include "ui.h"

#include <windows.h>
#include <shellapi.h>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

namespace
{
bool UiIsChinese()
{
    const LangID id = GetCurrentLanguage();
    return id == LangID::ZH_CN || id == LangID::ZH_TW;
}

struct MenuItem
{
    std::wstring text;
    void (*cb)(void *);
    void *user;
    HMODULE owner;
    bool checked = false;
};

struct EventHook
{
    void (*cb)(const wchar_t *, void *);
    void *user;
    HMODULE owner;
};

struct HlRule
{
    std::wstring lang;
    std::wstring word;
    COLORREF color;
    HMODULE owner;
};

struct FileHandler
{
    std::wstring ext;
    int (*load)(const wchar_t *, const unsigned char *, int, wchar_t *, int, void *);
    int (*save)(const wchar_t *, const wchar_t *, void *);
    void *user;
    HMODULE owner;
};

struct PluginEntry
{
    std::wstring file;   // 文件名
    std::wstring path;   // 完整路径
    HMODULE mod;         // 已加载才有
    bool enabled;        // 用户设定的启用状态
};

std::vector<MenuItem> g_menuItems;
std::vector<EventHook> g_hooks[QNP_EV_COUNT];
std::vector<HlRule> g_hl;
std::vector<FileHandler> g_fileHandlers;
std::vector<PluginEntry> g_plugins;
HMENU g_pluginMenu = nullptr;
int g_loaded = 0;
HMODULE g_initMod = nullptr;   // 正在执行 Init 的插件模块，用来标记它注册的菜单/钩子
std::wstring g_curPath;

#ifdef _MSC_VER
#define QNP_TRY __try
#define QNP_CATCH __except (EXCEPTION_EXECUTE_HANDLER)
#else
#define QNP_TRY try
#define QNP_CATCH catch (...)
#endif

// 插件菜单命令 id 基址：必须避开主程序自己的 40xxx 命令区间（40001 起），
// 否则插件第 2 项会顶掉「文件 → 新建」（Ctrl+N）。
const int kCmdBase = 41000;

void SafeMenuCall(void (*cb)(void *), void *user)
{
    QNP_TRY
    {
        cb(user);
    }
    QNP_CATCH
    {
        MessageBoxW(g_hwndMain, L"插件菜单回调崩溃，已被隔离。", L"插件", MB_ICONWARNING);
    }
}

void SafeEventCall(void (*cb)(const wchar_t *, void *), const wchar_t *path, void *user)
{
    QNP_TRY
    {
        cb(path, user);
    }
    QNP_CATCH
    {
        OutputDebugStringW(L"[QNP] plugin event callback crashed\n");
    }
}

void SafeInitCall(int (*fn)())
{
    QNP_TRY
    {
        fn();
    }
    QNP_CATCH
    {
        OutputDebugStringW(L"[QNP] plugin init crashed\n");
    }
}
} // namespace

extern "C" __declspec(dllexport) int QNP_ApiVersion()
{
    return 4;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_HostVersion()
{
    return L"4.18.0";
}

extern "C" __declspec(dllexport) int QNP_AddMenuItem(const wchar_t *text, void (*cb)(void *), void *user)
{
    if (!text || !cb)
        return -1;
    MenuItem it;
    it.text = text;
    it.cb = cb;
    it.user = user;
    it.owner = g_initMod;
    g_menuItems.push_back(it);
    return static_cast<int>(g_menuItems.size()) - 1;
}

extern "C" __declspec(dllexport) int QNP_SetMenuCheck(int index, int on)
{
    if (index < 0 || index >= static_cast<int>(g_menuItems.size()))
        return 0;
    g_menuItems[static_cast<size_t>(index)].checked = (on != 0);
    if (g_pluginMenu && IsMenu(g_pluginMenu))
        CheckMenuItem(g_pluginMenu, static_cast<UINT>(kCmdBase + index),
                      MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
    return 1;
}

extern "C" __declspec(dllexport) HWND QNP_GetMainWindow()
{
    return g_hwndMain;
}

extern "C" __declspec(dllexport) int QNP_IsDarkTheme()
{
    return IsDarkMode() ? 1 : 0;
}

/* ---------- 侧栏面板 ---------- */

extern "C" __declspec(dllexport) int QNP_RegisterSidePanel(const wchar_t *id, HWND hwnd, int widthPct)
{
    if (!id || !*id)
        return 0;
    return SidePanelRegister(id, hwnd, widthPct, g_initMod) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_ToggleSidePanel(const wchar_t *id)
{
    if (!id || !*id)
        return 0;
    return SidePanelToggle(id) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_SidePanelVisible(const wchar_t *id)
{
    if (!id || !*id)
        return 0;
    return SidePanelIsVisible(id) ? 1 : 0;
}

extern "C" __declspec(dllexport) void QNP_Relayout()
{
    ResizeControls();
}

extern "C" __declspec(dllexport) void QNP_AddEventHook(int ev, void (*cb)(const wchar_t *, void *), void *user)
{
    if (!cb || ev < 0 || ev >= QNP_EV_COUNT)
        return;
    EventHook h;
    h.cb = cb;
    h.user = user;
    h.owner = g_initMod;
    g_hooks[ev].push_back(h);
}

extern "C" __declspec(dllexport) void QNP_AddHighlight(const wchar_t *langId, const wchar_t *word, unsigned int rgb)
{
    if (!langId || !word || !*word)
        return;
    HlRule r;
    r.lang = langId;
    r.word = word;
    r.color = RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    r.owner = g_initMod;
    g_hl.push_back(r);
}

/* ---------- 语言扩展 ---------- */

extern "C" __declspec(dllexport) int QNP_RegisterLanguage(const PluginLanguageSpec *spec)
{
    if (!spec)
        return 0;
    return LanguageRegisterPlugin(*spec) ? 1 : 0;
}

/* ---------- 文件操作扩展 ---------- */

extern "C" __declspec(dllexport) int QNP_AddFileHandler(
    const wchar_t *ext, int (*load)(const wchar_t *, const unsigned char *, int, wchar_t *, int, void *),
    int (*save)(const wchar_t *, const wchar_t *, void *), void *user)
{
    if (!ext || (!load && !save))
        return 0;
    std::wstring e = ext;
    while (!e.empty() && (e.front() == L'.' || e.front() == L' '))
        e.erase(e.begin());
    for (wchar_t &c : e) c = static_cast<wchar_t>(towlower(c));
    if (e.empty())
        return 0;
    FileHandler h;
    h.ext = e;
    h.load = load;
    h.save = save;
    h.user = user;
    h.owner = g_initMod;
    g_fileHandlers.push_back(h);
    return 1;
}

/* ---------- UI 套件 ---------- */

extern "C" __declspec(dllexport) HWND QNP_UiPanel(HWND parent, int x, int y, int w, int h)
{
    return PlugUiPanel(parent ? parent : g_hwndMain, x, y, w, h);
}

extern "C" __declspec(dllexport) void QNP_UiSetLayout(HWND panel, int mode, int padding, int gap, int cols)
{
    PlugUiSetLayout(panel, mode, padding, gap, cols);
}

extern "C" __declspec(dllexport) void QNP_UiRelayout(HWND panel) { PlugUiRelayout(panel); }

extern "C" __declspec(dllexport) HWND QNP_UiButton(HWND parent, const wchar_t *text, int id)
{
    return PlugUiButton(parent, text, id);
}

extern "C" __declspec(dllexport) HWND QNP_UiLabel(HWND parent, const wchar_t *text)
{
    return PlugUiLabel(parent, text);
}

extern "C" __declspec(dllexport) HWND QNP_UiEdit(HWND parent, const wchar_t *text, int id, int multiline)
{
    return PlugUiEdit(parent, text, id, multiline != 0);
}

extern "C" __declspec(dllexport) HWND QNP_UiCheck(HWND parent, const wchar_t *text, int id)
{
    return PlugUiCheck(parent, text, id);
}

extern "C" __declspec(dllexport) HWND QNP_UiCombo(HWND parent, int id) { return PlugUiCombo(parent, id); }

extern "C" __declspec(dllexport) HWND QNP_UiList(HWND parent, int id) { return PlugUiList(parent, id); }

extern "C" __declspec(dllexport) HWND QNP_CreateChildWindow(const wchar_t *title, int w, int h)
{
    return PlugUiChildWindow(title, w, h);
}

extern "C" __declspec(dllexport) int QNP_SubclassChildWindow(HWND hwnd, WNDPROC proc)
{
    return PlugUiSubclass(hwnd, proc) ? 1 : 0;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_CurrentFile()
{
    g_curPath = g_state.filePath;
    return g_curPath.c_str();
}

extern "C" __declspec(dllexport) void QNP_Log(const wchar_t *msg)
{
    if (msg)
        OutputDebugStringW((std::wstring(L"[QNP] ") + msg + L"\n").c_str());
}

extern "C" __declspec(dllexport) void QNP_InsertText(const wchar_t *text)
{
    if (text && g_hwndEditor)
        CE_InsertAtCaret(g_hwndEditor, std::wstring(text));
}

/* 全文读写（4.10.0）：给插件做统计、排序、格式化等整篇处理用。
   以前插件只能拿到选区，做不了整篇工具。 */
extern "C" __declspec(dllexport) int QNP_GetEditorTextLen()
{
    if (!g_hwndEditor)
        return 0;
    return static_cast<int>(CE_GetText(g_hwndEditor).size());
}

extern "C" __declspec(dllexport) int QNP_GetEditorText(wchar_t *buf, int cap)
{
    if (!buf || cap <= 1 || !g_hwndEditor)
        return 0;
    const std::wstring t = CE_GetText(g_hwndEditor);
    const int n = (std::min)(cap - 1, static_cast<int>(t.size()));
    if (n > 0)
        memcpy(buf, t.c_str(), static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n] = 0;
    return n;
}

extern "C" __declspec(dllexport) int QNP_SetEditorText(const wchar_t *text)
{
    if (!g_hwndEditor)
        return 0;
    CE_SetText(g_hwndEditor, text ? std::wstring(text) : std::wstring());
    return 1;
}

extern "C" __declspec(dllexport) int QNP_GetSelection(wchar_t *buf, int cap)
{
    if (!buf || cap <= 0 || !g_hwndEditor)
        return 0;
    DWORD s = 0, e = 0;
    CE_GetSelection(g_hwndEditor, &s, &e);
    if (e <= s)
        return 0;
    std::wstring all;
    {
        const int len = GetWindowTextLengthW(g_hwndEditor);
        all.resize(static_cast<size_t>(len) + 1);
        GetWindowTextW(g_hwndEditor, all.data(), len + 1);
        all.resize(static_cast<size_t>(len));
    }
    if (static_cast<size_t>(e) > all.size())
        e = static_cast<DWORD>(all.size());
    std::wstring sel = all.substr(s, e - s);
    const int n = (std::min)(cap - 1, static_cast<int>(sel.size()));
    memcpy(buf, sel.c_str(), static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n] = 0;
    return n;
}

namespace
{
const wchar_t *kPluginSection = L"Plugins";
const wchar_t *kDisabledValue = L"Disabled";
// 插件管理命令 id，独立于插件自身的 41000 段
const int kMgBase = 43000;
const int kMgOpenDir = 42999;
const int kLpMaker = 42998;

bool ReadDisabledList(std::vector<std::wstring> *out)
{
    out->clear();
    std::wstring v;
    if (!StorageGetString(kPluginSection, kDisabledValue, &v) || v.empty())
        return false;
    size_t p = 0;
    while (p <= v.size())
    {
        const size_t q = v.find(L'|', p);
        std::wstring one = v.substr(p, q == std::wstring::npos ? std::wstring::npos : q - p);
        if (!one.empty())
            out->push_back(one);
        if (q == std::wstring::npos)
            break;
        p = q + 1;
    }
    return true;
}

void WriteDisabledList()
{
    std::wstring v;
    for (const PluginEntry &p : g_plugins)
    {
        if (p.enabled)
            continue;
        if (!v.empty())
            v += L'|';
        v += p.file;
    }
    StorageSetString(kPluginSection, kDisabledValue, v);
}

void RemoveOwned(HMODULE mod)
{
    if (!mod)
        return;
    g_menuItems.erase(std::remove_if(g_menuItems.begin(), g_menuItems.end(),
                                     [mod](const MenuItem &it) { return it.owner == mod; }),
                      g_menuItems.end());
    for (int i = 0; i < QNP_EV_COUNT; ++i)
        g_hooks[i].erase(std::remove_if(g_hooks[i].begin(), g_hooks[i].end(),
                                       [mod](const EventHook &h) { return h.owner == mod; }),
                         g_hooks[i].end());
    g_hl.erase(std::remove_if(g_hl.begin(), g_hl.end(),
                              [mod](const HlRule &r) { return r.owner == mod; }),
               g_hl.end());
    g_fileHandlers.erase(std::remove_if(g_fileHandlers.begin(), g_fileHandlers.end(),
                                        [mod](const FileHandler &h) { return h.owner == mod; }),
                         g_fileHandlers.end());
}

int CountLoaded()
{
    int n = 0;
    for (const PluginEntry &p : g_plugins)
        if (p.mod)
            ++n;
    return n;
}

bool LoadPlugin(PluginEntry &p)
{
    if (p.mod)
        return true;
    HMODULE mod = LoadLibraryW(p.path.c_str());
    if (!mod)
    {
        OutputDebugStringW((L"[QNP] load failed: " + p.path + L"\n").c_str());
        return false;
    }
    int (*init)() = reinterpret_cast<int (*)()>(GetProcAddress(mod, "QNP_PluginInit"));
    if (!init)
    {
        FreeLibrary(mod);
        OutputDebugStringW((L"[QNP] no QNP_PluginInit: " + p.path + L"\n").c_str());
        return false;
    }
    // 重装/重新启用时先把残留的旧注册项清掉，避免同一插件挂两遍
    RemoveOwned(mod);
    g_initMod = mod;
    SafeInitCall(init);
    g_initMod = nullptr;
    p.mod = mod;
    // 语言包插件：额外导出 QNP_LangPack*，挂进「语言」菜单
    LangPackRegister(mod, p.file);
    return true;
}

void UnloadPlugin(PluginEntry &p, bool keepState)
{
    if (!p.mod)
        return;
    LangPackUnregister(p.mod);
    RemoveOwned(p.mod);
    // 面板窗口的窗口过程在插件 DLL 里，必须先销毁再卸载，否则残留窗口一重绘就崩
    SidePanelUnregisterOwner(p.mod);
    FreeLibrary(p.mod);
    p.mod = nullptr;
    if (!keepState)
        p.enabled = false;
    g_loaded = CountLoaded();
}

void RebuildPluginMenu(HWND mainWnd)
{
    HMENU root = GetMenu(mainWnd);
    if (!root)
        return;
    // 切换模式/换语言时整份菜单会被重载并销毁，旧的插件子菜单句柄随之失效；
    // 直接沿用会往新菜单里塞一个野指针，所以先校验一次。
    if (g_pluginMenu && IsMenu(g_pluginMenu))
    {
        const int n = GetMenuItemCount(root);
        for (int i = 0; i < n; ++i)
        {
            if (GetSubMenu(root, i) == g_pluginMenu)
            {
                DeleteMenu(root, static_cast<UINT>(i), MF_BYPOSITION);
                break;
            }
        }
        DestroyMenu(g_pluginMenu);
    }
    g_pluginMenu = nullptr;

    const wchar_t *title = UiIsChinese() ? L"插件" : L"Plugins";
    g_pluginMenu = CreatePopupMenu();
    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(g_pluginMenu), title);

    for (size_t i = 0; i < g_menuItems.size(); ++i)
        AppendMenuW(g_pluginMenu, MF_STRING | (g_menuItems[i].checked ? MF_CHECKED : 0),
                    kCmdBase + static_cast<UINT>(i), g_menuItems[i].text.c_str());
    if (!g_menuItems.empty())
        AppendMenuW(g_pluginMenu, MF_SEPARATOR, 0, nullptr);

    if (!g_plugins.empty())
    {
        const wchar_t *mgTitle = UiIsChinese() ? L"插件管理" : L"Manage plugins";
        HMENU mg = CreatePopupMenu();
        for (size_t i = 0; i < g_plugins.size(); ++i)
        {
            const PluginEntry &p = g_plugins[i];
            std::wstring name = p.file;
            const size_t dot = name.rfind(L'.');
            if (dot != std::wstring::npos)
                name = name.substr(0, dot);
            name = (p.mod ? L"● " : L"○ ") + name;
            if (!p.enabled)
                name += UiIsChinese() ? L"（已停用）" : L" (disabled)";

            HMENU sub = CreatePopupMenu();
            AppendMenuW(sub, MF_STRING, static_cast<UINT>(kMgBase + static_cast<int>(i) * 2),
                        p.mod ? (UiIsChinese() ? L"停用" : L"Disable")
                              : (UiIsChinese() ? L"启用" : L"Enable"));
            AppendMenuW(sub, MF_STRING, static_cast<UINT>(kMgBase + static_cast<int>(i) * 2 + 1),
                        UiIsChinese() ? L"卸载（删除文件）" : L"Uninstall (delete file)");
            AppendMenuW(mg, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), name.c_str());
        }
        AppendMenuW(g_pluginMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(mg), mgTitle);
        AppendMenuW(g_pluginMenu, MF_STRING, static_cast<UINT>(kMgOpenDir),
                    UiIsChinese() ? L"打开插件文件夹" : L"Open plugins folder");
        AppendMenuW(g_pluginMenu, MF_SEPARATOR, 0, nullptr);
    }

    AppendMenuW(g_pluginMenu, MF_STRING, static_cast<UINT>(kLpMaker),
                UiIsChinese() ? L"语言包插件制作…" : L"Language pack maker…");
    if (!g_plugins.empty())
        AppendMenuW(g_pluginMenu, MF_SEPARATOR, 0, nullptr);
    wchar_t info[96] = {};
    _snwprintf_s(info, _countof(info), _TRUNCATE,
                 UiIsChinese() ? L"已加载 %d 个插件（plugins 文件夹）" : L"%d plugin(s) loaded",
                 g_loaded);
    AppendMenuW(g_pluginMenu, MF_STRING | MF_GRAYED, 0, info);
    DrawMenuBar(mainWnd);
}

bool HandleManageCommand(UINT cmd)
{
    if (cmd == static_cast<UINT>(kLpMaker))
    {
        ShowLangPackMaker(g_hwndMain);
        return true;
    }
    if (cmd == static_cast<UINT>(kMgOpenDir))
    {
        const std::wstring dir = StorageExeDir() + L"\\plugins";
        ShellExecuteW(g_hwndMain, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return true;
    }
    if (cmd < static_cast<UINT>(kMgBase) ||
        cmd >= static_cast<UINT>(kMgBase) + static_cast<UINT>(g_plugins.size() * 2))
        return false;

    const size_t idx = static_cast<size_t>((cmd - kMgBase) / 2);
    const bool uninstall = ((cmd - kMgBase) % 2) != 0;
    PluginEntry &p = g_plugins[idx];

    if (uninstall)
    {
        std::wstring msg = (UiIsChinese() ? L"卸载插件 " : L"Uninstall ") + p.file +
                           (UiIsChinese() ? L"？\n\n将删除文件：\n" : L"?\n\nFile will be deleted:\n") + p.path;
        if (MessageBoxW(g_hwndMain, msg.c_str(),
                        UiIsChinese() ? L"卸载插件" : L"Uninstall plugin",
                        MB_YESNO | MB_ICONWARNING) != IDYES)
            return true;
        UnloadPlugin(p, false);
        if (!DeleteFileW(p.path.c_str()))
        {
            const DWORD err = GetLastError();
            // 文件被占用时退到重启后删除，不让用户卡在这里
            if (!MoveFileExW(p.path.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT))
            {
                wchar_t buf[128];
                _snwprintf_s(buf, _countof(buf), _TRUNCATE,
                             UiIsChinese() ? L"删除失败（错误 %lu），插件已停用。"
                                           : L"Delete failed (error %lu). Plugin is now disabled.",
                             err);
                MessageBoxW(g_hwndMain, buf, UiIsChinese() ? L"卸载插件" : L"Uninstall plugin",
                            MB_OK | MB_ICONERROR);
                p.enabled = false;
                WriteDisabledList();
                g_loaded = CountLoaded();
                RebuildPluginMenu(g_hwndMain);
                return true;
            }
        }
        g_plugins.erase(g_plugins.begin() + static_cast<long long>(idx));
        WriteDisabledList();
        g_loaded = CountLoaded();
        RebuildPluginMenu(g_hwndMain);
        return true;
    }

    if (p.mod)
    {
        UnloadPlugin(p, false);
        p.enabled = false;
    }
    else
    {
        p.enabled = true;
        if (!LoadPlugin(p))
            p.enabled = false;
    }
    WriteDisabledList();
    g_loaded = CountLoaded();
    RebuildPluginMenu(g_hwndMain);
    return true;
}
} // namespace

void PluginsInit(HWND mainWnd)
{
    static bool done = false;
    if (done)
        return;
    done = true;

    const std::wstring dir = StorageExeDir() + L"\\plugins";
    std::vector<std::wstring> disabled;
    ReadDisabledList(&disabled);

    WIN32_FIND_DATAW fd = {};
    HANDLE hFind = FindFirstFileW((dir + L"\\*.dll").c_str(), &fd);
    std::vector<std::wstring> dlls;
    if (hFind != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            dlls.push_back(fd.cFileName);
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    std::sort(dlls.begin(), dlls.end());

    for (const std::wstring &file : dlls)
    {
        PluginEntry p;
        p.file = file;
        p.path = dir + L"\\" + file;
        p.mod = nullptr;
        p.enabled = std::find(disabled.begin(), disabled.end(), file) == disabled.end();
        g_plugins.push_back(p);
    }
    for (PluginEntry &p : g_plugins)
        if (p.enabled)
            LoadPlugin(p);
    g_loaded = CountLoaded();
    RebuildPluginMenu(mainWnd);
}

void PluginsRebuildMenu(HWND mainWnd)
{
    RebuildPluginMenu(mainWnd);
}

void PluginsRemoveMenu(HWND mainWnd)
{
    HMENU root = GetMenu(mainWnd);
    if (!root)
        return;
    if (g_pluginMenu && IsMenu(g_pluginMenu))
    {
        const int n = GetMenuItemCount(root);
        for (int i = 0; i < n; ++i)
        {
            if (GetSubMenu(root, i) == g_pluginMenu)
            {
                DeleteMenu(root, static_cast<UINT>(i), MF_BYPOSITION);
                break;
            }
        }
        DestroyMenu(g_pluginMenu);
    }
    g_pluginMenu = nullptr;
    DrawMenuBar(mainWnd);
}

bool PluginsHandleCommand(UINT cmd)
{
    if (HandleManageCommand(cmd))
        return true;
    if (cmd < static_cast<UINT>(kCmdBase) || cmd >= static_cast<UINT>(kCmdBase) + g_menuItems.size())
        return false;
    MenuItem &it = g_menuItems[static_cast<size_t>(cmd - kCmdBase)];
    SafeMenuCall(it.cb, it.user);
    return true;
}

void PluginsFireEvent(int ev, const std::wstring &path)
{
    if (ev < 0 || ev >= QNP_EV_COUNT || g_hooks[ev].empty())
        return;
    for (EventHook &h : g_hooks[ev])
        SafeEventCall(h.cb, path.c_str(), h.user);
}

bool PluginsHighlight(const wchar_t *langId, const std::wstring &token, COLORREF *out)
{
    if (!langId || !out || g_hl.empty() || token.size() >= 64)
        return false;
    for (const HlRule &r : g_hl)
    {
        if (r.lang != langId || r.word.size() != token.size())
            continue;
        bool same = true;
        for (size_t i = 0; i < token.size(); ++i)
            if (r.word[i] != token[i])
            {
                same = false;
                break;
            }
        if (same)
        {
            *out = r.color;
            return true;
        }
    }
    return false;
}

int PluginsLoadedCount()
{
    return g_loaded;
}

namespace
{
FileHandler *FindFileHandler(const std::wstring &path)
{
    const size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos || dot + 1 >= path.size())
        return nullptr;
    std::wstring ext = path.substr(dot + 1);
    for (wchar_t &c : ext)
        c = static_cast<wchar_t>(towlower(c));
    for (FileHandler &h : g_fileHandlers)
        if (h.ext == ext)
            return &h;
    return nullptr;
}

// 带 __try 的回调必须放在没有 C++ 析构对象的函数里（否则 C2712）
int RawLoadCall(FileHandler *h, const wchar_t *path, const BYTE *data, int size, wchar_t *buf, int cap)
{
    int len = 0;
    QNP_TRY
    {
        len = h->load(path, data, size, buf, cap, h->user);
    }
    QNP_CATCH
    {
        len = 0;
    }
    return len;
}

int RawSaveCall(FileHandler *h, const wchar_t *path, const wchar_t *text)
{
    int r = 0;
    QNP_TRY
    {
        r = h->save(path, text, h->user);
    }
    QNP_CATCH
    {
        r = 0;
    }
    return r;
}

wchar_t g_loadBuf[1 << 21]; // 2M 字符上限（静态数组，避免 __try 里带析构对象）
} // namespace

bool PluginsTryLoadText(const std::wstring &path, const std::vector<BYTE> &data, std::wstring *out)
{
    FileHandler *h = FindFileHandler(path);
    if (!h || !h->load || !out)
        return false;
    int len = RawLoadCall(h, path.c_str(), data.empty() ? nullptr : data.data(), static_cast<int>(data.size()),
                          g_loadBuf, static_cast<int>(sizeof(g_loadBuf) / sizeof(wchar_t)));
    if (len <= 0)
        return false;
    if (len > static_cast<int>(sizeof(g_loadBuf) / sizeof(wchar_t)))
        len = static_cast<int>(sizeof(g_loadBuf) / sizeof(wchar_t));
    out->assign(g_loadBuf, static_cast<size_t>(len));
    return true;
}

bool PluginsTrySaveText(const std::wstring &path, const std::wstring &text, bool *ok)
{
    FileHandler *h = FindFileHandler(path);
    if (!h || !h->save)
        return false;
    const int r = RawSaveCall(h, path.c_str(), text.c_str());
    if (ok)
        *ok = r != 0;
    return true;
}


