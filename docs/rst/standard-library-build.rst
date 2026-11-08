独立编译标准库
==============

本章说明如何在 SDK 已可用的前提下独立更新标准库。默认模块以 tools/stdlib-modules.txt 为准，构建和分发应核对同一份清单。

标准库编译脚本统一放在仓库根目录的 ``tools``，``src/std`` 只存放库源码。
PowerShell 和 Bash 共用 ``stdlib-modules.txt`` 清单，直接调用编译器，不依赖 CMake。
独立编译需要已经构建好的 SDK，以及对应平台的 AxiomStd 动态库。
脚本不会重新构建编译器或原生动态库。

PowerShell 7 入口::

   ./tools/compile-stdlib.ps1
   ./tools/compile-stdlib.ps1 -Compiler ./src/dist/bin/axiomc.exe -LibraryDirectory ./src/dist/bin -OutputDirectory ./out/std

Bash 入口（不依赖 PowerShell）::

   bash tools/compile-stdlib.sh
   bash tools/compile-stdlib.sh --compiler ./src/dist/bin/axiomc --library-directory ./src/dist/bin --output ./out/std

默认使用 ``src/dist/bin`` 内的编译器和库搜索目录，产物放在其中的 ``std``。
脚本自身的位置不依赖当前工作目录；显式传入的相对路径以调用目录为准。
带空格的路径需要使用引号。

模块与安全检查
--------------

``tools/stdlib-modules.txt`` 每行一个模块名，按依赖顺序编译，默认包含
``pathlib``、``text``、``numbers``、``encoding``、``hash``。
空行和以 ``#`` 开头的行会被忽略。重复、非法名称、缺少源码和空清单会报错。
PowerShell 可使用 ``-Manifest``、``-SourceDirectory``；Bash 对应
``--manifest``、``--source`` 来指定其他清单和源码目录。

CMake 默认构建使用以下工程入口；独立 Make 后端继续直接调用脚本::

   cmake -DCOMPILER=/sdk/bin/axiomc -DSOURCE_DIRECTORY=/repo/src/std -DLIBRARY_DIRECTORY=/sdk/bin -DOUTPUT_DIRECTORY=/out/std -P tools/compile-stdlib.cmake

输出包括 ``.axbin``、``.symbol``，以及编译器生成的可选 ``.axdb``。
同一输出目录有进程锁，不允许同时编译。输出目录不能是源码目录。
新脚本使用原子创建的 ``.compile-stdlib.lockdir``；异常终止后，
确认无编译进程再手动移除遗留锁目录。兼容 CMake 构建应使用独立的输出目录。
所有模块先在临时目录编译，全部成功后才发布；编译失败不替换旧库，保留临时目录用于诊断。
发布时的多文件复制不是原子事务，因此不要同时运行依赖这些正在更新的库的程序。
成功后只清理本次临时目录，以及相应模块已过期的调试文件，不删除其他模块。

总构建与打包
------------

总构建在全部原生 SDK、工具和测试程序完成后调用对应平台的独立脚本，
不再调用 ``src/std/compile.ps1``，也不要求 Linux 安装 PowerShell。
Make 使用 ``stdlib`` 目标；CMake 的 ``axiom_system_library`` 和
``axiom_pathlib_library`` 目标仅为旧工程兼容保留。
标准库仍属于默认构建和安装包，包含原有源码、字节码、符号表及原生动态库。

Windows 软件图标
----------------------

Windows 总构建使用 ``src/resource/axiom.rc``，将 ``src/resource/SICON.ico``
嵌入 axiom、axiomc、axiom-aot、axiom-debug、axbin-dump、axbin-as、axiom-as
和 axiom-ld。替换 ICO 后重新构建即可更新图标；资源编号为 1。
程序仍是控制台程序，安装包直接包含已嵌入图标的 EXE，不需要额外部署 ICO。
Linux/macOS 不编译 Windows RC 资源，也不需要 Windows 资源编译器。
Windows 回归检查每个工具的图标组及全部图像数据与原 ICO 一致。
