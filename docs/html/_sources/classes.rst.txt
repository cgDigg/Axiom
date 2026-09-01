类、成员与继承
==============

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

``static`` 成员属于类本身，使用 ``::`` 访问；实例成员使用 ``.``：

.. code-block:: text

   Counter::total = 1;
   Counter::reset();

继承
----

类体中的 ``override Base;`` 声明单继承。只有基类中标记为 ``override`` 的成员和
方法进入派生类的名称查找：

.. code-block:: text

   class Base {
       value number:override int = 1;
       func init:public void() { return; }
       func read:override int() { return self.number; }
   }

   class Child {
       override Base;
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

