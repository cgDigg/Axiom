泛型与编译期分支
================

本章说明 auto 如何在编译期具体化，以及 compif 如何选择可确定的分支。先用实验 C08 检查约束，再观察实例化诊断中的实际类型。

``auto`` 泛型
-------------

在函数或方法的参数、返回类型中使用 ``auto``，会把声明变成泛型模板：

.. code-block:: text

   func identity:auto(auto value) {
       return value;
   }

   func main:int() {
       return identity(42);
   }

编译器不会为模板本身生成运行时代码。每遇到一种实际类型，就在编译期生成一个具体
版本；例如分别调用 ``identity(42)`` 与 ``identity(1.5)`` 会生成 ``int`` 和
``float`` 两个版本。完全相同的具体版本只生成一次。普通的非泛型精确重载优先于泛型。

同一声明中的多个 ``auto`` 参数会分别推导，不要求绑定为相同类型。因此下面的
``pair(1, 2.5)`` 会生成参数为 ``(int, float)`` 的具体版本：

.. code-block:: text

   func pair:auto(auto left, auto right) {
       return left;
   }

返回类型 ``auto``、无参数的 ``Type()`` 以及函数体内需要主泛型类型的位置，以第一个
泛型参数的绑定为准。查询其他参数应使用 ``Type(right)`` 或 ``right.Type()``。

允许类型集合
------------

``auto<a,b,...>`` 限制泛型可以绑定的类型：

.. code-block:: text

   func add:auto<int,float>(auto<int,float> left,
                            auto<int,float> right) {
       return left + right;
   }

每个参数分别检查自己的允许集合。``add(1, 2.0)`` 也可以生成 ``(int, float)`` 版本；
``add(true, false)`` 会在编译期报错。
约束列表中的名称必须是已知且非 ``void`` 的类型。

类的实例方法、静态方法和 ``init`` 构造方法都可以使用相同语法。泛型构造方法仍须
遵守 ``init`` 的可见性和继承规则。

变量类型推断
------------

局部变量、全局常量和成员变量也可以用 ``auto``，但必须有初始化器：

.. code-block:: text

   value count:auto = 42;
   value ratio:auto<int,float> = 1.5;

初始化器类型必须属于 ``auto<...>`` 的允许集合。全局变量仍只能声明为 ``const``。

``compif``
----------

``compif`` 是编译期条件分支。条件必须能在编译期求值为 ``bool``；否则编译失败。
只有被选中的分支会接受类型检查并进入生成代码，另一分支会被彻底删除：

.. code-block:: text

   func increase:auto<int,float>(auto<int,float> value) {
       compif Type() == int; {
           return value + 1;
       } else {
           return value + 0.5;
       }
   }

``compif`` 支持整型、浮点型、布尔型和字符串字面量的常量运算与比较，也支持类型值；
可以使用 ``and``、``or`` 组合布尔条件。例如 ``compif 1 + 1 == 2;`` 会在编译期
直接选择真分支。

类型查询
--------

泛型的每个具体版本都可以在 ``compif`` 中查询类型：

* ``Type()``：当前泛型绑定的类型。
* ``Type(value)``：表达式 ``value`` 的静态类型。
* ``value.Type()``：同样取得 ``value`` 的静态类型。

``Tyoe`` 是为兼容早期拼写保留的别名，例如 ``Tyoe()`` 和 ``value.Tyoe()``；新代码
建议使用 ``Type``。这些查询只存在于编译期，不能作为普通运行时函数调用。

模板可见性
----------

单态化需要模板的函数体，因此调用方必须能看到泛型源码。预编译符号文件只描述已经
生成的具体函数，不携带泛型模板函数体。跨库使用时，应在库中显式使用所需类型以导出
对应具体版本，或者把模板放在调用方会一同编译的源码中。
