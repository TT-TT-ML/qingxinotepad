#pragma once

#include <windows.h>

// 「编译环境」窗口：下载 / 删除 / 自定义各语言的编译器（模态，阻塞到关闭）。
void ShowToolchainWindow(HWND owner);

// 提权后的后台拉取模式：命令行带 --tc-fetch-elevated <lang> <vendor> <结果文件> 时
// 在 wWinMain 最前面调用，干完写结果文件再退出，不建任何窗口。
// 返回 true 表示本次进程就是这种模式，exitCode 应作为进程退出码。
bool ToolchainElevatedEntry(int &exitCode);