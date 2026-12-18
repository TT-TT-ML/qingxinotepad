#include "menu.h"
#include "core/globals.h"
#include "resource.h"
#include "lang/lang.h"
#include "editor.h"
#include "file.h"
#include "menu_skin.h"
#include "syntax.h"
#include "compiler.h"
#include "langpack.h"

// 语言菜单的唯一真相来源：加语言只改这张表 + 对应 .h + RC 菜单项
struct LangMenuItem
{
    UINT id;
    LangID lang;
    std::wstring LangStrings::*text;
};
static const LangMenuItem kLangMenuItems[] = {
    {IDM_VIEW_LANG_EN, LangID::EN, &LangStrings::menuLangEnglish},
    {IDM_VIEW_LANG_ZH_CN, LangID::ZH_CN, &LangStrings::menuLangChinese},
    {IDM_VIEW_LANG_ZH_TW, LangID::ZH_TW, &LangStrings::menuLangChineseTW},
    {IDM_VIEW_LANG_JA, LangID::JA, &LangStrings::menuLangJapanese},
    {IDM_VIEW_LANG_KO, LangID::KO, &LangStrings::menuLangKorean},
    {IDM_VIEW_LANG_RU, LangID::RU, &LangStrings::menuLangRussian},
    {IDM_VIEW_LANG_ES, LangID::ES, &LangStrings::menuLangSpanish},
    {IDM_VIEW_LANG_FR, LangID::FR, &LangStrings::menuLangFrench},
    {IDM_VIEW_LANG_DE, LangID::DE, &LangStrings::menuLangGerman},
    {IDM_VIEW_LANG_PT, LangID::PT, &LangStrings::menuLangPortuguese},
    {IDM_VIEW_LANG_AR, LangID::AR, &LangStrings::menuLangArabic},
    {IDM_VIEW_LANG_HI, LangID::HI, &LangStrings::menuLangHindi},
    {IDM_VIEW_LANG_IT, LangID::IT, &LangStrings::menuLangItalian},
    {IDM_VIEW_LANG_NL, LangID::NL, &LangStrings::menuLangDutch},
    {IDM_VIEW_LANG_TR, LangID::TR, &LangStrings::menuLangTurkish},
};

void UpdateMenuStrings()
{
    HMENU hMenu = GetMenu(g_hwndMain);
    if (!hMenu)
        return;

    const auto& lang = GetLangStrings();

    // 先释放上一轮的自绘数据并还原成普通字符串项：ModifyMenuW 会重建菜单项、
    // 丢掉 OWNERDRAW 标记，不先释放的话 dwItemData 就泄漏了。
    MenuSkinFree(hMenu);

    ModifyMenuW(hMenu, 0, MF_BYPOSITION | MF_STRING | MF_POPUP, reinterpret_cast<UINT_PTR>(GetSubMenu(hMenu, 0)), lang.menuFile.c_str());
    ModifyMenuW(hMenu, 1, MF_BYPOSITION | MF_STRING | MF_POPUP, reinterpret_cast<UINT_PTR>(GetSubMenu(hMenu, 1)), lang.menuEdit.c_str());
    ModifyMenuW(hMenu, 2, MF_BYPOSITION | MF_STRING | MF_POPUP, reinterpret_cast<UINT_PTR>(GetSubMenu(hMenu, 2)), lang.menuFormat.c_str());
    ModifyMenuW(hMenu, 3, MF_BYPOSITION | MF_STRING | MF_POPUP, reinterpret_cast<UINT_PTR>(GetSubMenu(hMenu, 3)), lang.menuView.c_str());
    ModifyMenuW(hMenu, 4, MF_BYPOSITION | MF_STRING | MF_POPUP, reinterpret_cast<UINT_PTR>(GetSubMenu(hMenu, 4)), lang.menuLanguage.c_str());
    ModifyMenuW(hMenu, 5, MF_BYPOSITION | MF_STRING | MF_POPUP, reinterpret_cast<UINT_PTR>(GetSubMenu(hMenu, 5)), lang.menuHelp.c_str());

    HMENU hFileMenu = GetSubMenu(hMenu, 0);
    if (hFileMenu)
    {
        // 按 ID 定位，不按位置：最近文件子菜单是运行时插入到位置 5 的 POPUP，
        // 旧实现按位置改 5/6/8，会把这个子菜单覆盖成字符串项（最近文件整段消失），
        // 并让 Page Setup / Exit 留下英文残留。
        ModifyMenuW(hFileMenu, IDM_FILE_NEW, MF_BYCOMMAND | MF_STRING, IDM_FILE_NEW, lang.menuNew.c_str());
        ModifyMenuW(hFileMenu, IDM_FILE_OPEN, MF_BYCOMMAND | MF_STRING, IDM_FILE_OPEN, lang.menuOpen.c_str());
        ModifyMenuW(hFileMenu, IDM_FILE_SAVE, MF_BYCOMMAND | MF_STRING, IDM_FILE_SAVE, lang.menuSave.c_str());
        ModifyMenuW(hFileMenu, IDM_FILE_SAVEAS, MF_BYCOMMAND | MF_STRING, IDM_FILE_SAVEAS, lang.menuSaveAs.c_str());
        ModifyMenuW(hFileMenu, IDM_FILE_PRINT, MF_BYCOMMAND | MF_STRING, IDM_FILE_PRINT, lang.menuPrint.c_str());
        ModifyMenuW(hFileMenu, IDM_FILE_PAGESETUP, MF_BYCOMMAND | MF_STRING, IDM_FILE_PAGESETUP, lang.menuPageSetup.c_str());
        ModifyMenuW(hFileMenu, IDM_FILE_EXIT, MF_BYCOMMAND | MF_STRING, IDM_FILE_EXIT, lang.menuExit.c_str());
    }

    HMENU hEditMenu = GetSubMenu(hMenu, 1);
    if (hEditMenu)
    {
        ModifyMenuW(hEditMenu, 0, MF_BYPOSITION | MF_STRING, IDM_EDIT_UNDO, lang.menuUndo.c_str());
        ModifyMenuW(hEditMenu, 1, MF_BYPOSITION | MF_STRING, IDM_EDIT_REDO, lang.menuRedo.c_str());
        ModifyMenuW(hEditMenu, 3, MF_BYPOSITION | MF_STRING, IDM_EDIT_CUT, lang.menuCut.c_str());
        ModifyMenuW(hEditMenu, 4, MF_BYPOSITION | MF_STRING, IDM_EDIT_COPY, lang.menuCopy.c_str());
        ModifyMenuW(hEditMenu, 5, MF_BYPOSITION | MF_STRING, IDM_EDIT_PASTE, lang.menuPaste.c_str());
        ModifyMenuW(hEditMenu, 6, MF_BYPOSITION | MF_STRING, IDM_EDIT_DELETE, lang.menuDelete.c_str());
        ModifyMenuW(hEditMenu, 8, MF_BYPOSITION | MF_STRING, IDM_EDIT_FIND, lang.menuFind.c_str());
        ModifyMenuW(hEditMenu, 9, MF_BYPOSITION | MF_STRING, IDM_EDIT_FINDNEXT, lang.menuFindNext.c_str());
        ModifyMenuW(hEditMenu, 10, MF_BYPOSITION | MF_STRING, IDM_EDIT_FINDPREV, lang.menuFindPrev.c_str());
        ModifyMenuW(hEditMenu, 11, MF_BYPOSITION | MF_STRING, IDM_EDIT_REPLACE, lang.menuReplace.c_str());
        ModifyMenuW(hEditMenu, 12, MF_BYPOSITION | MF_STRING, IDM_EDIT_GOTO, lang.menuGoTo.c_str());
        ModifyMenuW(hEditMenu, 14, MF_BYPOSITION | MF_STRING, IDM_EDIT_SELECTALL, lang.menuSelectAll.c_str());
        ModifyMenuW(hEditMenu, 15, MF_BYPOSITION | MF_STRING, IDM_EDIT_TIMEDATE, lang.menuTimeDate.c_str());

        // 书签 / 注释 / 大小写（本轮新增，位置在「时间/日期」之后，不移动旧项）。
        const LangID lid = GetCurrentLanguage();
        const bool zh = (lid == LangID::ZH_CN || lid == LangID::ZH_TW);
        if (zh)
        {
            for (int i = 0; i < GetMenuItemCount(hEditMenu); ++i)
            {
                HMENU sub = GetSubMenu(hEditMenu, i);
                if (sub && GetMenuItemID(sub, 0) == IDM_EDIT_BKM_TOGGLE)
                {
                    ModifyMenuW(hEditMenu, static_cast<UINT>(i), MF_BYPOSITION | MF_STRING | MF_POPUP,
                                reinterpret_cast<UINT_PTR>(sub), L"书签(&B)");
                    break;
                }
            }
            ModifyMenuW(hEditMenu, IDM_EDIT_BKM_TOGGLE, MF_BYCOMMAND | MF_STRING, IDM_EDIT_BKM_TOGGLE, L"切换书签(&T)\tCtrl+F2");
            ModifyMenuW(hEditMenu, IDM_EDIT_BKM_NEXT, MF_BYCOMMAND | MF_STRING, IDM_EDIT_BKM_NEXT, L"下一个书签(&N)\tF2");
            ModifyMenuW(hEditMenu, IDM_EDIT_BKM_PREV, MF_BYCOMMAND | MF_STRING, IDM_EDIT_BKM_PREV, L"上一个书签(&P)\tShift+F2");
            ModifyMenuW(hEditMenu, IDM_EDIT_BKM_CLEARFILE, MF_BYCOMMAND | MF_STRING, IDM_EDIT_BKM_CLEARFILE, L"清除本文件书签(&C)\tCtrl+Shift+F2");
            ModifyMenuW(hEditMenu, IDM_EDIT_BKM_CLEARALL, MF_BYCOMMAND | MF_STRING, IDM_EDIT_BKM_CLEARALL, L"清除所有书签(&A)");
            ModifyMenuW(hEditMenu, IDM_EDIT_TOGGLECOMMENT, MF_BYCOMMAND | MF_STRING, IDM_EDIT_TOGGLECOMMENT, L"注释/取消注释(&M)\tCtrl+/");
            ModifyMenuW(hEditMenu, IDM_EDIT_UPPER, MF_BYCOMMAND | MF_STRING, IDM_EDIT_UPPER, L"转为大写(&U)");
            ModifyMenuW(hEditMenu, IDM_EDIT_LOWER, MF_BYCOMMAND | MF_STRING, IDM_EDIT_LOWER, L"转为小写(&L)");

            // 「高级」子菜单
            for (int i = 0; i < GetMenuItemCount(hEditMenu); ++i)
            {
                HMENU sub = GetSubMenu(hEditMenu, i);
                if (sub && GetMenuItemID(sub, 0) == IDM_EDIT_ADV_FORMATDOC)
                {
                    ModifyMenuW(hEditMenu, static_cast<UINT>(i), MF_BYPOSITION | MF_STRING | MF_POPUP,
                                reinterpret_cast<UINT_PTR>(sub), L"高级(&A)");
                    break;
                }
            }
            struct AdvItem { UINT id; const wchar_t *text; };
            const AdvItem adv[] = {
                {IDM_EDIT_ADV_FORMATDOC, L"设置文档的格式\tCtrl+K,Ctrl+D"},
                {IDM_EDIT_ADV_FORMATSEL, L"设置选定内容的格式\tCtrl+K,Ctrl+F"},
                {IDM_EDIT_ADV_TRIMWS, L"删除水平空白"},
                {IDM_EDIT_ADV_SPACES2TABS, L"空格转制表符"},
                {IDM_EDIT_ADV_TABS2SPACES, L"制表符转空格"},
                {IDM_EDIT_ADV_MOVEUP, L"行上移\tAlt+Up"},
                {IDM_EDIT_ADV_MOVEDOWN, L"行下移\tAlt+Down"},
                {IDM_EDIT_ADV_SORT, L"对行排序"},
                {IDM_EDIT_ADV_JOIN, L"联行"},
                {IDM_EDIT_ADV_INDENT_INC, L"增加行缩进\tTab"},
                {IDM_EDIT_ADV_INDENT_DEC, L"减少行缩进\tShift+Tab"},
                {IDM_EDIT_ADV_TOGGLEBLOCK, L"切换块注释\tCtrl+Shift+/"},
                {IDM_EDIT_ADV_EXPAND_LINE, L"所选内容扩展到行\tShift+Alt+E"},
                {IDM_EDIT_ADV_EXPAND_WORD, L"所选内容扩展到词"},
                {IDM_EDIT_ADV_EXPAND_BLOCK, L"扩展到包含块\tShift+Alt+]"},
                {IDM_EDIT_ADV_SHRINK, L"收缩选定内容\tShift+Alt+-"},
                {IDM_EDIT_ADV_TOGGLEWS, L"查看空白\tCtrl+R,Ctrl+W"},
                {IDM_EDIT_ADV_WRAP, L"自动换行\tCtrl+E,Ctrl+W"},
                {IDM_EDIT_ADV_SUBWORD_NEXT, L"下一个子字\tCtrl+Alt+Right"},
                {IDM_EDIT_ADV_SUBWORD_PREV, L"上一个子字\tCtrl+Alt+Left"},
            };
            for (const AdvItem &it : adv)
                ModifyMenuW(hEditMenu, it.id, MF_BYCOMMAND | MF_STRING, it.id, it.text);
            ModifyMenuW(hEditMenu, IDM_EDIT_ADV_OUTLINE, MF_BYCOMMAND | MF_STRING, IDM_EDIT_ADV_OUTLINE, L"大纲显示(&O)\tCtrl+Alt+O");
            ModifyMenuW(hEditMenu, IDM_EDIT_ADV_NEXTMETHOD, MF_BYCOMMAND | MF_STRING, IDM_EDIT_ADV_NEXTMETHOD, L"下一个方法");
            ModifyMenuW(hEditMenu, IDM_EDIT_ADV_PREVMETHOD, MF_BYCOMMAND | MF_STRING, IDM_EDIT_ADV_PREVMETHOD, L"上一个方法");
            ModifyMenuW(hEditMenu, IDM_EDIT_ADV_MULTICURSOR_CLEAR, MF_BYCOMMAND | MF_STRING,
                        IDM_EDIT_ADV_MULTICURSOR_CLEAR, L"多个光标：清除\tEsc");

            // 顶层菜单：编译 / 生成 / 环境
            const UINT cnt = static_cast<UINT>(GetMenuItemCount(hMenu));
            if (cnt >= 11)
            {
                ModifyMenuW(hMenu, 6, MF_BYPOSITION | MF_STRING | MF_POPUP,
                            reinterpret_cast<UINT_PTR>(GetSubMenu(hMenu, 6)), L"编译(&C)");
                ModifyMenuW(hMenu, 9, MF_BYPOSITION | MF_STRING | MF_POPUP,
                            reinterpret_cast<UINT_PTR>(GetSubMenu(hMenu, 9)), L"生成(&B)");
                ModifyMenuW(hMenu, 10, MF_BYPOSITION | MF_STRING | MF_POPUP,
                            reinterpret_cast<UINT_PTR>(GetSubMenu(hMenu, 10)), L"环境(&E)");
            }

            struct CmdText { UINT id; const wchar_t *text; };
            const CmdText build[] = {
                {IDM_BUILD_SOLUTION, L"生成解决方案\tF7"},
                {IDM_BUILD_REBUILD, L"重新生成解决方案\tCtrl+Alt+F7"},
                {IDM_BUILD_CLEAN, L"清理解决方案"},
                {IDM_BUILD_COMPILE, L"编译\tCtrl+F7"},
                {IDM_BUILD_RUN, L"编译并运行"},
                {IDM_BUILD_ANALYZE, L"代码分析"},
                {IDM_BUILD_BATCH, L"批生成…"},
                {IDM_BUILD_CONFIGMGR, L"配置管理器…"},
                {IDM_BUILD_PDB, L"为解决方案生成完整程序数据库"},
                {IDM_BUILD_INSIGHTS, L"在解决方案上运行 Build Insights"},
            };
            HMENU hBuildMenu = (cnt >= 11) ? GetSubMenu(hMenu, 9) : nullptr;
            if (hBuildMenu)
                for (const CmdText &it : build)
                    ModifyMenuW(hBuildMenu, it.id, MF_BYCOMMAND | MF_STRING, it.id, it.text);

            const CmdText env[] = {
                {IDM_ENV_SNIPPETS, L"代码片段管理器…\tCtrl+K,Ctrl+B"},
                {IDM_ENV_GUID, L"创建 GUID…"},
                {IDM_ENV_CMDLINE, L"命令行"},
                {IDM_ENV_EXTERNAL, L"外部工具…"},
                {IDM_ENV_IMPEXP, L"导入和导出设置…"},
                {IDM_ENV_OPTIONS, L"选项…"},
                {IDM_ENV_GETTOOLS, L"获取工具和功能"},
                {IDM_ENV_PREVIEW, L"管理预览功能"},
                {IDM_ENV_TOOLBOX, L"选择工具箱项"},
                {IDM_ENV_CONNDB, L"连接到数据库"},
                {IDM_ENV_CONNSRV, L"连接到服务器"},
                {IDM_ENV_SQL, L"SQL Server"},
                {IDM_ENV_LAKE, L"Data Lake"},
                {IDM_ENV_CONNMGR, L"连接管理器"},
                {IDM_ENV_SPY, L"Spy++"},
                {IDM_ENV_ILDASM, L"ILDasm"},
            };
            HMENU hEnvMenu = (cnt >= 11) ? GetSubMenu(hMenu, 10) : nullptr;
            if (hEnvMenu)
            {
                for (const CmdText &it : env)
                    ModifyMenuW(hEnvMenu, it.id, MF_BYCOMMAND | MF_STRING, it.id, it.text);
                for (int i = 0; i < GetMenuItemCount(hEnvMenu); ++i)
                {
                    HMENU sub = GetSubMenu(hEnvMenu, i);
                    if (!sub)
                        continue;
                    if (GetMenuItemID(sub, 0) == IDM_ENV_THEME_LIGHT)
                        ModifyMenuW(hEnvMenu, static_cast<UINT>(i), MF_BYPOSITION | MF_STRING | MF_POPUP,
                                    reinterpret_cast<UINT_PTR>(sub), L"主题");
                    else if (GetMenuItemID(sub, 0) == IDM_ENV_APPEAR_WS)
                        ModifyMenuW(hEnvMenu, static_cast<UINT>(i), MF_BYPOSITION | MF_STRING | MF_POPUP,
                                    reinterpret_cast<UINT_PTR>(sub), L"编辑器外观");
                }
                ModifyMenuW(hEnvMenu, IDM_ENV_THEME_LIGHT, MF_BYCOMMAND | MF_STRING, IDM_ENV_THEME_LIGHT, L"浅色");
                ModifyMenuW(hEnvMenu, IDM_ENV_THEME_DARK, MF_BYCOMMAND | MF_STRING, IDM_ENV_THEME_DARK, L"深色");
                ModifyMenuW(hEnvMenu, IDM_ENV_APPEAR_WS, MF_BYCOMMAND | MF_STRING, IDM_ENV_APPEAR_WS, L"查看空白");
                ModifyMenuW(hEnvMenu, IDM_ENV_APPEAR_WRAP, MF_BYCOMMAND | MF_STRING, IDM_ENV_APPEAR_WRAP, L"自动换行");
                ModifyMenuW(hEnvMenu, IDM_ENV_APPEAR_FONT, MF_BYCOMMAND | MF_STRING, IDM_ENV_APPEAR_FONT, L"字体…");
            }
        }
    }

    HMENU hFormatMenu = GetSubMenu(hMenu, 2);
    if (hFormatMenu)
    {
        ModifyMenuW(hFormatMenu, 0, MF_BYPOSITION | MF_STRING, IDM_FORMAT_WORDWRAP, lang.menuWordWrap.c_str());
        // ModifyMenuW 会重建菜单项、丢掉原来的勾选状态，这里补回来
        CheckMenuItem(hFormatMenu, IDM_FORMAT_WORDWRAP, g_state.wordWrap ? MF_CHECKED : MF_UNCHECKED);
        ModifyMenuW(hFormatMenu, 1, MF_BYPOSITION | MF_STRING, IDM_FORMAT_FONT, lang.menuFont.c_str());

        HMENU hEncMenu = GetSubMenu(hFormatMenu, 3);
        if (hEncMenu)
        {
            ModifyMenuW(hFormatMenu, 3, MF_BYPOSITION | MF_STRING | MF_POPUP,
                        reinterpret_cast<UINT_PTR>(hEncMenu), lang.menuEncoding.c_str());
            ModifyMenuW(hEncMenu, IDM_FORMAT_ENC_BASE + 0, MF_STRING, IDM_FORMAT_ENC_BASE + 0, lang.encodingUTF8.c_str());
            ModifyMenuW(hEncMenu, IDM_FORMAT_ENC_BASE + 1, MF_STRING, IDM_FORMAT_ENC_BASE + 1, lang.encodingUTF8BOM.c_str());
            ModifyMenuW(hEncMenu, IDM_FORMAT_ENC_BASE + 2, MF_STRING, IDM_FORMAT_ENC_BASE + 2, lang.encodingUTF16LE.c_str());
            ModifyMenuW(hEncMenu, IDM_FORMAT_ENC_BASE + 3, MF_STRING, IDM_FORMAT_ENC_BASE + 3, lang.encodingUTF16BE.c_str());
            ModifyMenuW(hEncMenu, IDM_FORMAT_ENC_BASE + 4, MF_STRING, IDM_FORMAT_ENC_BASE + 4, lang.encodingANSI.c_str());
        }

        HMENU hEolMenu = GetSubMenu(hFormatMenu, 4);
        if (hEolMenu)
        {
            ModifyMenuW(hFormatMenu, 4, MF_BYPOSITION | MF_STRING | MF_POPUP,
                        reinterpret_cast<UINT_PTR>(hEolMenu), lang.menuLineEnding.c_str());
            ModifyMenuW(hEolMenu, IDM_FORMAT_EOL_BASE + 0, MF_STRING, IDM_FORMAT_EOL_BASE + 0, lang.lineEndingCRLF.c_str());
            ModifyMenuW(hEolMenu, IDM_FORMAT_EOL_BASE + 1, MF_STRING, IDM_FORMAT_EOL_BASE + 1, lang.lineEndingLF.c_str());
            ModifyMenuW(hEolMenu, IDM_FORMAT_EOL_BASE + 2, MF_STRING, IDM_FORMAT_EOL_BASE + 2, lang.lineEndingCR.c_str());
        }
        UpdateEncodingMenuChecks();
    }

    HMENU hViewMenu = GetSubMenu(hMenu, 3);
    if (hViewMenu)
    {
        ModifyMenuW(hViewMenu, 0, MF_BYPOSITION | MF_STRING, IDM_VIEW_ZOOMIN, lang.menuZoomIn.c_str());
        ModifyMenuW(hViewMenu, 1, MF_BYPOSITION | MF_STRING, IDM_VIEW_ZOOMOUT, lang.menuZoomOut.c_str());
        ModifyMenuW(hViewMenu, 2, MF_BYPOSITION | MF_STRING, IDM_VIEW_ZOOMDEFAULT, lang.menuZoomDefault.c_str());
        ModifyMenuW(hViewMenu, 4, MF_BYPOSITION | MF_STRING, IDM_VIEW_STATUSBAR, lang.menuStatusBar.c_str());
        ModifyMenuW(hViewMenu, 5, MF_BYPOSITION | MF_STRING, IDM_VIEW_DARKMODE, lang.menuDarkMode.c_str());

        HMENU hBgMenu = GetSubMenu(hViewMenu, 7);
        if (hBgMenu)
        {
            ModifyMenuW(hViewMenu, 7, MF_BYPOSITION | MF_STRING | MF_POPUP, reinterpret_cast<UINT_PTR>(hBgMenu), lang.menuBackground.c_str());
            ModifyMenuW(hBgMenu, 0, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_SELECT, lang.menuBgSelect.c_str());
            ModifyMenuW(hBgMenu, 1, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_CLEAR, lang.menuBgClear.c_str());
            ModifyMenuW(hBgMenu, 2, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_OPACITY, lang.menuBgOpacity.c_str());

            HMENU hPosMenu = GetSubMenu(hBgMenu, 4);
            if (hPosMenu)
            {
                ModifyMenuW(hBgMenu, 4, MF_BYPOSITION | MF_STRING | MF_POPUP, reinterpret_cast<UINT_PTR>(hPosMenu), lang.menuBgPosition.c_str());
                ModifyMenuW(hPosMenu, 0, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_TOPLEFT, lang.menuBgPosTopLeft.c_str());
                ModifyMenuW(hPosMenu, 1, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_TOPCENTER, lang.menuBgPosTopCenter.c_str());
                ModifyMenuW(hPosMenu, 2, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_TOPRIGHT, lang.menuBgPosTopRight.c_str());
                ModifyMenuW(hPosMenu, 4, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_CENTERLEFT, lang.menuBgPosCenterLeft.c_str());
                ModifyMenuW(hPosMenu, 5, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_CENTER, lang.menuBgPosCenter.c_str());
                ModifyMenuW(hPosMenu, 6, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_CENTERRIGHT, lang.menuBgPosCenterRight.c_str());
                ModifyMenuW(hPosMenu, 8, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_BOTTOMLEFT, lang.menuBgPosBottomLeft.c_str());
                ModifyMenuW(hPosMenu, 9, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_BOTTOMCENTER, lang.menuBgPosBottomCenter.c_str());
                ModifyMenuW(hPosMenu, 10, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_BOTTOMRIGHT, lang.menuBgPosBottomRight.c_str());
                ModifyMenuW(hPosMenu, 12, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_TILE, lang.menuBgPosTile.c_str());
                ModifyMenuW(hPosMenu, 13, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_STRETCH, lang.menuBgPosStretch.c_str());
                ModifyMenuW(hPosMenu, 14, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_FIT, lang.menuBgPosFit.c_str());
                ModifyMenuW(hPosMenu, 15, MF_BYPOSITION | MF_STRING, IDM_VIEW_BG_POS_FILL, lang.menuBgPosFill.c_str());
            }
        }

        ModifyMenuW(hViewMenu, 9, MF_BYPOSITION | MF_STRING, IDM_VIEW_TRANSPARENCY, lang.menuTransparency.c_str());
        ModifyMenuW(hViewMenu, 10, MF_BYPOSITION | MF_STRING, IDM_VIEW_ALWAYSONTOP, lang.menuAlwaysOnTop.c_str());

        // 图标子菜单：按「哪个 popup 里含 IDM_VIEW_ICON_CHANGE」定位，不硬编码位置
        for (int i = 0; i < GetMenuItemCount(hViewMenu); ++i)
        {
            HMENU hSub = GetSubMenu(hViewMenu, i);
            if (!hSub)
                continue;
            if (GetMenuState(hSub, IDM_VIEW_ICON_CHANGE, MF_BYCOMMAND) == (UINT)-1)
                continue;
            ModifyMenuW(hViewMenu, i, MF_BYPOSITION | MF_STRING | MF_POPUP,
                        reinterpret_cast<UINT_PTR>(hSub), lang.menuIcon.c_str());
            ModifyMenuW(hSub, IDM_VIEW_ICON_CHANGE, MF_BYCOMMAND | MF_STRING, IDM_VIEW_ICON_CHANGE, lang.menuIconChange.c_str());
            ModifyMenuW(hSub, IDM_VIEW_ICON_RESET, MF_BYCOMMAND | MF_STRING, IDM_VIEW_ICON_RESET, lang.menuIconReset.c_str());
            break;
        }
    }

    HMENU hLangMenu = GetSubMenu(hMenu, 4);
    if (hLangMenu)
    {
        for (const auto &item : kLangMenuItems)
            ModifyMenuW(hLangMenu, item.id, MF_BYCOMMAND | MF_STRING, item.id,
                        (lang.*item.text).c_str());
    }

    HMENU hHelpMenu = GetSubMenu(hMenu, 5);
    if (hHelpMenu)
    {
        ModifyMenuW(hHelpMenu, 0, MF_BYPOSITION | MF_STRING, IDM_HELP_CHECKUPDATES, lang.menuCheckUpdates.c_str());
        ModifyMenuW(hHelpMenu, 1, MF_BYPOSITION | MF_STRING, IDM_HELP_ABOUT, lang.menuAbout.c_str());
    }

    HMENU hBuildMenu = GetSubMenu(hMenu, 6);
    if (hBuildMenu)
        ModifyMenuW(hMenu, 6, MF_BYPOSITION | MF_STRING | MF_POPUP, reinterpret_cast<UINT_PTR>(hBuildMenu), lang.menuBuild.c_str());
    RebuildBuildMenu();

    // 控制台：独立的一级菜单（命令行窗口 / 清空输出 / 关闭）
    HMENU hConsoleMenu = GetSubMenu(hMenu, 7);
    if (hConsoleMenu)
    {
        ModifyMenuW(hMenu, 7, MF_BYPOSITION | MF_STRING | MF_POPUP,
                    reinterpret_cast<UINT_PTR>(hConsoleMenu), lang.menuConsole.c_str());
        ModifyMenuW(hConsoleMenu, IDM_VIEW_CONSOLE, MF_BYCOMMAND | MF_STRING, IDM_VIEW_CONSOLE, lang.menuConsoleOpen.c_str());
        ModifyMenuW(hConsoleMenu, IDM_CONSOLE_SETTINGS, MF_BYCOMMAND | MF_STRING, IDM_CONSOLE_SETTINGS, lang.menuConsoleSettings.c_str());
        ModifyMenuW(hConsoleMenu, IDM_CONSOLE_CLEAR, MF_BYCOMMAND | MF_STRING, IDM_CONSOLE_CLEAR, lang.menuConsoleClear.c_str());
        ModifyMenuW(hConsoleMenu, IDM_CONSOLE_CLOSE, MF_BYCOMMAND | MF_STRING, IDM_CONSOLE_CLOSE, lang.menuConsoleClose.c_str());
    }

    // 模式菜单：按「哪个 popup 里含 IDM_MODE_NOTEPAD」定位，不硬编码位置
    // （记事本模式下程序菜单被删过，位置会变，模式菜单本身始终保留）
    for (int i = 0; i < GetMenuItemCount(hMenu); ++i)
    {
        HMENU hSub = GetSubMenu(hMenu, i);
        if (!hSub)
            continue;
        if (GetMenuState(hSub, IDM_MODE_NOTEPAD, MF_BYCOMMAND) == (UINT)-1)
            continue;
        ModifyMenuW(hMenu, i, MF_BYPOSITION | MF_STRING | MF_POPUP,
                    reinterpret_cast<UINT_PTR>(hSub), lang.menuMode.c_str());
        ModifyMenuW(hSub, IDM_MODE_NOTEPAD, MF_BYCOMMAND | MF_STRING, IDM_MODE_NOTEPAD, lang.menuModeNotepad.c_str());
        ModifyMenuW(hSub, IDM_MODE_DEV, MF_BYCOMMAND | MF_STRING, IDM_MODE_DEV, lang.menuModeDeveloper.c_str());
        break;
    }

    MenuSkinApplyAll(g_hwndMain);
    DrawMenuBar(g_hwndMain);
}

void RebuildBuildMenu()
{
    HMENU hMenu = GetMenu(g_hwndMain);
    if (!hMenu)
        return;
    HMENU hBuild = GetSubMenu(hMenu, 6);
    if (!hBuild)
        return;
    const auto &lang = GetLangStrings();

    // Rebuild the whole Build submenu from scratch.
    MenuSkinFree(hBuild);   // 释放自绘数据并把每一项还原成 MFT_STRING
    while (GetMenuItemCount(hBuild) > 0)
        DeleteMenu(hBuild, 0, MF_BYPOSITION);

    // 1) Current language info line (top, grayed).
    std::wstring info = lang.menuBuildCurrentLang;
    const wchar_t *dn = EditorLanguageName();
    if (dn)
        info += dn;
    AppendMenuW(hBuild, MF_STRING | MF_GRAYED, 0, info.c_str());

    // 2) Compile current file (F7).
    AppendMenuW(hBuild, MF_STRING, IDM_BUILD_COMPILE, lang.menuCompile.c_str());

    // 2a) Compile and run the result inside the console window (F8).
    //     解释型语言没有编译产物，菜单改成「运行并打开」（直接开命令行跑）。
    {
        std::wstring runLabel = lang.menuCompileRun;
        const wchar_t *lid = EditorLanguageId();
        const LangID uiLang = GetCurrentLanguage();
        const bool cn = (uiLang == LangID::ZH_CN || uiLang == LangID::ZH_TW);
        if (lid && CompilerRunsDirectly(lid) && cn)
            runLabel = L"运行并打开(&R)";
        AppendMenuW(hBuild, MF_STRING, IDM_BUILD_RUN, runLabel.c_str());
    }

    // 2b) Ignore checks, force compile.
    AppendMenuW(hBuild, MF_STRING, IDM_BUILD_FORCE, lang.menuForceCompile.c_str());

    // 2c) Code checking on/off (checked = the editor flags unknown functions
    // and missing #include). 一旦「禁止代码检查」勾上，这一项置灰且不勾。
    {
        UINT flags = MF_STRING;
        if (g_state.noCodeCheck)
            flags |= MF_GRAYED;
        else if (g_state.codeCheck)
            flags |= MF_CHECKED;
        AppendMenuW(hBuild, flags, IDM_BUILD_CODECHECK, lang.menuCodeCheck.c_str());
    }

    // 2d) Forbid code checking entirely: forces the switch above off.
    AppendMenuW(hBuild,
                MF_STRING | (g_state.noCodeCheck ? MF_CHECKED : MF_UNCHECKED),
                IDM_BUILD_NOCODECHECK, lang.menuNoCodeCheck.c_str());

    AppendMenuW(hBuild, MF_SEPARATOR, 0, nullptr);

    // 3) Compiler environments: download / delete / custom per-language toolchains.
    {
        const std::wstring label = lang.menuToolchain.empty() ? L"Compilers…" : lang.menuToolchain;
        AppendMenuW(hBuild, MF_STRING, IDM_BUILD_TOOLCHAIN, label.c_str());
    }

    // 3b) Library browser (C++ / Python packages).
    AppendMenuW(hBuild, MF_STRING, IDM_BUILD_LIBS, lang.menuLibDownload.c_str());

    AppendMenuW(hBuild, MF_SEPARATOR, 0, nullptr);

    // 4) One button per known language; current one is checked.
    const wchar_t *curId = EditorLanguageId();
    const int count = LanguageCount();
    for (int i = 0; i < count; ++i)
    {
        const LanguageDef *L = LanguageByIndex(i);
        if (!L || !L->display)
            continue;
        UINT flags = MF_STRING;
        if (curId && L->id && wcscmp(L->id, curId) == 0)
            flags |= MF_CHECKED;
        AppendMenuW(hBuild, flags, IDM_BUILD_LANG_BASE + i, L->display);
    }

    MenuSkinApply(hBuild);
    DrawMenuBar(g_hwndMain);
}

void UpdateLanguageMenu()
{
    HMENU hMenu = GetMenu(g_hwndMain);
    if (!hMenu)
        return;

    HMENU hLangMenu = GetSubMenu(hMenu, 4);
    if (!hLangMenu)
        return;

    LangID currentLang = GetCurrentLanguage();
    for (const auto &item : kLangMenuItems)
        CheckMenuItem(hLangMenu, item.id, (currentLang == item.lang && !LanguageIsPack()) ? MF_CHECKED : MF_UNCHECKED);

    // 语言包插件条目（没有语言包时什么都不加）
    LangPackUpdateMenu(hLangMenu);
}
