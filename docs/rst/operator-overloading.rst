操作符重载
============

Axiom 允许类型用成员函数定义二元操作符。操作符本身就是函数名，返回类型前必须写
``operator`` 标记：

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

方法体中的 ``self`` 仍表示当前实例，也可以使用 ``member$`` 访问其成员。操作符只能是
实例类成员，不能声明为自由函数或静态方法。

查找与匹配
----------

编译器检查二元表达式时，先根据左、右操作数的类型寻找同名操作符方法，再使用内置
操作规则。查找会遵循 ``self`` 的方向，参数类型必须匹配；精确类型优先于泛型匹配。
如果多个候选同样合适，编译器会报告二义性，而不会任意选择一个。

继承的方法也参与查找，并继续遵守成员可见性规则。私有操作符只能在允许访问该类私有
成员的上下文中使用。

当前支持的操作符名为：``+``、``-``、``*``、``/``、``%``、``==``、``!=``、
``<``、``>``、``<=``、``>=``、``=<`` 和 ``=>``。

