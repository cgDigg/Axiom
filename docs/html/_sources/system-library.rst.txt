跨平台系统标准库（1.10.0）
============================================================

本章说明系统能力的 Axiom 包装、C ABI 与共享库部署。运行时需要完整的 AxiomStd；可选 Axiom 包装是否安装仍由源码和模块清单决定。

本版本将 C++ 实体类型、系统功能和 AOT 原生标准库实现统一为一个共享库：
Windows 为 ``AxiomStd.dll``，Linux 为 ``libAxiomStd.so``，macOS 为 ``libAxiomStd.dylib``。
不再单独构建 ``AxiomNative`` 或 ``AxiomSystem``，不提供静态标准库实现。
Windows 的 ``AxiomStd.lib`` 仅为 DLL 导入库，不包含标准库的静态实现。
SDK 的编译器、VM/JIT、AOT 编译过程继续使用现有 ``AxiomCore`` 结构。
Axiom 封装保留在 ``std`` 命名空间，系统实现通过 C ABI 调用共享库。

MessageBox
--------------------------------------

.. code-block:: text

   from std import system;
   func main:int(){
       value result:int=std::MessageBox("Axiom","是否继续？",3);
       if result<0;{return 1;}
       return 0;
   }

签名为 ``std::MessageBox(title:str,text:str,kind:int):int``。
``kind``：0 信息、1 警告、2 错误、3 是/否确认；图标和按钮外观由平台后端决定。
返回 1 表示确定/是，0 表示取消/否，-1 表示无图形会话或后端，
-2 表示后端执行失败，-3 表示参数无效。标题和内容不再有语言层面的 512 字节限制，仍须满足平台后端约束。
失败后立即调用 ``std::system_error():str`` 获取线程局部错误信息；
它本身不清除错误，下一次系统库操作会清除或替换错误。

Windows 使用 UTF-8 转 UTF-16 后调用 ``MessageBoxW``。
Linux 需要图形会话及 ``zenity`` 或 ``kdialog``，依次查找；无后端时返回 -1，
不会安装软件，也不会偷偷改用终端提示。macOS 使用系统 ``/usr/bin/osascript``。
外部程序通过独立参数启动，不将标题或内容拼接成 shell 命令或 AppleScript 源码。
弹窗是同步调用，用户关闭前会阻塞当前线程；Linux 桌面工具来自用户的 ``PATH``。

配置文件
--------------------------------------

.. code-block:: text

   from std import system;
   func main:int(){
       value config:std::Config=std::Config("settings.ini");
       if not config.set("app","title","Axiom");{return 1;}
       if not config.set_int("app","width",800);{return 2;}
       if not config.set_bool("app","enabled",true);{return 3;}
       value title:str=config.get("app","title","Untitled");
       value width:int=config.get_int("app","width",640);
       value enabled:bool=config.get_bool("app","enabled",false);
       if config.has("app","obsolete");{config.erase("app","obsolete");}
       return 0;
   }

``std::Config(path:str)`` 保存配置路径，不持有外部资源。
各方法的前两个参数都是 ``section:str,key:str``：

* ``get(section,key,fallback:str):str``：读取字符串，缺失时返回默认值；解析/IO 错误返回空串。
* ``get_int(section,key,fallback:int):int``：严格读取十进制整数，缺失或错误返回默认值。
* ``get_bool(section,key,fallback:bool):bool``：接受 ``true/false/1/0``，缺失或错误返回默认值。
* ``set(section,key,value:str):bool``、``set_int(...,value:int):bool``、
  ``set_bool(...,value:bool):bool``：立即读取、更新并保存文件，成功返回 true。
* ``has(section,key):bool``：是否存在键；错误时为 false。
* ``erase(section,key):bool``：删除并保存，键不存在或失败返回 false。

这些返回值需要配合 ``std::system_error()`` 区分默认值、缺失和错误。
每次方法调用重新读取文件，没有隐藏的待保存状态；路径相对当前工作目录，语言侧使用 UTF-8。
缺失文件视为空配置，第一次写入创建文件；不会自动创建父目录。

格式和安全边界
--------------------------------------

配置采用分节 INI，空节名代表文件开头的默认节，示例：

.. code-block:: ini

   [app]
   title=Axiom
   width=800
   enabled=true

支持 UTF-8 BOM、LF/CRLF、整行 ``#`` 或 ``;`` 注释、重复键最后一项覆盖。
按第一个 ``=`` 分隔键值；键名和节名必须有效，值中的空格、等号和 Unicode 字节保留。
值支持 ``\\``、``\n``、``\r``、``\t`` 转义，未知转义及格式错误明确失败。
单文件最多 1 MiB，Axiom 字符串参数和返回值使用动态 str，整数范围仍为 ±4294967296。
整数和布尔读取会忽略值两端的空格，字符串读取保留这些空格。
不支持 INI 变量展开、内联注释、加密或密码存储。

保存使用同目录独占临时文件并替换目标；写入或替换失败不先截断原文件。
输出按节/键排序，注释、原始排版和文件元数据不保证保留；POSIX 临时文件权限为 0600。
同进程 C ABI 更新串行化，但多个进程的读改写没有事务锁，仍可能后写覆盖先写。
独立 C++ ``Config`` 对象需调用方自行同步；不保证断电后的目录项持久性。

C++ 接口
--------------------------------------

.. code-block:: cpp

   #include <axiom/system.hpp>
   Axiom::Std::Config config;
   config.load("settings.ini");
   config.set("app", "width", "800");
   config.save("settings.ini");
   auto width = config.getInt("app", "width", 640);
   auto result = Axiom::Std::messageBox("Axiom", "Hello");

C++ 使用 ``Config::load/save/get/getInt/getBool/set/has/erase``；错误抛出 ``Axiom::Std::Error``。
``load`` 失败保持对象原状态。链接 CMake 目标 ``Axiom::Std``，运行时部署共享库，
不需要 .NET、Python 或 Java；C++ ABI 客户端需使用兼容的编译器和运行库。
独立构建 ``stdlib`` 也只生成同一个共享库；Axiom C ABI 头文件为 ``AxiomStd.hpp``。

总构建与部署
--------------------------------------

.. code-block:: powershell

   pwsh -File ./build.ps1 -Jobs 8

.. code-block:: bash

   bash ./build.sh 8
   # 或 bash src/build.sh 8

需要 CMake 3.22.1+、C++20 编译器和平台汇编/链接工具。
PowerShell 的缓存目录是 src/build-pwsh，Bash 的缓存目录是 src/build-bash。
构建使用指定并行数，自动构建共享库，编译 std/system.ax 和 std/string.ax，
执行测试并安装到 src/dist，成功后清理本入口的构建缓存。
Bash 的 --check 或 PowerShell 的 -Check 仅检查构建环境。
Bash 可通过环境变量 AXIOM_INSTALL_PREFIX 指定安装目录，默认仍为 src/dist。

部署 Axiom 程序时，需要对应平台的 ``AxiomStd`` 共享库，以及使用到的
``std/system.axbin`` 和 ``std/system.symbol``；编译器头文件位于 ``bin/include``。
运行器会在程序目录、其 ``std`` 子目录及 SDK 可执行程序目录查找裸依赖名。
AOT 输出通过原生桥调用同一个共享库，不嵌入 VM；第三方任意 C 扩展仍不因此获得 AOT 支持。
原生程序应把共享库放到可执行文件旁或配置系统动态库查找路径。
Linux 可使用 ``LD_LIBRARY_PATH=./src/dist/bin``，macOS 使用对应的动态库查找设置。

验证覆盖 Windows x64 和 Ubuntu 22.04 x86-64 的配置读写、VM 调用、真实原生 AOT 调用，
以及 Linux 无图形会话和模拟桌面后端参数/返回码。
自动测试不会打开真实弹窗；macOS 后端为跨平台实现，尚未在真实 macOS 上验证。
