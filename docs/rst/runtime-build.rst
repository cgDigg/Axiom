运行时源码与分阶段构建
======================

本章面向修改 SDK 运行时的开发者。先区分引导工具、Axiom 内核目标文件和最终 SDK，避免用上一轮构建产物验证本轮修改。

总构建优先使用 CMake/CTest，保留独立 GNU Make/NMake 备用入口，详见 :doc:`make-build`。
可以设置 AXIOM_BUILD_SYSTEM=make 强制使用独立 Make；未安装 CMake 时自动使用它。

源码布局
--------

C++ 实现按职责分为独立翻译单元：

* ``language/`` 保存词法、语法、类型、类、函数、泛型、语义检查、优化、编译与库链接。
* ``vm/`` 保存虚拟机生命周期、指令解释、原生函数和动态库调用。
* ``jit/`` 与 ``aot/`` 分别保存运行时机器码生成和提前编译、汇编与链接。
* ``bytecode/`` 保存 AXBIN 序列化、验证、优化及文本汇编。
* ``debug/`` 保存调试映射和诊断显示，CLI 入口仍在 ``src/tool/``。
* ``runtime/`` 保存 C ABI 运行时、标准库原生支持和重写内核桥接。

模块目录均位于 ``src/src/cpp/``；语言内部共享声明位于
``language/language_internal.hpp``，VM 内部状态及模板位于本模块的私有头文件。
CMake、GNU Make 和 NMake 分别编译各翻译单元。

``src/src/cpp/`` 保存 VM、编译器、AOT、JIT、字节码读写以及 C++ 桥接实现，
同目录的内部头文件和 compile_time.inc 随实现一起移动。
``src/src/axiom/`` 保存可独立 AOT 编译的运行时算法。
对外 C++ 头文件仍位于 ``src/include/axiom/``。

已实现的 Axiom 候选纯标量内核包括：

1.13.0 性能策略覆盖以下历史默认选择：Release 仍编译并验证 Axiom 候选 object，
但默认使用更快的 C++ 数值/字节/扫描实现和 CRC 查表。仅显式配置
``-DAXIOM_RUNTIME_EXPERIMENTAL_KERNELS=ON`` 才选择细粒度 Axiom 桥接；
该选项要求 AXIOM_RUNTIME_REWRITE=ON，且只作用于 Release。
候选新增 classify.ax（十六进制数字和 UTF-8 首字节宽度，不是完整 UTF-8 校验器）。
完整输入域、微基准方法和结果见 :doc:`performance-runtime-kernels-20261024`。

* crc32.ax：CRC-32/IEEE 单字节更新，供实验选项下的 Release VM 与 AXBIN 校验使用。
* numeric.ax：整数 cpp::min/max、8 位 byte 取反，以及 byte 左右移。
* text.ax：字符字节序列查找、按字节比较，以及匹配后的下一段起点计算。

Debug 和默认 Release 使用 C++ 算法；仅实验选项使用候选 Axiom 内核。
输入验证、列表访问、内存管理和异常仍由 C++ 负责。
min/max 保留有符号比较、相等输入及整数上下界的行为，不增加 float 重载。
byte 取反只翻转低 8 位；左移丢弃移出位，右移补零，非负移位计数达到 8 即返回 0。
负计数和不在 0 到 255 内的 byte 输入仍由宿主拒绝，不改变错误信息。
共享的 byte 移位辅助路径也用于编译期计算；byte 取反的编译期计算仍使用原有 C++ 辅助函数。
实体标准库 AxiomStd 暂不替换这些算法的 C++ 实现，以避免引导阶段产生循环依赖。
本次迁移的是 VM 及共享标量辅助路径，普通程序直接 AOT 生成时的原生标准库路径保持不变。
这不是整个 VM 自举，也没有改变字节码格式或语言的错误语义。

构建模式
--------

.. code-block:: powershell

   ./build.ps1 --debug -Jobs 8
   ./build.ps1 --release -Jobs 8
   ./src/build.ps1 --release -Check

.. code-block:: bash

   bash build.sh --debug 8
   bash build.sh --release 8
   bash build.sh --release --check

默认模式为 Debug，使用 C++ 实现，不要求先运行 AOT。
``--debug`` 与 ``--release`` 不能同时使用；重复同一模式允许。
兼容旧的 PowerShell ``-Configuration Debug/Release`` 和 Bash ``--config Debug/Release``，
PowerShell 同样接受 ``./build.ps1 --config Release``；无需提供 -Jobs 才能使用模式标志。
若同时提供兼容参数与模式标志，以模式标志为准。
Jobs 和 Bash 的数字参数仍控制并行编译数。
``-Check`` / ``--check`` 仅检查环境，不生成或删除构建产物。

Release 的执行顺序固定如下：

#. 在总构建缓存的 bootstrap 子目录中配置 C++ 后端，构建引导版 axiomc、axiom-aot 及其必要依赖。
#. 引导编译器将 crc32.ax、numeric.ax、text.ax 和 classify.ax 合并为 primitives.ax，再生成库 AXBIN 和 .symbol；引导 AOT 用真实汇编器生成 primitives.obj（Windows）或 primitives.o（Linux/macOS），不链接可执行程序。
#. 配置最终 Release 构建，把 object 纳入 axiom_bytecode，再链接完整 SDK、工具和测试；SDK 的共享库仍为 AxiomCore。
#. 运行测试，成功后安装并清理本次构建缓存。失败时保留缓存用于诊断，不自动改用 C++ 掩盖失败。

当前原生 AOT 仅支持 x86-64。Windows 使用 MSVC 的 ml64，Linux/macOS 使用系统 as。
缺少真实汇编器、生成失败或目标文件缺失会终止 Release 构建，不能用占位 object 代替。
这一模式会编译两次 C++ 支撑代码，因此不保证缩短 SDK 构建耗时。
当前 Axiom CRC 内核按位更新，不宣称快于 Debug 的 C++ 查表实现。
min/max 和 byte 位运算原本很短，跨函数调用也可能增加开销，重写不等于提速。
文本内核逐块调用也可能慢于 C++ 优化过的 memcmp/find；此次迁移不宣称性能提升。

桥接与限制
----------

此次桥接仅传递 int64 和 bool 标量，CRC 状态限定在 0 到 4294967295，输入字节限定在 0 到 255。
这一有效输入域不会触发 AOT 溢出检查或访问任何外部资源。
整数 min/max 直接传递两个 int64 参数；byte 运算先验证再缩窄，过大的移位计数在桥接中饱和为 8。
目标文件为名称以 ``axiom_vm_`` 开头、完整符号可使用 C 标识符表示且不超过 200 个字符的
已定义自由标量函数生成内部稳定入口：
``axiom_cabi`` 加完整 Axiom 符号，例如 ``axiom_cabi_Faxiom_vm_miniii``。
具名入口跳转到原有导出 trampoline，重置 AOT 内部调用深度；新增或调换导出顺序不会改变入口名。
重载通过完整类型编码区分。只为 int、float、bool、byte、void 等标量签名生成，
不把类、str、List、操作符符号或外部声明作为通用 C ABI 导出。
原有 axiom_export_序号 入口和动态库导出规则保持兼容；Windows DLL 的导出表不自动添加这些内部具名入口。
旧的单函数 crc32.obj、或未包含当前全部内核入口的 primitives.obj 不满足桥接接口，
需重新运行 Release 总构建，不能混用旧 object。
不把 C++ 对象、List 内部布局、异常或 VM 调用栈跨过此边界。

文本内核与切分语义
^^^^^^^^^^^^^^^^^^

Release VM 的内置 str 栈/槽比较、string 的 ==/!=、string.cut，以及 file.binary 的零字节查找
使用文本辅助路径；编译期常量字符串比较、JIT 直接降级和普通程序 AOT 的实体标准库路径不变。
没有新增 string.find 成员，也没有改变现有公开函数签名。

C++ 保留字符串所有权、长度检查和小块读取，把至多四字节按小端顺序打包成 uint32，
零扩展为 int64 传给 Axiom，最大值为 4294967295，不超出语言 int 范围。
查找每次检查四个候选起点，并附带下一块的至多三字节，以覆盖跨块的多字节分隔符。
Axiom 返回首次匹配位置和下一段起点的紧凑编码；C++ 检查解码范围后映射回绝对字节偏移。
长度不限于一个块，也不受历史版本 str 的 512 字节上限影响；宿主不会把缓冲区地址当作整数传入。

查找内核处理 1～4 字节模式，空模式或更长模式的内部兼容调用仍使用 C++ find。
string.cut 原本就只允许一个有效 UTF-8 字符，因此它的有效分隔符都走 Axiom 路径。
UTF-8 合法性检查仍在 C++ 中完成，空分隔符、多字符及非法编码保持原错误。
结果仍为 List<string>，由 C++ 构造；空输入返回一个空字符串，首尾及连续分隔符保留空项，
分隔符本身不会进入结果。内嵌零字节按普通内容或单字符分隔符处理。

比较使用无符号字节的字典顺序，并非 Unicode 排序、大小写折叠或规范化。
Axiom 判断每块中第一个不同字节；共同前缀相等时由宿主按完整长度判定先后。
比较结果在内部规范为 -1、0、1，再映射到原有六种比较操作。

原始 CMake 默认使用 C++ 后端，适合引导及独立开发。
手工构建 Axiom 后端时须提供本次工具链生成的目标文件：

.. code-block:: console

   cmake -S src -B build-bootstrap -DAXIOM_BUILD_RUNTIME_OBJECT=ON -DAXIOM_RUNTIME_REWRITE=OFF
   cmake --build build-bootstrap --config Release --target axiom_runtime_object
   cmake -S src -B build-final -DAXIOM_RUNTIME_REWRITE=ON -DAXIOM_RUNTIME_REWRITE_OBJECT=/absolute/path/build-bootstrap/runtime/primitives.obj
   cmake --build build-final --config Release

Linux/macOS 使用 primitives.o；单配置生成器还需传入 ``-DCMAKE_BUILD_TYPE=Release``。
即使配置了 Axiom 后端，Debug 配置也不链接该 object，而使用 C++ 实现。
不要混用不同平台、架构或编译器生成的缓存和 object。

如果用户移除了可选的 src/std/compile.ps1，原生 SDK 仍可构建，
但跳过实体 Axiom 标准库封装的打包，不恢复用户删除的文件。
