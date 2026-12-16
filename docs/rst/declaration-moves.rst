编译期复用声明实现
==================

``@database`` 标记可共享实现的基础函数或类。``@datamove(::完整名称)``
为一条无实现的声明复制该基础实现。任何数量的声明都可以引用同一基础声明，
每条声明保留自己的名称。基础声明也可以照常使用。

函数示例
--------

.. code-block:: text

   @database func increment:int(input:int) {
       return input + 1;
   }

   @datamove(::increment) func first:int(n:int);
   @datamove(::increment) func second:int(n:int);

   func main:int() {
       return first(20) + second(20);
   }

复制声明使用分号结束，也可写空的 ``{}``。函数的参数类型、返回类型、
public/private/static 属性和模板参数必须匹配。形参名可以不同，代码沿用
基础函数体中的形参名。递归调用会绑定到各自的新函数。

类示例
------

.. code-block:: text

   @database class Counter {
       value count:int = 0;
       func init:void(n:int) { self.count = n; }
       func get:int() { return self.count; }
   }

   @datamove(::Counter) class Left;
   @datamove(::Counter) class Right {}

   func main:int() {
       value left:Left = Left(20);
       value right:Right = Right(22);
       return left.get() + right.get();
   }

复制类各自保留类名和类型标识，拥有基础类的字段、方法、构造函数、
继承与友元。基础类内部的自身类型引用和构造调用会绑定到各自的复制类。
访问修饰符、unsigned 和 ``model<T>`` 参数需与基础类一致。

作用域、库与诊断
----------------

使用从根开始的完整名称，例如 ``@datamove(::app::increment)``；
方法可以引用 ``@datamove(::Counter::get)``。复制后的代码在新声明的作用域内
进行类型检查和编译，跨命名空间复用时可以用完整名称引用外部声明。
变换在模板实例化前完成，VM、JIT 和 AOT 使用同一份编译结果。

基础声明必须有源码。目标缺失、类别或签名不匹配、复制声明包含函数体或类成员，
以及同一声明混用两个注解时，编译器会报错。
