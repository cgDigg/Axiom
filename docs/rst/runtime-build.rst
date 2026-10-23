运行时源码与分阶段构建
======================

源码布局
--------

``src/src/cpp/`` 保存 VM、编译器、AOT、JIT、字节码读写以及 C++ 桥接实现，
同目录的内部头文件和 compile_time.inc 随实现一起移动。
``src/src/axiom/`` 保存可独立 AOT 编译的运行时算法。
对外 C++ 头文件仍位于 ``src/include/axiom/``。

已迁移的纯标量内核包括：

* crc32.ax：CRC-32/IEEE 单字节更新，供 Release VM 的 cpp::crc32 和 AXBIN 校验使用。
* numeric.ax：整数 cpp::min/max、8 位 byte 取反，以及 byte 左右移。

Debug 继续使用 C++ 算法。输入验证、列表访问、内存管理和异常仍由 C++ 负责。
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
#. 引导编译器将 crc32.ax 和 numeric.ax 合并为 primitives.ax，再生成库 AXBIN 和 .symbol；引导 AOT 用真实汇编器生成 primitives.obj（Windows）或 primitives.o（Linux/macOS），不链接可执行程序。
#. 配置最终 Release 构建，把 object 纳入 axiom_bytecode，再链接完整 SDK、工具和测试；SDK 的共享库仍为 AxiomCore。
#. 运行测试，成功后安装并清理本次构建缓存。失败时保留缓存用于诊断，不自动改用 C++ 掩盖失败。

当前原生 AOT 仅支持 x86-64。Windows 使用 MSVC 的 ml64，Linux/macOS 使用系统 as。
缺少真实汇编器、生成失败或目标文件缺失会终止 Release 构建，不能用占位 object 代替。
这一模式会编译两次 C++ 支撑代码，因此不保证缩短 SDK 构建耗时。
当前 Axiom CRC 内核按位更新，不宣称快于 Debug 的 C++ 查表实现。
min/max 和 byte 位运算原本很短，跨函数调用也可能增加开销，重写不等于提速。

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
旧的单函数 crc32.obj 不再满足桥接接口，需重新运行 Release 总构建，不能混用旧 object。
不把 C++ 对象、List 内部布局、异常或 VM 调用栈跨过此边界。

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
