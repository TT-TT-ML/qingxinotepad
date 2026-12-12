/*
  Ctrl+U 符号键盘：符号总表来自 Unicode 官方 UnicodeData.txt，
  10 列 × 5 行、每格 30×30 像素，可按编号或名称搜索，点击插入到编辑器。

  总表不随安装包分发：程序启动时检查数据目录里的缓存，没有就后台拉一次。
*/

#pragma once

#include <windows.h>

void ShowSymbolPad(HWND owner);
void CloseSymbolPad();
bool IsSymbolPadOpen();

// 启动时调用：无缓存则后台拉取官方总表（有缓存不联网）
void SymbolPadWarmup();