#pragma once

#include <windows.h>
#include <string>
#include <vector>

// 内容判定：控制字符 / DEL / C1 控制符占比超过 20% 视为二进制（不看扩展名）。
// 带 UTF-16 BOM 的文件按文本处理。
bool BinaryLooksBinary(const std::vector<BYTE> &data);

// 模式菜单里的开关：打开普通文件时也用「字符串 / ASCII / Unicode」三栏视图。
bool BinaryThreePaneEnabled();
void BinarySetThreePaneEnabled(bool on);

// 二进制文件打开方式
enum class BinaryOpenMode
{
    Hex,  // 十六进制字符串
    Bits, // 二进制字符串
    Text, // 普通文本三栏
};

// 弹窗让用户选「十六进制 / 二进制字符串」，取消返回 false（调用方按文本打开）。
bool BinaryAskOpenMode(HWND owner, const std::wstring &path, BinaryOpenMode *mode);

// 打开三栏查看/编辑窗口（独立顶层窗口）。
void BinaryShowWindow(HWND owner, const std::wstring &path, std::vector<BYTE> data, BinaryOpenMode mode);
