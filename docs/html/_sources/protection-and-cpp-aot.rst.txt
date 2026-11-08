保护栈与 C++ 原生 AOT
=====================

本章解释局部槽保护栈和 C++ 伴随汇编输出。阅读时分别核对字节码语义、平台汇编方式和原生异常展开限制。

保护局部变量槽
--------------

Axiom 1.14.0 新增 AXBIN 1.8 指令，编号 68 为 push，69 为 pop_local。
字节码文本将它们显示为 ``push local=9``、``pop local=9``。
两条指令只有 a 操作数（局部槽索引）；format、flags、b、c 必须为零。
槽索引必须小于所在函数的 local_count，不受算术指令 16 槽窗口限制。
原有不带操作数的 ``pop`` 仍丢弃计算栈顶，不访问保护栈。

.. code-block:: text

   push local=9
   push local=10
   pop local=10
   pop local=9

push 复制槽当前值到独立保护栈，不清空槽；pop 消费保护栈顶并写入指定槽。
允许写入另一个槽，不要求槽号与 push 相同。保护栈是后进先出，
每次函数调用独立；保存对象是保留引用，不是深拷贝对象。
VM 支持所有 Value 类型，原生后端仍受其既有类型支持范围限制。
读取未初始化槽会报错。保护栈最多 256 项，下溢、跨分支深度不一致、
循环不平衡和返回时未弹完均会被验证器拒绝。
进入 catch 时恢复 try_begin 时的保护栈快照，丢弃 try 内额外保存的值；
函数抛出异常退出时释放本调用的保护栈，不影响调用者。

在函数内 asm 中使用可见变量名，保留 int/bool 类型、初始化和 const 写入规则：

.. code-block:: text

   func main:int(){
       value a:int=42;
       asm{
           push a;
           constant 7;
           SLCL a;
           pop a;
       }
       return a;
   }

这里也可写 ``push local=a``、``pop local=a``；内联块结束时计算栈与保护栈都必须为空。
不要在 inline asm 中硬编码编译器分配的槽号；数字槽号用于独立字节码文本。
JIT 的简单 int/bool 函数和 AOT 将保护值放入独立原生栈帧位置，
而不是调用 VM。区域 JIT 遇到不支持的保护指令会在该位置交还 VM，
不会跳过保存或恢复；严格 JIT 不支持的函数仍明确报错。

编译器自动插入
--------------

后置优化可将一个基本块内的单次临时快照：
``LLCL source; SLCL temporary; ... LLCL temporary; SLCL destination``
替换为 ``push source; ... pop destination``，减少两条槽搬运指令。
只在临时值确认为单次保存/单次读取、无控制流入口穿入、无异常区域、
且函数尚无保护栈指令时替换一组，避免交叉生命期破坏后进先出顺序。
存在疑义时保持原代码，不在每次调用前无条件插入保存。

生成 C++ 加原生汇编
--------------------------------------

.. code-block:: text

   axiomc main.ax
   axiom-aot main.axbin --cpp-allow -o main.cpp
   axiom-aot main.axbin --cpp-allow -O -o main.cpp
   axiom-aot library.axbin --cpp-allow --library -o library.cpp

这是仅生成源文件的输出模式，不自动调用 C++ 编译器。
默认输出同名 cpp；与 ``--asm``、``--object/-obj`` 互斥，
不能同时指定 ``--assembly`` 或 ``--object-output``。
输入仍是预编译 AXBIN，库依赖和同名 symbol 按普通 AOT 规则处理。
它不是将每条指令翻译为 VM 调用：运算、函数调用和跳转仍是 x86-64 原生代码。
标准库操作通过生成的 C++ C ABI 桥接函数调用 AxiomStd 动态库；
不会把标准库逻辑复制进每份产物，也不依赖 AxiomCore 或解释器。

GCC/Clang 使用文件作用域 ``asm(R"...(汇编)...")``，
并在末尾恢复代码段与 AT&T 语法，避免污染后面的编译器输出。
它不是把整个函数放入普通 C++ 函数内部的扩展 asm，因而没有隐藏的局部寄存器约束问题。
需要使用同一目标平台和 x86-64 ABI 编译；不能拿 Windows 生成的代码直接当 Linux 代码。

.. code-block:: bash

   g++ -std=c++20 main.cpp -L/path/to/sdk/bin -lAxiomStd -Wl,-rpath,/path/to/sdk/bin -o main

MSVC x64 不支持内联汇编。Windows 生成时还会输出同名 asm，
cpp 根据编译器选择：MSVC 链接独立 MASM object；GCC/Clang 使用嵌入的 GAS 汇编。
在 x64 开发者终端中可使用：

.. code-block:: text

   ml64 /nologo /c /Fo:main.obj main.asm
   cl /nologo /EHsc main.cpp main.obj /link /LIBPATH:path\to\sdk\lib AxiomStd.lib /OUT:main.exe

MSVC 库模式自动通过链接指示导出 ``axiom_export_0`` 等别名。
这些别名按原生 AOT 的导出顺序映射到符号表；原有别名调用约定不变。
库模式用 MSVC ``/LD`` 或 GCC/Clang ``-shared -fPIC`` 编译。
运行时仍需部署相同平台、相同架构的 AxiomStd 动态库。

-O 与异常边界
-------------

``--cpp-allow -O`` 沿用原生 AOT 的 unchecked integer 优化：
不生成整数运算 jo 和整数结果范围检查，不保证溢出后的 Axiom 整数语义。
默认不加 -O 时保留这些检查。对象、下标、分配、调用深度与除零检查仍保留。

生成的可执行程序 C++ main 有 try/catch 入口，但这不是硬件异常保护。
普通 C++ try 不保证捕获访问越界、SIGFPE、SIGSEGV、Windows 结构化异常或 ud2。
当前汇编函数也没有可供 C++ 异常穿越的完整展开信息；
不要让 C++ 异常从自定义桥接层跨汇编栈帧传播。
现有 AxiomStd C ABI 是 noexcept，并按既有原生错误路径终止，
不是自动转换为 Axiom catch 或 C++ main catch。
所以不会以“有 try”为理由删除内存和除零保护；当前原生 AOT 对 Axiom try/catch
等尚不支持的指令仍会报错，不能借 --cpp-allow 绕过。
