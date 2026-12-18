#include "plugin.h"
#include "core/globals.h"
#include "core/storage.h"
#include "lang/lang.h"
#include "syntax.h"
#include "plugui.h"
#include "codeeditor.h"

#include <windows.h>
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
};

struct EventHook
{
    void (*cb)(const wchar_t *, void *);
    void *user;
};

struct HlRule
{
    std::wstring lang;
    std::wstring word;
    COLORREF color;
};

struct FileHandler
{
    std::wstring ext;
    int (*load)(const wchar_t *, const unsigned char *, int, wchar_t *, int, void *);
    int (*save)(const wchar_t *, const wchar_t *, void *);
    void *user;
};

std::vector<MenuItem> g_menuItems;
std::vector<EventHook> g_hooks[QNP_EV_COUNT];
std::vector<HlRule> g_hl;
std::vector<FileHandler> g_fileHandlers;
HMENU g_pluginMenu = nullptr;
int g_loaded = 0;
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
    return 3;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_HostVersion()
{
    return L"4.11.0";
}

extern "C" __declspec(dllexport) void QNP_AddMenuItem(const wchar_t *text, void (*cb)(void *), void *user)
{
    if (!text || !cb)
        return;
    MenuItem it;
    it.text = text;
    it.cb = cb;
    it.user = user;
    g_menuItems.push_back(it);
}

extern "C" __declspec(dllexport) void QNP_AddEventHook(int ev, void (*cb)(const wchar_t *, void *), void *user)
{
    if (!cb || ev < 0 || ev >= QNP_EV_COUNT)
        return;
    EventHook h;
    h.cb = cb;
    h.user = user;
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
void RebuildPluginMenu(HWND mainWnd)
{
    HMENU root = GetMenu(mainWnd);
    if (!root)
        return;
    // 切换模式/换语言时整份菜单会被重载并销毁，旧的插件子菜单句柄随之失效；
    // 直接沿用会往新菜单里塞一个野指针，所以先校验一次。
    if (g_pluginMenu && !IsMenu(g_pluginMenu))
        g_pluginMenu = nullptr;
    if (!g_pluginMenu)
    {
        const wchar_t *title = UiIsChinese() ? L"插件" : L"Plugins";
        g_pluginMenu = CreatePopupMenu();
        AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(g_pluginMenu), title);
    }
    while (GetMenuItemCount(g_pluginMenu) > 0)
        DeleteMenu(g_pluginMenu, 0, MF_BYPOSITION);

    for (size_t i = 0; i < g_menuItems.size(); ++i)
        AppendMenuW(g_pluginMenu, MF_STRING, kCmdBase + static_cast<UINT>(i), g_menuItems[i].text.c_str());
    if (!g_menuItems.empty())
        AppendMenuW(g_pluginMenu, MF_SEPARATOR, 0, nullptr);
    wchar_t info[96] = {};
    _snwprintf_s(info, _countof(info), _TRUNCATE,
                 UiIsChinese() ? L"已加载 %d 个插件（plugins 文件夹）" : L"%d plugin(s) loaded",
                 g_loaded);
    AppendMenuW(g_pluginMenu, MF_STRING | MF_GRAYED, 0, info);
    DrawMenuBar(mainWnd);
}
} // namespace

void PluginsInit(HWND mainWnd)
{
    static bool done = false;
    if (done)
        return;
    done = true;

    const std::wstring dir = StorageExeDir() + L"\\plugins";
    WIN32_FIND_DATAW fd = {};
    HANDLE hFind = FindFirstFileW((dir + L"\\*.dll").c_str(), &fd);
    std::vector<std::wstring> dlls;
    if (hFind != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            dlls.push_back(dir + L"\\" + fd.cFileName);
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    std::sort(dlls.begin(), dlls.end());

    for (const std::wstring &dll : dlls)
    {
        HMODULE mod = LoadLibraryW(dll.c_str());
        if (!mod)
        {
            OutputDebugStringW((L"[QNP] load failed: " + dll + L"\n").c_str());
            continue;
        }
        int (*init)() = reinterpret_cast<int (*)()>(GetProcAddress(mod, "QNP_PluginInit"));
        if (!init)
        {
            FreeLibrary(mod);
            OutputDebugStringW((L"[QNP] no QNP_PluginInit: " + dll + L"\n").c_str());
            continue;
        }
        SafeInitCall(init);
        ++g_loaded;
    }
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

