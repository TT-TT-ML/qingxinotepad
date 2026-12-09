/*
  Ctrl+U 符号键盘：从 Unicode 官方 UnicodeData.txt 生成的符号总表，
  10 列 × 5 行、每格 30×30 像素，可按编号或名称搜索，点击插入到编辑器。
*/

#pragma once

#include <windows.h>

void ShowSymbolPad(HWND owner);
void CloseSymbolPad();
bool IsSymbolPadOpen();