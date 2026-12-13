/*
   VS 2026 风格的一组配套窗口：代码片段管理器、选项、创建 GUID、大纲、
   外部工具、批生成、配置管理器、NuGet、模板导出、设置导入导出。
   编辑器本体仍由 codeeditor 负责，这里只做「外壳」和命令实现。
*/

#pragma once

#include <windows.h>

void AdvancedSnippets(HWND owner, HWND editor);
void AdvancedOptions(HWND owner, HWND editor);
void AdvancedCreateGuid(HWND owner);
void AdvancedOutline(HWND owner, HWND editor);
void AdvancedExternalTools(HWND owner);
void AdvancedNuGet(HWND owner);
void AdvancedBatchBuild(HWND owner);
void AdvancedConfigManager(HWND owner);
void AdvancedCodeCleanup(HWND editor);
void AdvancedExportTemplate(HWND owner);
void AdvancedRetarget(HWND owner);
void AdvancedShowProps(HWND owner);
void AdvancedExportSettings(HWND owner);
void AdvancedImportSettings(HWND owner);
void AdvancedRunSpy(HWND owner);
void AdvancedRunIldasm(HWND owner);
// 与文本编辑关系不大的 VS 菜单项，统一走这里给出说明与替代入口。kind 见 advanced.cpp。
void AdvancedInfo(HWND owner, int kind);
