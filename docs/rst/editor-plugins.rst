编辑器插件
==========

仓库的 ``IDEP/`` 提供 VS Code 与 Visual Studio 2022 x64 插件源码。
两个插件共用 TextMate 高亮和 LSP 服务，识别 ``.ax`` 文件，
打开或保存时调用 ``axiomc`` 提供编译期语法、类型错误及警告。
检查不会运行用户程序，临时编译产物在检查结束后删除。

VS Code
-------

安装 Axiom SDK，将 ``axiomc`` 加入 PATH，或在用户设置中指定
``axiom.compilerPath``。``axiom.libraryPaths`` 为额外导入目录数组，
相对路径以当前检查文件的目录解析。

使用 Node.js 22 和 npm 打包：

.. code-block:: powershell

   cd IDEP/vscode
   npm install
   npm run package

在 VS Code 的扩展菜单选择从 VSIX 安装。未信任工作区不会启动检查。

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
完整安装、设置、测试和手动验收步骤见 ``IDEP/README.md``。
