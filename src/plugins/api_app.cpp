// 插件 API —— 方向六：宿主集成（4.20.0 起，4.19.x 的 250 个接口之外新增）
// QNP_Tab*  文档标签：枚举、切换、关闭、取路径 / 脏标记
// QNP_Con*  控制台：开/关/清屏、跑命令行与可执行文件、行列数
// QNP_Proj* 工程：打开/关闭目录、取根目录、显隐、全局查找
// QNP_App*  应用：按命令 id 执行菜单命令、任务栏闪烁、DPI、状态栏文字
#include "core/globals.h"
#include "core/types.h"
#include "consolewindow.h"
#include "project.h"
#include "tabs.h"
#include "ui.h"

#include <windows.h>
#include <algorithm>
#include <cstring>
#include <string>

namespace
{

// 统一把字符串写进调用方缓冲区：返回写入的字符数（不含结尾零）；
// 缓冲区太小则截到 cap-1，返回值仍是实际写入长度。
int PutText(const std::wstring &s, wchar_t *buf, int cap)
{
    if (!buf || cap <= 0)
        return 0;
    const int n = (std::min)(static_cast<int>(s.size()), cap - 1);
    if (n > 0)
        std::memcpy(buf, s.c_str(), static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n] = 0;
    return n;
}

HWND Host()
{
    return g_hwndMain;
}

} // namespace

/* ---------------- 文档标签 ---------------- */

extern "C" __declspec(dllexport) int QNP_TabCount()
{
    return TabsCount();
}

extern "C" __declspec(dllexport) int QNP_TabActive()
{
    return TabsActiveIndex();
}

extern "C" __declspec(dllexport) int QNP_TabSwitch(int index)
{
    if (index < 0 || index >= TabsCount())
        return 0;
    TabsSwitchTo(index);
    return 1;
}

extern "C" __declspec(dllexport) int QNP_TabClose(int index)
{
    if (index < 0 || index >= TabsCount())
        return 0;
    TabsClose(index);
    return 1;
}

extern "C" __declspec(dllexport) void QNP_TabRefresh()
{
    TabsRefresh();
}

extern "C" __declspec(dllexport) int QNP_TabPath(int index, wchar_t *buf, int cap)
{
    return PutText(TabsPathOf(index), buf, cap);
}

extern "C" __declspec(dllexport) int QNP_TabIsModified(int index)
{
    return TabsModified(index) ? 1 : 0;
}

/* ---------------- 控制台 ---------------- */

extern "C" __declspec(dllexport) void QNP_ConOpen()
{
    ConsoleShow(Host());
}

extern "C" __declspec(dllexport) void QNP_ConClose()
{
    ConsoleClose();
}

extern "C" __declspec(dllexport) void QNP_ConClear()
{
    ConsoleClear();
}

extern "C" __declspec(dllexport) int QNP_ConIsOpen()
{
    return ConsoleIsOpen() ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_ConRun(const wchar_t *cmdLine)
{
    if (!cmdLine || !*cmdLine)
        return 0;
    ConsoleRunLine(cmdLine);
    return 1;
}

extern "C" __declspec(dllexport) int QNP_ConRunIn(const wchar_t *cmdLine, const wchar_t *dir)
{
    if (!cmdLine || !*cmdLine || !dir || !*dir)
        return 0;
    ConsoleRunLineIn(cmdLine, dir);
    return 1;
}

extern "C" __declspec(dllexport) int QNP_ConRunExe(const wchar_t *exePath)
{
    if (!exePath || !*exePath)
        return 0;
    ConsoleRunBuiltExe(exePath);
    return 1;
}

extern "C" __declspec(dllexport) void QNP_ConSetSize(int rows, int cols)
{
    ConsoleSetDefaultSize(rows, cols);
}

extern "C" __declspec(dllexport) int QNP_ConRows()
{
    return ConsoleDefaultRows();
}

extern "C" __declspec(dllexport) int QNP_ConCols()
{
    return ConsoleDefaultCols();
}

/* ---------------- 工程 ---------------- */

extern "C" __declspec(dllexport) int QNP_ProjIsOpen()
{
    return ProjectRootPath().empty() ? 0 : 1;
}

extern "C" __declspec(dllexport) int QNP_ProjRoot(wchar_t *buf, int cap)
{
    return PutText(ProjectRootPath(), buf, cap);
}

extern "C" __declspec(dllexport) int QNP_ProjOpen(const wchar_t *path)
{
    if (!path || !*path)
        return 0;
    ProjectOpenPath(path);
    return ProjectRootPath().empty() ? 0 : 1;
}

extern "C" __declspec(dllexport) void QNP_ProjOpenDialog()
{
    ProjectOpenFolderDialog(Host());
}

extern "C" __declspec(dllexport) void QNP_ProjClose()
{
    ProjectCloseFolder();
}

extern "C" __declspec(dllexport) int QNP_ProjVisible()
{
    return ProjectVisible() ? 1 : 0;
}

extern "C" __declspec(dllexport) void QNP_ProjSetVisible(int vis)
{
    ProjectSetModeVisible(vis != 0);
    ResizeControls();
}

extern "C" __declspec(dllexport) void QNP_ProjSearch()
{
    ProjectGlobalSearch(Host());
}

/* ---------------- 应用 ---------------- */

// 直接执行一个菜单命令（resource.h 里的 IDM_*），等于替用户点了那个菜单。
extern "C" __declspec(dllexport) int QNP_AppRunCommand(int cmdId)
{
    if (!Host() || cmdId <= 0)
        return 0;
    PostMessageW(Host(), WM_COMMAND, static_cast<WPARAM>(cmdId), 0);
    return 1;
}

// 任务栏按钮闪烁，count 次后停（0 = 一直闪到窗口被激活）。
extern "C" __declspec(dllexport) void QNP_AppFlash(int count)
{
    FLASHWINFO fi = {};
    fi.cbSize = sizeof(fi);
    fi.hwnd = Host();
    fi.dwFlags = (count == 0) ? (FLASHW_ALL | FLASHW_TIMERNOFG) : FLASHW_ALL;
    fi.uCount = static_cast<UINT>(count < 0 ? 0 : count);
    FlashWindowEx(&fi);
}

// 宿主窗口当前 DPI（96 / 120 / 144 …），插件按它缩放自绘尺寸。
extern "C" __declspec(dllexport) int QNP_AppDpi()
{
    HWND h = Host();
    if (!h)
        return 96;
    using Fn = UINT(WINAPI *)(HWND);
    if (HMODULE u = GetModuleHandleW(L"user32.dll"))
        if (Fn fn = reinterpret_cast<Fn>(GetProcAddress(u, "GetDpiForWindow")))
            return static_cast<int>(fn(h));
    HDC dc = GetDC(h);
    const int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc)
        ReleaseDC(h, dc);
    return dpi;
}

// 改状态栏某一段文字（0 左、1..4 依次向右，最多 5 段），传空串清空该段。
extern "C" __declspec(dllexport) int QNP_AppStatusText(int part, const wchar_t *text)
{
    if (part < 0 || part >= 5)
        return 0;
    g_statusTexts[part] = text ? text : L"";
    UpdateStatus();
    return 1;
}
