函数
====

声明与调用
----------

.. code-block:: text

   func add:int(left:int, right:int) {
       return left + right;
   }

   func main:int() {
       return add(20, 22);
   }

编译器也接受 ``function`` 关键字，以及 ``int left`` 形式的参数声明。
非 ``void`` 函数的所有有效执行路径都必须返回兼容类型的值。

无返回值函数
------------

.. code-block:: text

   func observe:void(value:int) {
       if value == 0; {
           return;
       }
   }

``void`` 调用可以作为独立语句，但不能用于赋值、运算或返回值表达式。

重载
----

函数可以按参数类型重载；只有返回类型不同不能构成重载：

.. code-block:: text

   func twice:int(value:int) {
       return value * 2;
   }

   func twice:float(value:float) {
       return value * 2;
   }

数组和自定义类也可以作为参数类型。数组参数仍需写明长度，例如 ``int[4]``。

