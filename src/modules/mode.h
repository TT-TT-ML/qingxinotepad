#pragma once

#include <windows.h>

// 两种使用形态：记事本模式（只留日常记事本功能）与开发者模式（全部编程工具）。
// 当前模式写入 data\settings.ini，下次启动沿用上次关闭时的模式。
bool ModeIsDeveloper();
void ModeInit(HWND main);                       // WM_CREATE 末尾调用：读设置并应用
void ModeSetDeveloper(HWND main, bool dev);     // 切换并持久化
void ModeRefreshUi(HWND main);                  // 换语言等场景后按当前模式重搭菜单
bool ModeIsDeveloperCommand(UINT cmd);          // 记事本模式下应被拦下的编程类命令
