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
       } catch {
           return 42;
       }
       return 0;
   }

``catch`` 当前不绑定错误变量。语言抛出的错误、VM 运行错误和受保护 FFI 调用故障
都会进入最近的 ``catch``；没有处理器时继续向调用者传播。

自定义错误
----------

错误子类必须声明自己的 ``init``，因为初始化方法不能继承：

.. code-block:: text

   class ParseError {
       override Error;

       func init:public void(str text) {
           self.message = text;
           return;
       }
   }

   func parse:void() {
       throw ParseError("invalid token");
   }

``Error.message`` 是可继承成员，因此派生错误可以在自己的初始化方法中设置它。
