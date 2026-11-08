全局常量
========

本章说明模块级状态的初始化与只读规则。全局 const 与局部 const 都约束写入，但只有满足编译期求值条件的函数调用才能提前计算。

声明
----

模块顶层可以声明全局变量，但必须使用 ``const`` 并立即初始化：

.. code-block:: text

   value answer:const int = 42;
   value names:const str[2] = {"Axiom", "Lang"};

   func main:int() {
       return answer;
   }

非 ``const`` 的全局变量和没有初始化器的全局常量都会在编译期被拒绝。全局常量
可以写在文件顶层，也可以声明在 ``namespace`` 内。

初始化规则
----------

全局初始化器必须是自包含表达式，可以使用字面量、数组字面量、算术或字符串表达式，
也可以创建空的 ``List<T>``。初始化器不能读取其他变量或调用函数。这使初始化顺序
保持明确，并保证 VM 与 AOT 后端行为一致。

只读规则
--------

函数可以直接读取全局常量。如果局部、命名空间、当前文件或导入库中存在多个同名候选，
未限定的名称会产生二义性错误；使用 ``local$``、``namespace$``、``static$`` 或
``lib_库名$`` 明确选择。完整规则见 :doc:`caller-qualifiers`。不能对全局常量执行：

* 普通赋值；
* ``free``；
* 数组或列表的下标赋值；
* ``List.new`` 或 ``List.delete``。

.. code-block:: text

   import cpp;

   value limit:const int = 40 + 2;
   value empty:const List<int> = List<int>();

   func main:int() {
       return limit + empty.size();
   }
