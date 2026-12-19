独立 Make 构建与安装
======================================

本章说明如何选择构建后端、并行数和安装位置。排查时保留失败阶段日志，先确认原生编译完成，再验证标准库编译与安装。

总构建现在默认优先使用 CMake/CTest；1.15.0 新增的独立 Make 构建仍可使用，
其 SDK、标准库、测试与安装不依赖 CMake/CTest。
``src/Makefile`` 是手写 GNU Make 规则，不再是含固定 WSL 路径的生成文件。
Windows 使用 ``src/Makefile.msvc``，由 NMake 直接调用 MSVC、LIB、LINK、MASM、RC。
两种语法分别维护入口，共用 ``tools/make/targets.mk`` 的目标和源码清单。
不是通过 make 再转调 CMake。

构建依赖
--------

默认后端需要 CMake 3.22.1 或更新版本及配套的 CTest；Windows 的 Visual Studio
生成器会使用 MSBuild。以下编译器依赖也适用于独立 Make 后端。

Linux/macOS 需要 GNU Make、Bash 4.4+、C++20 编译器、C 编译器、ar、as 和 ld。
Linux 已验证 GCC 11 与 GNU Make；macOS 提供 dylib、install_name、loader_path 规则，
但本机没有执行 macOS 实机回归。可通过 ``MAKE=gmake`` 选择 GNU Make，
``CC``、``CXX``、``AR`` 和 ``AS`` 选择工具，默认使用系统工具。
不支持 BSD Make 直接解析 GNU Makefile；macOS 如有需要应安装 GNU Make 和新版 Bash。

Windows 需要 PowerShell 7、x64 MSVC C++20 和 Windows SDK，包含 nmake、lib、link、ml64、rc。
推荐使用 x64 开发者终端；总脚本也可通过 vswhere 初始化安装好的开发环境。
独立 NMake 后端不需要 Ninja、MSBuild 或 CMake。NMake 不使用 GNU 的 -j，
而通过 MSVC /MP 按源文件并行编译核心与 AsmJit。
编译器和 SDK 属于开发依赖，运行安装后的 Axiom SDK 不需要这些工具。

独立 Make 后端的源目录和缓存目录不能带空白字符；会明确报错，不会生成错误路径。
安装目标目录和单独标准库输出目录可以带空格。
安装包依赖的 x64 系统运行库与原有构建一致；发布版本使用 Release。

推荐的一键入口
--------------

.. code-block:: powershell

   ./build.ps1 --debug -Jobs 4
   ./build.ps1 --release -j 8
   ./build.ps1 --config Release -Check
   $env:AXIOM_BUILD_SYSTEM = 'make'
   ./build.ps1 --release -j 8

.. code-block:: bash

   bash build.sh 4 --debug
   bash build.sh -j 8 --release
   bash build.sh -j8 --release
   bash build.sh --config Release --check
   AXIOM_BUILD_SYSTEM=make MAKE=gmake CXX=clang++ bash build.sh 4 --release

根目录和 src 下的入口等价。保留 --debug、--release、--config 及正整数并发数，
冲突或非法参数会失败。``-Check``/``--check`` 只检查环境，不编译和安装。

需要只编译和安装时，使用 ``pwsh -File build.ps1 --release --notest`` 或
``bash build.sh --release --notest``。CMake、GNU Make 与 NMake 都会跳过测试程序及
测试辅助库的编译，也不执行测试；仍会构建 SDK、命令行工具、示例扩展、生成标准库并安装。
此选项从第一次构建开始生效，Release 的引导构建也不编译测试。
直接使用 GNU Make 或 NMake 时，应在 ``all`` 和 ``install`` 阶段都传入 ``NOTEST=1``；
直接使用 CMake 时传入 ``-DBUILD_TESTING=OFF``，测试目标不会进入默认构建及标准库依赖链。
不带 ``--notest`` 的总构建会重新启用测试。旧缓存中已经生成的测试文件不会因此被删除。

链接时优化
----------

``--lto`` 显式开启链接时优化，默认关闭；可以与 ``--notest``、``--with-pdb`` 组合：

.. code-block:: powershell

   ./build.ps1 --release --lto --notest -j 8

.. code-block:: bash

   bash build.sh --release --lto --notest -j 8

CMake 后端使用 ``-DAXIOM_WITH_LTO=ON``，检查当前 C/C++ 工具链是否支持 IPO，
不支持时配置失败并给出原因，不会静默退回普通编译。
GNU Make 使用编译和链接参数 ``-flto``；NMake/MSVC 使用 ``/GL``、``/LTCG``，
关闭增量链接。直接使用 Make 时传入 ``WITH_LTO=1``，与 ``NOTEST=1`` 独立设置。
LTO 同时传给 Release 引导和最终构建。保留缓存后改变 LTO 设置会触发相应重编译；
不带参数的后续总构建会明确恢复为关闭状态。

这里的 ``build --lto`` 用于 SDK 的 C/C++ 二进制构建。
Axiom 程序另用 ``axiomc --lto`` 合并普通库并裁剪未引用的函数，见 :doc:`language-lto`。
两者也不替代 ``axiom-aot -O``，性能收益需按实际程序测量。

工具与测试源码目录
------------------

SDK 原生运行库自包含构建
------------------------------------------------------------

从 1.29.0 开始，总构建不再依赖根目录的 ``stdlib/``，也不从 ``dist`` 借用预编译库。
CMake、GNU Make 和 NMake 都直接编译 SDK 自有的三个源文件：

* ``src/src/cpp/runtime/native_stdlib.cpp``：VM/AOT 内置函数的原生支持。
* ``src/src/cpp/runtime/native_system.cpp``：内部 MessageBox、INI 配置实现。
* ``src/src/cpp/runtime/native_system_abi.cpp``：路径、配置和系统接口的 C ABI。

三者仍组成 ``AxiomStd.dll``、``libAxiomStd.so`` 或 ``libAxiomStd.dylib``，
供 VM 和 AOT 使用；解除旧源码目录依赖不代表删除这个运行库。
公开兼容头文件位于 ``src/Clib/include/AxiomStd.hpp``，随 SDK 同时安装到
``include`` 和 ``bin/include``。内部 ``native_system.hpp`` 不安装为公开 C++ API。
旧实体库的 String、List、File 等 C++ 包装实现不再参与 SDK 编译。
Axiom 源码标准库 ``src/std`` 仍在原生工具完成后编译并打包。

全新工作区可以直接执行：

.. code-block:: text

   ./build.ps1 --release --notest -j 8
   bash build.sh --release --notest -j 8

不使用 ``--notest`` 时仍执行测试；不需要恢复已删除的实体库目录。
``sdk_native_system_abi`` 验证路径、INI 往返、参数错误、线程局部错误状态及简记导出接口。

SDK 工具源码
------------------------------------------------------------

SDK 工具的 C++ 源码位于 ``src/tool/``，原生 C/C++ 测试位于 ``src/src/cpp/tests/``，
脚本和语言实验输入位于 ``src/tool/tests/``。CMake、GNU Make、NMake、源码格式检查和
诊断文档生成器均使用新的目录布局；根目录 ``tools/`` 继续存放构建及维护脚本。
安装后的辅助汇编器、链接器仍位于 ``bin/tools/``，不要把源码目录改名与安装布局混淆。
迁移不会改变测试执行方式，``--notest`` 仍控制测试程序的编译与执行。

构建帮助与打包选项
------------------

``--help`` 显示构建用法并退出。构建成功后默认清理缓存；
加上 ``--save-cache`` 可保留所选配置及 Release 的引导缓存。

SDK 构建格式版本记录在 ``tools/build-cache-version.txt`` 中，当前为 3。
每个配置和引导缓存保存自己的 ``.axiom-build-version`` 文件。
PowerShell、Bash、GNU Make、NMake 和 CI 会在实际构建前检查版本。
缺少有效标记或版本低于当前值时，仅重新创建相应的缓存目录；
版本相同可复用缓存，版本更高则报错并保留缓存。
当更改构建目录结构、对象文件清单或其他不兼容的构建格式时，需要递增该整数。
它与 Axiom SDK 发布版本独立。
``--add-docs`` 会在安装后将 HTML、FTS、RST、源码实验和版本说明复制到
``dist/docs``。PowerShell 和 Bash 均支持这三个选项。

.. code-block:: powershell

   ./build.ps1 --release --save-cache --add-docs

Windows WiX 安装包
------------------

Windows 上可使用 ``--build-wix``（或 ``build_wix``）构建 MSI。
先正常构建并安装 SDK，再从 ``src`` 目录调用 Python 生成 WiX 源文件，
然后调用 WiX Toolset v3 的 ``candle.exe`` 和 ``light.exe``：

.. code-block:: powershell

   ./build.ps1 --release --build-wix
   ./build.ps1 --release --wix-update

产物位于 ``src/dist/wix``，包括 ``axiom.wxs``、``axiom.wixobj`` 和
``axiom.msi``。链接使用 ``WixUIExtension`` 和 ``zh-cn``。
``--wix-update``（或 ``wix_update``）另外向生成器传入 ``--update``，
递增 ``src/build.json`` 的安装包版本并轮换 ProductCode。若生成、汇编或
链接失败，脚本恢复构建前的配置。MSI 的文件清单由 ``src/build.json`` 控制。
WiX 选项在非 Windows 环境中会在构建前报错。

Windows 调试符号
----------------

用 MSVC 构建 SDK 时，可在 Debug 或 Release 加上 ``--with-pdb``：

.. code-block:: powershell

   ./build.ps1 --release --with-pdb -j 8

CMake 和 NMake 会把工具及 DLL 的链接器 PDB 安装在对应二进制旁边，
例如 ``src/dist/bin/axiom.pdb`` 和 ``src/dist/bin/AxiomCore.pdb``。
Release 仍使用 Release 优化。直接使用 CMake 时传入
``-DAXIOM_WITH_PDB=ON``，直接使用 NMake 时传入 ``WITH_PDB=1``。
Windows 上的 Git Bash 可以通过 ``bash build.sh --release --with-pdb`` 调用
PowerShell 入口。Linux 和 macOS 构建会拒绝该选项。

并行数与构建后端
----------------

PowerShell 的 ``-j 8`` 是 ``-Jobs 8`` 的别名；Bash 支持 ``-j 8``、``-j8``，
并保留原有位置数字写法。并行数必须是正整数。
默认是 Debug；``AXIOM_BUILD_JOBS`` 可设置默认并发数。
也兼容旧的 CMAKE_BUILD_PARALLEL_LEVEL 环境变量名。

AXIOM_BUILD_SYSTEM 默认为 auto：发现 cmake 时使用 CMake 和 CTest，
没有 cmake 时回退 GNU Make/NMake。设为 cmake 或 make 可以显式指定后端。
配置、编译或测试失败时，脚本会停止。启用测试时需要 CTest。
CMake 编译使用 --parallel 传递并行数；Make 后端保留 -j 和 MSVC /MP。
CMake 缓存单独存放在 src/build-cmake/平台/Debug 或 Release，成功后清理，
并与 Bash/PowerShell 共用目录锁；拒绝把符号链接或目录联接当作缓存。
若进程被强制终止而遗留 src/.build-cmake.lockdir，确认没有构建运行后再移除该锁目录。

Debug 直接使用 C++ 运行时。Release 先构建独立 C++ 引导编译器和 AOT，
再编译 crc32、numeric、text、classify 为真实 primitives.obj/o，
最后构建链接该 object 的完整 SDK。默认仍按已有性能策略使用较快的 C++/CRC 查表，
不会因为更换构建系统而强制切换慢的细粒度实验内核。
原生 SDK、工具和测试程序全部完成后才编译 Axiom 标准库。
测试失败不安装到目标 dist；成功后安装到 src/dist，并清理本轮配置及引导缓存。
失败缓存保留便于诊断；不要删除其他任务正在使用的目录。

直接使用 make
-------------

.. code-block:: bash

   make -C src -j4 MODE=Release all
   make -C src MODE=Release test
   make -C src MODE=Release install PREFIX=/path/to/sdk
   make -C src MODE=Release clean

.. code-block:: text

   cd src
   nmake /f Makefile.msvc MODE=Release JOBS=4 all
   nmake /f Makefile.msvc MODE=Release test
   nmake /f Makefile.msvc MODE=Release install PREFIX=D:\AxiomSDK
   nmake /f Makefile.msvc MODE=Release clean

all 编译 SDK 和标准库；test 在 all 完成后执行回归；install 先测试再复制。
native 只构建原生目标，stdlib 等待 native 完成；runtime-object 构建引导工具及 Axiom object。
GNU 缓存位于 src/build-make/平台/模式，NMake 位于 src/build-nmake/windows/模式。
平台目录固定使用 windows、linux、macos，按运行构建工具的系统自动选择；
PowerShell 和 Bash 的 CMake 入口在同一平台共用相同目录。
自举工具和运行时 object 也放在对应的平台目录内，--save-cache 只保留当前平台缓存；
默认清理只删除当前平台的本次构建目录，不删除其他平台或旧布局缓存。
旧布局不自动迁移，首次切换后会重新构建；同一后端的构建锁仍然保留，
避免其构建入口并发写入共享的安装输出。
非 SDK 的 PowerShell 构建同样使用 build-pwsh/平台/模式。
GNU Make 有对象级头文件依赖；NMake 核心与 AsmJit 按批次编译，并跟踪头文件和配置。
不要同时在同一缓存中运行多个构建。调整编译器或自定义编译参数后先 clean。

直接 all 默认编译所选优化级别的 C++ 运行时；要完整执行 Release 自举流程，
推荐使用一键 --release。手工流水线可以先用 RUNTIME_REWRITE=0 和
BUILD=build-make/平台/bootstrap 或 build-nmake/windows/bootstrap 执行 runtime-object，
再以 RUNTIME_REWRITE=1、RUNTIME_OBJECT=生成的绝对路径构建最终目标。
Make 变量不是 CMake 的 -D 选项，不能混用。

安装内容与验证
--------------

安装包含六个主工具、tools 下的汇编/链接占位工具、AxiomCore 和 AxiomStd 动态库、
开发用静态/导入库、公开 C/C++ 头文件、实体标准库头文件及 Axiom 源码、AXBIN、symbol、axdb。
Windows 八个工具仍嵌入 SICON.ico；Linux 使用 SONAME 和相对 ORIGIN 运行路径，
复制或移动 SDK 后不依赖原来的构建目录。不会把测试程序装入正式 bin。

Make 回归覆盖原来的原生语言、字节码、JIT、AOT、C ABI 和标准库可运行测试组，
并使用真实编译器验证 C++ AOT、动态库导出和隔离安装包。
依赖缺失源码的 practical 测试及原先未注册的测试保持未注册，不伪造通过。
原有 .cmake 驱动的测试保留给 CMake 兼容工程；新 Make 的对应安装、C++ AOT、
标准库和命令行检查由独立 Bash/PowerShell 驱动，不运行 cmake -P。

完整的不依赖验证入口会把 cmake 和 ctest 替换为一调用就失败的测试程序：

.. code-block:: powershell

   ./tools/make/verify.ps1 -Mode Release -Jobs 4

.. code-block:: bash

   bash tools/make/verify.sh Release 4

它们把产物安装到隔离目录，删除构建缓存后再用安装后的编译器和 AOT 生成并运行原生程序，
验证没有隐含依赖。本次已在 Windows 和 Linux 验证 Debug/Release 流水线。

CMake 默认入口
--------------

原 CMakeLists.txt、cmake 模块和 CTest 注册用于默认构建，也支持直接运行
cmake -S src -B 路径等命令。标准库继续在全部原生目标完成后编译，测试通过后才安装。
tools-refuse 等可选独立旧项目保留原构建方式。已有旧缓存不迁移、不删除，也不复用为新缓存。

构建失败诊断
------------

PowerShell 和 Bash 构建入口保留编译器、汇编器、链接器及测试程序的标准输出和错误输出。
失败摘要显示阶段、工具退出码、执行目录、完整参数以及保留的构建缓存路径。
CMake、GNU Make 和 NMake 自举与正式构建均使用此诊断。失败后停止后续安装，
可根据摘要重新执行命令并检查缓存中的中间产物。WiX 各阶段也报告失败命令。

原生 C/C++ 测试源码统一放在 src/src/cpp/tests/，Axiom 测试输入和脚本保留在 src/tool/tests/。
CMake、GNU Make 和 NMake 均从新目录编译测试。构建缓存格式升级到 3。
