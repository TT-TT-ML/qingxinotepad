#pragma once

#include <windows.h>

// Markdown 预览（4.11.0）
// 主窗口右侧的只读预览面板：把当前编辑器的 Markdown 文本排版成
// 标题 / 列表 / 引用 / 代码块 / 链接 / 表格等，链接可点击打开。
// 与二进制分屏互斥：分屏可见时预览先隐藏，退出分屏后恢复。

bool MdPreviewVisible();
HWND MdPreviewHwnd();
void MdPreviewToggle(HWND mainWnd);      // 开/关预览（会同步菜单勾选并重排布局）
void MdPreviewLayout(int x, int y, int w, int h);
void MdPreviewNotifyChange();            // 编辑内容变化：防抖后重排
void MdPreviewRefreshNow();              // 立即重排（切换标签 / 打开文件）
void MdPreviewThemeChanged();            // 深色/浅色切换后重绘
