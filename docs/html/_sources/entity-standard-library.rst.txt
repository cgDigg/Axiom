实体标准库教程
==============

``src/std`` 提供用 Axiom 源码实现的实体标准库。安装工具链时，这些 ``.ax`` 文件会被
复制到 ``bin/std``，应用通过 ``from std import ...;`` 导入。所有公开实体和函数都位于
``std`` 命名空间，不会把 ``Int``、``File`` 等名称放进应用的全局空间。

一次导入全部实体
------------------

``core`` 是聚合入口：

.. code-block:: text

   from std import core;

   func main:int() {
       value left:std::Int = std::Int(40);
       value right:std::Int = std::Int(2);
       return left + right;
   }

也可以只导入所需文件，例如 ``from std import file;`` 或
``from std import list;``。实体名称使用大写开头，以便与原生 ``int``、``file`` 等类型
区分。实体内部保存原生值，``value()`` 返回对应原生值；运算符的结果遵循原生类型规则。

内置值实体
----------

=================  ==============  ==========================================
导入文件           实体            主要接口
=================  ==============  ==========================================
``int``            ``std::Int``    ``value``、算术和比较运算符
``float``          ``std::Float``  ``value``、算术和比较运算符
``bool``           ``std::Bool``   ``value``、``==``、``!=``
``byte``           ``std::Byte``   ``value``、``==``、``!=``
``str``            ``std::Str``    ``value``、拼接、``==``、``!=``
``string``         ``std::String`` ``size``、拼接、比较和只读 ``[]``
=================  ==============  ==========================================

同类实例之间可以读取对方的私有 ``dat`` 成员，因此运算符不需要公开实体的内部表示。
例如 ``std::Int + std::Int`` 返回原生 ``int``，而整数除法按语言规则返回 ``float``。

泛型列表
--------

导入 ``list`` 后，``std::List<T>`` 是原生 ``List<T>`` 的命名空间限定写法，仍保留元素
静态类型、下标访问以及禁止嵌套列表的规则。它不是无类型容器：

.. code-block:: text

   from std import list;

   func main:int() {
       value numbers:std::List<int> = std::List<int>();
       std::append(numbers, 40);
       std::append(numbers, 2);
       std::set(numbers, 0, 42);
       std::erase(numbers, 1);
       return std::at(numbers, 0);
   }

``std::append``、``erase``、``length``、``at`` 和 ``set`` 是编译期单态化的泛型函数。
传入元素类型不匹配时会在编译期报错。``std::List<std::List<int>>`` 与原写法一样被拒绝。

文件、输入输出和系统
--------------------

``std::File`` 封装原生 ``file``，提供 ``read``、``write``、``overwrite``、``size``、
``binary``、``bread``、``bwrite`` 和 ``boverwrite``。二进制接口使用
``std::List<byte>``（它与 ``List<byte>`` 是同一静态类型）。

.. code-block:: text

   from std import file;

   func main:int() {
       value output:std::File = std::File("result.txt"s);
       output.overwrite("Axiom"S);
       return output.size();
   }

``io`` 导出 ``std::print``、``std::input`` 和 ``std::nextline``；``system`` 导出
``std::argv`` 与 ``std::platform``。``math`` 在 ``std`` 命名空间中封装 ``cpp`` 的固定
数学接口和 ``std::PI`` 常量。

发布规则
--------

实体库包含泛型源码，因此发布时保留 ``bin/std/*.ax``。编译器首先在自身旁边的
``std`` 目录查找这些文件。项目不需要把标准实体库复制进自己的源码目录。
