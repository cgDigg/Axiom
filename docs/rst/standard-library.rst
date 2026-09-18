标准库与 C++ 包装
=================

``std`` 和 ``cpp`` 是运行时直接提供的原生库，不需要外部 ``.ax`` 文件。

独立实体库
----------

仓库的 ``stdlib/`` 目录还提供独立的 C++20 实体标准库 ``AxiomStd``。它不链接
编译器或虚拟机，可以由普通原生程序直接链接。公开头文件为
``stdlib/include/axiom/entity.hpp``，包含 ``Axiom::Std::String``、
``Axiom::Std::File``、``Axiom::Std::List<T>``、``Io``、``Object`` 和 ``Cpp``。

.. code-block:: cpp

   #include <axiom/entity.hpp>

   Axiom::Std::List<Axiom::Std::Int> values;
   values.append(40);
   values.append(2);

   auto text = Axiom::Std::String::int_str(values[0] + values[1]);

``List<T>`` 是头文件模板，允许基础类型及用户实体类型，并在编译期拒绝嵌套
``List<List<T>>``。实体库的构建和测试命令参见 ``stdlib/README.md``。

字符串对象
----------

基础 ``str`` 最多 512 个字符。需要对象式字符串操作时导入 ``std`` 并使用 ``string``：

.. code-block:: text

   import std;

   func main:int() {
       value text:string = string("hello");
       value number:string = string::int_str(37);
       return text.size() + object::string_int(number);
   }

``object`` 提供基础类型与 ``string`` 之间的显式转换，方法名采用
``源类型_目标类型``，例如 ``object::int_string``。

输入输出
--------

``ioput::printf(string)`` 输出文本，``ioput::input(string)`` 显示提示并读取一行。
旧名称 ``oiput`` 仍为兼容别名。

文件
----

``file`` 是可实例化类型，每个对象独立保存一个文件路径。构造对象时会打开文件，文件
不存在则创建：

.. code-block:: text

   import std;

   func main:int() {
       value source:file = file("source.txt");
       value target:file = file("target.txt");
       target.overwrite(source.read());
       return target.size();
   }

实例方法包括 ``read``、``write``、``overwrite``、``size`` 和 ``binary``。
二进制操作使用 ``bread``、``bwrite`` 与 ``boverwrite``。多个 ``file`` 实例可以同时
操作不同文件，不共享当前路径。

C++ 数学包装
------------

.. code-block:: text

   import cpp;

   func main:int() {
       value root:float = cpp::sqrt(1764);
       return cpp::max(40, 2);
   }

``cpp`` 还提供 ``abs``、``pow``、``min``、``to_string``、``stoi``、``stod``、
``sin``、``cos`` 和只读常量 ``cpp::PI``。这些接口拥有固定的 Axiom 类型签名。

动态列表
--------

导入 ``cpp`` 后可以使用泛型动态数组 ``List<T>``。``new(value)`` 追加元素，
``delete(index)`` 删除元素，``size()`` 返回当前长度，并可通过 ``list[index]``
读取或修改元素。``T`` 不能是另一个 ``List``，嵌套列表会在编译期被拒绝。
完整用法参见 :doc:`lists`。
