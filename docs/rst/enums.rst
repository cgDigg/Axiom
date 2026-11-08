枚举
====

本章说明枚举成员的类型与取值关系。先区分枚举类型和底层整数，再检查比较、显式成员值及名称查找规则。

声明与成员值
------------

使用 ``enum`` 声明一组具名常量。成员默认从 ``0`` 开始，每个后续成员自动加
一；也可以使用整数文字显式指定值。显式值之后的成员继续自动递增。

.. code-block:: text

   enum Direction {
       North,
       East = 4,
       South,
       West,
   };

上例中 ``North``、``East``、``South`` 和 ``West`` 的底层值依次为 ``0``、
``4``、``5`` 和 ``6``。末尾逗号和声明后的分号都可以省略。

枚举类型与访问方式
------------------

枚举是一种独立的强类型。变量、参数、返回值和数组元素都可以使用枚举类型，
成员通过 ``枚举名::成员名`` 访问：

.. code-block:: text

   func turn:Direction(Direction current) {
       if current == Direction::North; {
           return Direction::East;
       }
       return current;
   }

   func main:int() {
       value current:Direction = Direction::South;
       return 0;
   }

普通整数不能隐式赋给枚举，不同枚举之间也不能赋值或比较。枚举值支持
``==``、``!=``、``<``、``>``、``<=`` 和 ``>=`` 比较，但不支持算术运算。
枚举不是类，不能使用 ``Direction()`` 构造，也不能被继承。

在 ``switch`` 中使用
---------------------

``case`` 可以直接使用枚举成员：

.. code-block:: text

   func score:int(Direction direction) {
       switch(direction) {
           case Direction::North { return 10; }
           case Direction::South { return 20; }
           case default { return 0; }
       }
       return 0;
   }

``switch`` 表达式与每个 ``case`` 必须属于同一个枚举类型。

命名空间与库
------------

枚举可以声明在命名空间中，并能随 ``export`` 库导出：

.. code-block:: text

   namespace net {
       enum State { Disconnected, Connecting, Connected }
   }

   value state:net::State = net::State::Connected;
