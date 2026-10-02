标准库与 C++ 包装
=================

``std``、``cpp`` 和 ``os`` 是运行时直接提供的原生库，不需要外部 ``.ax`` 文件。
``src/std`` 另外提供位于 ``std`` 命名空间中的 Axiom 实体包装，详见
:doc:`entity-standard-library`。操作系统参数和平台信息参见 :doc:`os-library`。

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

``string`` 还提供以下实例成员：

* ``upper(): string``：返回 ASCII 字母转为大写后的新字符串；
* ``lower(): string``：返回 ASCII 字母转为小写后的新字符串；
* ``cut(separator:string): List<string>``：按单个字符分割字符串。

``string`` 支持只读下标访问，``text[index]`` 返回长度为 1 的 ``string``。下标从 0
开始，必须是非负 ``int``；越界会报告 ``string index out of bounds``。当前下标按 UTF-8
字节计算，因此一个非 ASCII 字符可能占用多个下标。

类也可以用 ``func []:operator`` 声明自己的只读下标操作。例如：

.. code-block:: text

   func []:operator string(self, index:int) {
       return self.dat[index];
   }

两个标准库 ``string`` 值可以使用 ``+`` 拼接，结果仍为 ``string``：

.. code-block:: text

   value prefix:string = "hello "S;
   value suffix:string = "world"S;
   value greeting:string = prefix + suffix;

这与内置 ``str`` 的 ``+`` 类型操作相互独立；两边必须是同一种字符串类型。标准库
``string`` 也重载了 ``==`` 和 ``!=``，按字符串内容比较。

``cut`` 的参数必须恰好包含一个 Unicode 字符；空字符串和包含多个字符的字符串都会
在运行时报告 ``string.cut separator must contain exactly one character``。分隔符可
以多个 UTF-8 字节编码，例如 ``string("甲分乙").cut(string("分"))`` 合法。``cut``
保留空片段，因此 ``string("a\nb\n").cut(string("\n"))`` 会得到三个元素：
``"a"``、``"b"`` 和 ``""``。
``import std`` 会同时提供 ``List``，所以 ``cut`` 的返回值不要求额外导入 ``cpp``。

字符串字面量支持标准反斜杠转义。换行使用 ``\n``，制表使用 ``\t``；例如：

.. code-block:: text

   value lines:string = string("first\nsecond");
   value parts:List<string> = lines.cut(string("\n"));

这里是反斜杠 ``\``，不是正斜杠 ``/``。

字符串字面量后缀
----------------

字符串后缀可以在词法阶段明确区分两种字符串类型：

* ``"text"s`` 的类型是内置 ``str``；
* ``"text"S`` 的类型是标准库 ``string``，使用前需要 ``import std``；
* 无后缀字符串继续按 ``str`` 处理，以兼容现有代码。

后缀区分大小写，并且必须紧跟在右引号之后：

.. code-block:: text

   import std;

   value raw:str = "hello"s;
   value text:string = "hello"S;
   value empty:string = null;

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
二进制操作统一使用动态列表 ``List<byte>``：``bread(): List<byte>`` 读取全部字节，
``bwrite(List<byte>)`` 追加字节，``boverwrite(List<byte>)`` 覆盖文件。返回的列表可以
继续调用 ``new``、``delete``、``size``，也可以用 ``[]`` 读写元素：

.. code-block:: text

   import std;

   func main:int() {
       value data:file = file("data.bin");
       value bytes:List<byte> = data.bread();
       bytes.new(255);
       return data.boverwrite(bytes);
   }

多个 ``file`` 实例可以同时操作不同文件，不共享当前路径。旧的 ``byte[]`` 参数不再
与二进制写入方法匹配；需要先把元素加入 ``List<byte>``。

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
