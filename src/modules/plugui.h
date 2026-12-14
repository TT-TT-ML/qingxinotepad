#pragma once

// 插件 UI 套件（4.3.0）：给插件用的自绘容器 + 常用控件 + 简易布局 + 子窗口。
// 颜色跟随主程序浅/深色主题，字体与主界面一致。

#include <windows.h>

// 布局：0 不排版；1 横向一行；2 纵向一列；3 网格
#define QNP_UI_NONE 0
#define QNP_UI_ROW 1
#define QNP_UI_COLUMN 2
#define QNP_UI_GRID 3

HWND PlugUiPanel(HWND parent, int x, int y, int w, int h);
void PlugUiSetLayout(HWND panel, int mode, int padding, int gap, int cols);
void PlugUiRelayout(HWND panel);

HWND PlugUiButton(HWND parent, const wchar_t *text, int id);
HWND PlugUiLabel(HWND parent, const wchar_t *text);
HWND PlugUiEdit(HWND parent, const wchar_t *text, int id, bool multiline);
HWND PlugUiCheck(HWND parent, const wchar_t *text, int id);
HWND PlugUiCombo(HWND parent, int id);
HWND PlugUiList(HWND parent, int id);

HWND PlugUiChildWindow(const wchar_t *title, int w, int h);
bool PlugUiSubclass(HWND hwnd, WNDPROC proc);
void PlugUiRefresh();
