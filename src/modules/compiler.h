/*
   ▄████████  ▄██████▄     ▄████████  ▄█        ▄██████▄   ▄██████▄     ▄███████▄
  ███    ███ ███    ███   ███    ███ ███       ███    ███ ███    ███   ███    ███
  ███    █▀  ███    ███   ███    ███ ███       ███    ███ ███    ███   ███    ███
 ▄███▄▄▄     ███    ███  ▄███▄▄▄▄██▀ ███       ███    ███ ███    ███   ███    ███
▀▀███▀▀▀     ███    ███ ▀▀███▀▀▀▀▀   ███       ███    ███ ███    ███ ▀█████████▀
  ███        ███    ███ ▀███████████ ███       ███    ███ ███    ███   ███
  ███        ███    ███   ███    ███ ███▌    ▄ ███    ███ ███    ███   ███
  ███         ▀██████▀    ███    ███ █████▄▄██  ▀██████▀   ▀██████▀   ▄████▀

  Build / compile integration: per-language compiler command (configurable and
  saved to the registry) plus a "compile current file" runner that captures the
  tool's output.
*/

#pragma once

#include <windows.h>
#include <string>

// Posted from the compile worker thread back to the main window when a
// background compile finishes. wParam = pointer to a heap-allocated
// CompileResult that the main thread must delete after use.
#define WM_APP_COMPILE_DONE (WM_APP + 5)

struct CompileResult
{
    bool success = false;
    bool timedOut = false;
    std::wstring output;
};

void LoadCompilerCommands();      // read saved per-language commands at startup
void BuildCompile();              // compile (or run) the current file on a worker thread
void BuildCompileLang(const std::wstring &id); // compile the current file as a specific language
void BuildCompileForce();         // "ignore checks, force compile": build while suppressing the code-check popup
void BuildToggleCodeCheck();      // 代码检查开关：未知函数 / 缺 #include 的红线与提示
void BuildToggleNoCodeCheck();    // 禁止代码检查：强制关闭检查，并让上面的开关置灰
void BuildCompileRun();           // 编译并运行：成功后把产物送进命令行窗口执行
// 该语言是不是「解释执行、没有编译产物」（python / node / php …）。
// 这类语言的「编译并运行」改成「运行并打开」：直接把解释器命令丢进命令行窗口。
bool CompilerRunsDirectly(const std::wstring &id);
void BuildShowSettings();         // modal dialog to view/edit per-language commands

// Per-language compile command storage (also used by the toolchain window).
std::wstring CompilerCommandFor(const std::wstring &id);
void SetCompilerCommand(const std::wstring &id, const std::wstring &cmd);

// UI-thread handler for the compile-finished notification (WM_APP_COMPILE_DONE).
void CompileNotifyDone(HWND hwnd, WPARAM wParam);
