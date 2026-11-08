container 动态值容器
====================

本章区分编译期泛型 auto 与运行时装箱 container。阅读时同时关注“当前保存什么类型”和“声明允许保存哪些类型”。

``container`` 用来保存运行时类型可能变化的值。它与 ``auto`` 不同：
``auto`` 在编译期确定为一个具体类型，而 ``container`` 在每次赋值时都可以保存
另一种类型的值。

基本用法
--------

下面的 ``item`` 先保存 ``int``，随后保存 ``str``：

.. code-block:: text

   func main:int(){
       value item:container=42;
       if item.type!="int";{return 0;}

       item="hello";
       if item.type=="str";{return 42;}
       return 0;
   }

``type`` 是只读的 ``str`` 成员，返回容器当前保存值的 Axiom 类型名。
类型名采用源码写法，例如 ``int``、``byte``、``Direction``、``List<int>``。

限定可保存的类型
----------------

使用 ``container<a,b,...>`` 可以在编译期限制允许的类型：

.. code-block:: text

   value result:container<int,str>=10;
   result="done";       // 正确
   result=true;         // 编译错误：bool 不在允许集合中

限定项必须是已知的具体、可存储类型，不能使用 ``void``、``auto``、
``handle`` 或另一个 ``container``，也不能重复列出同一类型。

赋值和传参
----------

容器可以用于局部变量、成员、全局常量、形参和返回值。把普通值赋给容器时，
编译器会保留该值并记录它的精确类型；把容器赋给另一个兼容容器时会复制其
当前内容和类型标签。

.. code-block:: text

   func inspect:int(container<int,str> value){
       if value.type=="str";{return 1;}
       return 0;
   }

   func main:int(){
       value value:container<int,str>="ready";
       return inspect(value);
   }

受限容器之间赋值时，源容器的允许集合必须是目标允许集合的子集。
无限制 ``container`` 可以接收任意容器，但不能赋给受限容器，因为编译器
无法证明它以后只会保存目标允许的类型。

安全限制
--------

``container`` 不能保存 ``void``。``handle`` 也不能装入容器，以免绕过
``handle`` 的操作者、写许可和生命周期规则。``type`` 只用于查询，给
``item.type`` 赋值会产生编译错误。

容器不提供隐式取值或类型转换；读取其内容前，应通过面向具体类型设计的函数
接口处理。当前接口直接支持的通用观察操作是 ``type``。
