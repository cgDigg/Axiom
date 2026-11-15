调用者限定符
============

本章解决同名变量或函数来自哪里的问题。限定符只确定查找范围，不会跳过类型、权限或初始化检查。

用途
----

名称前可以使用 ``限定符$名称`` 明确指定查找范围。变量读取、赋值目标以及函数调用
使用同一套写法：

.. code-block:: text

   local$total
   argv$value
   member$count
   namespace$limit
   static$helper()
   lib_math$add(20, 22)

这里的限定符用于选择值或函数的来源。类型位置使用的 ``type$``、``class$`` 和
``enum$`` 属于另一组语法，参见 :doc:`type-qualifiers`。

支持的限定符
------------

``local$``
   选择当前函数中声明的局部变量，不包括形参。Axiom 目前不支持局部函数，因此
   ``local$name()`` 会报错。

``argv$``
   选择当前函数的形参。Axiom 目前不支持函数类型的形参，因此 ``argv$name()`` 会报错。

``member$``
   选择当前空间实例的成员或方法，等价于显式写 ``self.成员`` 或 ``self.方法()``。
   只能在实例方法内使用；在普通函数、静态方法或非类型空间函数中使用会报错。

``namespace$``
   选择当前命名空间中的全局常量或函数。在文件的根作用域中，它选择根命名空间。

``static$``
   选择当前源文件根作用域中的全局常量或函数。这里的 ``static`` 表示文件来源，
   不会改变声明的存储期或可见性。

``lib_库名$``
   选择指定导入库根作用域中的全局常量或函数。例如 ``import math`` 后可以写
   ``lib_math$pi`` 或 ``lib_math$round(value)``。库名必须与 ``import`` 使用的名字一致。

示例
----

.. code-block:: text

   value score:const int = 1;

   func helper:int() { return 2; }

   namespace game {
       value score:const int = 20;

       func helper:int() { return 3; }

       func calculate:int(int input) {
           value temporary:int = 11;
           return namespace$score + static$score
                + argv$input + local$temporary
                + namespace$helper() + static$helper();
       }
   }

   class Box {
       value number:private int;

       func init:public void(int number) {
           member$number = argv$number;
           return;
       }

       func read:public int() {
           return member$number;
       }
   }

二义性
------

不写 ``$`` 限定符时，编译器收集当前可见的同名候选。多个候选都匹配时会在编译期
报告二义性，不会按照某个隐式优先级任选一个。例如局部变量与全局常量同名，或两个
导入库都导出同签名函数时，必须加限定符：

.. code-block:: text

   import alpha;
   import beta;

   func main:int() {
       return lib_alpha$choose() + lib_beta$choose();
   }

函数重载仍先按参数类型匹配；同一查找范围内若匹配到多个候选，同样报告二义性。
