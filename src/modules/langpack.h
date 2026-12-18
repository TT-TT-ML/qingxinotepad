#pragma once

/*
  语言包插件（4.14.0）

  - 语言包 DLL 是普通插件，额外导出 QNP_LangPack* 四个函数；
  - 宿主把它们挂到「语言」菜单里，选中就整份替换界面字符串；
  - 「语言包插件制作」窗口负责逐条翻译并现场编译出 DLL。
*/

#include <windows.h>
#include <string>

#define LANGPACK_CMD_BASE 43700  // 语言菜单里语言包条目的命令 id 起点
#define LANGPACK_CMD_LAST 43900  // 独占这一区间，别给别处用

void LangPackRegister(HMODULE mod, const std::wstring &file); // 插件加载成功后由 plugin.cpp 调
void LangPackUnregister(HMODULE mod);
int LangPackCount();
std::wstring LangPackName(int idx);
bool LangPackApply(int idx);      // 切换界面语言到该语言包
bool LangPackActiveIs(int idx);
bool LangPackApplySaved();        // 启动时恢复上次选中的语言包；切换了返回 true
void LangPackSaveChoice(const std::wstring &name);
void LangPackClearChoice();
void LangPackUpdateMenu(HMENU langMenu); // 追加「语言包」条目（先删旧的）
bool LangPackHandleCommand(UINT cmd);    // 处理 LANGPACK_CMD_BASE+i，返回是否属于本区间

void ShowLangPackMaker(HWND owner); // 语言包插件制作窗口（模态）
