操作符重载
============

Axiom 允许在类、文件顶层或命名空间中定义二元操作符。操作符本身就是函数名，返回
类型前必须写 ``operator`` 标记：

.. code-block:: text

   class Number {
       value amount:private int;

       func init:public void(int value) {
           member$amount = value;
           return;
       }

       func +:operator int(self, int right) {
           return member$amount + right;
       }

       func *:operator int(int left, self) {
           return left * member$amount;
       }
   }

   func main:int() {
       value number:Number = Number(6);
       return 7 * number;
   }

这里的返回类型分别是 ``operator int``。如果只写 ``:int``，编译器会报告错误；
``operator`` 不能用于普通函数的返回类型。

``self`` 的位置
-----------------

操作符方法必须有且只有一个裸 ``self`` 和一个普通参数。``self`` 不需要类型和名称，
它的位置决定当前实例位于表达式哪一侧：

* ``func +:operator int(self, int right)`` 匹配 ``number + 1``；
* ``func *:operator int(int left, self)`` 匹配 ``7 * number``。

方法体中的 ``self`` 仍表示当前实例，也可以使用 ``member$`` 访问其成员。静态方法没有
实例，因此不能使用这种成员形式。

自由函数和命名空间操作符
--------------------------

类外操作符写成普通的二参数函数，不使用 ``self``。两个参数的声明顺序就是表达式的
左、右操作数顺序：

.. code-block:: text

   namespace arithmetic {
       func +:operator int(Number left, int right) {
           return left.get() + right;
       }
   }

   func *:operator int(int left, Number right) {
       return left * right.get();
   }

顶层和命名空间声明都会参加操作符查找。自由操作符必须恰好有两个带类型的普通参数；
裸 ``self`` 只对类实例操作符有意义。公开的自由操作符也会写入库的 ``.symbol`` 文件，
因此导入实体库后可以直接参与表达式匹配。

查找与匹配
----------

编译器检查二元表达式时，会同时寻找匹配的成员操作符和自由操作符，再使用内置操作
规则。成员查找遵循 ``self`` 的方向；自由函数按两个参数的位置匹配。精确类型优先于
泛型匹配。如果成员和自由函数或多个自由函数同样合适，编译器会报告二义性，而不会
任意选择一个。

继承的方法也参与查找，并继续遵守成员可见性规则。私有操作符只能在允许访问该类私有
成员的上下文中使用。

当前支持的操作符名为：``+``、``-``、``*``、``/``、``%``、``==``、``!=``、
``<``、``>``、``<=``、``>=``、``=<`` 和 ``=>``。
