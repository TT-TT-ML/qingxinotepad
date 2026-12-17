#pragma once

#include <windows.h>
#include <string>
#include <vector>

// 主窗口内的分屏视图：1~4 栏，每栏可选一种显示/编辑模式
enum class PaneMode
{
    Hex = 0,     // 0x 十六进制
    Bits,        // 0b 二进制
    Utf8,
    Utf8Bom,
    Ascii,
    Utf16Le,
    Utf16Be,
    Ansi,
    Count
};

bool SplitViewActive();
void SplitViewShow(HWND parent, const std::wstring &path, std::vector<BYTE> data, PaneMode initial);
void SplitViewLayout(int x, int y, int w, int h);
bool SplitViewHandleSave();
bool SplitViewConfirmClose();
void SplitViewClose();
