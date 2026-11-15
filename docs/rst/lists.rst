动态列表 ``List<T>``
=====================

本章说明 List 的元素类型、长度变化与下标访问。实验 C15 和 R02 分别验证类型层级限制与运行时边界，二者不能相互替代。

创建列表
--------

``List<T>`` 是 ``cpp`` 标准库提供的强类型动态数组，使用前需要导入 ``cpp``。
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
