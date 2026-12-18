# 晴溪notepad · Qingxi Notepad 4.6.0.202612_a

轻量、原生的 Windows 文本 / 代码编辑器，用 C++17 + Win32 API 手写，**界面全部自绘**，不依赖 RichEdit / Qt / .NET，单文件 exe 无第三方运行时。

A lightweight native Windows text & code editor written in C++17 with the Win32 API — fully self-drawn UI, no RichEdit, no Qt, no .NET, one exe and no third-party runtime.

---

## 下载

| 渠道 | 地址 |
| --- | --- |
| 官方下载中心 | <https://ttqx.cc.cd/d/> → 「晴溪notepad文本编辑器 / 4.6.0.202612_a」 |
| 安装版直链 | <https://ttqx.cc.cd/d/get/%E6%99%B4%E6%BA%AAnotepad%E6%96%87%E6%9C%AC%E7%BC%96%E8%BE%91%E5%99%A8/4.6.0.202612_a/qingxinotepad_install.exe> |
| 绿色版直链 | <https://ttqx.cc.cd/d/get/%E6%99%B4%E6%BA%AAnotepad%E6%96%87%E6%9C%AC%E7%BC%96%E8%BE%91%E5%99%A8/4.6.0.202612_a/qingxinotepad-portable-4.6.0.202612_a.zip> |
| 源码 | 本仓库（`main` 分支） |

- **安装版**：单个 `qingxinotepad_install.exe`，安装时可选要注册的文件关联扩展名。默认装到 `%LOCALAPPDATA%\qingxinotepad`，**所有用户配置都在安装目录的 `data\settings.ini`**（更新安装不覆盖 `data`、卸载也保留 `data`）。
- **绿色版**：`qingxinotepad-portable-4.6.0.202612_a.zip` 解压后直接运行 `qingxinotepad.exe`，配置同样写在 exe 同目录的 `data\settings.ini`，不往系统里写任何东西。

**各平台构建（每个大版本的第一版出全平台，其余版本只出 Windows x64）**

| 目标 | 文件 | 说明 |
| --- | --- | --- |
| Windows x64 | `qingxinotepad_install.exe` / `qingxinotepad-portable-4.6.0.202612_a.zip` | MSVC 2026，静态 CRT，Win7+，官方主推 |
| Windows x86 | `qingxinotepad-portable-4.3.0.202612_a-win32-x86.zip` | MSVC 2026 32 位，老机器 |
| Windows x64（MinGW） | `qingxinotepad-portable-4.3.0.202612_a-mingw-x64.zip` | GCC 静态构建，不依赖 VC++ 运行库 |
| Windows on ARM64 | `qingxinotepad-portable-4.3.0.202612_a-arm64.zip` | llvm-mingw clang 交叉编译，Windows on ARM |

绿色包里的 `qingxinotepad.portable` 标记文件让程序走便携模式（配置与数据都留在 exe 旁边）。

## 功能

**两种使用形态（模式菜单）**
- **记事本模式**：打开就是纯粹的文本记事本——文件、编辑、格式、查看、语言、帮助，没有编译/工程/控制台/插件等编程入口，左侧工程面板收起，适合随手写东西。
- **开发者模式**：项目管理（文件树、解决方案、构建配置）、编译/生成、命令行控制台、编译环境、插件全部可用。
- 菜单栏「模式」随时切换，选择写入 `data\settings.ini`，**下次启动自动恢复上次关闭时的模式**；切到记事本模式不会关掉已打开的工程，切回开发者模式文件树原样还在。

**编辑与排版**
- 自绘编辑器控件：按单词软换行、折行块行号居中 + GDI 中括号、列选/行选中、光标逐字素移动。
- 软换行分词规则：**空格之外，任何标点、运算符、符号都能断开单词**；连续字母数字串算一个词，行尾放不下整体下移；**超过 15 个字符的串不再算单词**（URL、压缩代码），行尾允许硬断。
- **中日韩按「一字即一词」处理**：汉字、假名、韩文、全角形式在行尾逐字断开，不再整段搬家。
- 中文 / 阿拉伯文等宽字符按 2 列布局，混合排版与 RTL 菜单可用。
- 按 `Down` 在折行块内直接跳到**下一逻辑行**（折行行属于同一行，不再逐视觉行爬）。
- 自动换行是可选开关，在**格式 → 自动换行**（`Alt+W`）里勾选，状态记在 `data\settings.ini`（`[LegacyNotepad]` 段）。
- **符号键盘（`Ctrl+U`）**：内置 Unicode 全表约 3.9 万个可见符号（首次运行自动拉取官方表），10×5 网格、每格 30×30，按**编号或名称**搜索，悬停看全名，单击插入。

**代码能力**
- 语法高亮：C/C++、Python、JavaScript、HTML/CSS 等，含括号配对标记。
- **自动括号配对**：`()` `[]` `{}` `<>` 成对补全，收尾括号可直接跳过；**单双引号同样按括号处理**——打 `"` 自动补 `"`，再打同一个引号就跳过而不是重复插入，反斜杠后不配对。
- **结构体补全**：光标行（含 Allman 风格另起一行的 `{`、带继承列表的 `class Foo : public Bar`）出现 `struct / class / enum / union` 时打 `{`，补成 `{};`，光标停在两花括号之间；回车自动拆成三行，**分号留在右大括号后**。函数体、`if/for` 块等普通花括号保持原样，不加分号，`namespace {}` 也不加分号。
- **代码检查开关**：`编译 → 代码检查`（勾选即开启），关掉后不再把未知函数 / 缺 `#include` 的标红，也不弹提示；状态同样记在 `data\settings.ini`。
- **语法的强制补全**：代码语言里打完关键字再敲空格，自动带出结构骨架并定位光标——`if` / `for` / `while` / `switch` / `catch` → `() {}` 三行骨架（光标在圆括号内），`do` / `try` / `namespace`（`using namespace` 这种 using 指令不展开）→ `{}` 骨架（光标在花括号内），`public` / `private` / `protected`（**只在类体内生效**）与 `default`（**只在 switch 内生效**）→ 补成 `xxx:` 并按包围它的花括号对齐缩进。`template<` 的尖括号也成对补全。
- 自动补全：按已输入前缀过滤符号与库函数，带类型前缀；光标前没有正在输入的词时不弹窗，`Ctrl+Space` 可手动呼出。
- 代码检查：未定义函数标红行 + 弹窗提示缺头文件；`#include "本地头文件"` 会并入符号集。
- 多语言编译：选语言直接编译，编译在独立线程跑，错误/警告进自绘报错窗口（黄底警告、红底错误、可滚动），支持忽略检查强制编译。
- 库窗口：内置库目录，可搜索并下载 C++ 库与 Python 包。

**命令行（控制台，`Ctrl+反引号`）**
- **独立菜单**：菜单栏单独一列「控制台 → 命令行窗口 / 设置… / 清空输出 / 关闭命令行窗口」，不再塞在「查看」菜单末尾；菜单文案跟随界面语言。
- **设置对话框**：行数（3-60）、列数（20-300）、字号（10-32 像素）、是否启用 ANSI 彩色输出，改完立即按新网格重排窗口并写入注册表；关掉彩色后新输出只用主题默认色，已有的彩色行也按单色显示。
- 自绘命令行窗口，工作目录跟随当前文件；执行 `cmd.exe /C` 并把 stdout/stderr 画进字符网格。
- **交互式标准输入**：进程运行中输入行回车，内容作为 stdin 送进进程，`readline` / `scanf` / `input()` 这类程序可以直接对话；`Ctrl+C` 杀掉整棵进程树（作业对象），`stop` 同理。
- **输出查找**：`Ctrl+F` 进入查找行，`Enter` / `F3` 跳到下一个命中、`Shift+Enter` 上一个；所有命中行淡黄底，当前命中深黄底并自动滚动到可视区。
- **字符级选中**：拖选按字符精确选择、双击选整行、`Ctrl+A` 全选；右键「复制选中 / 复制全部输出 / 导出输出…」，导出为 UTF-8。
- **右侧滚动条**：显示当前位置，可拖动滑块、点击空白翻页；滚轮与 `PgUp/PgDn` 同步，滚动后自动脱离「跟随末尾」。
- **ANSI 颜色**：16 色 + 256 色调色板（`38;5;n`）与真彩色近似（`38;2;r;g;b`）；支持 `\r` 覆盖（进度条）、`\x1b[K` 清行、`\x1b[2J` 清屏、`\x1b[1A` 回退一行。
- **内置命令**：`cls` / `pwd` / `cd` / `open`（资源管理器）/ `history [n]` / `size <行> <列>` / `font <字号>` / `stop` / `save [文件]` / `help` / `exit`。
- 输入行点击即可定位光标，`Tab` 补全路径（重复按轮换候选），`Ctrl+滚轮` 缩放字号，窗口网格尺寸与字号写入注册表；控制台文案跟随界面语言（中文界面中文，其余英文）。

**界面**
- 多标签：顶部标签栏显示文件名（超长省略）+ 未保存状态。
- 深色模式：标题栏、菜单栏、**所有菜单项（含子菜单父项、分隔线、三角箭头、弹出菜单底色）全部自绘**，不残留系统白条。
- 15 种界面语言，运行时可切换：英语、日语、简体中文、俄语、西班牙语、繁体中文、韩语、法语、德语、葡萄牙语、阿拉伯语、印地语、意大利语、荷兰语、土耳其语。
- 背景图：可设图片背景，平铺 / 拉伸 / 适应 / 填充 / 锚点 + 透明度。
- 其他：缩放、状态栏（行列 / 编码 / 行尾 / 缩放 / 语法）、窗口置顶、自定义图标（`.ico` / `.exe` / `.dll` / `.icl` / `.mun`）。

**文件**
- 编码：UTF-8、UTF-8 带 BOM、UTF-16 LE/BE、ANSI；行尾 CRLF / LF / CR。
- 查找 / 替换 / 跳转，区分大小写与方向；最近文件列表；打印与页面设置。

**工程（文件夹）模式**
- `工程 → 打开文件夹…` 后左侧出现文件树：双击打开、右键新建/重命名/删除/刷新、`F2`/`Delete`/`F5` 快捷键，删除进回收站可撤销。
- `工程内查找…` 跨文件全文搜索，结果按文件 / 行 / 内容三列列出，双击跳到对应行；勾选「按文件分组」可按文件折叠成组；`全部替换` 保持每个文件原来的编码与行尾。
- **顶部一键构建条**：工程模式左侧面板最上面一条 ——  `Debug / Release` 下拉 + `x64 / x86` 下拉 + **▶ 构建产物** 大按钮，点一下就按选中的配置和平台编译，输出直接进命令行窗口（工作目录是工程根）。构建命令仍然按工程自身的定义来（CMake 用 CMakeLists，MSBuild 用 `.sln` / `.slnx`），C++ 标准等由工程文件决定。
- **编译器跟着「编译环境」走**：CMake 工程会把「编译环境」里给 C++ 配的编译器（绝对路径的 `g++` / `clang++`）自动塞进 `-DCMAKE_CXX_COMPILER=`；VS 工程找不到 MSVC 时会先问一句，同意就打开「编译环境」自动检测/配置 MSVC（本机装过 Visual Studio 会直接认出来，下载的编译器也放在程序旁的 `cp` 目录里，会一并搜索）。
- 工程根与面板宽度写入 `data\settings.ini`（`ProjectRoot` / `PanelWidth`）；为保持「打开软件就是纯文本模式」，启动不再自动恢复上次工程，需要时从 `文件 → 打开项目…` 重新打开。

**项目模板库（新建工程向导）**
- `工程 → 新建项目（模板）…`（`Ctrl+Alt+N`）打开模板库：左边 16 个模板，右边是说明、适用 IDE 与将要生成的文件清单，底部填目标文件夹（默认上次的工程根，可 `浏览…`）。
- 覆盖主流编辑器：VS Code（C++/CMake、**C++ 空白**、Python、前端网页、TypeScript/Node）、Visual Studio（C++ 控制台 `.sln` + `.vcxproj`、**C++ 空白**）、CLion（CMake）、Qt Creator（Qt Widgets `.pro`）、IntelliJ IDEA（Maven / Gradle）、PyCharm（Python 包）、Cargo（Rust）、Go Module、.NET 控制台，外加一个空白工程。
- 每个模板都带 `.gitignore`，C/C++ 带 `.vscode/tasks.json` + `launch.json` + `c_cpp_properties.json`，生成的代码能直接编译跑起来。
- 模板是**程序内置**的纯文本，不联网；点 `创建` 后逐级建目录、写 UTF-8 文件，自动切到工程模式并把主文件打开（如 `src/main.cpp`）。
- 目标文件夹已存在会先问一句「继续会覆盖同名文件」，确认后按文件覆盖，不会删除原有内容。

**插件（4.1.0 起，4.4.0 扩成四类接口）**
- 程序目录 `plugins\` 下的 `*.dll` 启动时自动加载，导出 `QNP_PluginInit()` 即可；注册的菜单项挂在菜单栏最后的「插件」下，菜单底部显示已加载数量。
- 基础 API：`QNP_AddMenuItem`（加命令）、`QNP_AddEventHook`（打开 / 保存 / 内容变化 / 切换标签）、`QNP_AddHighlight`（某语言某单词换色）、`QNP_InsertText`、`QNP_GetSelection`、`QNP_CurrentFile`、`QNP_Log`。
- 语言扩展：`QNP_RegisterLanguage` 注册新语言（扩展名 / 关键字 / 注释 / 字符串规则），打开对应文件即用新语言高亮。
- 文件操作扩展：`QNP_AddFileHandler` 按扩展名接管读取（字节→文本）与保存（文本→字节），可做自定义编码或加密格式。
- UI 套件：`QNP_UiPanel` + 横排 / 竖排 / 网格布局，配合 `QNP_UiButton/Label/Edit/Check/Combo/List`，底色字体自动跟随主题。
- 子窗口：`QNP_CreateChildWindow` + `QNP_SubclassChildWindow`，插件自建工具窗口，面板自动铺满，控件事件回到插件。
- 所有回调都有 SEH 隔离：插件崩了只弹一次提示，主程序继续跑。示例插件源码在 `plugins\sample\`（同时演示四类扩展），说明见 `plugins\README.md`。

## 构建

依赖：Windows 10/11 x64、CMake ≥ 3.16、C++17 编译器（MSVC 2022/2026 或 MinGW-w64）。

```powershell
# 配置（MSVC）
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
# 或 MinGW
cmake -S . -B build -G "MinGW Makefiles"

# 编译 Release
cmake --build build --config Release
```

产物：`build/Release/qingxinotepad.exe`。MSVC 下按 `/W4 /WX` 编译，当前为 0 warning。

> 编译前请先关掉正在运行的 `qingxinotepad.exe`，否则链接器无法覆盖同名文件。

## 打包（安装包 + 绿色包）

```powershell
pwsh -File build_and_pack.ps1              # 默认版本 1.4.0
pwsh -File build_and_pack.ps1 -Version 1.4.0
pwsh -File build_and_pack.ps1 -SkipBuild   # 只重新打包，不重编译
```

输出到 `dist/`：

- `qingxinotepad_install.exe` —— 单文件安装包（安装器 stub + 内嵌 zip），由安装包构建器 CLI 生成，全程无 GUI 点击。
- `qingxinotepad-portable-<version>.zip` —— 绿色包，配置跟着 exe 走。

### 配置与数据（data 文件夹）

不管安装版还是绿色版，**所有用户状态都放在 exe 旁边的 `data` 文件夹**，不再写注册表：

```
<exe 所在目录>\
├─ qingxinotepad.exe
└─ data\
   ├─ settings.ini      # 全部设置（UTF-16 INI，[LegacyNotepad] 段）
   ├─ cp\               # 「编译环境」下载的编译器
   ├─ libs\             # 库窗口下载的库
   └─ ...               # 符号表缓存等
```

- 安装版默认装到 `%LOCALAPPDATA%\qingxinotepad`（普通用户可写，不需要管理员就能保存设置）；安装包在 `setting.txt` 里带了 `keepDirs=data`（**更新安装不覆盖 data 里已有文件**）与 `keepData=data`（**卸载/重装不删 data**），所以升级、卸载重装都不会丢配置。
- 绿色版不需要任何标记文件，行为相同；放一个空的 `qingxinotepad.portable`（或 `portable.txt`）仍会被识别为便携模式。
- 从旧版本升级：第一次启动时会把 `HKCU\Software\LegacyNotepad` 里的旧设置一次性导入 `data\settings.ini`，之后只读写 INI。
## 跨平台

### Windows 构建矩阵

| 目标 | 编译器 | 命令 | 产物 |
| --- | --- | --- | --- |
| Windows x64（官方） | MSVC 19.x（VS 2026 生成器） | `cmake --build build --config Release` | `build\Release\qingxinotepad.exe`，静态 CRT，Win7+ |
| Windows x86 | MSVC 2026 `-A Win32` | `build_matrix.ps1 -Only msvc-x86` | `qingxinotepad-portable-4.3.0.202612_a-win32-x86.zip` |
| Windows x64（MinGW） | GCC 16（`F:\MinGW`） | `build_matrix.ps1 -Only mingw-x64` | `qingxinotepad-portable-4.3.0.202612_a-mingw-x64.zip` |
| Windows ARM64 | llvm-mingw clang（`F:\Qt\Tools\llvm-mingw2217_64`） | `build_matrix.ps1 -Only arm64` | `qingxinotepad-portable-4.3.0.202612_a-arm64.zip` |
> 编译前请先关掉正在运行的 `qingxinotepad.exe`，否则链接器无法覆盖同名文件。

一条命令可同时产出四个 Windows 构建：

```powershell
pwsh -File build_matrix.ps1 -Only msvc-x86
pwsh -File build_matrix.ps1 -Only mingw-x64
pwsh -File build_matrix.ps1 -Only arm64
```

### Windows 兼容性

- `src/notepad.manifest` 内嵌为 RT_MANIFEST：声明 Win7/8/8.1/10/11 `supportedOS`、`longPathAware`、`asInvoker`、Common-Controls v6；MSVC 侧以 `/MANIFEST:NO` 关闭链接器自动清单，避免 CVT1100 资源重复。
- `src/notepad.rc` 内嵌 `VERSIONINFO`（4.4.0.0）：资源管理器属性页可见 `Qingxi Notepad` 与版本号。
- DPI：`main.cpp` 运行时调用 `SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)`（Win10 1703+，旧系统自动回退），因此清单里不声明 `dpiAware`，避免冲突。
- x86（32 位）用 MSVC `-A Win32`，ARM64 用 `F:\Qt\Tools\llvm-mingw2217_64` 的 clang 交叉编译（连同 `.rc` 资源一起编）；`F:\MinGW` 只有 x86_64 一套，只出 64 位 MinGW 包。

### Linux（Wine 承载，已发布）

主程序是纯 Win32 自绘应用，Linux 上通过 **Wine** 运行；启动器、安装脚本与桌面项都是原生 Linux 文件，包在 Windows 上就能构建（`packaging\linux\pack_linux.ps1`）。

每个架构出两种包（内容相同，只有启动器不同）：

| 包 | 启动器 | 体积 |
| --- | --- | --- |
| `qingxinotepad-linux-<arch>-1.4.6.tar.gz` | POSIX shell（任何有 `/bin/sh` 的系统都能跑） | ~396–519 KB |
| `qingxinotepad-linux-<arch>-1.4.6-musl.tar.gz` | 静态 ELF（zig 交叉编译，无 glibc/`/bin/sh` 依赖） | ~423–540 KB |

`<arch>` 取 `x86_64` / `arm64` / `i686`，包内主程序分别是 MinGW-x64、原生 ARM64（clang 交叉）、MSVC x86 的 Windows 可执行文件：

```
qingxinotepad-linux-<arch>-1.4.6[-musl].tar.gz
├── qingxi-notepad              # 启动器（shell 或静态 ELF）
├── qingxinotepad.exe           # 对应架构的主程序（Wine 加载）
├── qingxi-notepad.desktop      # 桌面项（MimeType=text/plain）
├── install.sh                  # ./install.sh（系统）或 ./install.sh --user（~/.local）
├── LICENSE / README.md
```

| 需求 | 说明 |
| --- | --- |
| Wine | **7.0 或更新**（6.0.3 下主程序会 page fault，见下方实测）；`apt install wine64` / `pacman -S wine` / `dnf install wine`，也可 `QINGXI_WINE=/path/to/wine` 指定 |
| WINEPREFIX | 依次尝试 `$XDG_DATA_HOME/qingxi-notepad/wine`、`~/.local/share/qingxi-notepad/wine`、`~/.qingxi-notepad/wine`，取第一个可写的（某些系统 `~/.local/share` 属 root） |
| 首次运行 | 自动 `wineboot --init`（约 30 秒），不污染默认 prefix |
| 免弹窗 | 启动器已设 `WINEDLLOVERRIDES=mscoree,mshtml=`，不需要 Mono/Gecko |
| ARM64 | 用原生 ARM64 exe，在 ARM64 Linux 的 Wine 上直接加载，不经 x86 转译 |

**云主机实测（Ubuntu 22.04，x86_64，Wine 6.0.3，Xvfb 虚拟显示）**

启动器侧全部通过：解包与权限位正确（`qingxi-notepad`、`install.sh` 为 755）；`sh -n` 通过；缺 exe → `找不到 qingxinotepad.exe`（退出码 1）；缺 Wine → 安装指引（退出码 127）；有 Wine 时逐级创建 prefix 到 `~/.qingxi-notepad/wine` 并生成 `system.reg`/`user.reg`/`drive_c`/`dosdevices`，随后转入 Wine。

**主程序在 Wine 6.0.3 下会崩溃，这是当前已知限制**：主程序启动后稳定复现 `wine: Unhandled page fault on read access to 00006C6C64746EFF`，加 `-portable`、`/console`、`--help`、`explorer /desktop=` 虚拟桌面都一样，崩溃地址完全一致（稳定复现，非随机）。已做对照：
- 同一 Wine 下 `notepad`、`winver`、`winecfg` 都能正常起（超时保持常驻），说明 Wine 环境本身可用，问题在我们程序侧。
- **MSVC x64 与 MinGW x64 两个版本崩溃地址完全相同**，所以与编译器无关，是代码路径撞上 Wine 6 缺失的功能（或本程序在旧 Wine 上的真实缺陷）。

因此**建议使用 Wine 7.0 及以上**（`apt install wine64` 默认源版本通常已 ≥ 7；Ubuntu 22.04 自带的是 6.0.3，需从 winehq 源装新版）。本仓库尚无在 Wine ≥ 7 下的图形界面验证记录，README 如实保留该结论；如果 Wine 新版同样崩溃，那就是程序缺陷，需要按 Wine 报的地址反查启动路径里的 API。

交叉编译能力（本机实测）：`clang --target=x86_64-linux-gnu -c` 能出 `elf64-x86-64` 目标文件，但链接缺 Linux sysroot（`Scrt1.o`、`crti.o`、`libc`）；改用 **zig 0.14.1**（`zig cc --target=<arch>-linux-musl -static`）可完整链接出 x86_64 / aarch64 / i386 的静态 ELF，已在 `F:\zig\zig.exe`，是 `-Flavor musl` 的依赖。真要出**原生 Linux 版**（不用 Wine），前置条件仍未变：把 `HWND/GDI/WM_*` 抽成 platform 层并写 X11 后端。

## 目录结构

```
src/
  core/        # 类型、全局句柄、设置存储（storage）
  lang/        # 15 种界面语言表 + 语言运行时（lang.cpp）
  modules/
    codeeditor  # 自绘编辑器控件：布局、软换行、绘制、命中测试、补全
    syntax      # 语法定义、扩展名检测、分词与高亮着色
    symbols     # 符号表与代码检查（未定义函数、头文件提示）
    compiler    # 多语言编译调度（独立线程）
    compilewindow  # 自绘报错/警告窗口
    tabs        # 标签栏
    menu / menu_skin  # 菜单构建与全项自绘（含子菜单、分隔线）
    theme       # 浅/深色主题与菜单刷新
    background  # GDI+ 背景图/透明度/位置
    dialog      # 查找、替换、字体、透明度等对话框
    consolewindow  # 自绘命令行窗口（终端：实时输出、交互输入、查找、滚动条）
    settings / file / ui / commands / editor
    libwindow / libcatalog / libsource / netlib  # 库窗口与下载
    presets     # 预置库函数/关键字表
    textfit     # 按实测文字宽度排布控件（高 DPI 安全）
    symbolpad   # Ctrl+U 符号键盘（Unicode 全表网格 + 编号/名称搜索）
project     # 工程模式：左侧文件树 + 跨文件查找/替换
    plugin      # 插件宿主：plugins 目录扫描、菜单/事件/高亮 API、崩溃隔离
  data/         # unicode_symbols.txt：内嵌的紧凑符号表（编号<TAB>名称）
plugins/        # 插件说明与示例工程（sample）
  main.cpp      # 窗口类、消息循环、模块装配
  notepad.rc    # 菜单、加速键、图标
CMakeLists.txt
build_and_pack.ps1
```

## 版本历史

### 4.13.0.202612_a
- **Markdown 预览器支持数学公式**：行内 `$...$`、独占一段的 `$$...$$`（可跨行）都会排版成真正的公式，支持分式 `\frac{}{}`、根号 `\sqrt{}`、上下标 `^` `_`、希腊字母与常用数学符号（`\alpha`、`\pi`、`\infty`、`\sum`、`\int`、`\times`、`\le` 等）、`\text{}`/`\mathrm{}`/`\mathbf{}` 与 `\sin`/`\log`/`\lim` 等函数名。
- 公式用 GDI 自绘：分数线、根号横线、上下标缩放与偏移都按字体度量计算，深色/浅色主题颜色跟随正文。

### 4.12.0.202612_a
- **插件启用 / 停用 / 卸载**：菜单「插件 → 插件管理」按插件列出子菜单，每个插件可「启用」「停用」「卸载（删除文件）」；菜单标题用 ●/○ 显示当前是否在运行。停用的插件会记进 `data\settings.ini` 的 `[Plugins] Disabled`，下次启动不再加载；卸载会先卸下 DLL 再删文件（文件被占用时改为重启后删除）。另外新增「打开插件文件夹」。
- 停用/卸载会同时摘掉该插件注册的菜单项、事件钩子、高亮规则和文件处理器；插件自建的窗口不会被自动关闭。

### 4.11.0.202612_a
- **Markdown 预览器**：菜单「视图 → Markdown Preview」（或 `Ctrl+Shift+M`）打开右侧只读预览面板，编辑器里的 Markdown 实时排版成标题、列表、引用、代码块、表格、链接；链接可点击（http/https/mailto 用默认浏览器打开），右键可刷新或关闭。预览与二进制分屏互斥，分屏打开时预览自动隐藏。
- 预览面板跟随标签切换自动换内容，切换深色/浅色主题时配色同步。

### 4.10.0.202612_a
- **新增 10 个内置插件**（安装包和绿色版都自带 `plugins\` 文件夹，菜单栏「插件」里直接可用）：时间戳、大小写与命名、行处理、JSON 工具、Base64、转义工具、正则替换、文本统计、待办清单、Markdown 表格。每个插件也能单独下载使用，说明见 `plugins\pack\README.md`。
- **插件 API 扩展**：新增 `QNP_GetEditorTextLen`、`QNP_GetEditorText`、`QNP_SetEditorText`，插件终于能整篇读取和改写文档，不再局限于选区。

### 4.9.0.202612_a
- **选中同文高亮**：选中一段文字后，当前可视区域里所有相同的文本都会铺浅蓝底，取消选择即恢复。
- **括号配对高亮**：光标紧贴在 `(` `[` `{` 或 `)` `]` `}` 的左边或右边时，这个括号和它配对的那个括号显示浅红底；按嵌套深度配对，找不到配对就不高亮。
- **快速打字首字即显**：补全候选表不再每敲一个字符就重建整篇（改为停手 60ms 后再算），并且每输入一个字符就立刻把这一笔刷到屏幕上，不再出现“打完一串字才一起显示”。

### 4.8.1.202612_a
- **大文件打开提速**：先取文件大小，4 MB 以上改成内存映射 + 多线程并行拷贝，线程数按大小在 1~8 之间取（约 8 MB 一条线程），最大 128 MB 的上限不变。
- **大文件编辑降卡**：超过 4 MB 的文档不再做全文语义扫描（符号表 / 代码检查）和补全候选重建，语法高亮仍按可视行处理；普通大小的文件行为不变。
- 打开文件时文本改用移动语义进标签，少一次整篇字符串拷贝。

### 4.8.0.202612_a
- **分屏视图搬到主窗口内部**：二进制文件（或模式菜单打开三栏的普通文件）直接在编辑区里以分屏方式打开，不再弹独立子窗口；主菜单的文件、视图、模式照常可用。
- **分屏数量可调**：1~4 栏，默认 4 栏，选择结果记进设置；少了栏位，各栏自动变宽。
- **每栏可单独选显示/编辑模式**：0x 十六进制、0b 二进制、UTF-8、UTF-8 BOM、ASCII、UTF-16LE、UTF-16BE、ANSI。改任意一栏都换算回字节并同步刷新其余栏。
- **顶部工具条**：文件名、分屏数、保存、关闭；Ctrl+S 也走这套保存，四种去向（写原文件 / 导出 .0x / 导出 .0b / 导出并写原文件）。
- 关掉分屏或打开普通文本文件时自动恢复原来的编辑区；有改动时关闭会先提示。

### 4.7.0.202612_a
- 三栏视图扩成**四栏**：字符串 / ASCII / Unicode / 原文（UTF-8 解释），窗口默认加宽到 1280 便于四栏并排。
- **ASCII 与 Unicode 现在可编辑**：改动任意一栏，都会换算回字节并同步刷新其余三栏（字符串栏跟着变十六进制/0-1 串，原文栏跟着变 UTF-8 文本）；光标停留在你正在编辑的那一栏，不跳。
- 保存统一取内存里的最新字节，四种保存去向不变；超过 256 KB 的仍然全部只读，按原字节保存。

### 4.6.0.202612_a
- **二进制文件识别（按内容，不看后缀）**：打开文件时统计不可见字符（控制符、DEL、C1 控制区）占比，超过 20% 就判定为二进制；带 UTF-16 BOM 的文件仍按文本处理。判定为二进制后会弹窗询问：「是」十六进制字符串、「否」二进制字符串（0/1）、「取消」不打开。
- **二进制三栏视图**：独立窗口，分「字符串 / ASCII / Unicode」三栏。字符串栏可编辑（十六进制或 0/1），改动后 ASCII 与 Unicode 两栏实时刷新；超过 256 KB 只预览不编辑，保存时按原始字节处理，避免截断误存。
- **保存方式四选一**：写入原文件 / 导出 `.0x` / 导出 `.0b` / 导出并写入原文件（导出文件名在原文件名后接扩展名）。
- **模式菜单新增「Binary Three-Pane View」**：打开后普通文本文件也按三栏视图打开（字符串栏显示文本，ASCII 与 Unicode 按字节解释），关闭即恢复原来的编辑方式；开关记在 `data\settings.ini`。
- 版本号按规则顺延（新增功能，小版本 +1）。

### 4.5.0.202612_a
- **开发库自动接入工程**：工程面板顶部构建条新增「开发库」按钮，打开库列表；库下载并自动构建成功后，会把成品直接接进当前打开的工程，不用再手动抄路径。
  - CMake 工程：生成 `qingxi_libs.cmake`（自动收集 `bin\bin_lib\*\include` 与 `lib\*.lib/*.a`），并在 `CMakeLists.txt` 的 `project()` 之后补一行 `include(...)`。
  - MSBuild 工程（`.sln` / `.slnx` / `.vcxproj`）：在工程根生成 `Directory.Build.props`，自动写入附加包含目录、库目录和依赖库。
  - 库窗口底部新增「配置到工程」按钮，已有成品可以随时重新接入；没有打开工程时会明确提示。
  - 工程类型自动识别，重复配置只覆盖生成的文件，不动用户自己的工程内容（CMakeLists 只补一次 include）。
- 版本号按规则顺延（新增功能，小版本 +1），本轮只出 Windows x64 安装包与绿色包。

### 4.4.0.202612_a
- **记事本 / 开发者双模式**：新增一级菜单「模式」，可在「记事本模式」和「开发者模式」之间切换。
  - 记事本模式：只留文件、编辑、格式、查看、语言、帮助这些日常项，编译/控制台/工程/生成/环境/插件菜单与「打开项目/关闭项目/新建项目」入口全部收起，快捷键同样失效，左侧工程面板隐藏，符合随手记东西的用法。
  - 开发者模式：原有的编程工具全部回来（编译、控制台、工程文件树、解决方案生成、编译环境、插件菜单）。
  - 模式写在 `data\settings.ini` 的 `[LegacyNotepad]` 段（`DeveloperMode`），下次启动沿用上次关闭时的模式；切换时工程不会被清掉，回到开发者模式后文件树原样回来。
  - 记事本模式下切换界面语言不会再按固定菜单下标去改菜单（改为重新从资源搭一份菜单再隐藏编程项），不会出现菜单错位。
  - 隐藏编程菜单改为按「子菜单第一项的命令 id」识别，重复应用也不会把「模式」菜单一起删掉。
- **插件菜单命令 id 冲突修复**：插件菜单项以前从 40000 起编号，第 2 项正好等于「文件 → 新建」的 40001，装了插件后 Ctrl+N 会执行插件命令；现在基址改为 41000，与主程序 40xxx 命令完全分开。
- **菜单重载后插件子菜单失效修复**：切换模式/语言会整份重建菜单并销毁旧的，插件子菜单句柄随之失效；重建前先校验句柄有效，避免菜单错乱。
- 版本号按规则顺延（新增功能，小版本 +1），本轮只出 Windows x64 安装包与绿色包。

### 4.3.1.202612_a
- **插件 UI 套件修 bug**：面板状态（布局/内边距/列数）以前会随窗口销毁泄漏，现在在 `WM_NCDESTROY` 释放；主题切换时面板与控件不会立即重画，新增 `PlugUiRefresh()` 由 `ApplyTheme()` 调用，面板底色/文字色/列表底色同步刷新。
- **网格布局重写**：以前每个控件按自己的原始高度算行数，行高互相不一致；改为先统计总数与最大高度，统一 `ceil(n/cols)` 行、等高单元格。
- **控件命令误转发修复**：面板直接挂在主窗口上时，插件控件的 id 会被主窗口当菜单命令处理；现在只转发给确实挂了插件窗口过程的父窗口。
- **按钮/文字在深色下消失修复**：自绘按钮改为显式选入控件字体并恢复；顺带把普通按钮改成自绘（跟随主题），浅/深色都不再出现白块。
- **示例插件**：子窗口关闭时清空面板句柄，重新打开不再残留失效 HWND。
- 版本号按规则顺延（分版本 +1），本轮只出 Windows x64 安装包与绿色包。

### 4.3.0.202612_a（里程碑）
- **插件 API 体系化（四类扩展）**：
  - 语言扩展 `QNP_RegisterLanguage`：插件注册新语言（id、显示名、扩展名、关键字/类型/字面量表、行注释、块注释、字符串开关），打开对应扩展名文件即刻使用该语言的分词与高亮，扩展名冲突时插件优先。
  - 文件操作扩展 `QNP_AddFileHandler`：按扩展名接管读取（原始字节 → 文本）与保存（文本 → 写盘），自定义编码/加密/压缩格式可直接内嵌进编辑器。
  - UI 套件 `QNP_UiPanel` / `QNP_UiSetLayout` / `QNP_UiButton` / `QNP_UiLabel` / `QNP_UiEdit` / `QNP_UiCheck` / `QNP_UiCombo` / `QNP_UiList`：自绘面板 + 横排/竖排/网格三种布局，底色字体跟随主题与主界面，控件增删自动重排。
  - 子窗口 `QNP_CreateChildWindow` / `QNP_SubclassChildWindow`：插件自建浮动工具窗口并挂自己的窗口过程，面板自动铺满客户区，控件命令回到插件。
  - `QNP_ApiVersion` 升到 3，`QNP_HostVersion` 返回 4.3.0；示例插件同步演示四类扩展（`.todo` 语言、`.qd` 倒序文本读写、面板 + 子窗口），说明见 `plugins\README.md`。
- **语言表补全**：14 种译文补齐「编译环境」菜单项，MinGW 构建警告从 14 条降到 0。
- **全平台出包**：Windows x64 / x86 / MinGW x64 / ARM64 四包 + x64 安装包。

### 4.2.0.202612_a（里程碑）
- **插件系统（4.1.0）**：程序目录 `plugins\` 下的 DLL 启动时自动扫描加载，导出 `QNP_PluginInit` 即可；宿主提供 `QNP_AddMenuItem`（「插件」菜单加命令）、`QNP_AddEventHook`（打开 / 保存 / 内容变化 / 切换标签）、`QNP_AddHighlight`（按语言 + 单词自定义颜色）、`QNP_InsertText`、`QNP_CurrentFile`、`QNP_Log`。菜单回调用 SEH 隔离，插件崩溃不带走主程序；示例插件在 `plugins\sample\`，编译说明见 `plugins\README.md`。
- **全平台出包**：本大版本首版同时给出 Windows x64 / x86 / MinGW x64 / ARM64 四个绿色包与 x64 安装包。
- **工程模式第二轮打磨（4.0.0）**：工程面板宽度可拖拽（右侧 5px 分割条，180–760 像素，松手记进 `data\settings.ini` 的 `PanelWidth`）；文件树按 `git status --porcelain` 打 Git 状态点（新增绿、修改橙、删除红、未跟踪灰）；全局查找支持「按文件分组」折叠。
### 3.5.1.202612_a
- **修 INI 单行限制导致的多行设置被截断**：`settings.ini` 里的值现在做转义（`\` → `\\`、换行 → `\n`）再写入、读回时还原成 CRLF；工程属性（`ProjProps_*`）、外部工具命令这类多行文本不会再只剩第一行。
- **修「导入 / 导出设置」还在操作注册表**：改为直接复制 `data\settings.ini`，默认文件名从 `data` + `settings.reg` 的错拼接改成 `data\settings_export.ini`。
- **只读位置兜底**：程序所在目录写不进 `data` 时（例如装在 Program Files 的旧安装），自动改用 `%LOCALAPPDATA%\LegacyNotepad` 存放，设置不会静默丢失。
### 3.5.0.202612_a
- **用户配置全部搬到 `data` 文件夹**：设置从注册表 `HKCU\Software\LegacyNotepad` 迁到 exe 同目录 `data\settings.ini`（UTF-16 INI），库、编译器、符号表缓存也统一在 `data` 下；旧注册表值在首次启动时自动导入一次，升级不丢配置。
- **安装包按新构建器配置**：`defaultDir=%LOCALAPPDATA%\qingxinotepad`（普通用户可写，无需管理员即可保存设置）、`keepDirs=data`（更新安装不覆盖 data 里已有的文件）、`keepData=data`（卸载/重装保留 data）、`backupOld=1`（覆盖安装前先备份旧目录）。
- **打包脚本改用新版构建器**：优先 `E:\codes\installer\t2\Builder.exe`（2026-12-13 版，支持 31 项自定义设置），再退回旧路径。
### 3.4.0.202612_a
- **工程面板新增 Git 工具条**：构建条下面一条两行共 8 个按钮 —— 补充文件 / 初始化 / 状态 / 日志 / 提交 / 推送 / 拉取 / 绑定账号，面板就在编辑器左边，每个工程都有一条。
- **一键补充项目文件**：CMakeLists.txt 里是显式列文件（`add_executable(...)` / `add_library(...)`）时，递归扫描 `src/include` 之类的源码目录，把漏掉的 `.cpp/.c/.h/.hpp` 按相对路径插到右括号前（右括号仍单独成行、自动去重、反斜杠统一成 `/`）；已经用 `file(GLOB ... CONFIGURE_DEPENDS)` 自动收集的工程直接提示不用改。
- **Git 全流程**：自动找 `git.exe`（注册表 GitPath → MinGit → Program Files Git → VS 内置 git → PATH），初始化仓库、看 `status --porcelain -b`、看最近 10 条 `log --oneline`、`add -A` + 提交、`push -u origin HEAD`、`pull --ff-only`；输出都在自绘窗口里给出，不是黑框一闪。
- **绑定账号**：依次填 user.name、user.email、仓库地址（默认取 `remote get-url origin`）、访问令牌，写进仓库的 local config 并设置 origin remote，令牌拼成 `https://x-access-token:<token>@host/...` 形式，下次推送不用再输密码。
### 3.3.0.202612_a
- **新建项目属性向导**：模板库点「创建」不再直接写文件，而是弹出「新建项目 · 项目属性」窗口，4 页、每页 3 项，全部带预填值，可「上一步 / 下一步」翻页，最后一页按钮变成「创建」。
- 第 1 页：项目名称、目标文件夹、主文件（模板默认，只读）。
- 第 2 页：语言（C++ / C）、标准（C++17 / C++20 / C++23）、项目类型（随模板 / 仅空文件夹）。
- 第 3 页：作者、版本（默认 0.1.0）、许可证（MIT / Apache-2.0 / 不指定）。
- 第 4 页：构建配置（Debug / Release）、目标平台（x64 / x86）、创建后是否立即打开工程。
- **属性会真正落到文件里**：项目名替换 CMake 的 `project()` 与 `add_executable()` 目标、`tasks.json` 的 `-std=`、`.vcxproj` 的 `LanguageStandard`；标准按选择写入 `CMAKE_CXX_STANDARD`；README 按向导信息重写（模板：名称 / 作者 / 版本 / 许可证 / 标准 / 构建配置）；模板本身没有 README 时也会补一份。选「仅空文件夹」则只生成 README 与 `.gitignore`。
### 3.2.0.202612_a
- **解决方案管理器**：工程面板改成 VS 式三级层级 —— 解决方案根（`.slnx` / `.sln` / CMake / `.vcxproj` 自动识别，CMake 取 `project()` 里的名字）、项目节点、真实文件夹树；根节点标题带类型后缀（如 `Demo (CMake)`、`App (.slnx)`）。
- **文件夹可展开**：目录节点声明 `TVIF_CHILDREN`，树里出现展开箭头，双击 / 回车 / 右方向键都能展开并懒加载子项；双击改用 `NM_DBLCLK` 的 `itemNew.hItem`，不再因为选择滞后而点不动。
- **默认展开一层**：打开工程后自动展开解决方案根与项目节点，直接看到文件，不用先点一遍。
- **名称回退**：没有 `project()` 名时依次取 `.slnx` / `.sln` / `.vcxproj` 文件名主干，再退回目录名。
### 3.1.0.202612_a
- **编辑 → 高级整组（对齐 VS 2026）**：设置文档 / 选定内容格式、删除水平空白、空格↔制表符、行上移/下移、对行排序、联行、增加/减少缩进、切换块注释、扩展到行/词/包含块、收缩选区、查看空白、自动换行、上/下一个子字。
- **多光标**：`Alt+单击` 落下额外光标，输入 / 退格 / Delete 会同时作用在所有光标上，`Esc` 或菜单「多个光标：清除」收回；额外光标画成橙色竖线。
- **大纲显示（`Ctrl+Alt+O`）**：列出当前文件的类 / 结构 / 命名空间 / 枚举 / 函数与所在行，双击直接跳过去；`下一个方法 / 上一个方法` 按定义行跳转。
- **新增「生成」菜单**：生成解决方案 `F7`、重新生成 `Ctrl+Alt+F7`、清理、编译 `Ctrl+F7`、编译并运行、代码分析、批生成（Debug/Release × x64/x86 依次跑）、配置管理器（改构建条上的配置/平台）、完整程序数据库 / Build Insights 说明入口。
- **新增「环境」菜单**：代码片段管理器（`Ctrl+K,Ctrl+B`，双击插入 for/if/class 等骨架）、创建 GUID、命令行、外部工具（工程目录里执行任意命令）、主题（浅色/深色）、编辑器外观（空白 / 换行 / 字体）、导入导出设置（reg 文件）、选项（深色 / 自动换行 / 显示空白 / 代码检查）、Spy++、ILDasm，以及与文本编辑无关的 VS 项的统一说明入口。
- **工程右键补齐**：从项目中排除（目录整棵跳过，按工程路径存设置）、显示所有文件（隐藏/系统文件开关）、设为启动项目；工程菜单加 属性 `Alt+F7`、代码清理（格式化 + 去尾空白）、重定目标（`.vcxproj` 旧工具集统一改 `v143`）、导出模板（复制到数据目录 templates）、管理 NuGet 包。
- 顶层菜单现在是 **文件 / 编辑 / 格式 / 查看 / 语言 / 帮助 / 编译 / 控制台 / 工程 / 生成 / 环境**，中文菜单覆盖到新增项。
### 3.0.0.202612_a
- **书签体系（里程碑）**：`Ctrl+F2` 切换书签、`F2` 下一个、`Shift+F2` 上一个、`Ctrl+Shift+F2` 清除本文件书签，`编辑 → 书签` 里另有「清除所有书签」；gutter 左侧用蓝色小方块标出书签行，按文件路径存进设置（便携版写 ini），重开仍在。
- **编辑菜单补齐 VS 2026 那几项**：注释 / 取消注释（按当前语言的行注释符，`Ctrl+/`）、转为大写、转为小写。
- **工程「添加…」一组**：`工程 → 添加类…`（生成 `类名.h` + `类名.cpp` 并直接打开，有 `src/` 就放进 `src/`）、`添加新项…`（按扩展名出骨架：cpp/py/html/js/md 等，`Ctrl+Shift+A`）、`添加现有项…`（工程外的文件确认后复制进工程并打开）；文件树右键同样有「添加类… / 添加新项…」。
- 顺带把 `todo.md` 里后续计划的版本号整体挪到 4 系（本次里程碑占用 3.0.0）。

### 2.5.0.202612_a
- **新增工程模式顶部「一键构建产物」条**：左侧面板最上面一排 —— `Debug / Release`、`x64 / x86` 两个下拉加一个 **▶ 构建产物** 大按钮；换下拉会同步改写属性里的配置/平台并重算命令，点按钮直接出产物，输出进命令行窗口（cwd = 工程根）。`工程 → 构建项目`（`Ctrl+Shift+B`）走同一条通路。
- **编译器按「编译环境」里配的那套来**：CMake 工程自动带上 `-DCMAKE_CXX_COMPILER=<配置里的 g++/clang++ 绝对路径>`（`cl.exe` 不注入，交给 VS 环境）；VS 工程（`.sln` / `.slnx` / `.vcxproj`）找不到 MSVC / MSBuild 时弹提示，同意即打开「编译环境」自动检测并配置 MSVC。MSBuild 的查找顺带覆盖编译器下载目录 `cp\**\MSBuild.exe`，以及从 cl.exe 反推的 VS 安装根。
- **平台参数规范化**：界面选 `x86`，传给 MSBuild 时自动写成 `Win32`；CMake 的 Visual Studio 生成器会加 `-A Win32` / `-A x64`。

### 2.4.0.202612_a
- **新增模板 `VS 2026 · C++ (.slnx)`**：模板库里终于能直接生成 VS 2026 的新版 XML 解决方案 —— 产出 `App.slnx` + `App.vcxproj`（x64 Debug/Release，`v143` 工具集，本机 MSBuild 18 实测可编）+ `main.cpp` + `.gitignore`，建完自动进工程模式，属性小窗识别为 `slnx · App.slnx · 目标 App`。
- **新增 `文件 → 关闭项目`**：只把工程关掉（清文件树、收起属性小窗），编辑区里的文件保持打开；关闭前若还有未保存的改动，统一弹一次「有 N 个文件尚未保存。是否保存这些更改再关闭项目？」，选取消就什么都不做。没开工程时该菜单项置灰；`工程 → 关闭文件夹` 也走同一个保存提示。

### 2.3.1.202612_a
- **修**：普通打开软件（没有工程）时，左下角那块工程属性小窗会跟着出现；现在整块只在工程模式里显示，进程退出后重开也不再自动恢复上次的工程，要文件树就自己选「打开项目」。
- **新增**：`文件` 菜单加了 `打开项目…`（直接选 `*.sln` / `*.slnx` / `CMakeLists.txt` / `*.vcxproj`，自动把该文件所在目录当工程根打开）和 `新建项目（模板）…`（与「工程」菜单里的模板库同一个对话框，`Ctrl+Alt+N`）。

### 2.3.0.202612_a
- **工程构建系统（里程碑级）**：文件树下面新增一块工程属性小窗 —— 顶部下拉框可选 `自动检测` / `CMake` / `MSBuild .sln` / `MSBuild .slnx`（VS 2026 的新版 XML 解决方案），下面是一段可直接编辑的 `键=值` 属性文本。
- **自动识别三类工程**：根目录有 `CMakeLists.txt` 判为 CMake（顺带解析 `add_executable` / `add_library` 拿到可用目标），有 `*.sln` 判为经典解决方案（解析 `SolutionConfigurationPlatforms` 拿到 `Debug|x64` 这类配置对与工程名），有 `*.slnx` 判为新版 XML 解决方案（解析 `<Project Path>` 与 `<Platform>`），只有 `*.vcxproj` 时按单工程 MSBuild 处理。
- **参数自动回填**：类型、解决方案/工程文件、源目录、构建目录、配置、平台、目标、生成器、附加参数、构建命令、清理命令全部预填；检测到的可用目标与可用配置写在文本末尾的注释里，方便直接改。
- **一键编译 / 清理**：`工程 → 构建项目`（`Ctrl+Shift+B`）、`工程 → 清理项目`、`工程 → 重新检测工程属性`；构建输出实时打进命令行窗口，工作目录自动切成工程根。CMake 走 `cmake -S/-B` + `cmake --build`，`.sln`/`.slnx` 走 MSBuild（先 `vswhere` 问安装位置，再扫常见目录，VS 装在 D 盘也能找到）。
- 属性按工程根路径分别记在 `data\settings.ini`（`ProjProps_<hash>`），不往工程目录里写文件；重新打开同一个工程自动恢复上次改过的命令。
- 工程面板宽度 240 → 320，树占上面、属性占下方约 2/5，中间一条分隔线；深浅色主题都跟着变。

### 2.2.0.202612_a
- **C++ 模板拆成两组**：VS Code 与 Visual Studio 各再拆出一个「空白」版 —— 只有 `main.cpp` + `.gitignore`，不带 CMake、不带 tasks.json / launch.json、不带 `.sln` / `.vcxproj`，适合自己决定怎么编译；原来的 CMake 版和 `.sln` 版保留为「开箱即跑」的预设版。
- 模板总数 14 → 16，列表顺序上空白版紧跟在对应的预设版后面，说明面板会写清「带不带编译配置」。
### 2.1.0.202612_a
- **项目模板库（里程碑级小版本）**：`工程 → 新建项目（模板）…`（`Ctrl+Alt+N`）一次生成 14 种主流工程骨架，覆盖 VS Code / Visual Studio / CLion / Qt Creator / IntelliJ IDEA(Maven·Gradle) / PyCharm / Cargo / Go / .NET，另有空白工程。
- 模板全部内置在 exe 里（纯文本，不联网、不拖安装包体积），点 `创建` 后逐级建目录、写 UTF-8 文件，成功后自动切工程模式并打开主文件。
- 对话框左侧列表（模板 / 适用两列）+ 右侧只读说明（描述、适用 IDE、文件清单），底部目标文件夹可手填也可 `浏览…` 选目录；目标已存在时先确认覆盖。
- 顺手修了两处：**软换行下表头行号错位**——窗口宽度变过以后折行表还是旧的，续行被当成下一逻辑行、行号整段错一格，现在绘制前先刷新折行表；**模板说明面板不换行**——只读 EDIT 只认 `\r\n`，原来用 `\n` 会整段粘成一行。

### 2.0.0.202612_b
- **工程 / 文件夹模式（里程碑）**：`工程 → 打开文件夹…`（`Ctrl+Shift+O`）选一个目录，主窗口左侧出现 **240px 文件树**，编辑器自动右移让位；树是**懒加载**（展开目录才枚举子项），上万文件的工程打开也不卡。双击文件直接在编辑器里打开（走和拖放、文件关联同一条 `LoadFile` 通路，编码/行尾/语法高亮全都照常）。打开过的工程根记在 `Software\LegacyNotepad\ProjectRoot`，下次启动自动恢复；`关闭文件夹` 收起面板、编辑器回满宽。
- **文件树上的工程级操作**：右键菜单或键盘 —— `新建文件`/`新建文件夹`（自定义输入框，同名会拦）、`重命名`（`F2`）、`删除`（`Delete`，走系统回收站可撤销）、`刷新`（`F5`）、`在资源管理器中显示`。图标取系统小图标，深色模式下树用 `DarkMode_Explorer` 主题。
- **跨文件全局查找 / 替换**：`工程 → 工程内查找…`（`Ctrl+Shift+F`）打开模态窗口，递归扫描工程内文本文件（跳过 `.git`、`node_modules`、`build`、`out`、回收站目录，跳过二进制扩展名与含 NUL 的文件，单文件上限 8 MB），按 **文件 / 行 / 内容** 三列列出命中（最多 1 万条，虚拟列表按需取行），支持区分大小写。双击或回车**跳转到对应文件的那一行并定位光标**。`全部替换` 会逐文件按**原有编码与行尾**写回（UTF-8/BOM、UTF-16、ANSI、CRLF/LF 都保持原样）。
- 版本号规则自本版起改为 **`大版本号.小版本号.分版本号.年月_序号`**（序号按 a~z 排）；本版是里程碑功能，所以大版本号 1→2。

### 1.7.0
- **新增 `Ctrl+U` 符号键盘**：弹出一个小面板，把 Unicode 全表约 3.9 万个可见符号按 **10 列 × 5 行、每格 30×30** 排成网格，格子内上半画字形、下半画 4 位十六进制编号，多出来的竖着滚。搜索框支持**编号或名称**：`2192`、`U+2192`、`0x2192` 直接按编号命中，`ARROW`、`HEART` 按名称子串命中；空查询列出 0020 起的全部。悬停或方向键移动时，状态栏和气泡显示完整名称（如 `U+2192   RIGHTWARDS ARROW`）。单击插入到光标处，回车插入、Esc 关闭，方向键 / PageUp / PageDown 移动并自动滚动。
- **字形逐字符回退**：`Segoe UI Symbol` → `Microsoft YaHei UI` → `Segoe UI Emoji` 依次找，代理对（emoji）也支持。因为 GDI 拿不到彩色 emoji 的字形索引，判断能否显示改为「实画一遍再扫像素」，所以 emoji 以单色图形呈现而不是空白；三套字体都画不出来的才显示灰色 `?`，不假装有。
- **符号表不随安装包分发，首次运行时自动拉取**：程序启动时检查数据目录（安装版 `%LOCALAPPDATA%\LegacyNotepad\unicode_symbols.txt`，绿色版 `exe 旁 data\`），没有就后台线程拉 `https://www.unicode.org/Public/UCD/latest/ucd/UnicodeData.txt`，解析成紧凑表存进缓存，下次直接读本地、不再联网；有缓存则完全不联网。冷启动时按 `Ctrl+U` 会先显示「正在从 unicode.org 拉取…」，拉完自动填充。这样安装包只有 1.3 MB，比内嵌表小了 1.2 MB。
- **「编译设置」菜单项终于接线了**：`编译 → 编译设置…`（40094）以前是死代码，点了没反应；现在打开「编译器命令设置」，可以逐语言查看/修改编译命令行、`恢复默认`、`确定` 写回。对话框尺寸改成**按实测字体高度反推**（含非客户区），高 DPI 下底部按钮和占位符提示不再被切掉。

### 1.6.9
- **关程序时如果还有下载/构建任务在跑，不再一声不响把任务干掉**：弹「有下载任务未完成请选择操作：」，三个按钮——**取消关闭**（什么都不做，继续用）、**直接关闭**（进程立即退出，没下完的文件留在原处，下次重拉）、**后台继续直到结束**（窗口藏起来，任务照跑，全部结束后程序自己退出；退出前如果还有没保存的文档，会照常弹保存提示）。
- 计数口径就是「开发库下载」里的任务：解析地址 → 下载 → 解压 → cmake 构建，从点下「下载」到出结果算一个，一个库算一个，同时拉多个就按个数累计。
- 判断时机在按关闭按钮的那一刻（`Alt+F4`、右上角 × 都算），任务已经跑完则照旧直接关闭，不会多问一句。

### 1.6.8
- **开发库记住上次拉取的东西，打开先给你看，不再是空白一片**：每次下载/构建完写一条记录（库名、版本、时间、结果），关掉再开「开发库下载」时，列表最上面立刻就是这些记录，第二行写着「上次拉取 · 12-07 20:15 · json-3.12.0」/「仅解压」之类。网络列表回来后再并到完整列表里，同名的不会重复占两行。
- 记录按语言分开存：`数据目录\pulls_cpp.txt`、`pulls_py.txt`，每行一条、UTF-8，最多保留 40 条。
- 记录里的条目可以直接选中再点「下载」重拉；状态栏提示「上次拉取记录 N 条，正在刷新完整列表…」。

### 1.6.7
- **C++ 库下完自动构建，头文件和 `.lib` / `.a` 装到 `bin\bin_lib\`**：解压后如果目录里有 `CMakeLists.txt`，自动用 cmake 配置 → 编译 → 安装到 `<程序目录>\bin\bin_lib\<库名-版本>\{include,lib,bin}`，装完直接把这个目录整个拷进开发工程即可。纯头文件库（没有 `.c/.cpp`）不构建，直接把头文件收到 `include\`。程序目录（比如 Program Files）写不动时自动退到数据目录下的同名结构。
- cmake 自动在 PATH、`Program Files\CMake`、`%LOCALAPPDATA%\Programs\CMake`、「编译环境」下载的目录里找，找不到会明说。
- 构建日志落在 `数据目录\build\<库名-版本>.log`；失败时状态栏给出退出码和日志尾部，源码仍保留在 `libs\cpp\<库名-版本>\` 里，可以手动处理。
- 同一库重复下载会先清空旧的解压目录和成品目录，不会新旧文件混在一起。

### 1.6.6
- **开发库下载完自动解压、压缩包自动删除**：以前点「下载」只是把 `tar.gz` / `zip` 丢进 `libs\cpp`（或 `libs\py`），既不解压也不告诉你解到哪，等于下了个寂寞。现在下载完立刻用系统 `tar.exe` 解开到 `libs\<cpp|py>\<库名-版本>\`，包里只套了一层顶层目录（GitHub 的 `<repo>-<tag>/`）会自动提到第一层，`include` / `src` 就在目录下；解压成功后删掉压缩包。
- 支持 `zip` / `tar.gz` / `tgz` / `tar.xz` / `txz` / `tar.bz2` / `tar`；`.7z` 之类的格式会明确提示解不了并保留原包。
- 同一库重复下载会先清空旧的解压目录再解，不会新旧文件混在一起。
- Python 的 `.whl` 不解压（解开也没用），状态栏提示「`pip install` 后才能真正 import」。

### 1.6.5
- **修「运行并打开」报 `'C:\Program' 不是内部或外部命令`**：命令行窗口内部是用 `cmd.exe /C` 起进程的，而 cmd 在命令以引号开头时会把首尾引号剥掉，`"C:\Program Files\…\python.exe" "1.py"` 送到 cmd 手里就只剩 `C:\Program`，于是必然报错。现在只要命令以引号开头，就用 `cmd.exe /S /C ""…""` 的形式包一层，cmd 剥掉外层后原样保留带空格的路径。装到 `C:\Program Files\…` 下的编译器、路径里带空格的项目都能正常跑。
- 1.6.4 的五项（编译环境选包内 exe / 指定编译器 / 解释型语言运行并打开 / 选区输入替换 / 拖动移动文字）同在此版。

### 1.6.4
- **「编译环境」可以挑包里的具体 exe**：下载完成的编译器目录里往往有几十个可执行文件（`python.exe` / `pythonw.exe`、`clang.exe` / `clang++.exe`、`gcc.exe` / `g++.exe` …），自动探测只会挑第一个。新增「选包内 exe…」，打开的就是该包目录，自己点哪个就用哪个。
- **新增「指定编译器…」**：手输或浏览任意位置的编译器（自己装的 MSYS2、绿色版、网络路径都行），可以带额外参数，确认后立刻写成该语言的编译命令。
- **「编译并运行」对解释型语言改为「运行并打开」**：Python / JavaScript / TypeScript / PHP / Lua / Ruby / Perl / Julia / Dart / Shell / PowerShell 这类没有编译产物的语言，菜单项变成「运行并打开」，按 F8 直接打开命令行窗口把解释器命令跑起来，输出实时刷在窗口里，不再等「编译」走完再弹结果框。
- **选中文字后输入直接替换**：以前选中一段再敲 `(`、`[`、`{`、引号会把整段包进括号里，现在和普通字符一样，用输入的字替换掉选中的内容。
- **选中文字可以直接拖动改位置**：按住选区拖到别处松手，文字就挪到那里（拖动中显示一个不占字符位的竖虚线插入标记，光标变成移动样式）；拖回选区内或原处等于没动。

### 1.6.3
- **修「开发库」里条目能列出来、下载却 404**：vcpkg 端口的下载地址不再靠猜。旧逻辑把 portfile 里的 `${…}` 一律替换成裸版本号，`curl` 这种用 `string(REPLACE "." "_" curl_version "curl-${VERSION}")` 拼 tag 的端口就会拼成 `refs/tags/8.23.0.tar.gz`（不存在），现在先按 portfile 里的 `string(REPLACE …)` / `set(…)` 逐行求值出真实变量，再拼 `refs/tags/curl-8_23_0.tar.gz`；求值不出来的端口直接报错说明，而不是给一个注定 404 的地址。
- **下载文件名不再重复仓库名**：`curl/curl` 这类 `owner/repo` 同名仓库以前会存成 `curl-curl-curl-8_23_0.tar.gz`，现在只保留一份。
- **取 portfile / PyPI 元数据加镜像兜底**：`raw.githubusercontent.com` 直连经常中断，现在依次尝试所选镜像、官方直连、`gh-proxy.com`、`ghfast.top`，避免「列表能刷出来、点下载提示网络错误」。
- 实测 `curl 8.23.0`、`openssl 3.6.0`、`zlib 1.3.1`、`libpng 1.6.97`、`fmt 11.2.0` 解析出的源码包地址全部返回 HTTP 200。

### 1.6.2
- **单实例 + 同窗新分页**：已经有一个晴溪在跑时，再双击文件（或命令行带文件打开）不再起第二个进程，而是激活原窗口并在里面**新开一个分页**加载该文件；一次传多个文件会开多个分页。
- **抗锯齿字体**：编辑器默认字体换成 **Cascadia Mono**（系统没装则回落 Consolas），字体创建改为 `OUT_TT_ONLY_PRECIS` + `CLEARTYPE_QUALITY`，拒绝宋体那类小字号走点阵字形，中文/符号边缘都是平滑的。
- **默认窗口 680×1280（竖版）**：首次启动按竖版布局给尺寸，超出屏幕时自动压到工作区高度；老用户只迁移一次，之后尊重自己拉过的尺寸。
- **编译器下载多镜像 + 测速 + 进度条**：同一条下载预设多个源（GitHub 走 ghproxy.net / gh-proxy.com / ghfast.top；Node 走 npmmirror / 阿里云 / 清华；Rust 走 rsproxy / 中科大；Go 走阿里云 / 中科大；Python 走清华 / npmmirror / 华为云；npm 走 npmmirror），先各拉一小段**测速挑最快的**，中途失败自动换下一个源，包大小对不上也换源重下。
- **下载有真进度条**：对话框底部加了进度条，按 `Content-Length` 算真实百分比（`已下载 MB / 总 MB`），解压、完成也会走到 100%；总长度未知时退回滚动条动画。
- **C 盘装不下就自动提权**：编译器目录写不进去（`C:\Program Files\…` 这种）时，点「拉取最新版」会自动弹 UAC 申请管理员权限，用一个隐藏的后台进程完成下载解压，结果回填列表；取消了会明确提示，可以去「更改…」换目录。

### 1.6.1
- **菜单里删掉旧的「编译设置」**：它和「编译环境…」功能重复，现在统一走「编译环境…」一个入口（要手改命令就在那里「自定义…」指定 exe）。
- **C/C++ 支持 MSVC**：自动用 `vswhere` 找到本机 Visual Studio 的 MSVC 工具集并列进列表，选中「设为该语言的编译器」后生成的命令会自动先 `call vcvars64.bat` 再调 `cl.exe`，不必自己开「x64 本机工具命令行」。
- **新增下载源（都取最新稳定版）**：C# / VB / F# → .NET SDK；Rust；Nim；Julia；Haskell → GHC；Ruby → RubyInstaller；Perl → Strawberry Perl；Lua → LuaBinaries；汇编 → NASM。
- 至此内置源覆盖 **C、C++、Objective-C、C#、F#、VB.NET、Python、JavaScript、Go、Rust、Zig、Nim、Julia、Haskell、Java、Kotlin、PHP、Ruby、Perl、Lua、Dart、汇编**；其余语言继续用「自定义…」指任意编译器。

### 1.6.0
- **新增「编译环境」管理器**（编译 → 编译环境…）：一条龙下载、切换、删除各语言编译器，装完自动写进对应语言的编译命令。
- **落盘结构固定**为 `cp/<语言>/<开发公司>/<版本>/`，例如 `cp/cpp/MinGW-w64/15.2.0/`、`cp/cpp/LLVM/20250715/`，同一语言可以并存多个厂商、多个版本。根目录默认是程序目录下的 `cp`，可在对话框里改到别的盘。
- **内置下载源（都取各发行方的最新稳定版）**：C/C++ → MinGW-w64、LLVM/Clang；Objective-C → LLVM/Clang；Python；JavaScript → Node.js；Go；Zig；Java → Adoptium Temurin JDK；Kotlin → JetBrains 官方编译器；PHP；Dart。
- 下载在后台线程进行，界面实时显示「查询版本 / 下载百分比 / 解压」进度；压缩包先落在 `cp/.download`，装完即删，不占系统盘。
- **自动配置**：装好会扫描目录里真正的编译器可执行文件（`g++.exe`、`clang++.exe`、`python.exe`、`node.exe`、`go.exe`、`zig.exe`、`javac.exe`、`kotlinc.bat`、`php.exe`、`dart.exe`），按语言生成带绝对路径的编译命令，点「设为该语言的编译器」即可直接用 F7 编译。
- **删除**：选中已安装的编译器一键整目录删除；如果当前命令正指向它，会自动回落到默认命令，不留死路径。
- **自定义**：可以把任意已有的编译器 exe（自家装的 MSVC、公司内网的工具链、`C:\msys64\ucrt64\bin\g++.exe` 之类）指定给某个语言，不必走下载。
- 新增语言高亮：**Zig、Nim、Julia、Elixir、OCaml、F#、Assembly（NASM）、GLSL**，并补上对应的默认编译命令。

### 1.5.3
- **打字不再发卡**：以前敲一个键会顺带做 4～5 趟全文级重算（行号索引、行高亮状态、全文符号扫描、最长行宽、软换行表），文件一大就明显掉帧；这一版把它们全部改成「只算受影响的那几行」。
- **行号索引增量维护**：插入 / 删除只在本行附近拼接索引，后面的行首偏移整体平移，不再每次按键重建整张索引表。
- **行高亮状态提前停手**：从改动那一行开始重算，一旦某行的结束状态和原来一致就立即停止——它后面的行不可能再变。编辑横跨多行时，命中范围内的每一行仍会老实重算，不会留下过期的配色。
- **全文符号扫描改为延迟触发**：打字期间不再每个键都扫全文，停手约 260 ms 后才补做一次诊断 / 符号表；期间需要补全候选时会先同步补算，保证候选仍然新鲜。
- **软换行表只补改动的行**：行数没变时只重算受影响行的折行数，行号前缀用整数累加更新，不再整篇重排。
- **最长行宽度带缓存**：只有新行更长、或原来最长的行被改短时才重新统计，横向滚动条宽度依然准确。
- **行视图零分配**：排版 / 绘制路径上的行内容改用 `std::wstring_view` 直接指向缓冲区，不再为每一行临时分配一个 `std::wstring`。

### 1.5.2
- **C++ 原始字符串 R"(...)" 可以正常高亮了**：以前 `R"( ... )"` 里的内容一旦出现 `"` 或 `//`，后半段就被当成普通代码/注释乱涂色；现在按原始字符串规则整段染色，内部不解析转义，`"`、`\`、`//`、`/*` 都原样属于字符串。
- **支持自定义分隔符**：`R"xx( ... )xx"` 这类写法会一直找到配对的 `)xx"` 才结束，中间出现的 `)"` 不会误闭合。
- **支持跨行**：未闭合的原始字符串会像块注释一样延续到后续行，直到遇到结束标记；每个视觉行的状态都单独记录，所以同一文件里多个不同 delim 的原始字符串互不干扰。
- 前缀写法 `u8R"( ... )"` / `uR"( ... )"` / `UR"( ... )"` / `LR"( ... )"` 同样识别。
- 只在 C / C++ / Objective-C 中启用；`fooR"(x)"` 这种紧贴标识符的写法、行注释或块注释里的 `R"(` 都不会被误判（Python 等语言完全不受影响）。

### 1.5.1
- **点击定位改成「靠哪边近」自动判定**：鼠标点在某个字符上时，落在该字符**左半边**就把光标插到它**前面**，落在**右半边**就插到它**后面**（正中算右边）。这是经典编辑器的半个字符宽判定，比 1.5.0 的一律落到字符后更跟手。
- 判定按字符的真实像素宽度算：全角汉字 / 假名（占 2 列）按 2 倍宽度取一半，点在左半边仍是「前面」，不会因为宽字符而偏到后面去；半角字符按标准半列判定。
- 行号槽里点击仍停行首；行尾空白 / 超出该行末尾仍停行尾；软换行折出来的每个视觉行各自按自己的字符边界判定；文本末尾不越界。
- 双击选词仍走原始 `OffsetAt`，单词边界判定不变。
- 命令行输入行同步成同一语义（左半边 → 前，右半边 → 后）。
- 关于框版本号统一 1.5.1（15 种语言）。

### 1.5.0
- **点击定位改到字符之后**：以前鼠标点在某字符上，光标插到该字符**前面**；现在落在该字符**后面**（新增 `ClickCaretOffset`，点击与拖动选区同一规则）。点在行尾空白处仍停在行尾，点在行号槽里仍停在行首，双击选词的判定不受影响。
- 命令行输入行同样是「点在字符上 → 光标到该字符之后」。

### 1.4.9
- **命令行窗口支持 `./` 开头的命令**：以前输入 `./a.exe`、`./run.bat`、`dir ./` 会报 `'.' 不是内部或外部命令` —— 因为命令是丢给 `cmd.exe /C` 执行的，而 cmd 不认 POSIX 风格的相对路径前缀。现在执行前会把**命令词开头**的 `./` 归一成 `.\`（新增 `NormalizePosixPaths`），`a/b/c.txt` 这类参数中间的斜杠保持原样；`cd ./sub`、带引号的 `"./my prog.exe"` 也能用。
- 关于框版本号统一 1.4.9（15 种语言）。

### 1.4.8
安全与稳定性修复（对应静态审查的 3 项发现）：
- **编译失败日志不再用固定栈缓冲区**：`CompileWorker` 里的 `wchar_t msg[512]` + `wsprintfW` 换成 `std::wstring` 拼接，错误码用 `std::to_wstring`；用户可编辑的编译命令按 2000 字符截断后再显示（`ClampForDisplay`），超长命令不会再越界写栈。创建线程失败的提示同理。
- **临时输出文件改为唯一名 + `CREATE_NEW` 原子创建**：原来固定 `%TEMP%\qingxinotepad_build.tmp` + `CREATE_ALWAYS`，可能跟随预置的符号链接/重解析点被截断，多实例也会互相覆盖。现在文件名带进程 ID、`GetTickCount64()` 与递增序号（`MakeUniqueTempPath`），用 `CREATE_NEW | FILE_ATTRIBUTE_TEMPORARY` 打开，读完立即 `DeleteFileW`；同时把编译输出读回的上限压到 32 MB，失控的编译器吐再多日志也不会把内存吃光。
- **打开文件加 128 MB 上限**：`LoadFile` 改用 `GetFileSizeEx`（能识别 >4 GiB 并判断失败），超过上限直接弹「文件超过 128 MB 上限，已取消打开。」，分配失败按“打不开”处理。符号扫描的 `ReadTextFile` 同样改用 `GetFileSizeEx`，超过 64 MB 或大小查询失败一律返回 false —— 修掉了原来 `GetFileSize` 失败时按 `0xFFFFFFFF` 分配近 4 GiB 的问题，`ReadFile` 的返回值也不再被忽略。
- 新增提示文案 `msgFileTooLarge`，15 种语言同步；关于框版本号统一 1.4.8。

### 1.4.7
- 「编译」菜单新增 **「禁止代码检查」**：勾选后强制关闭代码检查（未知函数 / 缺 `#include` 的标红与弹窗），上方的「代码检查」开关同时置灰、无法绕过；取消勾选即恢复可用。选择记在注册表 `Software\LegacyNotepad` 的 `NoCodeCheck`，下次启动保持。
- 关于框版本号统一显示 1.4.7（15 种语言）。
- **构建策略调整**：从本版起默认只构建本机架构（MSVC x64）的 Windows 安装包，`build_matrix.ps1` 默认 `-Only msvc-x64`；多架构/交叉编译改为显式 `-Only msvc-x86,mingw-x64,arm64` 时才执行。

### 1.4.6
- **Linux 三架构包**：`qingxinotepad-linux-x86_64-1.4.6.tar.gz`、`-arm64`、`-i686`，均由 `packaging\linux\pack_linux.ps1` 在 Windows 上构建；每个包内含对应架构的 Windows 主程序与 POSIX shell 启动器。
- arm64 包用的是原生 **ARM64 Windows** 主程序（clang 交叉产物），在 ARM64 Linux 上由 Wine 直接加载，无需 x86 转译；i686 包用 MSVC x86 主程序。

### 1.4.5
- **四目标构建矩阵**：`build_matrix.ps1` 一条命令产出 msvc-x64 / msvc-x86（32 位）/ mingw-x64（GCC 静态）/ arm64（llvm-mingw clang 22 交叉，Windows on ARM），四者均 0 告警。
- **告警清零**：修掉 clang/GCC 暴露的 12 处既有告警（`syntax.cpp` 未用数组、`libwindow.cpp` 未用常量与函数、`codeeditor.cpp` 逻辑括号、`symbols.cpp` set-but-unused），MSVC `/W4 /WX` 与 GCC/Clang `-Wall -Wextra` 同时干净。
- 绿色包分架构：`qingxinotepad-portable-1.4.6.zip`（x64）、`-mingw-x64`、`-win32-x86`、`-arm64`。

### 1.4.4
- **跨平台构建矩阵**：`build_matrix.ps1` 一次产出 MSVC x64 与 MinGW-w64 x64 两个构建；MinGW 版为静态链接的免安装包，不依赖 VC++ 运行库。
- **Windows 兼容性补全**：新增应用清单（`src/notepad.manifest`），声明 Win7/8/8.1/10/11 `supportedOS`、`longPathAware`、`asInvoker` 与 Common-Controls v6；exe 内嵌 `VERSIONINFO`（1.4.4.0，ProductName `Qingxi Notepad`），资源管理器属性里可见版本号。
- 构建清单：MSVC x64（安装版 / 官方绿色包）、MinGW-w64 GCC x64（`-mingw-x64` 绿色包）、Linux 侧待补（见 README「跨平台」一节）。

### 1.4.3
- **命名统一**：程序内文案、安装包描述、下载库的 User-Agent 全部统一为 `Qingxi Notepad`（晴溪），不再混用 `Qingxin` 拼写。

### 1.4.2
- **新增代码检查开关**：`编译 → 代码检查` 可一键关 / 开未知函数与缺 `#include` 的红线标记和弹窗提示；关掉时立刻清掉已有红线与待弹提示，重新打开会立刻重扫；选择写入注册表 `CodeCheck`，下次启动保持。

### 1.4.1
- **修复 `using namespace` 被展开**：`using namespace std;` 里的 `namespace` 是 using 指令，打完空格不再补出 `{}` 三行骨架，一条指令可以正常写完；`namespace 名字 { }` 的展开不受影响。

### 1.4.0
- **控制台（命令行窗口）全面升级**：
  - **独立一级菜单**——「控制台」单独成列：命令行窗口（`Ctrl+反引号`）/ 设置… / 清空输出 / 关闭命令行窗口。
  - **命令行设置**——行数、列数、字号、是否彩色四项可在对话框里调，立即生效并记忆。
  - **交互式标准输入**——运行中的进程可以直接在输入行回车送数据，`readline` / `scanf` / `input()` 类程序能真正对话；`Ctrl+C` / `stop` 用作业对象杀整棵进程树。
  - **输出查找**——`Ctrl+F` 输入关键字，`Enter` / `F3` 逐个跳转、`Shift+Enter` 反向；命中行高亮，当前命中加深并自动滚动定位。
  - **字符级选中与复制**——拖选按字符精确选取、双击选整行、`Ctrl+A` 全选；复制时自动去掉行尾补齐空格。
  - **滚动条**——右侧画出轨道与滑块，可拖动、点击翻页，和滚轮 / `PgUp` / `PgDn` 状态同步。
  - **ANSI 增强**——16 色 + 256 色（`38;5;n`）、真彩色近似（`38;2;r;g;b`）、`\x1b[K` 清行、`\x1b[2J` 清屏、`\x1b[1A` 回退一行。
  - **内置命令补齐**——`pwd`、`open`（资源管理器）、`history [n]`、点击输入行定位光标、`Esc` 关闭；`help` 重写。
  - 控制台文案接入界面语言：中文界面中文，其余语言英文。

### 1.3.1
- **折行细分词规则**：只有空格（和制表符）算天然分隔，其余标点、运算符、符号一律能断开单词；**长度超过 15 个字符的连续串不再视作单词**，行尾直接硬断。
- **自动换行开关**：收进「格式 → 自动换行」，勾选状态随注册表保存。
- **单双引号当括号**：成对补全，收尾引号跳过，反斜杠后不配对。
- **结构体补全**：`struct / class / enum / union` 的花括号补成 `{};`，回车后分号留在 `}` 后面；普通语句块、函数体、`namespace` 不加分号；大括号另起一行（Allman）与带继承列表的 `class` 也认。
- **语法级强制补全**：`if / for / while / switch / catch` + 空格带出 `() {}` 骨架，`do / try / namespace` + 空格带出 `{}` 骨架；类体内 `public / private / protected` + 空格补成 `public:` 并对齐缩进，`switch` 体内 `default` + 空格补成 `default:`；`template<` 的 `<>` 成对。

### 1.3.0
- **深色模式菜单**：所有菜单项（含「背景 / 图标 / 最近文件 / 语言 / 编译 / 编码 / 行尾」等子菜单父项）与分隔线全部改为自绘，子菜单箭头用 GDI 绘制，弹出菜单内边距与边框一并染深色，深色下不再出现白色条块。
- **自动补全**：光标前没有正在输入的词（刚敲空格/括号、自动配对后停在括号中）不再弹窗；候选只是把已输入词重列一遍时也不弹窗。
- **中文语言**：修正「关于」对话框与状态栏文案错位（原先关于框显示「行 」、状态栏显示整段关于文案），统一连字符写法。
- **自动换行**：按 `Down` 从折行块直接跳到下一逻辑行；**中日韩文字改为一字一词，行尾逐字断开**。
- 版本号统一 1.3.0，界面语言 15 种。

### 1.2.0 及更早
- 软换行分词规则升级（符号分隔 + 15 字符上限）、多文字宽度适配、界面语言扩到 15 种。
- 编译报错窗口、代码检查、自动补全、多标签、自绘菜单、背景图等逐版加入。

## 已知问题

- Windows Defender 可能对未签名 exe 报启发式误报，见 `.github/DEFENDER_FALSE_POSITIVE.md`。
- 背景图各模式在极端 DPI / 缩放比下可能有细微差异。

## 许可

MIT License，见 [LICENSE](LICENSE)。

## 反馈

命令面板 <https://ttqx.cc.cd/p/> 或仓库 Issues。

## Queries

[x.com/forloopcodes](https://x.com/forloopcodes)
