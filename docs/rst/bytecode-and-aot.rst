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

生成汇编并调用工具链
--------------------

``axiom-aot`` 接受已经编译并验证的 ``.axbin``，把字节码嵌入汇编数据段，生成入口
桩，然后依次调用汇编器和链接器：

.. code-block:: powershell

   src\dist\bin\axiom-aot.exe program.axbin -o program.exe

输出包含汇编源文件、目标文件和 ``-o`` 指定的链接产物。可用 ``--assembly``、
``--object``、``--assembler`` 和 ``--linker`` 分别覆盖路径。三种输出必须使用不同路径。
AOT 输入必须是预编译 AXBIN；源码仍要先交给 ``axiomc`` 完成语法和类型检查。

汇编语法在构建 AOT 编译器时确定，不能在单次命令中混用：

.. code-block:: console

   cmake -S src -B src/build-masm -DAXIOM_AOT_ASSEMBLY_SYNTAX=MASM
   cmake -S src -B src/build-gas -DAXIOM_AOT_ASSEMBLY_SYNTAX=GAS

``MASM`` 生成 Intel/MASM 格式的 ``.asm`` 和 Windows ``.obj``；``GAS`` 生成
``.s``，在非 Windows 平台生成 ``.o``。Linux 使用 ELF/GNU as 指令，macOS 使用
Mach-O 系统汇编器指令；x86-64 与 ARM64 入口寄存器按构建目标选择。MSVC 构建默认
选择 MASM，其他编译器默认选择 GAS。生成文件同时以注释列出函数、AXBIN 指令、
``CALL`` 目标和常量说明，便于定位编译结果。

工具链选择
^^^^^^^^^^

Windows 默认调用 ``bin/tools/axiom-as.exe`` 和 ``bin/tools/axiom-ld.exe``，并按
MASM/MSVC 工具约定传递 ``/c /Fo...``、``/OUT:...``、``/DLL`` 或 ``/ENTRY``。
因此可以用真实工具替换这两个文件而无需额外开关，也可以显式指定路径：

.. code-block:: powershell

   axiom-aot program.axbin -o program.exe --assembler tools\my-as.exe \
     --linker tools\my-ld.exe

仓库构建出的同名工具是验证流程用的占位实现，并兼容上述默认参数；在被真实工具
替换前，其产物仍带 ``AXIOM_FAKE_OBJECT`` 与 ``AXIOM_FAKE_LINKED`` 标记，不是可执行
程序。``--placeholder-tools`` 可显式使用带 ``--syntax``/``--kind`` 的占位协议。

Linux 和 macOS 默认直接调用系统 ``as`` 与 ``ld``。当前链接命令使用 ``ld -r`` 生成
可重定位产物，以保留尚待实体运行库提供的 ``axiom_aot_execute`` 或
``axiom_aot_load_library`` 入口；因此它验证真实汇编、目标文件和链接流程，但尚不等同
于可直接启动的最终程序。``--placeholder-tools`` 可切回占位工具参数约定。

库模式使用 ``--library`` 或 ``-LIB``，要求输入旁存在同名 ``.symbol``。生成的汇编
包含公开简记符号表，并把入口改为 ``axiom_aot_library_entry``。检测到 ``.symbol``
却未启用库模式时，生成器会拒绝继续，避免把库误作程序。

动态库中的 ``axiom_core_aot_assembly_syntax`` 和
``axiom_core_aot_assembly_extension`` 可查询当前构建选择；
``axiom_core_generate_aot`` 使用同一生成器和工具链流程。

排查问题
--------

遇到编译错误时先根据行列定位源码。遇到运行时错误时，可按以下顺序检查：

#. 使用 ``axbin-dump`` 确认入口函数和调用目标。
#. 检查数组下标、未初始化值和 ``Error.message``。
#. 检查应用旁边是否存在所需的 ``.axbin``、DLL 或共享库依赖。
#. 修改工具链源码后重新运行 ``src\build.bat``，确保完整测试通过。
