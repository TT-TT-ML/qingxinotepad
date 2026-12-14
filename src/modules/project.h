/*
  工程（文件夹）模式：左侧文件树 + 全局查找/替换。

  - 打开一个文件夹后，主窗口左侧出现文件树，双击文件直接在编辑器里打开
    （跟拖放、文件关联走的是同一条 LoadFile 通路，不会另起一套逻辑）。
  - 树是懒加载的：展开某个目录时才枚举它的子项，大工程（上万文件）也不会
    在打开时卡住。
  - 右键/键盘：新建文件、新建文件夹、重命名、删除（走回收站）、刷新、
    在资源管理器中显示。
  - 全局查找：递归扫工程内的文本文件，按行列出命中，双击跳到对应位置；
    支持「全部替换」，写回时沿用每个文件原来的编码与行尾。
*/

#pragma once

#include <windows.h>
#include <string>

void ProjectInit(HWND main);          // 主窗口 WM_CREATE 里调；会恢复上次打开的文件夹
void ProjectShutdown();

bool ProjectVisible();
int ProjectWidth();
void ProjectLayout(int x, int y, int w, int h);
void ProjectApplyTheme();

void ProjectOpenFolderDialog(HWND owner);
// 选一个工程结构文件（*.sln / *.slnx / CMakeLists.txt / *.vcxproj），打开它所在的目录。
void ProjectOpenProjectFile(HWND owner);
void ProjectOpenPath(const std::wstring &path);   // 直接打开某个目录（模板生成后用）
void ProjectSetModeVisible(bool vis);   // 模式切换：只显隐左侧工程面板，不清工程
void ProjectCloseFolder();
// 添加类 / 添加新项 / 添加现有项（VS 里「添加…」那一组）。
void ProjectAddClass(HWND owner);
void ProjectAddNewItem(HWND owner);
void ProjectAddExistingItem(HWND owner);
void ProjectExcludeSelected(HWND owner);
void ProjectToggleShowAll(HWND owner);
void ProjectSetStartup(HWND owner);
std::wstring ProjectRootPath();       // 当前工程根目录（未打开工程时为空）
void ProjectGlobalSearch(HWND owner);
void ProjectUpdateMenuText();
