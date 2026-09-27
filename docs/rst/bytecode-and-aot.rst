字节码、反汇编与 AOT
====================

查看 AXBIN
----------

``axiomc`` 生成 AXBIN 1.2 字节码。可以使用反汇编器检查函数和指令：

.. code-block:: powershell

   src\dist\bin\axbin-dump.exe program.axbin

反汇编器会在引用型指令后附加解析结果。``constant`` 显示常量池索引、类型和值，
``call`` 和 ``LCALL`` 显示函数表索引、函数名与完整简记符号。例如：

.. code-block:: text

        2  constant          1 0 0  ; constant[1] = int(20)
        4  call              2 2 0  ; function[2] first _Ffirstifi

字符串中的换行、制表符、反斜杠和双引号会转义显示，避免破坏每条指令一行的格式。

常见指令包括：

* ``constant``：把常量池中的值压栈。
* ``LLCL`` / ``SLCL``：读取或写入局部变量槽。
* ``call`` / ``RET``：调用和返回。
* ``BR`` / ``jump``：条件分支和无条件跳转。
* ``new_object``、``load_member``、``store_member``：对象操作。
* ``make_array``、``load_index``、``store_index``：数组操作。
* ``try_begin``、``try_end``、``throw_value``：异常处理。

16 槽直达优化
-------------

每个函数的前 16 个局部变量槽可以由优化指令直接寻址，槽编号范围是 0 到 15。
当表达式两侧和结果都位于这个窗口内时，编译器会把读取、运算和写回融合成一条
指令。例如 ``LADD 0 1 2`` 表示读取槽 0 和槽 1，执行加法并把结果写入槽 2。

所有基础运算都有对应形式：``LADD``、``LSUB``、``LMUL``、``LDIV``、``LMOD``、
``LNEG``、``LEQ``、``LNE``、``LLT``、``LLE``、``LGT``、``LGE``、``LAND`` 和
``LOR``。此外：

* ``LCALL function argc result`` 从栈上取得参数，但将调用结果直接写入 ``result`` 槽。
* ``LIFJUMP condition true_target false_target`` 直接读取布尔槽并选择跳转目标。

槽编号超过 15、操作数不是局部变量或必须保留短路求值时，编译器自动使用原有栈
指令，因此 16 槽窗口不会限制函数可拥有的局部变量总数。

每条指令固定为 16 字节。文件包含 CRC32 校验；运行器在执行前验证版本、节边界、
索引、函数范围和控制流目标。

生成 C++20
-----------

``axiom-aot`` 接受已经编译的 ``.axbin``，生成配套的 C++ 源文件与头文件：

.. code-block:: powershell

   src\dist\bin\axiom-aot.exe program.axbin -o program.cpp --header program.hpp

可以通过 ``-I`` 或 ``--header-dir`` 添加 AOT 所需的头文件搜索目录。AOT 输入必须是
预编译 AXBIN；源码需要先交给 ``axiomc`` 完成语法和类型检查。

非标准依赖会生成双引号形式的本地头文件包含。Axiom ``.axbin`` 库通过其 AOT
简记符号（例如 ``_Faddiii``）完成直接调用，C 扩展则根据 AXBIN 签名直接调用头文件声明的 ``extern "C"``
符号。跨 AOT 库边界当前支持基础标量、``str`` 和 ``string``。

库模式还会把 ``.symbol`` 中可由基础 C++ 类型表达的顶层公开函数生成为真实的
``extern "C"`` 导出。例如 ``ms|function|_Fmsi|int|`` 会在 DLL/共享库中导出
``_Fmsi``。检测到同名 ``.symbol`` 却未指定 ``--library`` 或 ``-LIB`` 时，生成器
会拒绝误生成可执行入口并给出库模式提示。

库实现文件自动定义 ``AXIOM_AOT_BUILD_LIBRARY`` 以启用导出属性；普通调用方包含
生成头文件时不会把外部简记符号误标记为 ``dllexport``。

排查问题
--------

遇到编译错误时先根据行列定位源码。遇到运行时错误时，可按以下顺序检查：

#. 使用 ``axbin-dump`` 确认入口函数和调用目标。
#. 检查数组下标、未初始化值和 ``Error.message``。
#. 检查应用旁边是否存在所需的 ``.axbin``、DLL 或共享库依赖。
#. 修改工具链源码后重新运行 ``src\build.bat``，确保完整测试通过。
