#include "templates.h"
#include "core/globals.h"
#include "core/storage.h"
#include "textfit.h"
#include "theme.h"
#include "project.h"
#include "file.h"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <uxtheme.h>
#pragma comment(lib, "uxtheme.lib")

#include <string>
#include <vector>

namespace
{

struct TplFile
{
    const wchar_t *rel;
    const wchar_t *body;
};

struct Template
{
    const wchar_t *name;
    const wchar_t *family;
    const wchar_t *desc;
    const wchar_t *mainRel;
    std::vector<TplFile> files;
};

std::vector<Template> g_tpls;
bool g_tplReady = false;

/* ------------------------------------------------------------------ */
/*  模板内容                                                           */
/* ------------------------------------------------------------------ */

const wchar_t *kGitIgnore =
    L"# build output\nbuild/\nbin/\nobj/\n*.exe\n*.obj\n*.pdb\n*.ilk\n.vs/\n\n# editor\n.vscode/*\n!.vscode/tasks.json\n!.vscode/launch.json\n";
const wchar_t *kReadme =
    L"# Project\n\n用晴溪notepad 的模板生成的工程。\n";

void EnsureTemplates()
{
    if (g_tplReady)
        return;
    g_tplReady = true;

    Template t;
    t.files.clear();

    // 1. 空白项目
    t.name = L"空白项目";
    t.family = L"通用";
    t.desc = L"只有 README 与 .gitignore，适合随手写点东西。";
    t.mainRel = L"README.md";
    t.files = {{L"README.md", kReadme}, {L".gitignore", kGitIgnore}};
    g_tpls.push_back(t);

    // 2. VS Code · C++ (CMake)
    t.name = L"VS Code · C++ CMake";
    t.family = L"VS Code";
    t.desc = L"CMake 构建 + F5 用 gdb 调试，tasks.json 里已经配好 build 任务。";
    t.mainRel = L"src/main.cpp";
    t.files = {
        {L"CMakeLists.txt", LR"(cmake_minimum_required(VERSION 3.16)
project(app CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB_RECURSE APP_SRC CONFIGURE_DEPENDS src/*.cpp)
add_executable(app ${APP_SRC})
)"},
        {L"src/main.cpp", LR"(#include <iostream>

int main()
{
    std::cout << "Hello, Qingxi Notepad template!\n";
    return 0;
}
)"},
        {L".vscode/tasks.json", LR"({
  "version": "2.0.0",
  "tasks": [
    {
      "label": "build",
      "type": "shell",
      "command": "cmake -S . -B build && cmake --build build --config Release",
      "group": { "kind": "build", "isDefault": true },
      "problemMatcher": ["$gcc"]
    }
  ]
}
)"},
        {L".vscode/launch.json", LR"({
  "version": "0.2.0",
  "configurations": [
    {
      "name": "Debug with gdb",
      "type": "cppdbg",
      "request": "launch",
      "program": "${workspaceFolder}/build/app.exe",
      "args": [],
      "stopAtEntry": false,
      "cwd": "${workspaceFolder}",
      "environment": [],
      "externalConsole": false,
      "MIMode": "gdb"
    }
  ]
}
)"},
        {L".vscode/c_cpp_properties.json", LR"({
  "configurations": [
    {
      "name": "Win32",
      "includePath": ["${workspaceFolder}/**"],
      "cppStandard": "c++17",
      "intelliSenseMode": "windows-gcc-x64"
    }
  ],
  "version": 4
}
)"},
        {L".gitignore", kGitIgnore}};
    g_tpls.push_back(t);

    // 2b. VS Code · C++（空白，不带编译/调试预设）
    t.name = L"VS Code · C++ 空白";
    t.family = L"VS Code";
    t.desc = L"只有一个 main.cpp 和 .gitignore，不配 CMake、不配 tasks.json / launch.json，自己搭编译方式。";
    t.mainRel = L"main.cpp";
    t.files = {
        {L"main.cpp", LR"(#include <iostream>

int main()
{
    std::cout << "Hello, Qingxi Notepad template!\n";
    return 0;
}
)"},
        {L".gitignore", kGitIgnore}};
    g_tpls.push_back(t);

    // 3. VS Code · Python
    t.name = L"VS Code · Python";
    t.family = L"VS Code";
    t.desc = L"main.py + requirements.txt，F5 直接跑当前文件。";
    t.mainRel = L"main.py";
    t.files = {
        {L"main.py", LR"(def main():
    print("Hello, Qingxi Notepad template!")


if __name__ == "__main__":
    main()
)"},
        {L"requirements.txt", L"# 在这里写依赖，例如：\n# requests>=2.31\n"},
        {L".vscode/launch.json", LR"({
  "version": "0.2.0",
  "configurations": [
    {
      "name": "Python: current file",
      "type": "python",
      "request": "launch",
      "program": "${file}",
      "console": "integratedTerminal"
    }
  ]
}
)"},
        {L".gitignore", L"__pycache__/\n.venv/\nvenv/\n*.pyc\nbuild/\n.vs/\n"}};
    g_tpls.push_back(t);

    // 4. VS Code · 前端网页
    t.name = L"VS Code · 前端网页";
    t.family = L"VS Code";
    t.desc = L"index.html + style.css + app.js，双击 html 就能看效果。";
    t.mainRel = L"index.html";
    t.files = {
        {L"index.html", LR"(<!DOCTYPE html>
<html lang="zh-CN">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Project</title>
  <link rel="stylesheet" href="style.css">
</head>
<body>
  <h1>Hello, Qingxi Notepad template!</h1>
  <button id="btn">点我</button>
  <p id="msg"></p>
  <script src="app.js"></script>
</body>
</html>
)"},
        {L"style.css", LR"(* { box-sizing: border-box; }

body {
  margin: 0;
  min-height: 100vh;
  display: grid;
  place-items: center;
  gap: 12px;
  font-family: system-ui, "Segoe UI", sans-serif;
  background: #f5f6f8;
  color: #20242c;
}

h1 { font-size: 22px; font-weight: 600; }

button {
  padding: 8px 18px;
  border: 1px solid #c9ced8;
  border-radius: 8px;
  background: #fff;
  cursor: pointer;
}
button:hover { background: #eef1f6; }
)"},
        {L"app.js", LR"(const btn = document.getElementById("btn");
const msg = document.getElementById("msg");

btn.addEventListener("click", () => {
  msg.textContent = "按钮被点了 " + new Date().toLocaleTimeString();
});
)"},
        {L".gitignore", kGitIgnore}};
    g_tpls.push_back(t);

    // 5. VS Code · TypeScript (Node)
    t.name = L"VS Code · TypeScript (Node)";
    t.family = L"VS Code";
    t.desc = L"package.json + tsconfig，npm run build 出 dist/index.js。";
    t.mainRel = L"src/index.ts";
    t.files = {
        {L"package.json", LR"({
  "name": "app",
  "version": "0.1.0",
  "private": true,
  "scripts": {
    "build": "tsc",
    "start": "node dist/index.js"
  },
  "devDependencies": {
    "typescript": "^5.4.0",
    "@types/node": "^20.0.0"
  }
}
)"},
        {L"tsconfig.json", LR"({
  "compilerOptions": {
    "target": "ES2021",
    "module": "commonjs",
    "rootDir": "src",
    "outDir": "dist",
    "strict": true,
    "esModuleInterop": true,
    "skipLibCheck": true
  },
  "include": ["src"]
}
)"},
        {L"src/index.ts", LR"(function main(): void {
  console.log("Hello, Qingxi Notepad template!");
}

main();
)"},
        {L".gitignore", L"node_modules/\ndist/\nbuild/\n.vs/\n*.log\n"}};
    g_tpls.push_back(t);

    // 6. Visual Studio · C++ 控制台
    t.name = L"VS Studio · C++ 预设";
    t.family = L"Visual Studio";
    t.desc = L".sln + .vcxproj（x64 Debug/Release），VS 直接双击打开。";
    t.mainRel = L"main.cpp";
    t.files = {
        {L"App.sln", LR"(Microsoft Visual Studio Solution File, Format Version 12.00
# Visual Studio Version 17
VisualStudioVersion = 17.0.0.0
MinimumVisualStudioVersion = 10.0.40219.1
Project("{8BC9CEB8-8B4A-11D0-8D11-00A0C91BC942}") = "App", "App.vcxproj", "{8F2A0B7C-1111-4B2C-9D3E-1234567890AB}"
EndProject
Global
	GlobalSection(SolutionConfigurationPlatforms) = preSolution
		Debug|x64 = Debug|x64
		Release|x64 = Release|x64
	EndGlobalSection
	GlobalSection(ProjectConfigurationPlatforms) = postSolution
		{8F2A0B7C-1111-4B2C-9D3E-1234567890AB}.Debug|x64.ActiveCfg = Debug|x64
		{8F2A0B7C-1111-4B2C-9D3E-1234567890AB}.Debug|x64.Build.0 = Debug|x64
		{8F2A0B7C-1111-4B2C-9D3E-1234567890AB}.Release|x64.ActiveCfg = Release|x64
		{8F2A0B7C-1111-4B2C-9D3E-1234567890AB}.Release|x64.Build.0 = Release|x64
	EndGlobalSection
	GlobalSection(SolutionProperties) = preSolution
		HideSolutionNode = FALSE
	EndGlobalSection
EndGlobal
)"},
        {L"App.vcxproj", LR"(<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup Label="ProjectConfigurations">
    <ProjectConfiguration Include="Debug|x64">
      <Configuration>Debug</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
    <ProjectConfiguration Include="Release|x64">
      <Configuration>Release</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
  </ItemGroup>
  <PropertyGroup Label="Globals">
    <ProjectGuid>{8F2A0B7C-1111-4B2C-9D3E-1234567890AB}</ProjectGuid>
    <RootNamespace>App</RootNamespace>
    <WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.Default.props" />
  <PropertyGroup Label="Configuration">
    <ConfigurationType>Application</ConfigurationType>
    <PlatformToolset>v143</PlatformToolset>
    <UseDebugLibraries Condition="'$(Configuration)'=='Debug'">true</UseDebugLibraries>
    <UseDebugLibraries Condition="'$(Configuration)'=='Release'">false</UseDebugLibraries>
    <CharacterSet>Unicode</CharacterSet>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
  <ItemDefinitionGroup>
    <ClCompile>
      <LanguageStandard>stdcpp17</LanguageStandard>
      <WarningLevel>Level3</WarningLevel>
    </ClCompile>
    <Link>
      <SubSystem>Console</SubSystem>
    </Link>
  </ItemDefinitionGroup>
  <ItemGroup>
    <ClCompile Include="main.cpp" />
  </ItemGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
</Project>
)"},
        {L"main.cpp", LR"(#include <iostream>

int main()
{
    std::cout << "Hello, Qingxi Notepad template!\n";
    return 0;
}
)"},
        {L".gitignore", kGitIgnore}};
    g_tpls.push_back(t);

    // 6b. Visual Studio · C++（空白，不带 .sln / .vcxproj）
    t.name = L"VS Studio · C++ 空白";
    t.family = L"Visual Studio";
    t.desc = L"只有 main.cpp 和 .gitignore，不带 .sln / .vcxproj，需要自己在 VS 里新建空项目再把文件加进去。";
    t.mainRel = L"main.cpp";
    t.files = {
        {L"main.cpp", LR"(#include <iostream>

int main()
{
    std::cout << "Hello, Qingxi Notepad template!\n";
    return 0;
}
)"},
        {L".gitignore", kGitIgnore}};
    g_tpls.push_back(t);

    // 6c. Visual Studio 2026 · C++（新版 XML 解决方案 .slnx）
    t.name = L"VS 2026 · C++ (.slnx)";
    t.family = L"Visual Studio 2026";
    t.desc = L"新版 XML 解决方案 App.slnx + App.vcxproj（x64 Debug/Release），VS 2026 直接双击打开，也兼容 MSBuild。";
    t.mainRel = L"main.cpp";
    t.files = {
        {L"App.slnx", LR"(<Solution>
  <Configurations>
    <Platform Name="x64" />
  </Configurations>
  <Project Path="App.vcxproj" />
</Solution>
)"},
        {L"App.vcxproj", LR"(<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup Label="ProjectConfigurations">
    <ProjectConfiguration Include="Debug|x64">
      <Configuration>Debug</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
    <ProjectConfiguration Include="Release|x64">
      <Configuration>Release</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
  </ItemGroup>
  <PropertyGroup Label="Globals">
    <ProjectGuid>{9A3C1D2E-2222-4C3D-8E4F-234567890ABC}</ProjectGuid>
    <RootNamespace>App</RootNamespace>
    <WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.Default.props" />
  <PropertyGroup Label="Configuration">
    <ConfigurationType>Application</ConfigurationType>
    <PlatformToolset>v143</PlatformToolset>
    <UseDebugLibraries Condition="'$(Configuration)'=='Debug'">true</UseDebugLibraries>
    <UseDebugLibraries Condition="'$(Configuration)'=='Release'">false</UseDebugLibraries>
    <CharacterSet>Unicode</CharacterSet>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
  <ItemDefinitionGroup>
    <ClCompile>
      <LanguageStandard>stdcpp17</LanguageStandard>
      <WarningLevel>Level3</WarningLevel>
    </ClCompile>
    <Link>
      <SubSystem>Console</SubSystem>
    </Link>
  </ItemDefinitionGroup>
  <ItemGroup>
    <ClCompile Include="main.cpp" />
  </ItemGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
</Project>
)"},
        {L"main.cpp", LR"(#include <iostream>

int main()
{
    std::cout << "Hello, Qingxi Notepad template!\n";
    return 0;
}
)"},
        {L".gitignore", kGitIgnore}};
    g_tpls.push_back(t);

    // 7. CLion · CMake C++
    t.name = L"CLion · C++ (CMake)";
    t.family = L"CLion";
    t.desc = L"标准 CMake 工程，CLion 打开目录即识别。";
    t.mainRel = L"main.cpp";
    t.files = {
        {L"CMakeLists.txt", LR"(cmake_minimum_required(VERSION 3.16)
project(app CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(app main.cpp)
)"},
        {L"main.cpp", LR"(#include <iostream>

int main()
{
    std::cout << "Hello, Qingxi Notepad template!\n";
    return 0;
}
)"},
        {L".gitignore", kGitIgnore}};
    g_tpls.push_back(t);

    // 8. Qt Creator · Qt Widgets
    t.name = L"Qt Creator · Qt Widgets";
    t.family = L"Qt";
    t.desc = L".pro 工程 + 一个 QLabel 窗口，qmake + Qt Creator 直接打开。";
    t.mainRel = L"main.cpp";
    t.files = {
        {L"app.pro", LR"(QT += core gui widgets
CONFIG += c++17
TARGET = app
TEMPLATE = app
SOURCES += main.cpp
)"},
        {L"main.cpp", LR"(#include <QApplication>
#include <QLabel>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QLabel label("Hello, Qt!");
    label.resize(320, 120);
    label.setAlignment(Qt::AlignCenter);
    label.show();

    return app.exec();
}
)"},
        {L".gitignore", L"build*/\n*.pro.user\n*.autosave\n.vs/\n"}};
    g_tpls.push_back(t);

    // 9. IntelliJ · Java (Maven)
    t.name = L"IntelliJ IDEA · Java (Maven)";
    t.family = L"IntelliJ IDEA";
    t.desc = L"pom.xml + src/main/java，Maven 标准目录结构。";
    t.mainRel = L"src/main/java/com/example/App.java";
    t.files = {
        {L"pom.xml", LR"(<?xml version="1.0" encoding="UTF-8"?>
<project xmlns="http://maven.apache.org/POM/4.0.0"
         xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
         xsi:schemaLocation="http://maven.apache.org/POM/4.0.0 http://maven.apache.org/xsd/maven-4.0.0.xsd">
  <modelVersion>4.0.0</modelVersion>
  <groupId>com.example</groupId>
  <artifactId>app</artifactId>
  <version>0.1.0</version>
  <properties>
    <maven.compiler.source>17</maven.compiler.source>
    <maven.compiler.target>17</maven.compiler.target>
    <project.build.sourceEncoding>UTF-8</project.build.sourceEncoding>
  </properties>
</project>
)"},
        {L"src/main/java/com/example/App.java", LR"(package com.example;

public class App {
    public static void main(String[] args) {
        System.out.println("Hello, Qingxi Notepad template!");
    }
}
)"},
        {L".gitignore", L"target/\nbuild/\n*.class\n.idea/\n.vs/\n"}};
    g_tpls.push_back(t);

    // 10. IntelliJ · Java (Gradle)
    t.name = L"IntelliJ IDEA · Java (Gradle)";
    t.family = L"IntelliJ IDEA";
    t.desc = L"build.gradle（Groovy DSL）+ 标准 Java 目录。";
    t.mainRel = L"src/main/java/com/example/App.java";
    t.files = {
        {L"build.gradle", LR"(plugins {
    id 'java'
    id 'application'
}

group = 'com.example'
version = '0.1.0'

java {
    sourceCompatibility = JavaVersion.VERSION_17
    targetCompatibility = JavaVersion.VERSION_17
}

application {
    mainClass = 'com.example.App'
}
)"},
        {L"settings.gradle", L"rootProject.name = 'app'\n"},
        {L"src/main/java/com/example/App.java", LR"(package com.example;

public class App {
    public static void main(String[] args) {
        System.out.println("Hello, Qingxi Notepad template!");
    }
}
)"},
        {L".gitignore", L"build/\n.gradle/\n*.class\n.idea/\n.vs/\n"}};
    g_tpls.push_back(t);

    // 11. PyCharm · Python 包
    t.name = L"PyCharm · Python 包";
    t.family = L"PyCharm";
    t.desc = L"包结构（mypkg）+ 入口 main.py，可直接 python main.py 跑。";
    t.mainRel = L"main.py";
    t.files = {
        {L"main.py", LR"(from mypkg.core import greet


def main() -> None:
    print(greet("Qingxi Notepad"))


if __name__ == "__main__":
    main()
)"},
        {L"mypkg/__init__.py", L"from .core import greet\n"},
        {L"mypkg/core.py", LR"(def greet(name: str) -> str:
    return f"Hello, {name} template!"
)"},
        {L"requirements.txt", L"# 依赖写这里\n"},
        {L".gitignore", L"__pycache__/\n.venv/\n*.pyc\nbuild/\n.vs/\n"}};
    g_tpls.push_back(t);

    // 12. Rust · Cargo
    t.name = L"Cargo · Rust";
    t.family = L"Rust";
    t.desc = L"Cargo.toml + src/main.rs，cargo run 即可。";
    t.mainRel = L"src/main.rs";
    t.files = {
        {L"Cargo.toml", LR"([package]
name = "app"
version = "0.1.0"
edition = "2021"

[dependencies]
)"},
        {L"src/main.rs", LR"(fn main() {
    println!("Hello, Qingxi Notepad template!");
}
)"},
        {L".gitignore", L"target/\n.vs/\nCargo.lock\n"}};
    g_tpls.push_back(t);

    // 13. Go Module
    t.name = L"Go Module";
    t.family = L"Go";
    t.desc = L"go.mod + main.go，go run . 直接跑。";
    t.mainRel = L"main.go";
    t.files = {
        {L"go.mod", L"module app\n\ngo 1.21\n"},
        {L"main.go", LR"(package main

import "fmt"

func main() {
	fmt.Println("Hello, Qingxi Notepad template!")
}
)"},
        {L".gitignore", L"bin/\n*.exe\n.vs/\n"}};
    g_tpls.push_back(t);

    // 14. .NET 控制台
    t.name = L".NET · 控制台";
    t.family = L".NET";
    t.desc = L"App.csproj（net8.0）+ Program.cs，dotnet run 即可。";
    t.mainRel = L"Program.cs";
    t.files = {
        {L"App.csproj", LR"(<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net8.0</TargetFramework>
    <Nullable>enable</Nullable>
    <ImplicitUsings>enable</ImplicitUsings>
  </PropertyGroup>
</Project>
)"},
        {L"Program.cs", LR"(Console.WriteLine("Hello, Qingxi Notepad template!");
)"},
        {L".gitignore", L"bin/\nobj/\n.vs/\n"}};
    g_tpls.push_back(t);
}

/* ------------------------------------------------------------------ */
/*  写盘                                                               */
/* ------------------------------------------------------------------ */

std::string WideToUtf8(const std::wstring &w)
{
    if (w.empty())
        return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

bool EnsureDir(const std::wstring &dir)
{
    if (dir.empty())
        return true;
    if (GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES)
        return true;
    // 逐级创建
    std::wstring acc;
    size_t i = 0;
    if (dir.size() > 2 && dir[1] == L':')
    {
        acc = dir.substr(0, 2);
        i = 2;
    }
    while (i < dir.size())
    {
        if (dir[i] == L'\\' || dir[i] == L'/')
        {
            if (!acc.empty())
                CreateDirectoryW(acc.c_str(), nullptr);
            acc.push_back(L'\\');
        }
        else
        {
            acc.push_back(dir[i]);
        }
        ++i;
    }
    if (!acc.empty())
        CreateDirectoryW(acc.c_str(), nullptr);
    return GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool WriteTextFile(const std::wstring &path, const std::wstring &text)
{
    const std::string utf8 = WideToUtf8(text);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    bool ok = true;
    if (!utf8.empty())
    {
        DWORD wrote = 0;
        ok = WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &wrote, nullptr) != 0;
    }
    CloseHandle(h);
    return ok;
}

std::wstring Join(const std::wstring &a, const std::wstring &b)
{
    return a.empty() ? b : a + L"\\" + b;
}

/* ------------------------------------------------------------------ */
/*  对话框                                                             */
/* ------------------------------------------------------------------ */

const wchar_t *kClass = L"QingxiTemplateGallery";
const int kIdList = 3001;
const int kIdInfo = 3002;
const int kIdDir = 3003;
const int kIdBrowse = 3004;
const int kIdCreate = 3005;

HWND g_dlg = nullptr;
int g_sel = 0;
std::wstring g_targetDir;
std::wstring g_createdDir;   // 生成成功后的工程目录（模态循环结束后用来打开工程）
std::wstring g_createdMain;  // 生成成功后的主文件

struct Created
{
    bool ok = false;
    std::wstring err;
    std::wstring mainPath;
};

std::wstring BuildInfo(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(g_tpls.size()))
        return std::wstring();
    const Template &t = g_tpls[static_cast<size_t>(idx)];
    std::wstring s = t.desc;
    // 只读 EDIT 控件只认 \r\n，单独 \n 不会换行（会直接粘成一行）。
    s += L"\r\n\r\n适用：" + std::wstring(t.family) + L"\r\n\r\n生成的文件：\r\n";
    for (const TplFile &f : t.files)
        s += L"    " + std::wstring(f.rel) + L"\r\n";
    s += L"\r\n生成后会自动切到工程模式，并打开 " + std::wstring(t.mainRel);
    return s;
}

Created Generate(int idx, const std::wstring &dir)
{
    Created r;
    if (idx < 0 || idx >= static_cast<int>(g_tpls.size()))
    {
        r.err = L"模板编号无效。";
        return r;
    }
    if (!EnsureDir(dir))
    {
        r.err = L"无法创建目标文件夹。";
        return r;
    }
    const Template &t = g_tpls[static_cast<size_t>(idx)];
    int count = 0;
    for (const TplFile &f : t.files)
    {
        std::wstring rel = f.rel;
        for (wchar_t &c : rel)
            if (c == L'/')
                c = L'\\';
        // 拆出目录部分
        const size_t slash = rel.find_last_of(L'\\');
        std::wstring sub = (slash == std::wstring::npos) ? std::wstring() : rel.substr(0, slash);
        std::wstring name = (slash == std::wstring::npos) ? rel : rel.substr(slash + 1);
        if (!sub.empty() && !EnsureDir(Join(dir, sub)))
        {
            r.err = L"无法创建目录：" + sub;
            return r;
        }
        const std::wstring full = Join(dir, rel);
        if (!WriteTextFile(full, std::wstring(f.body)))
        {
            r.err = L"写入失败：" + full;
            return r;
        }
        if (rel == std::wstring(t.mainRel))
            r.mainPath = full;
        ++count;
    }
    if (r.mainPath.empty())
        r.mainPath = Join(dir, t.mainRel);
    r.ok = count > 0;
    return r;
}

void RefreshInfo(HWND dlg)
{
    SetDlgItemTextW(dlg, kIdInfo, BuildInfo(g_sel).c_str());
}

void Browse(HWND dlg)
{
    BROWSEINFOW bi = {};
    bi.hwndOwner = dlg;
    bi.lpszTitle = L"选择模板要生成到哪个文件夹";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX | BIF_USENEWUI;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl)
        return;
    wchar_t path[MAX_PATH] = {};
    const bool ok = SHGetPathFromIDListW(pidl, path);
    CoTaskMemFree(pidl);
    if (ok && path[0])
        SetDlgItemTextW(dlg, kIdDir, path);
}

LRESULT CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        HFONT f = UiFont();
        HWND list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                    WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                    12, 12, 316, 380, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdList)),
                                    GetModuleHandleW(nullptr), nullptr);
        ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        LVCOLUMNW col = {};
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.cx = 190;
        col.pszText = const_cast<LPWSTR>(L"模板");
        ListView_InsertColumn(list, 0, &col);
        col.cx = 124;
        col.pszText = const_cast<LPWSTR>(L"适用");
        ListView_InsertColumn(list, 1, &col);
        SendMessageW(list, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);

        for (size_t i = 0; i < g_tpls.size(); ++i)
        {
            LVITEMW it = {};
            it.mask = LVIF_TEXT;
            it.iItem = static_cast<int>(i);
            it.pszText = const_cast<LPWSTR>(g_tpls[i].name);
            const int row = ListView_InsertItem(list, &it);
            ListView_SetItemText(list, row, 1, const_cast<LPWSTR>(g_tpls[i].family));
        }
        ListView_SetItemState(list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);

        HWND info = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                    WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
                                    340, 12, 428, 380, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdInfo)),
                                    nullptr, nullptr);
        SendMessageW(info, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);

        HWND lbl = CreateWindowExW(0, L"STATIC", L"目标文件夹：", WS_CHILD | WS_VISIBLE,
                                   12, 404, 80, 22, hwnd, nullptr, nullptr, nullptr);
        HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 94, 402, 486, 24, hwnd,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdDir)), nullptr, nullptr);
        HWND brow = CreateWindowExW(0, L"BUTTON", L"浏览…", WS_CHILD | WS_VISIBLE,
                                    586, 401, 70, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdBrowse)), nullptr, nullptr);
        HWND createBtn = CreateWindowExW(0, L"BUTTON", L"创建", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                         662, 401, 84, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCreate)), nullptr, nullptr);
        HWND cancelBtn = CreateWindowExW(0, L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE,
                                         662, 433, 84, 26, hwnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
        for (HWND h : {lbl, edit, brow, createBtn, cancelBtn})
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);

        if (!g_targetDir.empty())
            SetWindowTextW(edit, g_targetDir.c_str());
        g_sel = 0;
        RefreshInfo(hwnd);
        SetFocus(list);
        return 0;
    }
    case WM_COMMAND:
    {
        const int id = LOWORD(wParam);
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == kIdBrowse)
        {
            Browse(hwnd);
            return 0;
        }
        if (id == kIdCreate)
        {
            wchar_t buf[MAX_PATH] = {};
            GetDlgItemTextW(hwnd, kIdDir, buf, MAX_PATH - 1);
            const std::wstring dir = buf;
            if (dir.empty())
            {
                MessageBoxW(hwnd, L"请先填写目标文件夹。", L"新建项目", MB_ICONINFORMATION);
                return 0;
            }
            int idx = ListView_GetNextItem(GetDlgItem(hwnd, kIdList), -1, LVNI_SELECTED);
            if (idx < 0)
                idx = g_sel;
            const Template &t = g_tpls[static_cast<size_t>(idx)];
            if (GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES)
            {
                wchar_t q[512] = {};
                _snwprintf_s(q, _countof(q), _TRUNCATE, L"目标文件夹里可能已有文件，继续会覆盖同名文件。\n\n%s",
                             t.name);
                if (MessageBoxW(hwnd, q, L"新建项目", MB_YESNO | MB_ICONWARNING) != IDYES)
                    return 0;
            }
            const Created c = Generate(idx, dir);
            if (!c.ok)
            {
                MessageBoxW(hwnd, c.err.c_str(), L"新建项目失败", MB_ICONERROR);
                return 0;
            }
            g_targetDir = dir;
            g_createdDir = dir;
            g_createdMain = c.mainPath;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_NOTIFY:
    {
        LPNMHDR hdr = reinterpret_cast<LPNMHDR>(lParam);
        if (hdr && hdr->idFrom == kIdList && hdr->code == LVN_ITEMCHANGED)
        {
            const int sel = ListView_GetNextItem(GetDlgItem(hwnd, kIdList), -1, LVNI_SELECTED);
            if (sel >= 0)
            {
                g_sel = sel;
                RefreshInfo(hwnd);
            }
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

void ShowTemplateGallery(HWND owner)
{
    EnsureTemplates();

    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DlgProc;
    wc.hInstance = inst;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    g_targetDir.clear();
    g_createdDir.clear();
    g_createdMain.clear();
    {
        // 已经打开着工程就默认生成在工程里，否则留空由用户选
        std::wstring saved;
        if (StorageGetString(L"Software\\LegacyNotepad", L"ProjectRoot", &saved))
            g_targetDir = saved;
    }

    RECT ro = {};
    GetWindowRect(owner, &ro);
    const int w = 780;
    const int h = 520;
    const int x = ro.left + (static_cast<int>(ro.right - ro.left) - w) / 2;
    const int y = ro.top + (static_cast<int>(ro.bottom - ro.top) - h) / 2;

    EnableWindow(owner, FALSE);
    g_dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kClass, L"新建项目 · 模板",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                            x, y, w, h, owner, nullptr, inst, nullptr);
    if (!g_dlg)
    {
        EnableWindow(owner, TRUE);
        return;
    }
    ShowWindow(g_dlg, SW_SHOW);

    MSG msg;
    while (IsWindow(g_dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        if (!IsDialogMessageW(g_dlg, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    g_dlg = nullptr;
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);

    // 生成成功：把目标目录切成工程，并打开模板的主文件
    if (!g_createdDir.empty())
    {
        const std::wstring dir = g_createdDir;
        const std::wstring main = g_createdMain;
        g_createdDir.clear();
        g_createdMain.clear();
        ProjectOpenPath(dir);
        if (!main.empty())
            LoadFile(main);
    }
}
