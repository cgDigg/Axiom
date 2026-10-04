``os`` 操作系统库
=================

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
均支持此接口；AOT 仍需按普通内置库规则部署 AxiomNative.dll 或对应的 .so/.dylib。

.. code-block:: text

   import os;

   func main:int() {
       value status:int = os::command("echo Axiom"s);
       return status;
   }

参数是内置 ``str``，不是动态 ``string``，长度上限仍为 512 字节。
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
实体标准库，旧版 AxiomNative 不提供 ``axiom_native_builtin_64``。

``os_command_builtin`` 与 ``os_command_aot_execution`` 回归测试覆盖退出码、
空命令、嵌入 NUL、空格/UTF-8 路径以及实际 VM、原生 EXE 和动态库执行。
测试仅执行 shell 内置 exit 和专用探针，不启动用户的软件。

底层系统接口说明：
https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/system-wsystem
与 https://man7.org/linux/man-pages/man3/system.3.html 。
