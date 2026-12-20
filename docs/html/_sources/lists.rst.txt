动态列表 ``List<T>``
=====================

本章说明 List 的元素类型、长度变化与下标访问。实验 C15 和 R02 分别验证类型层级限制与运行时边界，二者不能相互替代。

创建列表
--------

``List<T>`` 是内置强类型动态数组，从 1.29.2 起无需导入任何库。
``T`` 可以是基础类型、字符串、枚举、类或固定长度数组，但不能是另一个
``List``。因此 ``List<List<int>>`` 会在编译期报告 ``nested List is not allowed``：

.. code-block:: text

   import cpp;

   func main:int() {
       value numbers:List<int> = List<int>();
       return numbers.size();
   }

没有初始化表达式的 ``List`` 变量也会自动创建为空列表：

.. code-block:: text

   value numbers:List<int>;

添加元素
--------

``new(value)`` 将一个元素追加到列表末尾，并返回添加后的列表长度。参数必须与
``T`` 完全匹配：

.. code-block:: text

   value numbers:List<int> = List<int>();
   numbers.new(10);  // 长度为 1
   numbers.new(20);  // 长度为 2

追加另一个列表
------------------------------------------------------------

从 SDK 1.27.0 起，``new(other)`` 也接受相同类型的 ``List<T>``，
按顺序追加其中所有元素，并返回新长度。接收者和参数各求值一次；
追加前固定源列表长度，因此 ``numbers.new(numbers)`` 只把原内容复制一次。
空列表不改变接收者。元素按原值复制，类对象继续共享引用，不做深复制。
不同元素类型的列表在编译期报错。

.. code-block:: text

   value a:List<int> = List<int>();
   value b:List<int> = List<int>();
   a.new(10);
   b.new(20);
   a.new(b);  // a 为 [10,20]，b 不变
   a.new(a);  // a 为 [10,20,10,20]

比较列表
--------

``==`` 按长度和顺序比较相同类型的列表，逐项使用元素类型的 ``==``，
遇到首个不匹配即返回 false。两个空列表相等，``!=`` 返回相反结果。
string 元素按文本比较；自定义类元素可以注册 ``==``。
比较接收者和参数各求值一次，不要求两个列表是同一对象。
不同元素类型的两个列表沿用不同类型的比较规则，``==`` 为 false，``!=`` 为 true。

.. code-block:: text

   value a:List<int> = List<int>();
   value b:List<int> = List<int>();
   a.new(42);
   b.new(42);
   value same:bool = a == b;  // true

删除元素
--------

``delete(index)`` 删除指定下标的元素，后面的元素向前移动，并返回删除后的长度：

.. code-block:: text

   numbers.delete(0);

下标必须是非负 ``int`` 且小于当前长度，否则运行时报告越界错误。

下标访问与修改
--------------

列表使用与数组相同的 ``[]`` 和 ``size()``：

.. code-block:: text

   value first:int = numbers[0];
   numbers[0] = 42;
   value length:int = numbers.size();

``List<T>`` 与固定长度数组（例如 ``int[4]``）是不同类型。固定数组不能调用
``new`` 或 ``delete``。使用 ``const`` 声明的列表不能追加、删除或通过整体赋值
替换。

存储对象
--------

列表可以直接保存类实例及枚举值：

.. code-block:: text

   import cpp;

   enum State { Waiting, Ready }

   class Job {
       value state:public State;
       func init:public void(State value) {
           self.state = value;
           return;
       }
   }

   func main:int() {
       value jobs:List<Job> = List<Job>();
       jobs.new(Job(State::Ready));
       if jobs[0].state == State::Ready; { return 42; }
       return 0;
   }

列表字面量
----------

方括号中的逗号分隔表达式直接创建动态列表。元素按源码顺序求值，列表可以使用普通的下标、new、delete 和 size 操作，无需导入任何库。

.. code-block:: text

   func empty:List<int>() { return []; }

   func main:int() {
       value numbers:List<int> = [20, 22];
       value names:auto = ["Alice", "Bob"];
       value bytes:List<byte> = [0, 255];
       numbers.new([]);
       value copy:List<int> = empty();
       copy.new(numbers);
       return copy[0] + copy[1];
   }

非空字面量可以推导出统一的元素类型，例如 [20, 22] 为 List<int>。声明、赋值、返回值或已确定的 List 形参可提供元素类型，空字面量 [] 必须有这样的上下文。多个不同 List 类型的重载都能接受空列表时报告二义性。元素必须符合列表的元素类型，嵌套 List 仍然禁止。固定长度数组使用花括号初始化。

List<byte> 的上下文转换
-------------------------

当上下文要求 List<byte> 时，方括号字面量中的 int 元素可逐个转为 byte。元素按源码顺序求值，每项都检查 0 至 255 的范围。

.. code-block:: text

   value n:int = 42;
   value bytes:List<byte> = [4, 2, n];
   bytes.new(n);
   bytes.new([n, 0]);
   bytes[0] = n;

此规则也适用于 List<byte> 形参与返回值。已经构造的 List<int> 保持自身的元素类型，需要逐项构造新列表。
