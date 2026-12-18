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

// 判断某个一级菜单是否是编程类菜单：不看固定下标，也不看绝对第一项。
// 「生成」菜单是运行时重建的，开头可能是分隔线，所以先跳过分隔线取第一项命令 id；
// 只认这几个编程菜单的首项，避免把含 40130~40197 命令的「编辑」子项误判。
static bool IsDeveloperPopup(HMENU sub)
{
    if (!sub)
        return false;
    const int n = GetMenuItemCount(sub);
    for (int i = 0; i < n; ++i)
    {
        const int id = GetMenuItemID(sub, i);
        if (id == 0)
            continue;
        switch (id)
        {
        case IDM_BUILD_COMPILE:    // 编译
        case IDM_VIEW_CONSOLE:     // 控制台
        case IDM_PROJECT_OPEN:     // 工程
        case IDM_BUILD_SOLUTION:   // 生成
        case IDM_ENV_SNIPPETS:     // 环境
            return true;
        default:
            break;
        }
        // 插件菜单（命令 id 从 41000 起）
        return id >= 41000 && id < 41500;
    }
    return false;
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

    // 按内容识别并删除编程相关的一级菜单，不依赖固定下标：
    // 重复调用、或菜单项顺序变化时都不会误删「模式」菜单。
    for (int i = GetMenuItemCount(root) - 1; i >= 0; --i)
    {
        HMENU sub = GetSubMenu(root, i);
        if (IsDeveloperPopup(sub))
            DeleteMenu(root, i, MF_BYPOSITION);
    }
    // 编程菜单删掉后，两边的分隔线会留在菜单栏上，收尾清掉一级菜单里的分隔线。
    for (int i = GetMenuItemCount(root) - 1; i >= 0; --i)
    {
        if (GetMenuItemID(root, i) == 0 && !GetSubMenu(root, i))
            DeleteMenu(root, i, MF_BYPOSITION);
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
    UpdateLanguageMenu();     // 语言包里挂在语言菜单上的条目要补回来
    UpdateRecentFilesMenu();
    ProjectUpdateMenuText();
    PluginsRebuildMenu(main);
    ProjectSetModeVisible(g_dev);
    if (!g_dev)
    {
        HideDeveloperMenus(main);
        PluginsRemoveMenu(main);
    }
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
        PluginsRemoveMenu(main);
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
