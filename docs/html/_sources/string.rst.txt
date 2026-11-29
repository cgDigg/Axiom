虚拟标准库 string
=================

本章介绍原生 string 对象的构造、文本操作与转换。先与有容量限制的 str 区分，再用实验 R05 理解文本长度按字节校验的边界。

本章介绍 ``import std`` 提供的原生字符串对象 ``string``，不是
``src/std/string.ax`` 中的实体包装。虚拟标准库无需查找该源码文件；
VM 和汇编 AOT 均支持这些接口，AOT 部署需要配套的 AxiomStd 动态库。

创建与初始化
------------

.. code-block:: text

   import std;
   func main:int() {
       value text:string = "hello"S;
       value number:string = string(-37);
       value empty:string = null;
       text.init(42);
       return text.size();
   }

``string(str)`` 创建文本对象，``string(int)`` 将整数转换为十进制文本。
``init(value:str):int`` 和 ``init(value:int):int`` 修改已有对象的内容，
成功返回 0。整数范围为 ``-4294967296..4294967296``；不会添加正号、
补零或使用科学计数法。``bool`` 和 ``float`` 不会隐式匹配整数初始化。

``"text"S`` 是 ``string``，``"text"s`` 和无后缀字面量是内置 ``str``。
后缀区分大小写且紧跟引号。``null`` 在 ``string`` 上下文生成空字符串，
不是空指针；也可明确写 ``null:string``。两种字符串类型不隐式互换。

字面量中的换行写作 ``\n``，制表写作 ``\t``，内嵌零写作 ``\0``；
``/n`` 不是换行转义。

成员接口
--------

* ``size():int``：返回 UTF-8 字节数，不是 Unicode 字符数。
* ``index(index:int):str``：返回指定位置的单个字节，结果是内置 ``str``。
* ``text[index]``：只读下标，返回单字节 ``string``，与 ``index()`` 的返回类型不同。
* ``upper():string``、``lower():string``：返回 ASCII 字母大写或小写后的新对象；不修改原对象，也不做 Unicode 大小写转换。
* ``cut(separator:string):List<string>``：按单个 Unicode 字符切分，返回新列表。
* ``bytes():List<byte>``：复制原始 UTF-8 字节，返回独立列表。

下标从 0 开始，要求非负 ``int``；越界报告
``string index out of bounds``。中文等多字节字符会占多个下标，
截取单个字节不保证形成有效的 Unicode 字符。不能使用下标赋值。

``cut`` 保留开头、结尾和连续分隔符形成的空片段。分隔符可以是中文，
但必须恰好一个 Unicode 字符；空分隔符或多个字符会报告
``string.cut separator must contain exactly one character``。
``import std`` 同时提供 ``List``，无需额外导入 ``cpp``。

.. code-block:: text

   import std;
   func main:int() {
       value text:string = "a\nb\n"S;
       value parts:List<string> = text.cut("\n"S);
       value first:string = parts[0].upper();
       value ch:string = first[0];
       return parts.size();
   }

这个程序返回 3，三个片段依次为 ``"a"``、``"b"``、``""``。

拼接、比较与静态方法
--------------------

两个 ``string`` 可以用 ``+`` 拼接，结果仍是 ``string``；也可以调用
``string::paste(left:string,right:string):string``。
``==`` 和 ``!=`` 按内容比较，不按对象身份比较，不做 Unicode 归一化。
与其他类型比较时，在没有匹配重载的情况下，``==`` 为 false，``!=`` 为 true。
拼接 ``string`` 和 ``str`` 时应先显式转换为同一类型。

``string::int_str(value:int):string`` 与 ``string(value)`` 的整数文本结果一致。

.. code-block:: text

   import std;
   func main:int() {
       value text:string = "answer="S + string::int_str(42);
       if (text == "answer=42"S) { return 0; }
       return 1;
   }

转换和输入输出
--------------

``object`` 提供显式转换，命名方式为 ``源类型_目标类型``，例如
``object::int_string``、``object::str_string``、``object::string_str`` 和
``object::string_int``。数值解析失败或超出目标范围会报告运行时错误。
转换为 ``str`` 时还需满足内置字符串容量限制。

``object::string_bytes(text)`` 与 ``text.bytes()`` 相同；
``object::bytes_string(data:List<byte>):string`` 反向构造字符串。
字节转换不添加终止零，保留内嵌零，不进行字符集转换或归一化。
每次返回的字节列表独立，修改列表不会修改原字符串。列表最多 65536 个元素，
超出容量会失败；空字符串转换为空列表。``byte`` 才是类型名，``bte`` 不是别名。

``oiput::printf(text:string)`` 输出文本，
``oiput::input(prompt:string):string`` 显示提示并读取一行。
``oiput`` 是兼容别名。换行接口及其他类型转换参见 :doc:`standard-library`。

这些原生接口使用运行时资源，不能在要求编译期求值的 ``const`` 函数中调用。
字符串对象使用共享引用，赋值不是自动深拷贝；需要独立文本时可通过
``string::paste(text, ""S)`` 创建新对象。
