/*
  工程属性面板：文件树下面的那一小块。

  - 自动判断工程类型：CMake（CMakeLists.txt）/ MSBuild 经典解决方案（*.sln）/
    MSBuild 新版 XML 解决方案（*.slnx，VS 2026 用的那个）/ 单个 vcxproj。
  - 自动把能查到的参数填进可编辑的属性文本：目标、配置、平台、解决方案文件、
    源目录、构建目录、生成器、构建命令、清理命令；可用目标与配置列在注释里。
  - 用户直接改这段文本，「构建」时按文本里的值拼命令，送进命令行窗口执行。
  - 属性按工程根路径分别记在注册表，重新打开工程自动恢复。
*/

#pragma once

#include <windows.h>
#include <string>

void BuildPropsCreate(HWND panel);      // 面板 WM_CREATE 里调一次
int BuildPropsBarHeight();              // 顶部「一键构建」条的固定高度
void BuildPropsBarLayout(int w, int y); // 构建条（面板顶部）
int BuildPropsHeight(int panelHeight);  // 属性区高度（面板像素）
void BuildPropsLayout(int w, int h);     // 放在面板客户区底部
void BuildPropsDestroy();
void BuildPropsSetRoot(const std::wstring &root);     // 打开工程：检测并填默认值
void BuildPropsClear();                               // 关闭工程
void BuildPropsShow(bool visible);                    // 非项目模式整块藏起来
void BuildPropsDetect(HWND owner);                    // 「重新检测」
void BuildPropsBuild(HWND owner, bool clean);         // 一键构建 / 清理
void BuildPropsBuildArtifacts(HWND owner);            // 顶部构建条：按选中的配置/平台出产物
std::wstring BuildPropsGetConfig();                   // 当前构建条上的配置 / 平台
std::wstring BuildPropsGetPlatform();
void BuildPropsSetSelection(const std::wstring &cfg, const std::wstring &plat);
void BuildPropsApplyTheme();

// 面板收到子控件命令时转进来；处理了就返回 true。
bool BuildPropsCommand(HWND owner, WPARAM wParam);
// 面板处理 WM_CTLCOLOR* 时转进来。
bool BuildPropsCtlColor(HWND child, HDC dc, HBRUSH *out);
