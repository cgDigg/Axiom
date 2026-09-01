字节码、反汇编与 AOT
====================

查看 AXBIN
----------

``axiomc`` 生成 AXBIN 1.2 字节码。可以使用反汇编器检查函数和指令：

.. code-block:: powershell

   src\dist\bin\axbin-dump.exe program.axbin

常见指令包括：

* ``constant``：把常量池中的值压栈。
* ``LLCL`` / ``SLCL``：读取或写入局部变量槽。
* ``call`` / ``RET``：调用和返回。
* ``BR`` / ``jump``：条件分支和无条件跳转。
* ``new_object``、``load_member``、``store_member``：对象操作。
* ``make_array``、``load_index``、``store_index``：数组操作。
* ``try_begin``、``try_end``、``throw_value``：异常处理。

每条指令固定为 16 字节。文件包含 CRC32 校验；运行器在执行前验证版本、节边界、
索引、函数范围和控制流目标。

生成 C++20
-----------

``axiom-aot`` 接受已经编译的 ``.axbin``，生成配套的 C++ 源文件与头文件：

.. code-block:: powershell

   src\dist\bin\axiom-aot.exe program.axbin -o program.cpp --header program.hpp

可以通过 ``-I`` 或 ``--header-dir`` 添加 AOT 所需的头文件搜索目录。AOT 输入必须是
预编译 AXBIN；源码需要先交给 ``axiomc`` 完成语法和类型检查。

排查问题
--------

遇到编译错误时先根据行列定位源码。遇到运行时错误时，可按以下顺序检查：

#. 使用 ``axbin-dump`` 确认入口函数和调用目标。
#. 检查数组下标、未初始化值和 ``Error.message``。
#. 检查应用旁边是否存在所需的 ``.axbin``、DLL 或共享库依赖。
#. 修改工具链源码后重新运行 ``src\build.bat``，确保完整测试通过。

