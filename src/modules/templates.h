/*
  项目模板库：一键生成主流编辑器/IDE 的空白或预设工程。

  纯本地生成，不联网、不下载：每个模板就是一组「相对路径 + 文本」，写进用户
  选的目标文件夹后自动切换为工程模式（左侧文件树）并打开主文件。
  覆盖 VS Code / Visual Studio / CLion(CMake) / Qt Creator / IntelliJ(Maven、Gradle)
  / PyCharm / Rust Cargo / Go Module / .NET，另加一个纯空白项目。
*/

#pragma once

#include <windows.h>

void ShowTemplateGallery(HWND owner);
