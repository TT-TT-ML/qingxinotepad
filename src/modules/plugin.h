#pragma once

// 插件系统（4.1.0）
// 插件是一个普通 DLL，导出 QNP_PluginInit，通过宿主导出的 QNP_* 函数注册能力。
// 宿主 API 从 exe 的导出表取（GetProcAddress(GetModuleHandleW(nullptr), ...)）。

#include <windows.h>
#include <string>

enum
{
    QNP_EV_OPEN = 0,   // 打开文件后（path）
    QNP_EV_SAVE = 1,   // 保存文件后（path）
    QNP_EV_CHANGE = 2, // 编辑内容变化（path 可能为空）
    QNP_EV_TAB = 3,    // 切换标签（path 为新标签）
    QNP_EV_COUNT = 4
};

void PluginsInit(HWND mainWnd);            // 扫描 plugins 文件夹并加载，建“插件”菜单
bool PluginsHandleCommand(UINT cmd);       // 插件菜单命令分发（40000+）
void PluginsFireEvent(int ev, const std::wstring &path);
bool PluginsHighlight(const wchar_t *langId, const std::wstring &token, COLORREF *out);
int PluginsLoadedCount();
