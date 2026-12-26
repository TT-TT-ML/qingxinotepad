#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include "resource.h"
#include "core/types.h"
#include "core/globals.h"
#include "modules/theme.h"
#include "modules/editor.h"
#include "modules/codeeditor.h"
#include "modules/file.h"
#include "modules/binaryview.h"
#include "modules/splitview.h"
#include "modules/ui.h"
#include "modules/background.h"
#include "modules/dialog.h"
#include "modules/commands.h"
#include "modules/settings.h"
#include "modules/menu.h"
#include "modules/plugin.h"
#include "modules/mode.h"
#include "modules/compiler.h"
#include "modules/consolewindow.h"
#include "modules/buildprops.h"
#include "modules/tabs.h"
#include "modules/menu_skin.h"
#include "modules/libwindow.h"
#include "modules/toolchainui.h"
#include "modules/syntax.h"
#include "modules/symbolpad.h"
#include "modules/sidepanel.h"
#include "modules/project.h"
#include "modules/templates.h"
#include "modules/advanced.h"
#include "modules/langpack.h"
#include "lang/lang.h"

// ---- 单实例 ------------------------------------------------------------
// 已经有一个窗口在跑时，把命令行里的文件转发过去，在同一个窗口开新分页打开。
static const wchar_t *kMainClass = L"NotepadClass";
static const ULONG_PTR kCopyDataOpenFile = 0x5149;
// “后台继续直到结束”模式下，轮询任务计数的定时器
static const UINT_PTR kTimerExitWhenIdle = 0x5141;

// 后台继续时把本进程所有顶层窗口都收起来（开发库窗口是独立顶层窗口，不会跟着主窗口一起藏）
static BOOL CALLBACK HideOwnWindowProc(HWND hwnd, LPARAM param)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == static_cast<DWORD>(param) && IsWindowVisible(hwnd))
        ShowWindow(hwnd, SW_HIDE);
    return TRUE;
}

static HWND g_findMainResult = nullptr;

// 找"能接收文件"的那个晴溪实例：跳过正处于"后台继续"模式的隐藏实例
static BOOL CALLBACK FindForegroundMainProc(HWND hwnd, LPARAM)
{
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    if (lstrcmpW(cls, kMainClass) != 0)
        return TRUE;
    wchar_t title[64] = {};
    GetWindowTextW(hwnd, title, 64);
    if (lstrcmpW(title, L"QingxiNotepadBackground") == 0)
        return TRUE;
    g_findMainResult = hwnd;
    return FALSE;
}

static bool ForwardFilesToRunningInstance(const std::vector<std::wstring> &paths)
{
    g_findMainResult = nullptr;
    EnumWindows(FindForegroundMainProc, 0);
    HWND existing = g_findMainResult;
    if (!existing)
        return false;
    for (const std::wstring &p : paths)
    {
        if (p.empty())
            continue;
        COPYDATASTRUCT cd = {};
        cd.dwData = kCopyDataOpenFile;
        cd.cbData = static_cast<DWORD>((p.size() + 1) * sizeof(wchar_t));
        cd.lpData = const_cast<wchar_t *>(p.c_str());
        DWORD_PTR ok = 0;
        // 对方可能正忙，4 秒还没回就当它死了，继续走"自己开一个窗口"的路
        if (!SendMessageTimeoutW(existing, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cd),
                                 SMTO_ABORTIFHUNG | SMTO_NORMAL, 4000, &ok))
            return false;
    }
    if (IsIconic(existing))
        ShowWindow(existing, SW_RESTORE);
    SetForegroundWindow(existing);
    return true;
}

// 切换界面语言：统一走这一处，避免各 case 里漏掉某个刷新环节
static void CloseFindDialogIfOpen()
{
    if (g_hwndFindDlg)
    {
        DestroyWindow(g_hwndFindDlg);
        g_hwndFindDlg = nullptr;
    }
}

static void RefreshUiAfterLanguageChange()
{
    if (ModeIsDeveloper())
    {
        UpdateMenuStrings();
        UpdateRecentFilesMenu();   // 最近文件子菜单是运行时插入的 POPUP，标题也要跟着换
        UpdateLanguageMenu();
        ProjectUpdateMenuText();   // 工程菜单的标题/可用状态跟着语言和当前工程走
    }
    else
    {
        // 记事本模式下菜单里没有编程项，不能按固定下标去改；
        // 直接从资源重搭一份菜单、本地化后再隐藏掉编程菜单。
        ModeRefreshUi(g_hwndMain);
        UpdateLanguageMenu();
    }
    UpdateTitle();
    UpdateStatus();
    ProjectApplyTheme();
}

static void ApplyUiLanguage(LangID id)
{
    CloseFindDialogIfOpen();
    SetLanguage(id);
    LangPackClearChoice();   // 选回内置语言：下次启动不再套用语言包
    RefreshUiAfterLanguageChange();
}

static void ApplyLangPackLanguage(int idx)
{
    CloseFindDialogIfOpen();
    if (!LangPackApply(idx))
        return;
    RefreshUiAfterLanguageChange();
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    // 第二个实例把要打开的文件路径转发过来：在同一窗口里开新分页
    case WM_COPYDATA:
    {
        const COPYDATASTRUCT *cd = reinterpret_cast<const COPYDATASTRUCT *>(lParam);
        if (cd && cd->dwData == kCopyDataOpenFile && cd->lpData && cd->cbData >= sizeof(wchar_t))
        {
            const wchar_t *path = static_cast<const wchar_t *>(cd->lpData);
            if (path[0])
                LoadFile(path);
        }
        return TRUE;
    }
    case WM_CREATE:
    {
        g_hwndMain = hwnd;
        DragAcceptFiles(hwnd, TRUE);
        g_hwndEditor = CreateCodeEditor(hwnd, reinterpret_cast<HMENU>(IDC_EDITOR), GetModuleHandleW(nullptr));
        g_hwndStatus = CreateWindowExW(0, STATUSCLASSNAMEW, nullptr,
            WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_STATUSBAR), GetModuleHandleW(nullptr), nullptr);
        g_origStatusProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_hwndStatus, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(StatusSubclassProc)));
        TabsInit();
        TabsCreateBar(hwnd);
        // 符号键盘的总表不随包分发：没缓存时后台拉一次官方的
        SymbolPadWarmup();
        // 工程模式：恢复上次打开的文件夹（没有就什么都不做）
        ProjectInit(hwnd);
        ApplyFont();
        ApplyWordWrap();
        CheckMenuItem(GetMenu(g_hwndMain), IDM_FORMAT_WORDWRAP,
                      g_state.wordWrap ? MF_CHECKED : MF_UNCHECKED);
        SetupStatusBarParts();
        UpdateMenuStrings();
        ProjectUpdateMenuText();
        UpdateLanguageMenu();
        CheckMenuItem(GetMenu(g_hwndMain), IDM_VIEW_ALWAYSONTOP, g_state.alwaysOnTop ? MF_CHECKED : MF_UNCHECKED);
        if (g_state.alwaysOnTop)
            SetWindowPos(g_hwndMain, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        UpdateTitle();
        UpdateStatus();
        ApplyTheme();
        PluginsInit(hwnd);
        // 上次用的是语言包插件的话，这里恢复（插件已加载完才找得到）
        if (LangPackApplySaved())
        {
            UpdateMenuStrings();
            UpdateTitle();
            UpdateStatus();
        }
        ModeInit(hwnd);
        UpdateLanguageMenu();
        SetFocus(g_hwndEditor);
        return 0;
    }
    case WM_UAHDRAWMENU:
    {
        if (IsDarkMode())
        {
            UAHMENU* pUDM = reinterpret_cast<UAHMENU*>(lParam);
            MENUBARINFO mbi = {};
            mbi.cbSize = sizeof(mbi);
            if (GetMenuBarInfo(hwnd, OBJID_MENU, 0, &mbi))
            {
                RECT rcWindow;
                GetWindowRect(hwnd, &rcWindow);
                RECT rcMenuBar = mbi.rcBar;
                OffsetRect(&rcMenuBar, -rcWindow.left, -rcWindow.top);
                FillRect(pUDM->hdc, &rcMenuBar, g_hbrMenuDark ? g_hbrMenuDark : reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            }
            return TRUE;
        }
        break;
    }
    case WM_UAHDRAWMENUITEM:
    {
        if (IsDarkMode())
        {
            UAHDRAWMENUITEM* pUDMI = reinterpret_cast<UAHDRAWMENUITEM*>(lParam);
            wchar_t szText[256] = {};
            MENUITEMINFOW mii = {};
            mii.cbSize = sizeof(mii);
            mii.fMask = MIIM_STRING;
            mii.dwTypeData = szText;
            mii.cch = 255;
            GetMenuItemInfoW(pUDMI->um.hMenu, pUDMI->umi.iPosition, TRUE, &mii);
            COLORREF bgColor = RGB(45, 45, 45);
            COLORREF textColor = RGB(255, 255, 255);
            if ((pUDMI->dis.itemState & ODS_HOTLIGHT) || (pUDMI->dis.itemState & ODS_SELECTED))
                bgColor = RGB(65, 65, 65);
            HBRUSH hbr = CreateSolidBrush(bgColor);
            FillRect(pUDMI->um.hdc, &pUDMI->dis.rcItem, hbr);
            DeleteObject(hbr);
            NONCLIENTMETRICSW ncm = {};
            ncm.cbSize = sizeof(ncm);
            SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
            HFONT hFont = CreateFontIndirectW(&ncm.lfMenuFont);
            HFONT hOldFont = reinterpret_cast<HFONT>(SelectObject(pUDMI->um.hdc, hFont));
            SetBkMode(pUDMI->um.hdc, TRANSPARENT);
            SetTextColor(pUDMI->um.hdc, textColor);
            RECT rcText = pUDMI->dis.rcItem;
            DrawTextW(pUDMI->um.hdc, szText, -1, &rcText, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
            SelectObject(pUDMI->um.hdc, hOldFont);
            DeleteObject(hFont);
            return TRUE;
        }
        break;
    }
    case WM_NCPAINT:
    case WM_NCACTIVATE:
    {
        LRESULT result = DefWindowProcW(hwnd, msg, wParam, lParam);
        if (IsDarkMode())
        {
            HDC hdc = GetWindowDC(hwnd);
            MENUBARINFO mbi = {};
            mbi.cbSize = sizeof(mbi);
            if (GetMenuBarInfo(hwnd, OBJID_MENU, 0, &mbi))
            {
                RECT rcWindow;
                GetWindowRect(hwnd, &rcWindow);
                RECT rcMenuBar = mbi.rcBar;
                OffsetRect(&rcMenuBar, -rcWindow.left, -rcWindow.top);
                rcMenuBar.bottom += 2;
                FillRect(hdc, &rcMenuBar, g_hbrMenuDark ? g_hbrMenuDark : reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
                HMENU hMenu = GetMenu(hwnd);
                int itemCount = GetMenuItemCount(hMenu);
                NONCLIENTMETRICSW ncm = {};
                ncm.cbSize = sizeof(ncm);
                SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
                HFONT hFont = CreateFontIndirectW(&ncm.lfMenuFont);
                HFONT hOldFont = reinterpret_cast<HFONT>(SelectObject(hdc, hFont));
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, RGB(255, 255, 255));
                for (int i = 0; i < itemCount; i++)
                {
                    RECT rcItem;
                    if (GetMenuBarInfo(hwnd, OBJID_MENU, i + 1, &mbi))
                    {
                        rcItem = mbi.rcBar;
                        OffsetRect(&rcItem, -rcWindow.left, -rcWindow.top);
                        wchar_t szText[256] = {};
                        MENUITEMINFOW mii = {};
                        mii.cbSize = sizeof(mii);
                        mii.fMask = MIIM_STRING;
                        mii.dwTypeData = szText;
                        mii.cch = 255;
                        GetMenuItemInfoW(hMenu, i, TRUE, &mii);
                        DrawTextW(hdc, szText, -1, &rcItem, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
                    }
                }
                SelectObject(hdc, hOldFont);
                DeleteObject(hFont);
            }
            ReleaseDC(hwnd, hdc);
        }
        return result;
    }
    case WM_SETTINGCHANGE:
    {
        if (lParam && wcscmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0)
            ApplyTheme();
        return 0;
    }
    case WM_DROPFILES:
    {
        HDROP hDrop = reinterpret_cast<HDROP>(wParam);
        wchar_t path[MAX_PATH];
        if (DragQueryFileW(hDrop, 0, path, MAX_PATH))
            LoadFile(path); // opens as a new tab
        DragFinish(hDrop);
        return 0;
    }
    case WM_SIZE:
        ResizeControls();
        UpdateStatus();
        return 0;
    case WM_SETFOCUS:
        SetFocus(g_hwndEditor);
        return 0;
    case WM_CTLCOLOREDIT:
        if (g_state.background.enabled && g_bgImage && reinterpret_cast<HWND>(lParam) == g_hwndEditor)
        {
            SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
            return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
        }
        break;
    case WM_CTLCOLORSTATIC:
        if (reinterpret_cast<HWND>(lParam) == g_hwndStatus && IsDarkMode())
        {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, RGB(255, 255, 255));
            SetBkColor(hdc, RGB(45, 45, 45));
            return reinterpret_cast<LRESULT>(g_hbrStatusDark ? g_hbrStatusDark : GetStockObject(BLACK_BRUSH));
        }
        break;
    case WM_DRAWITEM:
    {
        LPDRAWITEMSTRUCT pDIS = reinterpret_cast<LPDRAWITEMSTRUCT>(lParam);
        if (pDIS->CtlType == ODT_MENU)
        {
            if (MenuSkinDraw(hwnd, pDIS))
                return TRUE;
            break;
        }
        if (pDIS->hwndItem == g_hwndStatus && IsDarkMode())
        {
            HBRUSH hbr = g_hbrStatusDark ? g_hbrStatusDark : CreateSolidBrush(RGB(45, 45, 45));
            FillRect(pDIS->hDC, &pDIS->rcItem, hbr);
            if (!g_hbrStatusDark)
                DeleteObject(hbr);
            SetBkMode(pDIS->hDC, TRANSPARENT);
            SetTextColor(pDIS->hDC, RGB(255, 255, 255));
            int part = static_cast<int>(pDIS->itemID);
            if (part >= 0 && part < 5)
            {
                RECT rc = pDIS->rcItem;
                rc.left += 4;
                DrawTextW(pDIS->hDC, g_statusTexts[part].c_str(), -1, &rc, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            }
            return TRUE;
        }
        break;
    }
    case WM_MEASUREITEM:
    {
        MEASUREITEMSTRUCT *mis = reinterpret_cast<MEASUREITEMSTRUCT *>(lParam);
        if (MenuSkinMeasure(mis))
            return TRUE;
        break;
    }
    case WM_COMMAND:
    {
        WORD cmd = LOWORD(wParam);
        if (cmd == IDC_EDITOR && HIWORD(wParam) == EN_CHANGE)
        {
            if (!g_state.modified)
            {
                g_state.modified = true;
                TabsMarkActiveModified();
                UpdateTitle();
            }
            UpdateStatus();
            PluginsFireEvent(QNP_EV_CHANGE, g_state.filePath);
            return 0;
        }
        if (cmd == IDC_EDITOR && HIWORD(wParam) == EN_SELCHANGE)
        {
            UpdateStatus();
            return 0;
        }
        if (cmd >= IDM_FILE_RECENT_BASE && cmd < IDM_FILE_RECENT_BASE + MAX_RECENT_FILES)
        {
            int idx = cmd - IDM_FILE_RECENT_BASE;
            if (idx < static_cast<int>(g_state.recentFiles.size()))
            {
                if (ConfirmDiscard())
                    LoadFile(g_state.recentFiles[idx]);
            }
            return 0;
        }
        if (PluginsHandleCommand(cmd))
            return 0;
        // 语言菜单里的语言包插件条目
        if (cmd >= LANGPACK_CMD_BASE && cmd < LANGPACK_CMD_LAST)
        {
            ApplyLangPackLanguage(static_cast<int>(cmd) - LANGPACK_CMD_BASE);
            return 0;
        }
        // 记事本模式：编程类命令（含快捷键）一律不执行
        if (!ModeIsDeveloper() && ModeIsDeveloperCommand(cmd))
            return 0;
        switch (cmd)
        {
        case IDM_MODE_NOTEPAD:
            ModeSetDeveloper(hwnd, false);
            break;
        case IDM_MODE_DEV:
            ModeSetDeveloper(hwnd, true);
            break;
        case IDM_MODE_BIN3:
        {
            const bool on = !BinaryThreePaneEnabled();
            BinarySetThreePaneEnabled(on);
            CheckMenuItem(GetMenu(hwnd), IDM_MODE_BIN3, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
            MessageBoxW(hwnd, on ? L"已开启：以后打开普通文件也走「字符串 / ASCII / Unicode」三栏视图。\n二进制文件仍然会先询问打开方式。"
                              : L"已关闭三栏视图，普通文件按原来的方式打开。",
                        L"模式", MB_ICONINFORMATION);
            break;
        }
        case IDM_FILE_NEW:
            FileNew();
            break;
        case IDM_FILE_OPEN:
            FileOpen();
            break;
        case IDM_FILE_SAVE:
            if (SplitViewHandleSave())
                break;
            FileSave();
            break;
        case IDM_FILE_SAVEAS:
            FileSaveAs();
            break;
        case IDM_FILE_PRINT:
            FilePrint();
            break;
        case IDM_FILE_PAGESETUP:
            FilePageSetup();
            break;
        case IDM_FILE_EXIT:
            if (ConfirmDiscard())
                DestroyWindow(hwnd);
            break;
        case IDM_EDIT_UNDO:
            EditUndo();
            break;
        case IDM_EDIT_REDO:
            EditRedo();
            break;
        case IDM_EDIT_CUT:
            EditCut();
            break;
        case IDM_EDIT_COPY:
            EditCopy();
            break;
        case IDM_EDIT_PASTE:
            EditPaste();
            break;
        case IDM_EDIT_DELETE:
            EditDelete();
            break;
        case IDM_EDIT_FIND:
            EditFind();
            break;
        case IDM_EDIT_FINDNEXT:
            EditFindNext();
            break;
        case IDM_EDIT_FINDPREV:
            EditFindPrev();
            break;
        case IDM_EDIT_REPLACE:
            EditReplace();
            break;
        case IDM_EDIT_GOTO:
            EditGoto();
            break;
        case IDM_EDIT_SELECTALL:
            EditSelectAll();
            break;
        case IDM_EDIT_TIMEDATE:
            EditTimeDate();
            break;
        case IDM_FORMAT_WORDWRAP:
            FormatWordWrap();
            break;
        case IDM_FORMAT_FONT:
            FormatFont();
            break;
        case IDM_FORMAT_ENC_BASE + 0:
            SetDocumentEncoding(Encoding::UTF8);
            break;
        case IDM_FORMAT_ENC_BASE + 1:
            SetDocumentEncoding(Encoding::UTF8BOM);
            break;
        case IDM_FORMAT_ENC_BASE + 2:
            SetDocumentEncoding(Encoding::UTF16LE);
            break;
        case IDM_FORMAT_ENC_BASE + 3:
            SetDocumentEncoding(Encoding::UTF16BE);
            break;
        case IDM_FORMAT_ENC_BASE + 4:
            SetDocumentEncoding(Encoding::ANSI);
            break;
        case IDM_FORMAT_EOL_BASE + 0:
            SetDocumentLineEnding(LineEnding::CRLF);
            break;
        case IDM_FORMAT_EOL_BASE + 1:
            SetDocumentLineEnding(LineEnding::LF);
            break;
        case IDM_FORMAT_EOL_BASE + 2:
            SetDocumentLineEnding(LineEnding::CR);
            break;
        case IDM_VIEW_ZOOMIN:
            ViewZoomIn();
            break;
        case IDM_VIEW_ZOOMOUT:
            ViewZoomOut();
            break;
        case IDM_VIEW_ZOOMDEFAULT:
            ViewZoomDefault();
            break;
        case IDM_VIEW_STATUSBAR:
            ViewStatusBar();
            break;
        case IDM_VIEW_DARKMODE:
            ToggleDarkMode();
            PluginsFireEvent(QNP_EV_THEME, g_state.filePath);
            break;
        case IDM_VIEW_TRANSPARENCY:
            ViewTransparency();
            break;
        case IDM_VIEW_ALWAYSONTOP:
            ViewAlwaysOnTop();
            break;
        case IDM_VIEW_BG_SELECT:
            ViewSelectBackground();
            break;
        case IDM_VIEW_BG_CLEAR:
            ViewClearBackground();
            break;
        case IDM_VIEW_BG_OPACITY:
            ViewBackgroundOpacity();
            break;
        case IDM_VIEW_BG_POS_TOPLEFT:
            SetBackgroundPosition(BgPosition::TopLeft);
            break;
        case IDM_VIEW_BG_POS_TOPCENTER:
            SetBackgroundPosition(BgPosition::TopCenter);
            break;
        case IDM_VIEW_BG_POS_TOPRIGHT:
            SetBackgroundPosition(BgPosition::TopRight);
            break;
        case IDM_VIEW_BG_POS_CENTERLEFT:
            SetBackgroundPosition(BgPosition::CenterLeft);
            break;
        case IDM_VIEW_BG_POS_CENTER:
            SetBackgroundPosition(BgPosition::Center);
            break;
        case IDM_VIEW_BG_POS_CENTERRIGHT:
            SetBackgroundPosition(BgPosition::CenterRight);
            break;
        case IDM_VIEW_BG_POS_BOTTOMLEFT:
            SetBackgroundPosition(BgPosition::BottomLeft);
            break;
        case IDM_VIEW_BG_POS_BOTTOMCENTER:
            SetBackgroundPosition(BgPosition::BottomCenter);
            break;
        case IDM_VIEW_BG_POS_BOTTOMRIGHT:
            SetBackgroundPosition(BgPosition::BottomRight);
            break;
        case IDM_VIEW_BG_POS_TILE:
            SetBackgroundPosition(BgPosition::Tile);
            break;
        case IDM_VIEW_BG_POS_STRETCH:
            SetBackgroundPosition(BgPosition::Stretch);
            break;
        case IDM_VIEW_BG_POS_FIT:
            SetBackgroundPosition(BgPosition::Fit);
            break;
        case IDM_VIEW_BG_POS_FILL:
            SetBackgroundPosition(BgPosition::Fill);
            break;
        case IDM_VIEW_LANG_EN:
            ApplyUiLanguage(LangID::EN);
            break;
        case IDM_VIEW_LANG_JA:
            ApplyUiLanguage(LangID::JA);
            break;
        case IDM_VIEW_LANG_ZH_CN:
            ApplyUiLanguage(LangID::ZH_CN);
            break;
        case IDM_VIEW_LANG_RU:
            ApplyUiLanguage(LangID::RU);
            break;
        case IDM_VIEW_LANG_ES:
            ApplyUiLanguage(LangID::ES);
            break;
        case IDM_VIEW_LANG_ZH_TW:
            ApplyUiLanguage(LangID::ZH_TW);
            break;
        case IDM_VIEW_LANG_KO:
            ApplyUiLanguage(LangID::KO);
            break;
        case IDM_VIEW_LANG_FR:
            ApplyUiLanguage(LangID::FR);
            break;
        case IDM_VIEW_LANG_DE:
            ApplyUiLanguage(LangID::DE);
            break;
        case IDM_VIEW_LANG_PT:
            ApplyUiLanguage(LangID::PT);
            break;
        case IDM_VIEW_LANG_AR:
            ApplyUiLanguage(LangID::AR);
            break;
        case IDM_VIEW_LANG_HI:
            ApplyUiLanguage(LangID::HI);
            break;
        case IDM_VIEW_LANG_IT:
            ApplyUiLanguage(LangID::IT);
            break;
        case IDM_VIEW_LANG_NL:
            ApplyUiLanguage(LangID::NL);
            break;
        case IDM_VIEW_LANG_TR:
            ApplyUiLanguage(LangID::TR);
            break;
        case IDM_VIEW_ICON_CHANGE:
            ViewChangeIcon();
            break;
        case IDM_VIEW_ICON_RESET:
            ViewResetIcon();
            break;
        case IDM_VIEW_CONSOLE:
            // 打开自绘命令行窗口，工作目录跟随当前显示的文件
            ConsoleShow(g_hwndMain);
            break;
        case IDM_VIEW_SYMBOLPAD:
            ShowSymbolPad(g_hwndMain);
            break;
        case IDM_PROJECT_OPEN:
            ProjectOpenFolderDialog(g_hwndMain);
            ProjectUpdateMenuText();
            break;
        case IDM_PROJECT_CLOSE:
            if (TabsConfirmCloseProject())
                ProjectCloseFolder();
            ProjectUpdateMenuText();
            break;
        case IDM_PROJECT_SEARCH:
            ProjectGlobalSearch(g_hwndMain);
            break;
        case IDM_FILE_OPENPROJ:
            ProjectOpenProjectFile(g_hwndMain);
            ProjectUpdateMenuText();
            break;
        case IDM_FILE_CLOSEPROJ:
            if (ProjectVisible() && TabsConfirmCloseProject())
            {
                ProjectCloseFolder();
                ProjectUpdateMenuText();
            }
            break;
        case IDM_FILE_NEWPROJ:
            ShowTemplateGallery(g_hwndMain);
            ProjectUpdateMenuText();
            break;
        case IDM_PROJECT_TEMPLATE:
            ShowTemplateGallery(g_hwndMain);
            ProjectUpdateMenuText();
            break;
        case IDM_PROJECT_BUILD:
            BuildPropsBuildArtifacts(g_hwndMain);
            break;
        case IDM_EDIT_BKM_TOGGLE:
            if (g_hwndEditor)
                CE_ToggleBookmark(g_hwndEditor);
            break;
        case IDM_EDIT_BKM_NEXT:
            if (g_hwndEditor)
                CE_NextBookmark(g_hwndEditor, false);
            break;
        case IDM_EDIT_BKM_PREV:
            if (g_hwndEditor)
                CE_NextBookmark(g_hwndEditor, true);
            break;
        case IDM_EDIT_BKM_CLEARFILE:
            if (g_hwndEditor)
                CE_ClearFileBookmarks(g_hwndEditor);
            break;
        case IDM_EDIT_BKM_CLEARALL:
            CE_ClearAllBookmarks();
            if (g_hwndEditor)
                InvalidateRect(g_hwndEditor, nullptr, FALSE);
            break;
        case IDM_EDIT_TOGGLECOMMENT:
            if (g_hwndEditor)
                CE_ToggleComment(g_hwndEditor);
            break;
        case IDM_EDIT_UPPER:
            if (g_hwndEditor)
                CE_ChangeCase(g_hwndEditor, true);
            break;
        case IDM_EDIT_LOWER:
            if (g_hwndEditor)
                CE_ChangeCase(g_hwndEditor, false);
            break;
        case IDM_PROJECT_NEWCLASS:
            ProjectAddClass(g_hwndMain);
            ProjectUpdateMenuText();
            break;
        case IDM_PROJECT_NEWITEM:
            ProjectAddNewItem(g_hwndMain);
            ProjectUpdateMenuText();
            break;
        case IDM_PROJECT_ADDEXIST:
            ProjectAddExistingItem(g_hwndMain);
            ProjectUpdateMenuText();
            break;
        case IDM_PROJECT_CLEAN:
            BuildPropsBuild(g_hwndMain, true);
            break;
        case IDM_PROJECT_DETECT:
            BuildPropsDetect(g_hwndMain);
            ProjectUpdateMenuText();
            break;
        case IDM_EDIT_ADV_FORMATDOC:
            if (g_hwndEditor) CE_FormatDocument(g_hwndEditor, false);
            break;
        case IDM_EDIT_ADV_FORMATSEL:
            if (g_hwndEditor) CE_FormatDocument(g_hwndEditor, true);
            break;
        case IDM_EDIT_ADV_TRIMWS:
            if (g_hwndEditor) CE_TrimTrailing(g_hwndEditor);
            break;
        case IDM_EDIT_ADV_SPACES2TABS:
            if (g_hwndEditor) CE_ConvertIndent(g_hwndEditor, true);
            break;
        case IDM_EDIT_ADV_TABS2SPACES:
            if (g_hwndEditor) CE_ConvertIndent(g_hwndEditor, false);
            break;
        case IDM_EDIT_ADV_MOVEUP:
            if (g_hwndEditor) CE_MoveLines(g_hwndEditor, -1);
            break;
        case IDM_EDIT_ADV_MOVEDOWN:
            if (g_hwndEditor) CE_MoveLines(g_hwndEditor, 1);
            break;
        case IDM_EDIT_ADV_SORT:
            if (g_hwndEditor) CE_SortLines(g_hwndEditor);
            break;
        case IDM_EDIT_ADV_JOIN:
            if (g_hwndEditor) CE_JoinLines(g_hwndEditor);
            break;
        case IDM_EDIT_ADV_DUPLINE:
            if (g_hwndEditor) CE_DuplicateLines(g_hwndEditor);
            break;
        case IDM_EDIT_ADV_DELLINE:
            if (g_hwndEditor) CE_DeleteLines(g_hwndEditor);
            break;
        case IDM_EDIT_ADV_SELLINE:
            if (g_hwndEditor) CE_SelectLines(g_hwndEditor);
            break;
        case IDM_EDIT_ADV_INDENT_INC:
            if (g_hwndEditor) CE_IndentLines(g_hwndEditor, 4);
            break;
        case IDM_EDIT_ADV_INDENT_DEC:
            if (g_hwndEditor) CE_IndentLines(g_hwndEditor, -4);
            break;
        case IDM_EDIT_ADV_TOGGLEBLOCK:
            if (g_hwndEditor) CE_ToggleBlockComment(g_hwndEditor);
            break;
        case IDM_EDIT_ADV_EXPAND_LINE:
            if (g_hwndEditor) CE_ExpandSelection(g_hwndEditor, 0);
            break;
        case IDM_EDIT_ADV_EXPAND_WORD:
            if (g_hwndEditor) CE_ExpandSelection(g_hwndEditor, 1);
            break;
        case IDM_EDIT_ADV_EXPAND_BLOCK:
            if (g_hwndEditor) CE_ExpandSelection(g_hwndEditor, 2);
            break;
        case IDM_EDIT_ADV_SHRINK:
            if (g_hwndEditor) CE_ShrinkSelection(g_hwndEditor);
            break;
        case IDM_EDIT_ADV_TOGGLEWS:
            if (g_hwndEditor) CE_ToggleWhitespace(g_hwndEditor);
            break;
        case IDM_EDIT_ADV_WRAP:
            if (g_hwndEditor) CE_SetWordWrap(g_hwndEditor, !CE_GetWordWrap(g_hwndEditor));
            break;
        case IDM_EDIT_ADV_SUBWORD_NEXT:
            if (g_hwndEditor) CE_MoveSubword(g_hwndEditor, true);
            break;
        case IDM_EDIT_ADV_SUBWORD_PREV:
            if (g_hwndEditor) CE_MoveSubword(g_hwndEditor, false);
            break;
        case IDM_EDIT_ADV_OUTLINE:
            AdvancedOutline(g_hwndMain, g_hwndEditor);
            break;
        case IDM_EDIT_ADV_NEXTMETHOD:
            if (g_hwndEditor) CE_GotoMethod(g_hwndEditor, true);
            break;
        case IDM_EDIT_ADV_PREVMETHOD:
            if (g_hwndEditor) CE_GotoMethod(g_hwndEditor, false);
            break;
        case IDM_EDIT_ADV_MULTICURSOR_CLEAR:
            if (g_hwndEditor) CE_ClearExtraCursors(g_hwndEditor);
            break;
        case IDM_BUILD_SOLUTION:
            BuildPropsBuildArtifacts(g_hwndMain);
            break;
        case IDM_BUILD_REBUILD:
            BuildPropsBuild(g_hwndMain, true);
            BuildPropsBuildArtifacts(g_hwndMain);
            break;
        case IDM_BUILD_CLEAN:
            BuildPropsBuild(g_hwndMain, true);
            break;
        case IDM_BUILD_ANALYZE:
            BuildCompile();
            break;
        case IDM_BUILD_BATCH:
            AdvancedBatchBuild(g_hwndMain);
            break;
        case IDM_BUILD_CONFIGMGR:
            AdvancedConfigManager(g_hwndMain);
            break;
        case IDM_BUILD_PDB:
        case IDM_BUILD_INSIGHTS:
            AdvancedInfo(g_hwndMain, 8);
            break;
        case IDM_PROJECT_EXCLUDE:
            ProjectExcludeSelected(g_hwndMain);
            break;
        case IDM_PROJECT_SHOWALL:
            ProjectToggleShowAll(g_hwndMain);
            break;
        case IDM_PROJECT_STARTUP:
            ProjectSetStartup(g_hwndMain);
            break;
        case IDM_PROJECT_PROPS:
            AdvancedShowProps(g_hwndMain);
            break;
        case IDM_PROJECT_CODECLEAN:
            AdvancedCodeCleanup(g_hwndEditor);
            break;
        case IDM_PROJECT_RETARGET:
            AdvancedRetarget(g_hwndMain);
            break;
        case IDM_PROJECT_EXPORTTPL:
            AdvancedExportTemplate(g_hwndMain);
            break;
        case IDM_PROJECT_NUGET:
            AdvancedNuGet(g_hwndMain);
            break;
        case IDM_ENV_SNIPPETS:
            AdvancedSnippets(g_hwndMain, g_hwndEditor);
            break;
        case IDM_ENV_GUID:
            AdvancedCreateGuid(g_hwndMain);
            break;
        case IDM_ENV_CMDLINE:
            ConsoleShow(g_hwndMain);
            break;
        case IDM_ENV_EXTERNAL:
            AdvancedExternalTools(g_hwndMain);
            break;
        case IDM_ENV_THEME_LIGHT:
        case IDM_ENV_THEME_DARK:
            if (IsDarkMode() == (cmd == IDM_ENV_THEME_DARK))
                break;
            ToggleDarkMode();
            break;
        case IDM_ENV_APPEAR_WS:
            if (g_hwndEditor) CE_ToggleWhitespace(g_hwndEditor);
            break;
        case IDM_ENV_APPEAR_WRAP:
            if (g_hwndEditor) CE_SetWordWrap(g_hwndEditor, !CE_GetWordWrap(g_hwndEditor));
            break;
        case IDM_ENV_APPEAR_FONT:
            FormatFont();
            break;
        case IDM_ENV_IMPEXP:
            if (MessageBoxW(g_hwndMain, L"导出当前设置？\n选「否」改为从文件导入。",
                            L"导入和导出设置", MB_YESNO | MB_ICONQUESTION) == IDYES)
                AdvancedExportSettings(g_hwndMain);
            else
                AdvancedImportSettings(g_hwndMain);
            break;
        case IDM_ENV_OPTIONS:
            AdvancedOptions(g_hwndMain, g_hwndEditor);
            break;
        case IDM_ENV_GETTOOLS:
            AdvancedInfo(g_hwndMain, 0);
            break;
        case IDM_ENV_PREVIEW:
            AdvancedInfo(g_hwndMain, 1);
            break;
        case IDM_ENV_TOOLBOX:
            AdvancedInfo(g_hwndMain, 4);
            break;
        case IDM_ENV_CONNDB:
            AdvancedInfo(g_hwndMain, 2);
            break;
        case IDM_ENV_CONNSRV:
            AdvancedInfo(g_hwndMain, 3);
            break;
        case IDM_ENV_SQL:
        case IDM_ENV_LAKE:
            AdvancedInfo(g_hwndMain, 2);
            break;
        case IDM_ENV_CONNMGR:
            AdvancedInfo(g_hwndMain, 3);
            break;
        case IDM_ENV_SPY:
            AdvancedRunSpy(g_hwndMain);
            break;
        case IDM_ENV_ILDASM:
            AdvancedRunIldasm(g_hwndMain);
            break;
        case IDM_CONSOLE_CLEAR:
            ConsoleClear();
            break;
        case IDM_CONSOLE_SETTINGS:
            ConsoleShowSettings(g_hwndMain);
            break;
        case IDM_CONSOLE_CLOSE:
            ConsoleClose();
            break;
        case IDM_HELP_ABOUT:
            HelpAbout();
            break;
        case IDM_BUILD_COMPILE:
            BuildCompile();
            break;
        case IDM_BUILD_RUN:
            // 编译并运行：编译成功后自动把产物送进命令行窗口执行
            BuildCompileRun();
            break;
        case IDM_BUILD_FORCE:
            BuildCompileForce();
            break;
        case IDM_BUILD_CODECHECK:
            BuildToggleCodeCheck();
            break;
        case IDM_BUILD_NOCODECHECK:
            BuildToggleNoCodeCheck();
            break;
        case IDM_BUILD_LIBS:
            ShowLibraryWindow(g_hwndMain);
            break;
        case IDM_BUILD_TOOLCHAIN:
            // 编译环境：拉取 / 删除 / 自定义各语言的编译器
            ShowToolchainWindow(g_hwndMain);
            break;
        case IDM_BUILD_SETTINGS:
            // 编译设置：逐语言查看 / 修改编译命令行
            BuildShowSettings();
            break;
        default:
            if (cmd >= IDM_BUILD_LANG_BASE && cmd < IDM_BUILD_LANG_BASE + LanguageCount())
            {
                const LanguageDef *L = LanguageByIndex(cmd - IDM_BUILD_LANG_BASE);
                if (L && L->id)
                    BuildCompileLang(std::wstring(L->id));
            }
            break;
        }
        return 0;
    }
    case WM_APP_COMPILE_DONE:
        // Background compile finished (posted from the compile worker thread).
        CompileNotifyDone(hwnd, wParam);
        return 0;
    case WM_TIMER:
        // 后台继续模式：任务都结束了就自己退出
        if (wParam == kTimerExitWhenIdle)
        {
            if (LibBusyTaskCount() == 0)
            {
                KillTimer(hwnd, kTimerExitWhenIdle);
                // 露一下窗口，万一有没保存的文档，保存提示要有地方显示
                ShowWindow(hwnd, SW_SHOWNORMAL);
                SetForegroundWindow(hwnd);
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            return 0;
        }
        break;
    case WM_NOTIFY:
    {
        NMHDR* pnmh = reinterpret_cast<NMHDR*>(lParam);
        if (pnmh->hwndFrom == g_hwndStatus && pnmh->code == NM_CUSTOMDRAW)
        {
            if (IsDarkMode())
            {
                LPNMCUSTOMDRAW lpnmcd = reinterpret_cast<LPNMCUSTOMDRAW>(lParam);
                if (lpnmcd->dwDrawStage == CDDS_PREPAINT)
                    return CDRF_NOTIFYITEMDRAW;
                if (lpnmcd->dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    HBRUSH hbr = g_hbrStatusDark ? g_hbrStatusDark : CreateSolidBrush(RGB(45, 45, 45));
                    FillRect(lpnmcd->hdc, &lpnmcd->rc, hbr);
                    if (!g_hbrStatusDark && hbr)
                        DeleteObject(hbr);
                    SetBkMode(lpnmcd->hdc, TRANSPARENT);
                    SetBkColor(lpnmcd->hdc, RGB(45, 45, 45));
                    SetTextColor(lpnmcd->hdc, RGB(255, 255, 255));
                    wchar_t buf[256] = {};
                    int part = static_cast<int>(lpnmcd->dwItemSpec);
                    SendMessageW(g_hwndStatus, SB_GETTEXTW, part, reinterpret_cast<LPARAM>(buf));
                    RECT rc = lpnmcd->rc;
                    rc.left += 6;
                    DrawTextW(lpnmcd->hdc, buf, -1, &rc, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
                    return CDRF_SKIPDEFAULT;
                }
            }
        }
        if (pnmh->hwndFrom == g_hwndEditor && pnmh->code == EN_SELCHANGE)
        {
            UpdateStatus();
        }
        return 0;
    }
    case WM_CLOSE:
        if (g_state.closing)
            return 0;
        if (SplitViewActive() && !SplitViewConfirmClose())
            return 0;
        // 还有下载/构建任务在跑：问一下是等它跑完还是直接关
        if (LibBusyTaskCount() > 0)
        {
            const int choice = LibAskCloseChoice(hwnd);
            if (choice == 0)
                return 0; // 取消关闭
            if (choice == 2)
            {
                // 后台继续：藏起来，等任务计数归零再由 WM_TIMER 退出
                EnumWindows(HideOwnWindowProc,
                            static_cast<LPARAM>(GetCurrentProcessId()));
                // 改个标题，免得再开一个晴溪时被单实例转发到这个看不见的窗口
                SetWindowTextW(hwnd, L"QingxiNotepadBackground");
                SetTimer(hwnd, kTimerExitWhenIdle, 500, nullptr);
                return 0;
            }
        }
        g_state.closing = true;
        if (TabsConfirmExit())
            DestroyWindow(hwnd);
        else
            g_state.closing = false;
        return 0;
    case WM_DESTROY:
    {
        WINDOWPLACEMENT wp = {};
        wp.length = sizeof(WINDOWPLACEMENT);
        if (GetWindowPlacement(hwnd, &wp))
        {
            RECT rect = wp.rcNormalPosition;
            g_state.windowX = rect.left;
            g_state.windowY = rect.top;
            g_state.windowWidth = rect.right - rect.left;
            g_state.windowHeight = rect.bottom - rect.top;
        }
        SaveWindowSettings();
    }
    ProjectShutdown();
    if (g_state.hFont)
    {
        DeleteObject(g_state.hFont);
        g_state.hFont = nullptr;
    }
    if (g_bgImage)
    {
        delete g_bgImage;
        g_bgImage = nullptr;
    }
    if (g_bgBitmap)
    {
        DeleteObject(g_bgBitmap);
        g_bgBitmap = nullptr;
    }
    if (g_hCustomIcon)
    {
        DestroyIcon(g_hCustomIcon);
        g_hCustomIcon = nullptr;
    }
    PostQuitMessage(0);
    return 0;
    case WM_MOUSEWHEEL:
        if (GetKeyState(VK_CONTROL) & 0x8000)
        {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (delta > 0)
                ViewZoomIn();
            else
                ViewZoomOut();
            return 0;
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int nCmdShow)
{
    // 提权后拉取编译器的后台模式：不建窗口，干完就退，结果写进结果文件
    {
        int exitCode = 0;
        if (ToolchainElevatedEntry(exitCode))
            return exitCode;
    }
    InitLanguage();
    typedef BOOL(WINAPI* fnSetProcessDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32)
    {
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-function-type"
#endif
        auto setProcDPI = reinterpret_cast<fnSetProcessDpiAwarenessContext>(GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif
        if (setProcDPI)
            setProcDPI(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
    LoadFontSettings();
    LoadWindowSettings();
    LoadCompilerCommands();
    // 先解析命令行：拿到要打开的文件，再看有没有已经在跑的实例。
    std::vector<std::wstring> argPaths;
    bool argConsole = false;
    int argRows = -1;
    int argCols = -1;
    {
        int argc = 0;
        LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv)
        {
            for (int i = 1; i < argc; ++i)
            {
                std::wstring a = argv[i];
                if (a == L"--console-rows" && i + 1 < argc)
                    argRows = _wtoi(argv[++i]);
                else if (a == L"--console-cols" && i + 1 < argc)
                    argCols = _wtoi(argv[++i]);
                else if (a == L"--console")
                    argConsole = true;
                else if (!a.empty() && a[0] != L'-')
                {
                    // 去掉可能残留的引号
                    if (a.size() > 1 && a.front() == L'"' && a.back() == L'"')
                        a = a.substr(1, a.size() - 2);
                    argPaths.push_back(a);
                }
            }
            LocalFree(argv);
        }
    }
    // 已经有一个晴溪在跑：把文件交给它，在同一窗口开新分页
    if (ForwardFilesToRunningInstance(argPaths))
        return 0;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_NOTEPAD));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MAINMENU);
    wc.lpszClassName = L"NotepadClass";
    wc.hIconSm = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_NOTEPAD));
    RegisterClassExW(&wc);
    RegisterCodeEditorClasses(hInstance);
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, nullptr);
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_BAR_CLASSES | ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&icc);
    const auto& lang = GetLangStrings();
    std::wstring initialTitle = lang.untitled + L" - " + lang.appName;
    g_hwndMain = CreateWindowExW(0, L"NotepadClass", initialTitle.c_str(),
        WS_OVERLAPPEDWINDOW | WS_MAXIMIZEBOX | WS_CLIPCHILDREN, g_state.windowX, g_state.windowY, g_state.windowWidth, g_state.windowHeight,
        nullptr, nullptr, hInstance, nullptr);
    g_hAccel = LoadAcceleratorsW(hInstance, MAKEINTRESOURCEW(IDR_ACCEL));
    ShowWindow(g_hwndMain, nCmdShow);
    UpdateWindow(g_hwndMain);
    // 自绘命令行窗口（查看 → 命令行）：注册窗口类并读取保存的行列网格
    ConsoleInstall(g_hwndMain);
    if (argRows > 0 || argCols > 0)
        ConsoleSetDefaultSize(argRows > 0 ? argRows : ConsoleDefaultRows(),
                              argCols > 0 ? argCols : ConsoleDefaultCols());
    for (const std::wstring &p : argPaths)
        LoadFile(p);
    if (argConsole)
        ConsoleShow(g_hwndMain);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0))
    {
        if (g_hwndFindDlg && IsDialogMessageW(g_hwndFindDlg, &msg))
            continue;
        // Ctrl+Tab / Ctrl+Shift+Tab 切换文档标签页
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB &&
            (GetKeyState(VK_CONTROL) & 0x8000))
        {
            const int n = TabsCount();
            if (n > 1)
            {
                const int cur = TabsActiveIndex();
                const bool back = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                const int next = back ? (cur - 1 + n) % n : (cur + 1) % n;
                TabsSwitchTo(next);
            }
            continue;
        }
        if (!TranslateAcceleratorW(g_hwndMain, g_hAccel, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    Gdiplus::GdiplusShutdown(g_gdiplusToken);
    return static_cast<int>(msg.wParam);
}
