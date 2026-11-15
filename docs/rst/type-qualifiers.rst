类型限定符
==========

本章解释 type$、class$、enum$ 如何限制类型查找。限定符不是转换函数，也不能把一个不兼容值自动变成所声明的类型。

用途
----

类型名前可以写 ``限定符$类型名``，要求编译器验证这个名字属于指定的类型类别。
限定符只增加编译期检查，不会创建一种新的运行时类型，也不会改变函数重载或 ABI
中的类型标识。

``type$``
----------

``type$`` 表示后面的名字必须是 Axiom 内置类型。当前可用的内置类型是
``int``、``float``、``bool``、``str``、``byte`` 和 ``void``：

.. code-block:: text

   value count:type$int = 42;
   func ready:type$bool(type$int count) { return count > 0; }

``void`` 仍然只能出现在允许 ``void`` 的位置，例如函数返回类型。标准库中的
``string`` 和 ``file`` 是类，因此不能写成 ``type$string`` 或 ``type$file``。

``class$``
-----------

``class$`` 表示后面的名字必须由 ``class`` 声明，并且不能是枚举：

.. code-block:: text

   class Box {
       value number:private type$int;

       func init:public type$void(type$int number) {
           member$number = argv$number;
           return;
       }
   }

   value box:class$Box = class$Box(42);

构造对象时也可以写 ``class$Box(...)``，从而明确要求 ``Box`` 是可构造的类。
命名空间类同样受支持，例如 ``class$geometry::Point``。

``enum$``
----------

``enum$`` 表示后面的名字必须由 ``enum`` 声明。声明变量和选择枚举成员时都可以
使用：

.. code-block:: text

   enum Color { Red, Green, Blue }

   value color:enum$Color = enum$Color::Green;

枚举不是类，不能使用 ``class$Color``；枚举也不能像类一样构造，因此
``enum$Color()`` 会在编译期报错。

数组与 List
------------

限定符放在实际元素类型之前：

.. code-block:: text

   value bytes:type$byte[16];
   value boxes:List<class$Box> = List<class$Box>();
   value colors:List<enum$Color> = List<enum$Color>();

``List`` 本身是标准库 ``cpp`` 提供的类型模板，所以应限定它的元素类型，而不是写
``class$List<...>``。使用 ``List`` 前仍需 ``import cpp;``，并且仍然禁止
``List<List<...>>``。

类别不匹配
----------

限定类别与实际声明不匹配时，编译器会直接报错。例如 ``type$Box``、
``class$int``、``class$Color`` 和 ``enum$Box`` 都是无效写法。这使同名候选较多的
代码更明确，也能在声明处尽早发现把类、枚举和内置类型混用的问题。

类型限定符与 :doc:`caller-qualifiers` 使用相同的 ``$`` 外观，但解决的问题不同：
类型限定符验证类型的类别；调用者限定符选择变量或函数的查找范围。
