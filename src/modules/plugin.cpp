#include "plugin.h"
#include "core/globals.h"
#include "core/storage.h"
#include "lang/lang.h"
#include "syntax.h"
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

std::vector<MenuItem> g_menuItems;
std::vector<EventHook> g_hooks[QNP_EV_COUNT];
std::vector<HlRule> g_hl;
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

const int kCmdBase = 40000;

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
    return 1;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_HostVersion()
{
    return L"4.1.0";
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

