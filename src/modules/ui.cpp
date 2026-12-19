
#include "ui.h"
#include "core/globals.h"
#include "lang/lang.h"
#include "editor.h"
#include "file.h"
#include "tabs.h"
#include "splitview.h"
#include "project.h"
#include "sidepanel.h"
#include <commctrl.h>
#include <shlwapi.h>
#include <algorithm>

void UpdateTitle()
{
    const auto &lang = GetLangStrings();
    std::wstring filename = g_state.filePath.empty() ? lang.untitled : PathFindFileNameW(g_state.filePath.c_str());
    std::wstring title = (g_state.modified ? L"*" : L"") + filename + L" - " + lang.appName;
    SetWindowTextW(g_hwndMain, title.c_str());
}

void UpdateStatus()
{
    if (!g_state.showStatusBar)
    {
        ShowWindow(g_hwndStatus, SW_HIDE);
        return;
    }
    ShowWindow(g_hwndStatus, SW_SHOW);
    auto [line, col] = GetCursorPos();
    const auto &lang = GetLangStrings();
    wchar_t buf[256];
    swprintf(buf, sizeof(buf) / sizeof(wchar_t), L"%s%d%s%d ", lang.statusLn.c_str(), line, lang.statusCol.c_str(), col);
    g_statusTexts[0] = buf;
    g_statusTexts[1] = GetEncodingName(g_state.encoding);
    g_statusTexts[2] = GetLineEndingName(g_state.lineEnding);
    wsprintfW(buf, L" %d%% ", g_state.zoomLevel);
    g_statusTexts[3] = buf;
    g_statusTexts[4] = std::wstring(L" ") + EditorLanguageName() + L" ";
    for (int i = 0; i < 5; i++)
        SendMessageW(g_hwndStatus, SB_SETTEXTW, i | SBT_NOBORDERS, reinterpret_cast<LPARAM>(g_statusTexts[i].c_str()));
    InvalidateRect(g_hwndStatus, nullptr, TRUE);
}

void SetupStatusBarParts()
{
    RECT rc;
    GetClientRect(g_hwndMain, &rc);
    HDC hdc = GetDC(g_hwndStatus);
    HFONT hFont = reinterpret_cast<HFONT>(SendMessageW(g_hwndStatus, WM_GETFONT, 0, 0));
    HFONT old = reinterpret_cast<HFONT>(SelectObject(hdc, hFont ? hFont : reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT))));
    auto textW = [&](const wchar_t *s)
    {
        SIZE sz{};
        GetTextExtentPoint32W(hdc, s, static_cast<int>(wcslen(s)), &sz);
        return sz.cx + 24;
    };
    int wZoom = textW(L" 500% ");
    int wLE = textW(L" Windows (CRLF) ");
    int wEnc = textW(L" UTF-8 with BOM ");
    std::wstring langText = std::wstring(L" ") + EditorLanguageName() + L" ";
    int wLang = textW(langText.c_str());
    SelectObject(hdc, old);
    ReleaseDC(g_hwndStatus, hdc);
    int w = rc.right;
    int parts[5] = {w - (wEnc + wLE + wZoom + wLang),
                    w - (wLE + wZoom + wLang),
                    w - (wZoom + wLang),
                    w - wLang,
                    -1};
    SendMessageW(g_hwndStatus, SB_SETPARTS, 5, reinterpret_cast<LPARAM>(parts));
}

void ResizeControls()
{
    RECT rc;
    GetClientRect(g_hwndMain, &rc);
    int statusH = 0;
    if (g_state.showStatusBar)
    {
        ShowWindow(g_hwndStatus, SW_SHOW);
        SendMessageW(g_hwndStatus, WM_SIZE, 0, 0);
        RECT rs;
        GetWindowRect(g_hwndStatus, &rs);
        statusH = rs.bottom - rs.top;
    }
    else
        ShowWindow(g_hwndStatus, SW_HIDE);
    int tabH = TabsBarHeight();
    TabsMoveBar(0, 0, rc.right, tabH);
    // 工程模式：左侧让出文件树面板
    const int projW = ProjectVisible() ? ProjectWidth() : 0;
    const int bodyH = static_cast<int>(rc.bottom) - statusH - tabH;
    if (projW > 0)
        ProjectLayout(0, tabH, projW, (std::max)(1, bodyH));
    const int availW = rc.right - projW;
    // 插件侧栏面板（Markdown 预览等）：仅在与分屏互斥时占用右侧
    HWND panel = SidePanelVisibleHwnd();
    int panelW = 0;
    if (panel && !SplitViewActive() && availW > 480)
    {
        const int pct = SidePanelWidthPct();
        int want = (std::max)(280, availW * (pct > 0 ? pct : 45) / 100);
        if (want > availW - 240)
            want = availW - 240;
        if (want > 0)
            panelW = want;
    }

    if (SplitViewActive())
    {
        if (panel)
            ShowWindow(panel, SW_HIDE);
        ShowWindow(g_hwndEditor, SW_HIDE);
        SplitViewLayout(projW, tabH, rc.right - projW, bodyH);
    }
    else
    {
        ShowWindow(g_hwndEditor, SW_SHOW);
        MoveWindow(g_hwndEditor, projW, tabH, availW - panelW, bodyH, TRUE);
        if (panel)
        {
            if (panelW > 0)
            {
                ShowWindow(panel, SW_SHOW);
                SidePanelLayout(projW + availW - panelW, tabH, panelW, bodyH);
            }
            else
                ShowWindow(panel, SW_HIDE);
        }
    }
    SetupStatusBarParts();
}
