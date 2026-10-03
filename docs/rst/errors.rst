错误与异常
==========

源码诊断
--------

``axiomc`` 会输出文件、行列、出错源码和范围标记。``-`` 表示定位点之前的正常源码，
``^`` 用于警告范围，``~`` 用于错误范围：

.. code-block:: text

   example.ax:4:12: error: no matching function overload: choose
   selected: choose(bool)
   candidates:
     choose(int) -> int
     choose(str) -> str
     |
   4 |     return choose(true);
     | -----------~~~~~~

表达式检查失败时，诊断会指出正在处理的函数和具体指令。泛型函数会显示本次 ``auto``
展开的实际参数类型，并把标记定位到失败的操作符，而不是整个 ``return`` 语句：

.. code-block:: text

   CS.ax:3:13: error: in function a<string,string>, binary instruction '+': invalid operand types: string and string
     |
   3 |     return b+c;
     | ------------~

重载或泛型匹配失败时，``selected`` 显示当前调用推导出的实参类型，``candidates``
列出可见候选、返回类型、泛型标记以及参数数量不匹配信息。

未被 ``catch`` 处理的运行错误会附加调用链。每一帧包含函数名、完整简记符号以及
发生错误的字节码 ``pc``，从实际出错函数一直列到入口函数。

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
