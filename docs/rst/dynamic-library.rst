AxiomCore 动态链接库
====================

本章面向通过 C/C++ 调用 SDK 的宿主程序。先核对 ABI 头文件、库名和生命周期，再处理返回值及线程局部错误信息。

编译器、字节码读写器、虚拟机和 AOT 生成器集中在同一个动态链接库中。
动态库与命令行工具复用同一套核心实现，而对外只暴露与编译器无关的 C ABI。

构建产物
--------

使用 CMake 构建 ``src`` 目录：

.. code-block:: console

   cmake -S src -B src/build
   cmake --build src/build --config Release

Windows 会生成 ``AxiomCore.dll`` 和供链接使用的 ``AxiomCore.lib``；Linux
生成 ``libAxiomCore.so``，macOS 生成 ``libAxiomCore.dylib``。安装时，公开头文件
位于 ``include/Axiom_Core.h``，内部复用 ``include/axiom/runtime.h`` 的唯一接口声明。
两者均支持 C 和 C++，旧的 ``#include <axiom/runtime.h>`` 保持兼容。
请完整保留 SDK include 目录，不要只复制入口头文件。

使用统一头文件
--------------

.. code-block:: c

   #include <Axiom_Core.h>
   #include <stdio.h>
   int main(void) {
       char error[1024];
       int64_t result = 0;
       if (axiom_core_run("hello.axbin", 0, NULL, &result, error, sizeof error)) {
           fprintf(stderr, "%s\n", error);
           return 1;
       }
       return (int)result;
   }

头文件名采用 Axiom_Core，但实际 Windows 动态库名为 AxiomCore.dll，导入库为
AxiomCore.lib，不要把文件改名为 Axiom_Core.dll。Windows 示例（MSVC 开发者终端）：

.. code-block:: console

   cl /I SDK\include example.c /link /LIBPATH:SDK\lib AxiomCore.lib

运行时部署 SDK 的 AxiomCore.dll，以及程序实际依赖的 AxiomStd 和标准库产物。
Linux/macOS 的同名入口头文件不变，链接对应的 AxiomCore 共享库，例如：

.. code-block:: console

   cc -I SDK/include example.c -L SDK/bin -lAxiomCore -o example

运行时仍须配置共享库搜索路径或将库安装到系统可搜索位置；头文件不会自动装载 DLL。
无需在客户端定义 AXIOM_CORE_BUILD。头文件复用原有 C ABI，不引入 C++ STL、
隐式字符串所有权或异常跨边界传播；具体参数、内存寿命和错误规则见下文。

C 接口
------

内存运行与 C 数组
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. code-block:: console

   axbin-dump --list program.axbin -o program.h
   axbin-dump program.axbin --list --file program.h

``--list``（兼容 ``-list``）导出完整原始 AXBIN 文件字节，生成
``static const int axiom_program[]`` 和 ``size_t axiom_program_count``，
不是 OpCode 号列表。不指定输出文件时写到标准输出。
``--file 文件名`` 与 ``-o 文件名`` 等价，只用于 list 模式；写文件时不再向标准输出打印数组。
支持带空格的文件路径，禁止覆盖输入或通过硬链接覆盖输入，缺少文件名及重复指定输出会报错。
生成文件可直接用 C 或 C++ 编译，不需要手工编辑或把字节码保存为临时文件。

.. code-block:: c

   #include <axiom/runtime.h>
   #include "program.h"
   int main(void) {
       const char *args[] = {"hello"};
       int64_t result = 0;
       char error[512];
       int status = axiom_core_run_list(axiom_program, axiom_program_count,
           NULL, 1, args, &result, error, sizeof error);
       return status ? 1 : (int)result;
   }

完整签名为 ``axiom_core_run_list(const int *data,size_t count,const char *library_directory,
int argc,const char *const *argv,int64_t *exit_value,char *error_message,size_t error_capacity)``。
count 是元素数，范围 1～64 MiB；每个 int 必须在 0～255 内。
library_directory 为 NULL 时使用当前工作目录；显式目录用于解析 AXBIN/动态库依赖。
数组和参数只在调用期间借用，宿主应提供真实有效且足够长的缓冲区；接口不能验证原生指针。
数据经过与文件输入相同的解码、CRC 和字节码验证，不能绕过语言类型或指令检查。
成功返回 0 并写入 main 返回值；失败非零，exit_value 保持原值。
exit_value 和错误缓冲区允许为 NULL；非空错误缓冲区在容量大于零时保证以 NUL 结尾。
传给 os::argv() 的仍是字符串参数，不是 int 数组内容。
已有 axiom_core_run 文件入口保持兼容；新函数不生成 AXDB 源码映射，也不新增运行模式选项。

动态库提供不依赖 C++ 名字修饰的稳定 C 接口：

* ``axiom_core_compile``：把 ``.ax`` 源码编译为 ``.axbin``；
* ``axiom_core_run``：装载并运行 ``.axbin``，可传入 ``os::argv()`` 参数；
* ``axiom_core_run_list``：从 int 数组装载完整 AXBIN 字节，不创建临时文件；
* ``axiom_core_aot_assembly_syntax``：取得构建时选择的 ``masm`` 或 ``gas``；
* ``axiom_core_aot_assembly_extension``：取得对应的 ``.asm`` 或 ``.s``；
* ``axiom_core_generate_aot``：生成汇编并调用指定的汇编器与链接器；
* ``axiom_core_version``：取得动态库版本。

下面的 C 程序演示完整调用过程：

.. code-block:: c

   #include <axiom/runtime.h>
   #include <stdint.h>
   #include <stdio.h>

   int main(void) {
       char error[1024];
       if (axiom_core_compile("hello.ax", "hello.axbin", error, sizeof error)) {
           fprintf(stderr, "compile: %s\n", error);
           return 1;
       }

       const char *arguments[] = {"first", "second"};
       int64_t result = 0;
       if (axiom_core_run("hello.axbin", 2, arguments, &result,
                          error, sizeof error)) {
           fprintf(stderr, "run: %s\n", error);
           return 1;
       }
       return (int)result;
   }

所有操作成功时返回 ``0``，失败时返回非零值，并把以空字符结尾的错误信息写入
调用者提供的缓冲区。缓冲区可以为 ``NULL``；此时只返回状态码。路径、参数数组和
错误缓冲区仍由调用者所有，库不会保存或释放它们。``axiom_core_run`` 的参数数组
只包含 Axiom 程序能通过 ``os::argv()`` 读取的参数，不应包含宿主程序名。

``axiom_core_generate_aot`` 依次接收 AXBIN、汇编、目标文件、链接产物、汇编器和
链接器路径。``use_system_tools`` 非零时采用系统 ``as``/``ld`` 参数形式，否则采用
仓库占位工具的参数形式；``library_mode`` 非零时生成库入口。Windows 随发布目录提供
的占位工具兼容 MASM/MSVC 参数但只验证流程，不生成可运行程序；替换成真实工具后可
直接使用默认系统模式。Linux 和 macOS 可传入 ``as`` 与 ``ld``，链接阶段生成原生
可执行文件或共享库，不再生成保留 VM 入口的可重定位容器。当前原生后端的支持范围、
调用约定和平台验证边界见 :doc:`bytecode-and-aot`；不支持的操作在生成阶段明确报错。

链接与部署
----------

使用 CMake 的 C 或 C++ 项目可以包含 ``axiom/runtime.h``，并链接 AxiomCore 的导入库。
运行时应把动态库放在应用程序可搜索的位置；Windows 最简单的做法是把
``AxiomCore.dll`` 与可执行文件放在同一目录。C++ 工具链内部还可使用
``axiom/language.hpp``、``axiom/bytecode.hpp`` 和 ``axiom/aot.hpp`` 中的静态库接口，
跨语言或跨编译器边界时则应优先使用上面的 C 接口。
