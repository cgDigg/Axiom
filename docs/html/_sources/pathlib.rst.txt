路径标准库 pathlib
==================

本章说明路径文本操作与文件系统存在检查的区别。路径拼接成功并不表示目标存在；部署时同时核对 Axiom 包装和 AxiomStd 依赖。

``pathlib`` 是随 SDK 构建、安装的实体标准库，所有函数位于 ``std::pathlib``。
实现位于现有 AxiomStd 动态库，不增加独立 DLL，也不静态链接标准库。

.. code-block:: text

   from std import pathlib;
   func main:int(){
       value path:str=std::pathlib::join("assets","config.ini");
       if std::pathlib::is_file(path);{return 0;}
       if std::pathlib::error()!="";{return 2;}
       return 1;
   }

接口
----

* ``exists(path:str):bool``：目标存在，包含文件、目录和其他文件系统对象。
* ``is_file(path:str):bool``：目标是普通文件。
* ``is_dir(path:str):bool``：目标是目录。
* ``filename(path:str):str``：取最后一个路径分量，不查询磁盘。
* ``parent(path:str):str``：取父路径，不查询磁盘；单个文件名返回空串。
* ``join(left:str,right:str):str``：按宿主系统路径规则连接；右侧绝对路径可以替换左侧，
  不适合直接拼接未经验证的沙盒路径，不消除 ``..``。
* ``error():str``：最近一次系统库操作的线程局部错误；与 ``std::system_error`` 共用。
* ``extension(path:str):str``：最后一个扩展名（含点），archive.tar.gz 返回 .gz。
* ``stem(path:str):str``：移除最后扩展名的文件名，archive.tar.gz 返回 archive.tar。
* ``absolute(path:str):str``：返回基于当前目录的绝对路径并做词法规范化，不检查存在性。
* ``is_absolute(path:str):bool``：按当前平台判断是否为绝对路径，不查询磁盘。

extension/stem 遵循 std::filesystem 规则，隐藏文件 .profile 的扩展名为空。
absolute 的词法消除 .. 不解析符号链接，不等价于 realpath，也不能用作沙盒安全检查。

查询跟随符号链接；断开的链接、目标不存在或中间分量不是目录返回 false，错误为空。
权限不足、IO 故障等返回 false 并设置错误。字符串操作失败返回空串并设置错误。
每次操作清除上一次错误，``error()`` 本身不清除；请立即读取它以区分不存在和失败。
查询是瞬时状态，不保证后续打开文件仍然成功，也不能用于替代访问控制。

路径使用 UTF-8，不再施加 512 字节文本限制，实际路径长度受操作系统约束；
不支持内嵌 NUL。相对路径基于进程当前工作目录。Windows 支持系统的反斜杠与正斜杠，
Linux/macOS 的反斜杠是普通字符。大小写、符号链接和权限规则由文件系统决定。
路径查询函数不修改文件系统。Path 类还提供 read_text 与 write_text；目录创建、删除及重命名由 std::os 提供。

构建和部署
----------

编译器从实际可执行文件所在目录的 ``std`` 子目录查找标准库。
因此将 SDK 的 ``bin`` 加入 PATH 后，可以在项目目录直接执行
``axiomc axbuild.ax``；项目目录不需要复制一份 ``std``。
这与使用编译器的绝对路径调用具有相同的查找行为。
如果仍然报告 ``standard library not found: pathlib``，请在 PowerShell 中用
``Get-Command axiomc -All`` 检查是否调用了旧版编译器，并核对该编译器旁是否有
``std/pathlib.ax`` 或配套的预编译库。升级时应一并更新 SDK 的标准库文件。

PowerShell 总构建 ``./build.ps1 --debug`` 或 ``--release``，Bash 使用
``./build.sh --debug`` 或 ``--release``。全部原生 SDK/工具/测试程序构建完成后，
``axiom_pathlib_library`` 自动使用本次 axiomc 编译 ``src/std/pathlib.ax``。
标准库不再是需要用户另行复制的可选附件。

安装包含 ``bin/std/pathlib.ax``、``pathlib.axbin``、``pathlib.symbol``、
``bin/include/AxiomStd.hpp`` 及平台对应的 AxiomStd.dll/libAxiomStd.so/libAxiomStd.dylib。
Windows 的导入库也按现有 SDK 安装规则分发。VM/混合 JIT 和原生 AOT 使用同一个动态库；
不支持系统调用的严格纯 JIT 模式仍遵循原有拒绝规则。

C++ 可包含 ``AxiomStd.hpp`` 并动态链接 AxiomStd，调用 ``path_exists``、
``path_is_file``、``path_is_dir``、``path_filename``、``path_parent``、``path_join``，
用 ``system_error()`` 查询错误。返回文本在同线程下一次返回文本的系统库调用前有效。
部署程序时必须同时携带 AxiomStd 和 pathlib 的 AXBIN/符号文件。

测试覆盖普通文件、目录、缺失路径、中间分量错误、UTF-8 文件名、链接（权限允许时）、
输入和结果容量、错误重置、VM/混合 JIT 封装、AOT 汇编生成和原生执行，
以及真实安装后导入运行。Windows 和 Linux 均有回归；macOS 使用同一 C++ 路径实现，
本次未在 macOS 机器上验证。
