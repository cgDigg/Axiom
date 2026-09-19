``null`` 空值生成
=================

``null`` 是一个可重载的空值生成操作符表达式。它不是类型，因此不能写成
``value item:null``。每一种希望支持空值的类型，都需要提供一个无参数的顶层
``null`` 操作符：

.. code-block:: text

   func null:operator int() {
       return 0;
   }

   func main:int() {
       value count:int = null;
       return count;
   }

编译器根据赋值目标、变量声明或实参位置推断 ``null`` 的类型，再把它编译为对相应
``null`` 操作符函数的 ``CALL`` 或 ``LCALL``。``null`` 不能声明为类成员，不能接收
参数，并且返回类型必须带有 ``operator`` 设置。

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
