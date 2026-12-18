独立编译标准库
==============

SDK 先构建原生工具与 AxiomStd 动态库，再把 ``src/lib/axbuild.ax`` 编译为
字节码，并在 ``src/std`` 执行 ``axbuild build``。构建工具使用内置 I/O
和 AxiomStd 的路径接口，可在标准库字节码尚未生成时启动。

``src/std/AXFILE`` 登记库项目，``.axproj`` 声明源文件、输出和选项。
库之间的依赖由 AXFILE 的 ``deps`` 字段指定，axbuild 按依赖顺序构建。

SDK 已可用时，可单独构建标准库。PowerShell 7 与 Bash 入口分别为::

   ./tools/compile-stdlib.ps1 -OutputDirectory ./out/std
   bash tools/compile-stdlib.sh --output ./out/std

默认使用 ``src/dist/bin`` 中的工具，产物写入其 ``std`` 子目录。
PowerShell 的 ``-Compiler``、``-Runtime``、``-SourceDirectory`` 分别对应 Bash 的
``--compiler``、``--runtime``、``--source``。路径含空格时需要加引号。

总构建与打包
------------

CMake、GNU Make 和 NMake 在原生工具构建之后执行标准库项目。
脚本使用 ``--compiler`` 选择本次生成的编译器，并用 ``--output-dir``
让所有库先写入临时目录。全部成功后才发布字节码、符号表和可选的调试文件。
同一输出目录的构建由进程锁保护。失败时保留旧产物和临时目录。
标准库继续随 SDK 安装。Windows 使用 ``--add-docs --build-wix`` 时，
WiX 将已复制到 ``dist/docs`` 的文档纳入安装包。

Visual Studio 构建会清理 SDK 自定义目标中指向旧构建位置的 MSBuild
状态标记，避免迁移 Release 缓存后触发 MSB8028。

Windows 软件图标
----------------------

Windows 总构建使用 ``src/resource/axiom.rc``，将 ``src/resource/SICON.ico``
嵌入 axiom、axiomc、axiom-aot、axiom-debug、axbin-dump、axbin-as、axiom-as
和 axiom-ld。替换 ICO 后重新构建即可更新图标；资源编号为 1。
程序仍是控制台程序，安装包直接包含已嵌入图标的 EXE，不需要额外部署 ICO。
Linux/macOS 不编译 Windows RC 资源，也不需要 Windows 资源编译器。
Windows 回归检查每个工具的图标组及全部图像数据与原 ICO 一致。

标准库构建诊断
------------

标准库编译失败会显示 axiomc 原始错误（包括源码位置），以及 axbuild 的目标名称、
项目文件、失败命令和退出码。外层脚本同时显示标准库编译阶段和保留的暂存目录。
源码与字节码暂存目录分离时，inline/const 库优先使用符号表旁边的源码，
缺失时继续按当前导入查找目录寻找同名 .ax 文件；所有目录均缺少源码时仍报错。
