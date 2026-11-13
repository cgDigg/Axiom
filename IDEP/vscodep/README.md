# Axiom 编辑器插件

`vscodep/` 是 VS Code 扩展，`visualstudio/` 是 Visual Studio 2022（17.x、x64）VSIX 项目。
两个插件共享 `syntaxes/` 的 TextMate 语法和 `server/server.js` 的 LSP 服务。
支持 `.ax` 文件关键字、类型、数字、字符串、转义、注释、运算符和函数调用高亮。
0.1.1 增加变量声明/引用、普通标识符、成员变量、函数声明、泛型调用、导入库名与命名空间高亮。
例如 `value total:int` 中的 `total` 使用变量作用域，`func add:int` 中的 `add` 使用函数作用域，
`import math` 与 `math::add()` 中的 `math` 使用命名空间作用域；类和枚举声明名使用类型作用域。
这些分类由语法位置识别，尚未做跨文件符号解析；普通标识符默认使用变量作用域。
最终颜色取决于主题，不保证每种主题都为变量与库名提供不同颜色。
注意 `//=` 是运算符，`//` 与 `#` 才是注释；不把 C 风格块注释当作 Axiom 语法。
0.1.3 修复 `case` 未按关键字高亮的问题，并补齐 `pass;` 无操作语句的关键字高亮。更新安装包后重载编辑器窗口即可生效。

## 一键构建插件

`build.bat` 使用 Windows PowerShell 5.1，`build.ps1` 也支持 PowerShell 7。两种环境均显式按 UTF-8 读取插件 JSON/XML 清单，避免中文别名因系统 ANSI 编码而损坏。若旧脚本在 `ConvertFrom-Json` 处报错，请更新构建脚本及 `tests/` 后重试；依赖已安装时可传 `-SkipInstall`。

Windows 下在仓库根目录执行：

```powershell
.\IDEP\build.ps1
# 或从命令提示符执行 IDEP\build.bat
```

默认构建两个插件：检查 Node.js/npm、PATH 中的 axiomc 和 MSBuild，按锁文件安装 npm 依赖，
运行 TypeScript 编译、lint、语言服务/高亮/工具查找测试，构建两个 VSIX，再检查包内文件。
Visual Studio 构建还会还原 NuGet 包；MSBuild 不在 PATH 时，通过 vswhere 自动定位安装的 Visual Studio。
需要 Node.js 22、Axiom SDK，以及 Visual Studio 的扩展开发工具和 .NET Framework 4.7.2 targeting pack。
首次构建需要 npm/NuGet 网络连接。扩展宿主交互测试仍通过 `npm run test:ide` 单独运行。

```powershell
.\IDEP\build.ps1 -Target VSCode                 # 只构建 VS Code 插件
.\IDEP\build.ps1 -Target VisualStudio           # 只构建 Visual Studio 插件
.\IDEP\build.ps1 -Target VSCode -SkipInstall    # 复用已安装的 node_modules
.\IDEP\build.ps1 -CompilerPath 'D:\Axiom\axiomc.exe' -OutputDirectory 'D:\packages'
```

`-MSBuildPath` 可指定 MSBuild.exe；`-CompilerPath` 默认使用 `AXIOM_COMPILER` 或 PATH 中的 axiomc。
`-SkipInstall` 只跳过 npm 安装，Visual Studio 仍需要还原 NuGet。
安装包统一输出到 `IDEP/dist/`，文件名中的版本从插件清单读取。
任何阶段失败都会停止，验证通过前不会覆盖输出目录里的旧包。
脚本在成功或失败后清理本轮临时依赖缓存及所选目标的编译缓存，保留 node_modules 供下次复用。
`.build.lock` 用于避免重复构建；若构建进程被强行终止，应先确认没有构建在运行，再清除遗留的锁和 `.build-*` 临时目录。

脚本回归测试：`powershell -File IDEP/tests/build.test.ps1`。
包验证也支持统一目录：`powershell -File IDEP/tests/packages.test.ps1 -PackageDirectory IDEP/dist`。

## 编辑器使用

### gc 类型编辑支持（0.1.12）

两款插件把 `gc` 标为类型，并在源码声明与函数返回类型中提供补全。符号表也使用类型高亮。编译器诊断以实际 SDK 支持的类型为准，AXI 和 dimport 的补全仍按标量签名规则提供。

### 常量声明与整数进制（0.1.11）

两种插件同步 SDK 1.20：`const limit:int = 0x2A;` 的常量名使用独立高亮，局部、全局、命名空间和成员常量进入相应范围的补全，旧写法 `value limit:const int = 42;` 仍可补全。VS Code 的 `ax-const` 片段可插入前置 `const` 声明。

`0x` / `0X` 十六进制和前导零八进制（如 `0755`）各有数字作用域，`010.5` 仍按十进制浮点高亮；`0x`、`0x1G`、`089` 等错误写法不会被拆成变量补全。颜色由主题决定，范围和语义诊断仍由编译器提供。插件构建回归需要支持这些语法的 SDK 1.20+，可用 `-CompilerPath` 指定。

### 函数修饰符与返回类型顺序（0.1.10）

按当前编译器教程，函数冒号后、参数表前的 `public`、`static`、`inline`、`const` 与实际返回类型可任意排列，例如：

```axiom
func digit:public static inline const int(number:int) { return number; }
func digit:int const public inline static(number:int) { return number; }
```

两种声明的修饰符含义相同（示例分别使用）。返回类型可以在首尾或修饰符之间，仍必须且只能出现一个完整类型。插件在函数头中只建议尚未使用的修饰符；已有完整返回类型后不再推荐第二种类型。仍保留重复和权限冲突规则：public/private/override 不混用，static 不与 private/override 组合；AXI/dimport 继续按纯标量接口处理。

关键字与类型高亮、函数签名建议和参数索引不依赖排列顺序，回归覆盖这五项的全部 120 种排列。编译支持由实际使用的 SDK 决定；本次同步插件，不改写工作区已有的编译器实现。

### 字符串内插编辑支持（0.1.9）

两个插件识别 `$"xxx{表达式}xxx"`：文本部分按字符串高亮，`{...}` 中使用源代码的变量、成员、函数、类型和运算符高亮，并提供当前文档的补全。比如已有 `value result:int?=42;` 时，在 `$"result={result.ha}"` 中输入 `ha` 可建议 `has_value`。

编辑规则支持反斜杠转义、`{{` / `}}` 字面括号、表达式中的嵌套括号和内层字符串，也能在尚未写完的 `{表达式` 中补全；普通字符串、内插文本、注释与表达式中的内层字符串不提供语言建议。

字符串内插的编译与执行需要 SDK 1.19+。

### 代码补全建议（0.1.8）

VS Code 与 Visual Studio 共用 LSP `textDocument/completion`，在 `.ax` / `.axi` 中输入标识符时提供 suggestion；也可按 `Ctrl+Space` 手动调用（快捷键可由编辑器设置调整）。输入 `.`, `::`, `$` 或 `@` 会触发相应成员、限定名或注解建议。

- 关键字、类型、`None` 等语言值及五种注解。
- 当前未保存文档中的变量、参数、函数、类、枚举、命名空间和导入库名；函数建议附声明签名。
- `self.`、已声明类型的对象成员、命名空间和当前文档 `dimport` 接口成员；显式 private/protected 成员不在外部对象建议中列出。
- 可空变量的 `.value`、`.has_value`，以及只读属性的类型说明。
- AXI 的基础建议仅保留 `func` 与允许的标量类型，不主动推荐函数体或可空接口类型。

建议按输入前缀筛选，接受时替换当前完整标识符。字符串、注释不提供语言建议，已退出块或其他函数的局部变量不进入列表。无需编译器即可提供建议；保存时的语义诊断仍由真实编译器决定。

这是当前文档的轻量语法索引：尚不读取导入文件/标准库的导出内容，不解析继承、复杂表达式的接收者或完整泛型/重载语义；`auto` 仅能识别直接构造函数形式的对象类型。复杂代码以编译结果为准。VS Code 自身的单词建议、已安装的其他补全提供者可另行贡献列表项。

### 可空类型（0.1.7）

按 SDK 1.18 教程补齐 `T?` 的 `?` 修饰符、`None` 空值和 `NullReferenceException` 高亮。
`result.value`、`result.has_value` 使用成员属性高亮，声明语句的 `value` 仍按关键字显示；
`.symbol` 中的 `int?`、`List<int?>` 等签名也保留可空修饰符高亮。
字符串、注释和 `NoneCount` 等普通标识符不受影响，`None` 区分大小写，`null` 保留原有含义。

VS Code 新增 `ax-nullable`（返回 `int?` 的函数）和 `ax-null-check`（检查 `has_value` 后读取 `value`）片段。
检查后变量仍是 `T?`，向普通参数或返回值传递时显式使用 `.value`；两个属性均只读。
打开/保存检查继续使用真实编译器，支持可空类型需要 SDK 1.18+，可设置 `axiom.compilerPath`。
插件构建回归也要求 1.18+ 编译器，可通过 `-CompilerPath` 指定。
AXI/dimport 动态 C ABI 仍只允许既有标量类型，不能把 `int?` 放入声明签名。

### AXI 声明文件（0.1.6）

两个插件增加 `.axi`（Axiom接口声明文件 / Axiom Interface Declaration）的语言类型、资源图标和函数签名高亮。
它是 1.17.0 的纯接口文件，例如 `func add:int(a:int, b:int);`，没有 `export`、函数体、class、全局变量或导入语句，
参数最多四个，参数类型为 int/float/bool/byte/str，返回值还允许 void。
使用方 `.ax` 通过 `from local import math;` 或普通 `import math;` 导入 `math.axi`，
调用自由函数 `add(...)` 或 `lib_math$add(...)`；同名 `.ax` 源码仍优先于 AXI。

打开或保存 AXI 时会用临时副本和库模式的导入包装交给真实编译器检查，不要求声明库、AXBIN 或符号文件存在，
不执行代码，也不把字节码等产物写入原文件目录；同名源码不会遮蔽正在编辑的 AXI。
错误行列映射回原声明文件。检查需要 Axiom SDK 1.17+；旧 SDK 会提示升级或设置 `axiom.compilerPath`。
构建新增 AXI 回归测试也需要 1.17+ 编译器，可用构建脚本 `-CompilerPath` 指定其完整路径。
`.axi` 不是可执行源码，插件会拒绝直接编译、运行或 AOT；应构建导入它的 `.ax` 应用。

VS Code 在 `.axi` 中提供 `axi-func` 纯标量签名片段，在 `.ax` 中提供 `ax-import-axi` 导入片段。
Windows 文件关联注册命令同时包含 `.axi`，沿用图标、中英名称、完整扩展名显示和原值恢复机制。

### 最新语法支持（0.1.5）

按当前 1.16.0 文档补齐 `dimport alias { ... }`、固定路径接口、运行时 `import(path, alias)`，
以及 `@debug`、`@hot`、`@unhot`、`@like`、`@unlike` 五种注解的高亮。
`asm { ... }` 内使用独立字节码规则，识别 `push`、`pop`、槽操作和命名操作数，离开块后恢复源代码规则；
块外同名标识符、字符串和注释不会按汇编指令着色。

两个插件同时增加 `.axasm` 的元数据指令、公开函数、代码块标签、指令与操作数高亮，
以及 `.symbol` 的导出记录类别、完整符号、类型和分隔符高亮。
`.axbin` 仍作为二进制文件处理。这些分类仅用于显示，编译诊断继续由所选 SDK 提供；
新动态导入语法需要支持该特性的 SDK，插件不会替旧编译器实现语言功能。

VS Code 源码文件可输入以下前缀选择代码片段（未启用 Tab 补全时使用“插入代码片段”命令）：

| 前缀 | 内容 |
| --- | --- |
| `ax-dimport` | 显式标量动态接口和固定路径 |
| `ax-import-runtime` | 运行时按路径加载并绑定别名 |
| `ax-protect` | 对已有局部变量执行配对的 push/pop，默认占位名 a |
| `ax-hot-debug` | 带 debug/hot 注解的函数 |

片段中的路径、别名、函数和变量需要按当前程序修改；保护片段要放进已有函数，并使用可见的 int/bool 局部变量。
没有增加对 axasm/symbol 的源码编译检查，也没有运行时加载库或执行字节码来生成高亮。

### 图标与文件类型（0.1.4 起）

插件管理器、文件图标使用各自 `resource/SICON.png`，Windows 使用 `resource/SICON.ico`。
支持的扩展名与名称如下（正式符号文件后缀是 `.symbol`）：

| 扩展名 | 中文 | English |
| --- | --- | --- |
| `.ax` | Axiom源文件 | Axiom Source File |
| `.axi` | Axiom接口声明文件 | Axiom Interface Declaration |
| `.axbin` | Axiom编译二进制 | Axiom Compiled Binary |
| `.axasm` | Axiom字节码汇编 | Axiom Bytecode Assembly |
| `.symbol` | Axiom导出符号 | Axiom Export Symbols |

VS Code 的语言名称随界面语言切换，文件名保留原始扩展名。二进制文件不会当作 `.ax` 源码检查。
通常当前图标主题会采用语言默认图标；若主题覆盖了这些图标，可以在“首选项：文件图标主题”选择
`Axiom File Icons` / `Axiom 文件图标`。这是仅提供 Axiom 文件图标的主题，其他文件回到通用图标。
插件不会自动替换用户选择的图标主题。Visual Studio 使用 ImageManifest 和四种扩展名的文件图标映射。

Windows 文件资源管理器需要额外注册当前用户文件关联：在 VS Code 命令面板运行
`Axiom: Register Windows File Types` / `Axiom: 注册 Windows 文件类型`。
`axiom.fileTypeLanguage` 可设为 `Auto`（跟随 Windows 界面语言）、`zh-CN`、`en` 或 `Both`。
此操作不需要管理员权限；只修改 HKCU 文件类型键，保留初始值用于恢复，
把图标复制到稳定的 `%LOCALAPPDATA%/Axiom/FileTypes/SICON.ico`，设置这些扩展名始终显示。
同时写入扩展名级的类型名称和图标，兼容已有编辑器关联。
它不会修改所有文件的“隐藏扩展名”全局选项，也不会修改 Windows 保护的 UserChoice。
如果 Windows 已明确选择了其他默认程序，可能仍需从“打开方式”手动选择编辑器后才显示新的类型名称。

Visual Studio 或命令行也可使用同一注册脚本，`-IconPath` 指向相应插件的资源：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File IDEP/server/file-types.ps1 -Language Both -IconPath IDEP/visualstudio/resource/SICON.ico
# 可选：-EditorPath '完整路径/Code.exe'，或 -Editor VisualStudio -EditorPath '完整路径/devenv.exe'
powershell -NoProfile -ExecutionPolicy Bypass -File IDEP/server/file-types.ps1 -Action Restore
```

VS Code 的 `Axiom: Restore Windows File Types` 命令同样可以恢复初始关联。
注册和恢复后会通知 Windows 刷新图标；已打开的文件资源管理器窗口可能需要刷新。
注册不会静默随插件启动执行，卸载插件前可先运行恢复命令。
参考 [VS Code 文件图标](https://code.visualstudio.com/api/extension-guides/file-icon-theme) 与
[Windows 文件类型图标](https://learn.microsoft.com/en-us/windows/win32/shell/how-to-assign-a-custom-icon-to-a-file-type)。

安装 Axiom SDK，将包含 `axiomc`、`axiom` 和 `axiom-aot` 的目录加入环境变量 `PATH`，然后重启编辑器。
自动诊断只编译检查；VS Code 的手动运行命令会启动用户程序。
打开、保存文件时调用真实编译器，提供语法、类型和其他编译期错误/警告，显示在编辑器和问题列表中。
编辑时清除旧诊断，保存后重新检查。未保存的新文件不检查；导入依赖以磁盘版本为准，
修改依赖后应保存并重新保存使用它的文件。当前没有补全、重命名、调试或项目级全量检查。
编译器当前通常报告第一个错误，插件不会凭空补充其余错误。

检查使用源文件目录作为工作目录，保持相对导入规则；字节码、符号与调试产物全部放在系统临时目录，
检查完成（包括失败）后删除。每次编译最多 15 秒，输出限制 2 MiB。
编译器不可用或检查超时会显示诊断；路径含空格无需手动加引号。

### VS Code

开发/打包需要 Node.js 22 和 npm：

```powershell
cd IDEP/vscodep
npm install
npm run package
```

在 VS Code 中执行 `Extensions: Install from VSIX...` 安装生成的 `.vsix`。
配置用户设置：

```json
{
  "axiom.compilerPath": "D:/Axiom/bin/axiomc.exe",
  "axiom.libraryPaths": ["D:/Axiom/lib", "../shared"]
}
```

编译器路径是机器级设置；扩展不会在未信任工作区启动。Node.js 运行时由 VS Code 提供。
修改设置后会重新检查已打开且已保存的文件。

### VS Code 编译、运行与 AOT（0.1.2）

先打开项目文件夹，再从命令面板或文件右键菜单使用：

| 命令 | 默认查找工具 | 行为 |
| --- | --- | --- |
| `Axiom: Compile File` | `PATH` 中的 `axiomc` | 编译当前 `.ax` 为同目录 `.axbin` |
| `Axiom: Run File` | `PATH` 中的 `axiomc`、`axiom` | 先编译 `.ax`，成功后运行 `.axbin`；也可直接运行选中的 `.axbin` |
| `Axiom: Build AOT` | `PATH` 中的 `axiomc`、`axiom-aot` | 先编译 `.ax`，成功后构建本机程序；也可直接构建选中的 `.axbin` |

源文件未保存的改动会先保存；编译失败或取消时不会继续运行旧字节码。
命令使用任务终端，支持程序输入和停止任务；参数直接传给进程，空格及 `&` 等字符无需手动转义。
输出位于源文件目录，同名旧产物会被编译器覆盖。源码库可以编译和 AOT 构建共享库，不能直接运行。
AOT 需要完整 SDK 以及其原生汇编、链接工具。Visual Studio 此版本继续提供高亮和自动诊断，以上任务命令是 VS Code 功能。

默认无需配置工具绝对路径。查找优先级为显式自定义设置、对应工具环境变量、`PATH`：
`axiom.compilerPath` / `AXIOM_COMPILER`、`axiom.runtimePath` / `AXIOM_RUNTIME`、
`axiom.aotPath` / `AXIOM_AOT`。设置保留默认工具名时仍允许环境变量覆盖。
两种编辑器的自动诊断也从 `PATH` 查找 `axiomc`。找不到工具时会提示添加 SDK 目录并重启编辑器。

### Visual Studio

构建需要 Visual Studio 2022、.NET Framework 4.7.2 targeting pack、
Visual Studio 扩展开发工具及 NuGet 网络连接。运行插件另需 Node.js 22 位于 PATH。

```powershell
node IDEP/prepare.js
msbuild IDEP/visualstudio/Axiom.VisualStudio.csproj /restore /p:Configuration=Release
```

安装 `IDEP/visualstudio/bin/Release/` 中生成的 VSIX，重启 Visual Studio，
通过“打开文件夹”或“打开文件”打开 `.ax`。
`AXIOM_COMPILER` 环境变量可设置编译器完整路径；`AXIOM_NODE` 可设置 Node.js 完整路径，设置后重启 IDE。
打开文件夹时也可在 `.vs/VSWorkspaceSettings.json` 中设置
`axiom.compilerPath` 与 `axiom.libraryPaths`（格式同上）。库路径相对当前检查文件的目录解析。

Visual Studio 接入遵循 Microsoft 的 [LSP 扩展说明](https://learn.microsoft.com/en-us/visualstudio/extensibility/adding-an-lsp-extension?view=vs-2022)。
插件自身的 .NET/Node 依赖只用于编辑器，不改变 Axiom SDK 和生成程序的运行要求。

## 验证

```powershell
$env:AXIOM_COMPILER = (Resolve-Path src/build-pwsh/Release/axiomc.exe).Path
node --test IDEP/tests/server.test.js
node IDEP/prepare.js
node --test IDEP/tests/grammar.test.js
```

测试覆盖真实编译器的成功、错误、export 库、空格/中文路径、缺失编译器、产物清理，
以及 LSP 分帧、打开/修改/保存/关闭、未知请求和退出。高亮规则另有优先级回归。
`node IDEP/prepare.js` 把共享文件复制到插件打包目录；这些复制件和依赖/构建缓存不纳入 Git。
IDE 手动验收：打开有效文件，制造类型错误并保存，检查波浪线/问题列表，修复后保存确认消失；
分别检查字符串中的 `//`、`#` 注释和 `//=` 运算符颜色。

本地验证：共享服务回归、TypeScript 编译/lint 与两个 VSIX 打包均执行；VS Code 已通过扩展宿主内真实文件诊断与修复测试；Visual Studio IDE 内安装和交互仍需按上述步骤验收。


两个包生成后，运行 powershell -File IDEP/tests/packages.test.ps1 验证打包内容。VS Code 工程支持 F5 调试；npm test 执行协议与编译器回归，npm run test:ide 可单独执行需要下载并启动 VS Code 的扩展宿主测试。


如需使用已安装的 VS Code 运行宿主测试，设置 AXIOM_VSCODE 为 Code.exe 完整路径，并设置 AXIOM_COMPILER。VSIX 包验证脚本要求把 Visual Studio 输出包复制为 IDEP/visualstudio/Axiom.VisualStudio-0.1.3.vsix。
