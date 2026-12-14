#include "mode.h"

#include "consolewindow.h"
#include "file.h"
#include "menu.h"
#include "menu_skin.h"
#include "plugin.h"
#include "project.h"

#include "../core/storage.h"
#include "../resource.h"

static const wchar_t *kModeKey = L"Software\\LegacyNotepad";
static const wchar_t *kModeValue = L"DeveloperMode";

static bool g_dev = true;

bool ModeIsDeveloper()
{
    return g_dev;
}

bool ModeIsDeveloperCommand(UINT cmd)
{
    switch (cmd)
    {
    case IDM_FILE_NEWPROJ:
    case IDM_FILE_OPENPROJ:
    case IDM_FILE_CLOSEPROJ:
        return true;
    default:
        break;
    }
    // 控制台
    if (cmd >= IDM_VIEW_CONSOLE && cmd <= IDM_CONSOLE_CLOSE)
        return true;
    if (cmd == IDM_CONSOLE_SETTINGS)
        return true;
    // 编译 / 代码检查 / 编译环境
    if (cmd == IDM_BUILD_CODECHECK || cmd == IDM_BUILD_NOCODECHECK)
        return true;
    if (cmd >= IDM_BUILD_COMPILE && cmd <= IDM_BUILD_TOOLCHAIN)
        return true;
    if (cmd >= IDM_BUILD_LANG_BASE && cmd <= IDM_BUILD_LANG_BASE + 20)
        return true;
    // 工程
    if (cmd >= IDM_PROJECT_OPEN && cmd <= IDM_FILE_CLOSEPROJ)
        return true;
    if (cmd >= IDM_BUILD_SOLUTION && cmd <= IDM_BUILD_INSIGHTS)
        return true;
    if (cmd >= IDM_PROJECT_EXCLUDE && cmd <= IDM_PROJECT_NUGET)
        return true;
    // 环境
    if (cmd >= IDM_ENV_SNIPPETS + 1 && cmd <= IDM_ENV_ILDASM)
        return true;
    return false;
}

static void ApplyCheckMarks(HWND main)
{
    HMENU root = GetMenu(main);
    if (!root)
        return;
    CheckMenuItem(root, IDM_MODE_NOTEPAD, MF_BYCOMMAND | (g_dev ? MF_UNCHECKED : MF_CHECKED));
    CheckMenuItem(root, IDM_MODE_DEV, MF_BYCOMMAND | (g_dev ? MF_CHECKED : MF_UNCHECKED));
}

static void HideDeveloperMenus(HWND main)
{
    HMENU root = GetMenu(main);
    if (!root)
        return;

    HMENU file = GetSubMenu(root, 0);
    if (file)
    {
        for (UINT id : {IDM_FILE_OPENPROJ, IDM_FILE_CLOSEPROJ, IDM_FILE_NEWPROJ})
            DeleteMenu(file, id, MF_BYCOMMAND);
    }

    // 从后往前删：插件菜单（最后一项，可能不存在）→ 环境 → Build → Project → Console → Compile
    for (int i = GetMenuItemCount(root) - 1; i >= 0; --i)
    {
        if (i >= 12 || (i >= 6 && i <= 10))
        {
            if (GetSubMenu(root, i))
                DeleteMenu(root, i, MF_BYPOSITION);
        }
    }
    DrawMenuBar(main);
}

static void ReloadFullMenu(HWND main)
{
    HMENU fresh = LoadMenuW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDR_MAINMENU));
    if (!fresh)
        return;
    HMENU old = GetMenu(main);
    SetMenu(main, fresh);
    if (old)
        DestroyMenu(old);
    UpdateMenuStrings();      // 重新本地化 + 重建编译菜单 + 套用菜单皮肤
    UpdateRecentFilesMenu();
    ProjectUpdateMenuText();
    PluginsRebuildMenu(main);
    ProjectSetModeVisible(g_dev);
    if (!g_dev)
        HideDeveloperMenus(main);
    ApplyCheckMarks(main);
    MenuSkinApplyAll(main);
    DrawMenuBar(main);
}

static void ApplyMode(HWND main)
{
    if (g_dev)
        ReloadFullMenu(main);
    else
    {
        if (ConsoleIsOpen())
            ConsoleClose();
        ProjectSetModeVisible(false);
        HideDeveloperMenus(main);
        MenuSkinApplyAll(main);
        DrawMenuBar(main);
        ApplyCheckMarks(main);
    }
    ProjectApplyTheme();
    InvalidateRect(main, nullptr, TRUE);
}

void ModeInit(HWND main)
{
    DWORD v = 1;
    StorageGetDword(kModeKey, kModeValue, &v);
    g_dev = (v != 0);
    ApplyMode(main);
}

void ModeSetDeveloper(HWND main, bool dev)
{
    if (g_dev == dev)
    {
        ApplyCheckMarks(main);
        return;
    }
    g_dev = dev;
    StorageSetDword(kModeKey, kModeValue, dev ? 1 : 0);
    ApplyMode(main);
}

void ModeRefreshUi(HWND main)
{
    ReloadFullMenu(main);
    ProjectApplyTheme();
    DrawMenuBar(main);
}
