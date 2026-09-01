错误与异常
==========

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

