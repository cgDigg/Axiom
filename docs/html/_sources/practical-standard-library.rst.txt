实用标准库与进程扩展
====================

本章是可选接口与进程扩展的参考资料。本章所述历史模块组合需要 text、numbers、process 源码及进程扩展，相关可选测试仍禁用。当前 collections 提供 std::collections::Deque<T> 与 Counter，见 Python 风格实用标准库教程。当前实用模块见 :doc:`utility-libraries`。

本章介绍 ``src/std/`` 中新增的 ``text.ax``、``numbers.ax``、
``collections.ax`` 和 ``process.ax``。所有公开包装都位于
``std`` 命名空间。前三个模块用 Axiom 编写，可以由 VM 或原生汇编 AOT
执行；进程模块使用独立的 C++ 动态库，不把命令执行实现放进 VM。

导入与示例
----------

先构建模块，再编译使用它们的程序：

.. code-block:: text

   from std import text;
   from std import numbers;
   from std import collections;
   import std;

   func main:int() {
       value title:string = std::Text::trim("  Axiom  "S);
       value stack:std::IntStack = std::IntStack();
       stack.push(40);
       stack.push(2);
       return stack.pop() + stack.pop();
   }

本章方法使用完整限定名，例如 ``std::Text::trim``。文本工具接收动态
``string``，字符串字面量使用 ``"..."S``；进程工具接收
``str``，使用 ``"..."s`` 或无后缀的字面量。

文本工具 Text
-------------

以下均为 ``std::Text`` 的静态方法，索引和长度按照底层字符串的字节计算，
不是 Unicode 字符或字素序号。对 UTF-8 文本切片时，应由调用者保证边界完整。

* ``is_whitespace(character:string):bool``：仅识别一个 ASCII 空格、制表符、换行或回车。
* ``slice(text:string, start:int, length:int):string``：从零基索引取指定长度；负值、越界或长度超出剩余内容抛出 Error。允许在末尾取零长度。
* ``starts_with(text:string, prefix:string):bool``：前缀匹配，空前缀匹配。
* ``ends_with(text:string, suffix:string):bool``：后缀匹配，空后缀匹配。
* ``find(text:string, needle:string, start:int):int``：从 start 查找，未找到返回 -1；空 needle 返回 start；start 必须在 0 到 text.size() 之间，否则抛出 Error。
* ``contains(text:string, needle:string):bool``：是否包含 needle，空 needle 返回 true。
* ``trim(text:string):string``：删除两端上述四种 ASCII 空白，不删除中间空白。
* ``join(parts:List<string>, separator:string):string``：按顺序拼接，空列表返回空 string，保留空元素。
* ``replace(text:string, needle:string, replacement:string):string``：替换全部非重叠匹配；不重新扫描替换后的内容；空 needle 抛出 Error。

.. code-block:: text

   value label:string = std::Text::replace("a/b/c"S, "/"S, ":"S);
   value position:int = std::Text::find("banana"S, "ana"S, 2);
   value middle:string = std::Text::slice("hello"S, 1, 3);

上例结果为 ``a:b:c``、``3`` 和 ``ell``。
这些方法是便于阅读的源码实现，查找采用顺序比较，重复拼接会复制字符串；
不应把它们当作大文本专用的高性能算法。

数值工具 Numbers
----------------

以下均为 ``std::Numbers`` 的静态方法，不修改输入列表。

* ``clamp(number:int, lower:int, upper:int):int``：限制在闭区间内，lower 大于 upper 时抛出 Error。
* ``gcd(left:int, right:int):int``：欧几里得算法，负数按绝对值处理；gcd(0, 0) 为 0，运算仍受 Axiom 整数范围限制。
* ``sum(items:List<int>):int``：求和，空列表为 0，溢出遵循语言的整数检查。
* ``minimum(items:List<int>):int``：最小值，空列表抛出 Error。
* ``maximum(items:List<int>):int``：最大值，空列表抛出 Error。
* ``mean(items:List<int>):float``：算术平均数，使用 float 累加，空列表抛出 Error，可能有浮点舍入误差。

栈与队列
--------

``std::IntStack()`` 存储 int，遵循后进先出；``std::StringQueue()``
存储 string，遵循先进先出。这是两个具体类型，不是泛型类。

* IntStack 的 ``push(item:int):void`` 添加元素，``peek():int`` 查看栈顶，``pop():int`` 删除并返回栈顶。
* StringQueue 的 ``enqueue(item:string):void`` 入队，``peek():string`` 查看队首，``dequeue():string`` 删除并返回队首。
* 两者都有 ``size():int``、``empty():bool``、``clear():void``。
* 两者的 ``to_list()`` 分别返回 List<int> 和 List<string>，是独立列表快照；修改该列表不会修改原栈或队列。
* 空容器的 peek、pop 或 dequeue 抛出 Error。clear 后仍可继续添加。
* 内部 List 是 private 成员；队列出队删除第零个元素并移动剩余元素，耗时随队列长度增长。

.. code-block:: text

   value queue:std::StringQueue = std::StringQueue();
   queue.enqueue("first"S);
   queue.enqueue("second"S);
   value item:string = queue.dequeue();
   value snapshot:List<string> = queue.to_list();

进程工具 Process
----------------

``process.ax`` 导入 ``axiom_process`` C 扩展，对外提供以下静态方法：

* ``std::Process::run(command:str):int``：通过系统 shell 执行命令并等待，返回退出码；空命令或无法启动返回 -1。Windows 使用系统 cmd.exe，Unix 使用系统 shell；Unix 信号退出返回 128 加信号号。
* ``std::Process::start(executable:str):bool``：不经过 shell，启动一个程序并立即返回；true 仅表示启动成功，不表示程序最后运行成功。参数是一整个可执行文件路径，不支持附加参数；空路径或启动失败返回 false。建议使用绝对路径。
* ``std::Process::validate(text:str):void``：检查嵌入的 NUL，发现后抛出 Error。run 和 start 已自动调用此检查，防止 C 字符串截断。

.. code-block:: text

   from std import process;

   func main:int() {
       value status:int = std::Process::run("echo Axiom"s);
       return status;
   }

run 会执行 shell 元字符，不能把不可信输入直接拼接为命令；本模块不是沙箱。
它不捕获输出，不设超时，也不提供终止或查询子进程的接口；长时间运行的命令会阻塞
调用者。str 的长度仍受语言限制。start 的子进程继承环境和工作目录；
Unix 分离子进程并将标准输入输出连接到 /dev/null，Windows 不创建额外控制台窗口，
但 GUI 程序仍可能显示自己的窗口。

扩展导出普通 C++ 调用名 ``run``、``start``，同时导出 Axiom 所需简记符号
``_Frunsi``、``_Fstartsb``。公开头文件为
``src/std/native/include/axiom_process.hpp``，可以从 C++ 独立调用，
无需链接 Axiom VM 或编译器。

构建脚本
--------

在仓库根目录用 PowerShell 执行：

.. code-block:: powershell

   ./src/std/build.ps1
   ./src/std/build.ps1 -Native

第一条默认编译 text、numbers、collections，输出到 ``src/dist/bin/std``，
生成每个模块的源码副本、.axbin 和 .symbol。第二条还构建 C++ 进程扩展与 process
模块，发布 DLL 或 libaxiom_process.so，以及 include 下的两个头文件。

脚本参数：

* ``-Compiler``：axiomc 路径，默认 src/dist/bin/axiomc.exe。
* ``-OutputDirectory``：产物目录，默认 src/dist/bin/std。
* ``-Modules``：模块名数组，默认 text、numbers、collections；只构建指定模块。Native 自动追加 process。
* ``-Native``：用 CMake 构建独立 C++ 扩展，需要 C++20 工具链。最终用户运行 DLL 不需要安装 SDK。
* ``-NativeBuildDirectory``：C++ 构建目录，默认 src/build/std-native。
* ``-Configuration``：Release（默认）或 Debug。
* ``-Aot``、``-AotCompiler``：对所选纯 Axiom 模块另生成汇编、目标文件及动态库。
* ``-Assembler``、``-Linker``：传给 AOT 的真实系统工具路径。

.. code-block:: powershell

   ./src/std/build.ps1 -Modules text,numbers,collections -Aot
   ./src/std/build.ps1 -Modules process -Native
   ./src/std/build.ps1 -Compiler ./src/build-native-stdlib/Release/axiomc.exe -OutputDirectory ./src/build/stdlib

AOT 使用系统工具模式：Windows 的 MASM/link 必须已配置 SDK 库路径，例如 LIB；
Linux 与 macOS 使用系统 as、ld。只能使用与编译 AOT 工具时选择的汇编语法匹配的工具。
也可以独立用 CMake 构建扩展：

.. code-block:: powershell

   cmake -S src/std/native -B src/build/std-native
   cmake --build src/build/std-native --config Release

构建全部成功后脚本才发布所选产物；编译失败不会发布该批次，临时目录会清理。
发布复制阶段不是跨文件的原子事务。输出目录中的其他模块不会被删除。
已有 group.ax、error.ax 不在默认列表内；可显式选取，但必须保证其源码自身能编译。

部署与执行边界
--------------

编译器优先从工具旁边的 std 目录查询库，也可用 ``-I`` 指定目录。
运行器从应用 .axbin 所在目录解析依赖，因此使用二进制模块时，必须将其 .axbin
及间接依赖 DLL/.so 放在应用目录；.symbol 和头文件只在编译阶段需要。
扩展的间接依赖会按所属库目录加载，并对函数依赖索引进行重定位；缺失扩展会报告
加载失败，不会把 DLL 当作 AXBIN 解析。

例如把测试程序和库都放到同一个目录：

.. code-block:: powershell

   ./src/dist/bin/axiomc.exe src/tool/tests/practical_stdlib.ax -I src/dist/bin/std -o src/dist/bin/std/demo.axbin
   ./src/dist/bin/axiom.exe src/dist/bin/std/demo.axbin

该测试程序的成功退出码为 42。纯 Axiom 模块的正常路径已在 VM 和原生 AOT 中验证。
VM 会按上述边界抛出 Error；当前原生 AOT 的 throw/异常分支属于运行时陷阱，
不能承诺可捕获异常与 VM 等价。process 的任意 C 扩展调用尚不被当前原生 AOT 后端支持，
脚本会拒绝同时选择 process 和 Aot；其 C++ DLL/.so 本身是独立原生代码。

回归测试
--------

CMake/CTest 新增 ``practical_standard_library``、
``process_cpp_extension``、``practical_stdlib_aot_execution``，
Windows 还运行 ``standard_library_build_script``。覆盖源码和仅二进制导入、
边界错误、列表快照、DLL 间接依赖、真实 AOT 退出码、命令退出码以及异步启动。
启动测试只运行专用探针程序，不启动用户的软件；脚本测试还覆盖带空格路径、
失败时不发布、无临时目录残留及保留已有文件。

系统接口参考
------------

实现采用 Windows CreateProcessW 与 POSIX 进程接口：
https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-createprocessw
以及 https://man7.org/linux/man-pages/man2/pipe.2.html 和
https://man7.org/linux/man-pages/man3/wait.3p.html 。
