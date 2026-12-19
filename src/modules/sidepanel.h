#pragma once

// 侧栏面板（4.18.0）
// 插件可以在主窗口右侧放一个自绘面板（Markdown 预览、大纲、统计等），
// 由宿主负责显示/隐藏、占用宽度与布局；插件只负责面板窗口自己的绘制和内容。

#include <windows.h>
#include <string>
#include <vector>

// 注册一个面板（hwnd 必须是主窗口的子窗口）。id 由插件命名，需全局唯一。
bool SidePanelRegister(const std::wstring &id, HWND hwnd, int widthPct, HMODULE owner);
// 切换显示状态；同一时刻只显示一个面板。返回切换后是否可见。
bool SidePanelToggle(const std::wstring &id);
bool SidePanelIsVisible(const std::wstring &id);
HWND SidePanelVisibleHwnd();
int SidePanelWidthPct();          // 当前可见面板希望的宽度百分比，0 表示无面板
void SidePanelLayout(int x, int y, int w, int h);
void SidePanelHideAll();
void SidePanelUnregisterOwner(HMODULE owner);   // 插件卸载前销毁它的面板窗口
