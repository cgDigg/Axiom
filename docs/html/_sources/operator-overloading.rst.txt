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

二元操作符方法必须有且只有一个裸 ``self`` 和一个普通参数。``self`` 不需要类型和名称，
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
``<``、``>``、``<=``、``>=``、``=<``、``=>``、``[]``、``and``、``or`` 和一元 ``not``。

逻辑操作符重载
--------------------------------------

``and`` 和 ``or`` 是二元操作符，沿用两个普通参数或 ``self`` 加一个参数的声明规则。
``not`` 是一元操作符：自由函数必须恰好有一个带类型参数；实例方法只写一个裸 ``self``。
三个操作符的返回类型都必须包含 ``operator`` 标记；可以返回 ``bool`` 或其他合法类型，
但用于 ``if``、``while``、``compif`` 条件时，整个条件仍必须是 ``bool``。
``!value`` 与 ``not value`` 使用同一个 ``not`` 操作符查找，不会通过 ``== false`` 间接调用比较重载。

.. code-block:: text

   class Flag {
       value value:private int;

       func init:public void(value:int) {
           member$value = argv$value;
       }

       func not:public operator bool(self) {
           return member$value == 0;
       }

       func and:public operator bool(self, right:int) {
           return member$value != 0 and right != 0;
       }
   }

   func main:int() {
       value off:Flag = Flag(0);
       value on:Flag = Flag(1);
       if not off and (on and 1); {
           return 42;
       }
       return 0;
   }

自由函数示例为 ``func not:operator bool(value:int)``、
``func and:operator bool(left:int, right:int)`` 和 ``func or:operator int(left:int, right:int)``。
它们也可以声明在命名空间中。精确匹配优先于泛型，成员与自由函数同样适合时报告二义性；
私有访问和继承仍遵守已有规则。

短路与求值顺序
^^^^^^^^^^^^^^

没有匹配重载时，``and`` / ``or`` 只接受 ``bool``，仍按内置规则短路：
``false and expr`` 不执行右侧，``true or expr`` 不执行右侧。
``not`` 没有匹配重载时也只接受 ``bool``。声明匹配 ``bool`` 的重载可以覆盖内置行为。

匹配重载后，它们是普通函数调用，不进行短路：左、右操作数从左到右各求值一次，
即使左侧值在内置规则下会短路，也必须执行右侧。
``self`` 在右边只改变调用参数的排列，不改变操作数的求值顺序。
一元 ``not`` 的操作数只求值一次。若需要短路副作用，应使用普通布尔表达式或显式 ``if``。
优先级不变：``not`` 高于二元操作，``and`` 高于 ``or``；括号可明确组合顺序。

泛型、编译期和后端
^^^^^^^^^^^^^^^^^^

支持 ``auto`` 泛型及自由函数 ``inline``；``const operator`` 仍必须能编译期求值，
不能调用非 ``const`` 函数或外部资源，不能修改成员或引用数据。
值表达式中的 ``compif`` 会按逻辑重载规则选择操作符，无法编译期计算时报告错误。
继承的成员操作符和导入库的操作符也参加查找；公开的自由 ``not`` 按 ``free_operator``
记录进 ``.symbol``，其中只有一个参数，成员 ``not`` 使用 ``operator_left`` 和零个普通参数。

VM、汇编 AOT、内联展开及 ``const`` 求值都按实际操作数数量调用：
``not`` 一个，``and`` / ``or`` 两个。不新增字节码指令，不改变原有内置逻辑指令。
后端原有的类型限制仍适用：VM 可以调用继承的操作符；目前 AOT 对派生实例
传给基类方法的 ``self`` 类型严格检查，可能报告 ``call argument type does not match native signature``，
不会自动退回 VM。
``logical_operator_overloads`` 与 ``logical_operator_aot_execution`` 验证自由/成员重载、
泛型、``inline``、``const``、二义性、权限、短路、副作用次序、库导入及原生执行。
仓库完整示例为 ``src/examples/logical_overloads.ax``。
