类、成员与继承
==============

本章说明实例、成员权限、初始化与继承的边界。先运行 :doc:`source-labs` 的 C10，比较直接访问私有成员和通过公开方法访问的区别。

声明类
------

Axiom 使用 ``class`` 声明空间类型，初始化方法固定命名为 ``init``：

.. code-block:: text

   class Box {
       value number:private int;

       func init:public void(int value) {
           self.number = value;
           return;
       }

       func get:public int() {
           return self.number;
       }
   }

   func main:int() {
       value box:Box = Box(42);
       return box.get();
   }

也可以先声明对象，再延迟初始化：

.. code-block:: text

   value box:Box;
   box = (42);

访问控制
--------

``public`` 可从类内外访问，``private`` 只允许该类的方法访问。同一个类的方法
可以通过 ``self`` 或任意同类实例访问私有字段和私有方法：

.. code-block:: text

   class Vault {
       value secret:private int;

       func init:public void(int value) {
           self.secret = value;
           return;
       }

       func copy_from:public void(Vault other) {
           self.secret = other.secret;
           return;
       }
   }

其他类和全局函数仍不能访问 ``Vault.secret``。

友元
----

类可以使用 ``friend`` 把私有访问权授予一个自由函数、一个类的全部方法，或某个类方法。
友元目标必须使用以 ``::`` 开头、从根作用域计算的绝对地址：

.. code-block:: text

   class Vault {
       friend function ::audit;
       friend class ::tools::Inspector;
       friend method ::tools::Reader::read;

       value secret:private int;

       func init:private void(int value) {
           self.secret = value;
           return;
       }
   }

``friend function`` 同时接受短写 ``friend func``。三种声明分别表示：

* ``friend function ::audit;``：根作用域的 ``audit`` 自由函数及其所有重载；
* ``friend class ::tools::Inspector;``：``tools::Inspector`` 的全部实例方法和静态方法；
* ``friend method ::tools::Reader::read;``：只允许 ``Reader.read`` 的所有重载。

被授权代码可以读取和写入私有字段，调用私有方法、私有操作符和私有 ``init``。友元关系
不会传递，也不会被派生类继承；把一个类设为友元不会自动授权该类的友元或基类。
同一目标的重复友元声明会在编译期报错。

绝对地址使声明不受当前命名空间影响。例如即使 ``Vault`` 位于另一个命名空间，
``::tools::Reader::read`` 仍始终从程序根查找。友元目标可以由之后导入或链接的模块提供，
因此实体库可以把私有访问权授予调用方中约定的函数。预编译库会在 ``.symbol`` 中保留
友元及必要的私有成员函数信息，但非友元代码仍会被访问检查拒绝。

``static`` 成员属于类本身，使用 ``::`` 访问；实例成员使用 ``.``：

.. code-block:: text

   Counter::total = 1;
   Counter::reset();

继承
----

类体中的 ``extends Base;`` 声明单继承。只有基类中标记为 ``override`` 的成员和
方法进入派生类的名称查找：

.. code-block:: text

   class Base {
       value number:override int = 1;
       func init:public void() { return; }
       func read:override int() { return self.number; }
   }

   class Child {
       extends Base;
       func init:public void(int value) {
           self.number = value;
           return;
       }
   }

``init`` 不能继承，也不能声明为 ``override``。每个可构造的派生类都必须声明
自己的公共 ``init``。

命名空间
--------

``namespace`` 可以包含函数和类。命名空间内的声明通过完整限定名访问：

.. code-block:: text

   namespace math {
       func add:int(int left, int right) {
           return left + right;
       }
   }

   value answer:int = math::add(20, 22);

``main`` 必须位于全局作用域。

using 名称引用
----------------

using 在编译期开放一个已声明的命名空间或已导入的 C 动态库名称。可省略该名称前缀来引用函数、类及其静态成员。文件级指令影响后续声明；命名空间级指令在该命名空间及其子空间生效；函数级指令写在函数体开头，作用到该函数体结束。指令不执行库加载，也不修改名字编码。

.. code-block:: text

   namespace tools {
       func add:int(a:int,b:int) { return a+b; }
       class Box {
           value number:public int;
           func init:void(n:int) { self.number=n; }
       }
   }
   using tools;

   func main:int() {
       value item:Box = Box(20);
       return add(item.number,22);
   }

如果两个 using 引入同名函数或类型，编译器列出冲突的限定名称和对应 using 指令。可以继续使用完整限定名称解决二义性。调用签名错误时，诊断显示原函数名、候选签名和 using 展开提示。普通类及枚举不能作为 using 的目标。
