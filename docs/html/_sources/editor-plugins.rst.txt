编辑器插件
==========

本章说明编辑器提示、实际编译检查和运行工具的职责。补全与高亮帮助书写；实际可用语法由正在调用的 SDK 决定。

仓库的 ``IDEP/`` 提供 VS Code 与 Visual Studio 2022 x64 插件源码。
两个插件共用 TextMate 高亮和 LSP 服务，识别 ``.ax`` 文件，
打开或保存时调用 ``axiomc`` 提供编译期语法、类型错误及警告。
检查不会运行用户程序，临时编译产物在检查结束后删除。

SDK 测试输入位于 ``src/tool/tests/``，IDE 的 AXI 语法回归也从此目录读取声明用例。
共享字节码汇编语法包含 ``checked_unsigned``；运行语法回归前先执行
``node IDEP/prepare.js``，使两端的生成副本与共享规则一致。

一键构建插件
------------

``build.bat`` 使用 Windows PowerShell 5.1，``build.ps1`` 同时支持 PowerShell 7。
构建和包校验均显式按 UTF-8 读取 JSON/XML 清单，避免中文别名因系统 ANSI 编码而损坏。
旧脚本若在 ``ConvertFrom-Json`` 报错，应更新构建脚本及 ``tests/`` 后重试；
已安装依赖时可以添加 ``-SkipInstall``，不需要改写清单中的中文。

Windows 下在仓库根目录执行 ``.\IDEP\build.ps1`` 或 ``IDEP\build.bat``。
默认检查工具、按锁文件安装 npm 依赖、运行编译/lint/自动测试、构建两个 VSIX 并验证包内容。
产物统一放在 ``IDEP/dist/``，版本读取插件清单；失败时停止，验证通过前不覆盖旧包，最后清理构建缓存。

.. code-block:: powershell

   .\IDEP\build.ps1 -Target VSCode
   .\IDEP\build.ps1 -Target VisualStudio
   .\IDEP\build.ps1 -Target VSCode -SkipInstall
   .\IDEP\build.ps1 -CompilerPath 'D:\Axiom\axiomc.exe' -OutputDirectory 'D:\packages'

需要 Node.js 22、Axiom SDK；构建 Visual Studio 插件还需要 MSBuild、扩展开发工具和
.NET Framework 4.7.2 targeting pack。首次安装需要 npm/NuGet 网络连接。
MSBuild 优先从 PATH 查找，否则通过 vswhere 定位，也可使用 ``-MSBuildPath`` 指定。
编译器默认使用 ``AXIOM_COMPILER`` 或 PATH 中的 ``axiomc``。
``-SkipInstall`` 只跳过 npm 安装；NuGet 仍会还原。
扩展宿主测试通过 ``npm run test:ide`` 单独运行。
并发构建由 ``.build.lock`` 阻止；强制终止后须确认构建已停止，才可删除遗留锁和临时目录。

代码补全建议（0.1.8）
----------------------

VS Code 与 Visual Studio 共用 LSP ``textDocument/completion``，支持 ``.ax`` / ``.axi``。
输入标识符会得到按前缀筛选的建议，也可按 ``Ctrl+Space`` 手动调用（可自定义快捷键）。
输入 ``.``、``::``、``$`` 或 ``@`` 会触发成员、限定名称或注解建议。
建议包括关键字、类型、语言值、五种注解，以及当前未保存文档的变量、参数、函数、
类、枚举、命名空间和导入库名；函数附声明签名。
支持 ``self.``、已声明类型的对象成员、命名空间与当前文档 ``dimport`` 接口成员，
显式 private/protected 成员不会在外部对象建议中列出。
可空变量提供只读 ``value`` / ``has_value`` 属性说明，AXI 的基础列表仅含 func 与标量类型。

接受建议会替换当前完整标识符。字符串和注释不提供语言建议，离开的局部块及其他函数的变量不会进入列表。
补全无需编译器；保存时语义诊断仍由真实编译器提供。
当前实现只索引当前文档，不读取导入文件或标准库导出，不解析继承、复杂接收者及完整泛型/重载语义；
auto 只识别直接构造函数形式的对象类型。复杂代码以编译结果为准。
VS Code 自身单词建议和其他提供者仍可另外贡献列表项。

VS Code
-------

0.1.14 增加 ``@database``、``@datamove(::目标)``、``@agree(函数)`` 高亮和补全。
参数建议来自当前文档标记的 database 声明或带 handle 参数的自由函数，签名和权限由 SDK 检查。
内置 str/string 与字符串字面量支持 size/index/upper/lower/cut/bytes 成员建议，可写变量还建议 init。
List 支持 size/new/delete，数组支持 size，本地直接创建的 handle 支持 free/point。
成员说明包含签名，支持简单类型别名和简单接收者，复杂调用链与跨文件声明由编译器解析。
新增 ``ax-datamove``、``ax-agree``、``ax-handle-reset`` 片段，``ax-input`` 使用恢复的 ioput 与内置 str。
输入输出仍需要导入 std；str/string 和 List 从 1.29.2 起可直接使用。
本次语法及诊断回归需要 SDK 1.30+；REPL 专用 dir 查询仅用于交互模式。

0.1.13 同步 SDK 1.22～1.27 的 unsigned 类型、rmtype 别名、@withobj 注解、
``func ()`` 转换和 ``func =`` 赋值操作符声明。当前文档中的简单别名链可用于类型与成员补全。
``gc`` 按局部声明限定符显示，只在函数体的声明起始类型位置建议，随后填写实际对象类型。
VS Code 增加 ``ax-rmtype``、``ax-withobj``、``ax-cast``、``ax-input`` 片段，
输入片段使用 ``oiput::input``，需要先导入 std。
``axiom.importPriority`` 可设为 default/source/header/cheader/symbol，后四项传入相应的 ``--*-first``。
``axiom.lto`` 开启 ``axiomc --lto``，默认关闭。这些工作区设置同时用于诊断与源码编译任务，
Visual Studio settings.json 提供同名配置。构建回归需要 SDK 1.27+，复杂或跨文件类型仍由编译器检查。

0.1.12 起识别 ``gc``，当前按局部声明限定符高亮并提供补全。
AXI 和 dimport 保留标量签名补全，编译诊断以所用 SDK 为准。

0.1.11 同步 SDK 1.20 的前置 ``const 名称:类型`` 声明和十六进制、八进制整数字面量。
常量名独立高亮并进入对应作用域的补全，旧 ``value 名称:const 类型`` 仍可补全；
VS Code 新增 ``ax-const`` 片段。``0x2A`` 和 ``0755`` 使用不同数字作用域，
``010.5`` 仍是十进制浮点；非法数字不作为变量名建议。颜色取决于主题，诊断由 SDK 提供。
新语法的检查和插件构建回归需要 SDK 1.20+，可用 ``-CompilerPath`` 指定编译器。

0.1.10 同步当前教程的函数声明顺序：冒号后、参数表前的实际返回类型与
public/static/inline/const 可以任意排列。例如
``func digit:int const public inline static(number:int) { return number; }``
与 ``func digit:public static inline const int(number:int) { return number; }`` 等价（示例分别使用）。
插件在函数头建议尚未使用的修饰符，已有完整返回类型后不推荐第二种类型。
public/private/override 不混用，static 不与 private/override 组合；AXI/dimport 仍仅建议标量类型。
两端高亮、函数签名和参数补全通过五项全部 120 种排列回归；编译能力仍由实际 SDK 决定。

0.1.9 增加字符串内插的编辑支持：``$"xxx{表达式}xxx"`` 的文本按字符串高亮，
``{...}`` 内复用源代码高亮，并提供变量、函数及成员等当前文档建议。
例如声明 ``value result:int?=42;`` 后，在 ``$"result={result.ha}"`` 中可补全 ``has_value``。
编辑规则识别反斜杠转义、``{{`` / ``}}`` 字面括号、内层字符串与嵌套括号，
也支持未完成的 ``{表达式`` 补全；文本、注释、普通或内层字符串保持无语言补全。
插件提供高亮和补全；SDK 1.19.0 起提供内插解析、类型检查和执行，语义见 :doc:`string-interpolation`。
已有 SDK 仍可能在保存/编译时报错；着色或建议并不表示该语法可以编译。

0.1.7 按 SDK 1.18 教程增加 ``T?`` 后缀、``None`` 和 ``NullReferenceException`` 高亮，
并在 ``.symbol`` 的可空签名中识别 ``?``。``result.value``、``result.has_value`` 使用成员属性作用域，
声明语句的 ``value`` 仍是关键字；字符串、注释和 ``NoneCount`` 等普通标识符保持原有分类。
VS Code 新增 ``ax-nullable`` 可空结果函数和 ``ax-null-check`` 非空检查/读取片段。
检查不会把变量从 ``T?`` 改成 ``T``，向普通参数或返回值传值应显式使用只读的 ``.value``。
``None`` 区分大小写，并与既有 ``null`` 操作符不同。
可空语义检查和插件构建回归要求 SDK 1.18+，可通过 ``axiom.compilerPath`` 或构建脚本
``-CompilerPath`` 选择新编译器。AXI/dimport 动态 C ABI 仍禁止可空签名。

0.1.6 补齐 ``.axi``（Axiom接口声明文件 / Axiom Interface Declaration）的文件类型、
资源图标、签名高亮和打开/保存检查。AXI 只含以分号结束的标量函数声明，
没有 ``export``、函数体、类、全局变量或导入语句；参数最多四个，
参数类型为 int/float/bool/byte/str，返回值还允许 void。
插件通过临时 AXI 副本和库模式导入包装调用真实编译器，不加载库，不写项目产物，
不受同名源码遮蔽；错误行列对应原文件。新检查和构建回归需要 SDK 1.17+，
旧 SDK 会提示更新或设置 ``axiom.compilerPath``。
AXI 不能直接编译、运行或 AOT，应构建导入它的 ``.ax`` 应用。
VS Code 增加 ``axi-func`` 声明片段和 ``ax-import-axi`` 导入片段；
``lib_math$add`` 来源限定调用也有命名空间/函数高亮。
Windows 文件关联注册命令现包含 AXI，保留中英名称、完整扩展名显示及原值恢复。

0.1.4 使用各插件 ``resource`` 目录的 PNG/ICO 图标，覆盖插件自身及
``.ax``、``.axbin``、``.axasm``、``.symbol`` 文件。
VS Code 语言名称随界面语言显示为 Axiom源文件、Axiom编译二进制、Axiom字节码汇编、
Axiom导出符号，或对应的 Axiom Source File、Axiom Compiled Binary、
Axiom Bytecode Assembly、Axiom Export Symbols。
如果当前图标主题覆盖默认语言图标，可手动选择 ``Axiom File Icons`` 文件图标主题。
Visual Studio 使用同一资源的 ImageManifest 图标映射。

Windows 文件资源管理器可通过 VS Code 的 ``Axiom: Register Windows File Types`` 命令注册，
``axiom.fileTypeLanguage`` 支持 ``Auto``、``zh-CN``、``en`` 和 ``Both``。
关联只写当前用户 HKCU，图标复制到本地稳定目录，四种扩展名始终显示；不修改全局隐藏扩展名设置或 UserChoice。
原值备份后可用 ``Axiom: Restore Windows File Types`` 恢复。
Visual Studio 用户也可运行 ``IDEP/server/file-types.ps1``，传入其 ``resource/SICON.ico`` 路径；
``-Language Both`` 同时显示中英文，``-Action Restore`` 恢复。
如果系统已有明确的默认应用选择，需通过 Windows 打开方式选择相应编辑器。
注册不随插件启动自动执行，完整使用步骤见 ``IDEP/README.md``。

安装 Axiom SDK，将 ``axiomc`` 加入 PATH，或在用户设置中指定
``axiom.compilerPath``。``axiom.libraryPaths`` 为额外导入目录数组，
相对路径以当前检查文件的目录解析。

使用 Node.js 22 和 npm 打包：

.. code-block:: powershell

   cd IDEP/vscode
   npm install
   npm run package

在 VS Code 的扩展菜单选择从 VSIX 安装。未信任工作区不会启动检查。

编译、运行和 AOT
------------------------

0.1.2 的 VS Code 插件增加三个命令：``Axiom: Compile File``、
``Axiom: Run File``、``Axiom: Build AOT``，分别查找环境变量 ``PATH``
中的 ``axiomc``、``axiom``、``axiom-aot``。将 SDK 的工具目录加入 PATH 后重启编辑器即可，
不需要填写工具绝对路径。两种编辑器的自动诊断也使用相同的编译器查找规则。

在 VS Code 中先打开项目文件夹，再使用命令面板或文件右键菜单。
运行和 AOT 接受 ``.ax`` 或 ``.axbin``；源文件会先保存并编译，编译失败或取消时不会运行旧产物。
输出显示在任务终端中，可输入内容或停止任务。字节码和本机产物写入源文件目录，覆盖同名产物。
源码库支持编译及 AOT 共享库构建，不能直接运行；AOT 需要完整的原生工具链。
Visual Studio 当前提供高亮和自动诊断，这三个任务命令是 VS Code 功能。

如需覆盖默认查找，可设置 ``axiom.compilerPath``、``axiom.runtimePath``、``axiom.aotPath``，
或设置 ``AXIOM_COMPILER``、``AXIOM_RUNTIME``、``AXIOM_AOT``。
优先级为显式自定义设置、工具环境变量、PATH；保留默认工具名时仍允许环境变量覆盖。

Visual Studio
-------------

使用 Visual Studio 2022 扩展开发工具、.NET Framework 4.7.2
targeting pack 和 NuGet 还原依赖后构建：

.. code-block:: powershell

   node IDEP/prepare.js
   msbuild IDEP/visualstudio/Axiom.VisualStudio.csproj /restore /p:Configuration=Release

安装输出目录的 VSIX 并重启 IDE，通过打开文件或文件夹使用。
运行语言服务需要 Node.js 22。``AXIOM_NODE`` 可指定 Node.js 完整路径，
``AXIOM_COMPILER`` 可指定编译器完整路径；更改环境变量后重启 IDE。
打开文件夹时也支持 ``.vs/VSWorkspaceSettings.json`` 中的
``axiom.compilerPath`` 和 ``axiom.libraryPaths``。

检查边界
--------

编辑后清除旧诊断，保存后重新检查；尚未保存的新文件不检查。
导入文件使用磁盘内容，修改依赖后需要重新保存使用它的文件。
检查结果与编译器一致，通常一次报告第一个错误。
当前不提供补全、重命名或调试功能。每次检查限制 15 秒和 2 MiB 输出。

高亮支持关键字、类型、数字、单双引号字符串、转义、运算符和注释。
0.1.1 增加变量声明和引用、普通标识符、成员变量、函数声明和调用、泛型调用、
导入库名与命名空间，以及类和枚举声明名的分类。
例如 ``value total:int`` 中的 ``total`` 是变量，``func add:int`` 中的 ``add`` 是函数，
``import math`` 和 ``math::add()`` 中的 ``math`` 是库名或命名空间。
分类根据语法位置确定，普通标识符默认按变量处理，暂不做跨文件符号类型推断。
颜色由编辑器主题决定，某些主题可能为不同分类使用相同颜色。
``//`` 和 ``#`` 是行注释，``//=`` 保持为运算符。
0.1.3 补齐 ``case`` 和无操作语句 ``pass;`` 的关键字高亮；更新插件后重载编辑器窗口即可生效。
完整安装、设置、测试和手动验收步骤见 ``IDEP/README.md``。
