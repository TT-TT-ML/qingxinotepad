/*
  Library browser window: pick C++ (vcpkg) or Python (PyPI) packages,
  search the list, download the package archive.
*/

#pragma once

#include <windows.h>

void ShowLibraryWindow(HWND parent);

// 正在跑的后台任务数（下载 + 解压 + 构建，一个库算一个）。
int LibBusyTaskCount();

// 关程序时还有任务没结束时问一句。返回 0=取消关闭 1=直接关闭 2=后台继续直到结束。
int LibAskCloseChoice(HWND owner);
