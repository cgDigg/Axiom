``null`` 空值生成
=================

本章解释 null 的默认值生成与操作符重载。它与表示缺失值的 None 不同；需要缺失值语义时，应同时阅读可空类型章节。

``null`` 是一个可重载的空值生成操作符表达式。它不是类型，因此不能写成
``value item:null``。编译器为内置类型以及导入后可见的标准库类型提供默认空值：

* ``int``、``byte`` 为 ``0``；
* ``float`` 为 ``0.0``；
* ``bool`` 为 ``false``；
* ``str`` 和标准库 ``string`` 为空字符串；
* ``List<T>`` 为空列表；
* 标准库 ``file`` 为空文件对象，必须重新赋予有效对象后才能进行文件操作。

用户类型可通过无参数的顶层或成员 ``null`` 操作符定义空值；用户声明的精确或泛型重载
优先于上述默认生成规则：

.. code-block:: text

   func null:operator int() {
       return 0;
   }

   func main:int() {
       value count:int = null;
       return count;
   }

编译器根据赋值目标、变量声明或实参位置推断 ``null`` 的类型。用户重载会编译为对
相应操作符函数的 ``CALL`` 或 ``LCALL``；默认空值由编译器生成。``null`` 不能声明
为类成员，不能接收参数，并且用户重载的返回类型必须带有 ``operator`` 设置。

显式选择类型
------------

当上下文不足或希望明确选择某个重载时，使用 ``null:<类型>``：

.. code-block:: text

   func null:operator int() { return 0; }
   func null:operator float() { return 0.0; }

   func main:int() {
       value decimal:float = null:float;
       return 0;
   }

冒号后的内容只是重载选择提示，不会让 ``null`` 成为类型。显式类型与上下文类型不
一致时，编译器会报错；没有上下文的 ``auto`` 变量也不能直接用裸 ``null`` 初始化。

成员空值生成函数
----------------

类内 ``null`` 要求返回类型包含 ``operator``，无参数且返回非 void 值。
它没有隐式实例，不能声明 ``self`` 参数或读取 ``self``、实例成员。
即使声明为 ``public``，也按无实例函数处理，可以写 ``类名::null()``，
不能通过 ``实例.null()`` 调用。允许创建和操作新的对象，也可组合 ``inline``。
私有 ``null`` 保留访问权限；可访问的成员候选和自由函数候选按返回类型匹配，
多个同类型候选报二义性，不按声明顺序挑选。

.. code-block:: text

   class Empty {
       value count:public int = 0;
       func init:public void() { return; }
       func null:public inline operator Empty() { return Empty(); }
   }
   func main:int() {
       value item:Empty = null:Empty;
       return item.count;
   }

泛型 ``null``
-------------

``null`` 操作符可以使用受限泛型。编译器会按实际需要的具体类型分别实例化代码：

.. code-block:: text

   func null:operator auto<int,float>() {
       compif Type()==int; { return 0; }
       else { return 0.0; }
   }

   func choose:auto(auto left,auto right) {
       return left+right;
   }

   func main:int() {
       value integer:int = null;
       value decimal:float = null:float;
       return choose(42, null);
   }

泛型调用会先由其他实参确定具体类型，再为裸 ``null`` 选择同一类型的生成函数。
例如 ``choose(1, null:float)`` 中两个泛型位置需要同一具体类型，因此会被拒绝。
