``os`` 操作系统库
=================

本章说明参数、平台信息、命令、随机数和休眠接口。它们依赖运行时环境；实验 C07 展示了为什么不能在 const 函数中查询这些资源。

``os`` 是非类型空间，使用前需要导入：

.. code-block:: text

   import os;

   func main:int() {
       value arguments:List<str> = os::argv();
       value system:str = os::platform();
       return arguments.size();
   }

``os::argv(): List<str>``
-------------------------

返回传给 Axiom 程序的参数，不包含运行器、字节码文件或 AOT 可执行文件自身的路径。
字节码程序可以这样接收参数：

.. code-block:: console

   axiom program.axbin first second

此时 ``os::argv()`` 返回 ``{"first", "second"}``。AOT 程序的行为相同：

.. code-block:: console

   program.exe first second

每次调用都会返回一个新的 ``List<str>``，修改该列表不会影响后续调用。

``os::platform(): str``
------------------------

返回编译或运行目标的平台标识：

* Windows：``"windows"``；
* Linux：``"linux"``；
* macOS：``"macos"``；
* 其他平台：``"unknown"``。

返回值是内置 ``str``，不需要导入 ``std``。单独导入 ``os`` 时，编译器也会提供
``List`` 类型，以便声明 ``argv()`` 的返回值。

``os::command(command:str): int``
----------------------------------

执行系统 shell 命令，等待命令结束并返回退出码。只需 ``import os;``，
不需要导入 ``std``、``process`` 或部署 axiom_process 扩展。VM 和原生汇编 AOT
均支持此接口；AOT 仍需按普通内置库规则部署 AxiomStd.dll 或对应的 .so/.dylib。

.. code-block:: text

   import os;

   func main:int() {
       value status:int = os::command("echo Axiom"s);
       return status;
   }

参数是统一的动态 ``str``，``string`` 为其别名，不再有 512 字节上限。
默认字符串字面量或 ``"..."s`` 可以直接传入。

* 正常结束时返回 shell 的退出码，0 通常表示成功；命令不存在时返回 shell 的非零退出码，不保证是 -1。
* Unix 返回已解码的退出码，而非原始 wait 状态；如果 shell 被信号终止，返回 128 加信号号。
* 空命令、包含 NUL 的命令、无法创建或等待 shell 时返回 -1；含 NUL 的命令不会被截断执行。
* Windows 将 UTF-8 转为 UTF-16，调用 _wsystem；非法 UTF-8 返回 -1。Unix 调用 system，命令按原始字节传递。
* Windows 命令按 cmd 的语法解释；Unix 按 /bin/sh 的语法解释。退出码及命令内容可能因平台而异。

此调用会解析 shell 的重定向、管道和其他元字符，不是沙箱；不要直接拼接不可信输入。
命令继承当前进程的环境、工作目录及标准输入输出；不捕获输出、不设置超时，也不会
自动异步执行。运行长时间命令会阻塞调用者。启动不经过 shell 的软件可使用
``std::Process::start``，其部署和支持范围见 :doc:`practical-standard-library`。

新增内置调用 ID 为 64，已有 ID 保持不变；简记符号为
``_NI_Cos_____Fcommandsi``。执行包含此调用的字节码或 AOT 产物需要更新运行器或
实体标准库，旧版 AxiomStd 不提供 ``axiom_native_builtin_64``。

``os_command_builtin`` 与 ``os_command_aot_execution`` 回归测试覆盖退出码、
空命令、嵌入 NUL、空格/UTF-8 路径以及实际 VM、原生 EXE 和动态库执行。
测试仅执行 shell 内置 exit 和专用探针，不启动用户的软件。

底层系统接口说明：
https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/system-wsystem
与 https://man7.org/linux/man-pages/man3/system.3.html 。

``os::radom(bound:int): int``
---------------------------------

返回 ``0 <= result < bound`` 的伪随机整数。名称保留为 ``radom``，
不是 ``random``；需要 ``import os;``，VM 和汇编 AOT 均支持。
参数必须在 ``1..4294967295``，上界不包含在结果中；``bound == 1`` 总是返回 0。
返回值是 Axiom 的 ``int``，可以表示大于有符号 32 位最大值的结果。

.. code-block:: text

   import os;

   func main:int() {
       value number:int = os::radom(100);
       if number >= 0 and number < 100; {
           return 0;
       }
       return 1;
   }

生成方式
^^^^^^^^

使用时间戳初始化 64 位状态，之后用 SplitMix64 产生完整的无符号 64 位值。
在 x86/x64 上通过 ``__rdtsc()`` 读取 ``EDX:EAX``；x64 使用编译器内建函数，
不依赖 MSVC 不支持的 x64 ``__asm``。其他架构使用 ``steady_clock`` 的计数播种。
时间戳只用于首次播种，不会每次直接执行 ``RDTSC % bound``。

范围转换采用拒绝采样：先丢弃不能组成完整分组的最小一段 64 位值，
再取余数，避免直接取模的范围偏差。状态通过原子操作更新，支持并发调用；
VM 与实体 AOT 运行库共享实现，但不保证两个执行环境产生相同的序列。
状态由执行环境和运行库维护，不与单个字节码文件绑定；
当前不提供用户设置种子的接口。
SplitMix64 的参考实现： https://prng.di.unimi.it/splitmix64.c 。

这是非密码学安全的伪随机接口：时间戳不是安全熵源，状态和输出可能被预测。
不要用于密码、密钥、验证码、安全令牌或其他安全决策。
重复值是正常的，不保证连续两次返回不同结果，也不提供原始时间戳或除法商。
函数不读取输入、不显示提示、不输出文本、不调用 shell。

错误与部署
^^^^^^^^^^

``bound <= 0`` 或 ``bound > 4294967295`` 会在消耗生成器状态前报运行时错误。
VM 抛出带范围说明的 ``SourceError``；实体 AOT 按已有运行时保护机制
打印错误并以退出码 1 结束，不会出现除零或整数截断。
错误的参数类型、参数数量或缺少 ``import os`` 在编译阶段报错。

``os::radom`` 是运行时资源接口，不能在 ``const`` 函数中使用。
新增内置调用 ID 为 65，已有 ID 62/63/64 等保持不变，简记符号为
``_NI_Cos_____Fradomii``。AOT 调用实体运行库的 ``axiom_native_builtin_65``，
不使用 VM 模拟；运行包含此调用的产物需要新版运行器和
``AxiomStd.dll`` / ``.so`` / ``.dylib``。

``os_radom_builtin`` 和 ``os_radom_aot_execution`` 测试覆盖 SplitMix64 固定向量、
拒绝采样、64 位高位、32 位上界、并发状态、类型错误、无效范围、
字节码往返、旧调用 ID，以及真实 VM、原生 EXE 和动态库执行。
测试不依赖样本的随机分布或连续值不重复，因此不会因正常随机结果而偶发失败。

``os::sleep(a:int): void``
----------------------------

使当前线程休眠 ``a`` 毫秒。需要 ``import os;``，VM 和汇编 AOT 均支持。
没有返回值，应作为独立语句调用，不能用于赋值或算术表达式。

.. code-block:: text

   import os;

   func main:int() {
       os::sleep(1000);
       return 0;
   }

``a == 0`` 立即返回；负数会报运行时错误。
允许范围为 Axiom ``int`` 的非负范围 ``0..4294967296``；
64 位毫秒时长不会被截断成 32 位，原生扩展或宿主传入的越界值也会拒绝。
很大的有效值可能使程序休眠数天，调用前应自行限制等待时长。

实现使用 ``std::this_thread::sleep_for``，等待期间不忙循环，不主动消耗 CPU。
它只阻塞调用线程，其他线程仍可运行；并非异步定时器。
系统计时粒度和调度可能使实际休眠比请求时间更长，因此不能作为精确定时保证。
该函数不打印文本，不提供取消或提前唤醒接口，也不会执行 shell 命令。
它是运行时资源调用，不能在 ``const`` 函数中使用。

VM 对非法时长抛出 ``SourceError``；实体 AOT 沿用运行时保护机制，
打印错误并以退出码 1 结束。类型错误、参数数量错误或缺少导入会在编译阶段报错。
新增内置 ID 为 66，原有 62/63/64/65 等 ID 不变；简记符号为
``_NI_Cos_____Fsleepiv``，实体入口为 ``axiom_native_builtin_66``。
AOT 使用真实调用而非 VM 模拟，部署时需要新版
``AxiomStd.dll`` / ``.so`` / ``.dylib``。

``os_sleep_builtin`` 和 ``os_sleep_aot_execution`` 覆盖毫秒计时、``void`` 返回值、
零等待、负数和越界保护、64 位时长转换、类型检查、字节码往返、
旧内置 ID，以及真实 VM、原生 EXE 和动态库执行。
