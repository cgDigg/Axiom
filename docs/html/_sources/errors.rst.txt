错误与异常
==========

本章解释诊断格式、失败阶段和异常传播。逐条错误原文、源码位置、原因与处理方法
见 :doc:`diagnostic-reference`；可运行的错误/修复对照见 :doc:`source-labs`。

先确认失败阶段
--------------------

.. list-table:: 失败阶段与第一步
   :header-rows: 1

   * - 现象
     - 意味着什么
     - 首先检查
   * - axiomc 返回 1
     - 编译检查或输出失败，本次产物不能视为有效。
     - 第一条 error、标记前一行的语法、实际类型和导入路径。
   * - axiom 输出 runtime error
     - 程序已开始执行，某条路径触发错误。
     - 最内层原因、调用链、实际输入；先以 --vm 作对照。
   * - AOT error
     - 生成、汇编或链接阶段失败。
     - 函数与指令位置、原生支持范围、工具路径及依赖。
   * - AXBIN/AXDB 校验失败
     - 文件、版本、指纹或元数据不匹配。
     - 重新生成配套产物；不要手改版本号来规避校验。
   * - strict JIT 拒绝函数
     - 当前函数不在严格 JIT 的支持子集中。
     - 使用默认混合模式或仅采用已支持的指令。

程序退出码与工具失败要分开判断。实验程序返回 42 是正常的约定结果，
编译错误的实验则要求编译器返回 1，并匹配清单中的诊断片段。
不要只搜索最后一行；后续错误可能由第一处语法或类型问题连锁产生。

源码诊断
--------

``axiomc`` 会输出文件、行列、出错源码和范围标记。``-`` 表示定位点之前的正常源码，
``^`` 用于警告范围，``~`` 用于错误范围：

.. code-block:: text

   example.ax:4:12: error: no matching function overload: choose
   selected: choose(bool)
   candidates:
     func choose(value:int) -> int
     func choose(value:str) -> str
     |
   4 |     return choose(true);
     | -----------~~~~~~

函数和方法的参数不匹配时，``selected`` 显示本次调用的实参类型，
``candidates`` 列出该名称及限定范围下的注册签名。
例如 ``oiput::input("start:")`` 会列出
``func nsp_oiput_input(arg0:string) -> string``，帮助定位 ``str``
和 ``string`` 的差异。命名空间及类限定名以 ``nsp_`` 形式展开。
来自库元数据或内置接口的参数可显示为 ``arg0``、``arg1`` 等。

表达式检查失败时，诊断会指出正在处理的函数和具体指令。泛型函数会显示本次 ``auto``
展开的实际参数类型，并把标记定位到失败的操作符，而不是整个 ``return`` 语句：

.. code-block:: text

   CS.ax:3:13: error: in function combine<int,bool>, binary instruction '+': invalid operand types: int and bool
     |
   3 |     return b+c;
     | ------------~

重载或泛型匹配失败时，``selected`` 显示当前调用推导出的实参类型，``candidates``
列出可见候选、返回类型、泛型标记以及参数数量不匹配信息。

未被 ``catch`` 处理的运行错误会附加调用链。每一帧包含函数名、完整简记符号以及
发生错误的字节码 ``pc``，从实际出错函数一直列到入口函数。

警告表示编译器发现了需要检查的情况，不等于当前输入已经被拒绝。
例如可确定的超位宽移位会提示警告，处理方法应按诊断对应规则判断。
字节码 ``pc`` 是指令位置，不是源码行号；有配套 AXDB 和源码时可使用
``axiom-debug --source`` 查看映射。用实验 R06 观察错误从 fail 经 middle 传播到 main。

抛出 Error
----------

``throw`` 只接受内置 ``Error`` 类或其派生类的对象。不能直接抛出 ``str``：

.. code-block:: text

   func fail:void() {
       throw Error("operation failed");
   }

``Error(str message)`` 创建错误对象，其 ``message`` 成员保存错误消息。

捕获异常
--------

.. code-block:: text

   func main:int() {
       try {
           throw Error("expected");
       } catch(Error) {
           value message:str = Error.message;
           return 42;
       }
       return 0;
   }

``catch(错误类型)`` 捕获该类型及其派生类型；括号内的类型必须是 ``Error`` 或其
派生类，可以使用命名空间限定名，例如 ``catch(std::FileNotFoundError)``。
同一个 ``try`` 可以紧接多个 ``catch``，按源码顺序选择第一个匹配分支。
不匹配时查找下一个分支，全部不匹配则继续向外层 ``try`` 或调用者传播。
分支自身再次抛出的错误不会交给同一 ``try`` 的其他 ``catch``。

``catch { ... }`` 和 ``catch() { ... }`` 均表示捕获全部错误，保留原有写法。
VM 运行错误和受保护 FFI 调用故障按 ``Error`` 匹配，不会误匹配某个自定义派生类。

所有捕获分支均使用只读的 ``Error.message`` 获取消息，类型是 ``str``。
即使捕获的是 ``ParseError``，也不能改写成 ``ParseError.message``。
该表达式只在捕获分支内有效；嵌套捕获时读取当前分支的消息，离开内层分支后
恢复外层消息。消息不包含传播时追加的诊断调用链。

.. code-block:: text

   try {
       parse();
   } catch(ParseError) {
       value text:str = Error.message;
   } catch(Error) {
       value text:str = Error.message;
   }

这些异常语法由字节码编译器和 VM 支持；原生 AOT 尚不支持异常执行，遇到异常
指令仍明确报错，不会退回 VM 模拟。

原生终止与语言异常
----------------------------

原生 AOT 的受保护检查可能跳转到 ``axiom_native_trap`` 并执行 ``ud2``。
此时操作系统报告的是进程异常终止，不一定存在一条 ``runtime error`` 文本，
也不会形成 VM 的 ``Error.message`` 或调用链。溢出、除零、下标和对象布局检查
可能经过这条路径，应回到对应函数、汇编注释和输入边界检查，而不是继续执行损坏状态。

``AOT runtime error: ...`` 表示 AxiomStd 的原生操作拒绝了输入；
可空读取还会输出 ``NullReferenceException`` 并退出。
这些路径与普通程序主动 ``return 1`` 不能仅凭同一个整数退出码区分，
因此排查时应同时保存 stderr、完整命令和产物。
``-O`` 省略的是规定范围内的保守整数检查，不应作为修复非法输入的方法。

自定义错误
----------

错误子类必须声明自己的 ``init``，因为初始化方法不能继承：

.. code-block:: text

   class ParseError {
       extends Error;

       func init:public void(str text) {
           self.message = text;
           return;
       }
   }

   func parse:void() {
       throw ParseError("invalid token");
   }

错误对象的 ``message`` 是可继承成员，派生错误在初始化方法中使用
``self.message`` 设置消息；捕获时则统一使用 ``Error.message`` 读取。
