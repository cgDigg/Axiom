显式转换与赋值重载
============================================================

学习目标
------------------------------------------------------------

掌握 ``(目标类型)值`` 的转换写法，使用 ``(目标类型)`` 注册自定义转换，
并区分对象初始化、引用赋值和 ``=`` 成员重载。从 SDK 1.27.0 开始提供这些功能。

显式转换
------------------------------------------------------------

.. code-block:: text

   import std;
   func main:int(){
       value octet:byte = (byte)42;
       value text:string = (string)42;
       value bytes:List<byte> = (List<byte>)text;
       value restored:string = (string)bytes;
       return (int)restored;
   }

保存为 ``convert.ax``，执行 ``axiomc convert.ax``，再执行
``axiom --vm convert.axbin``，退出码应为 42。也可用默认混合 JIT 或 AOT 执行。

转换表达式先求值一次右侧操作数，再按源类型和目标类型选择转换函数。
转换比二元运算结合得更紧：``(int)x + 2`` 等价于 ``((int)x) + 2``。
要转换整个加法结果，写 ``(int)(x + 2)``。
普通分组 ``(x) + 2`` 仍是加法；对导入类型与一元运算组合有歧义时，
可显式限定类型，例如 ``(class$Box)(-x)``。访问转换结果的成员时，给结果加括号：
``((string)42).size()``。

``import std`` 注册 int、float、str、bool、byte、string 之间的转换，
以及它们与 ``List<byte>`` 之间的编码、解码转换。
数值到 byte 仍要求 0～255，不截断、不取模；文本解析、整数范围、UTF-8、
字符串长度及二进制字节数检查沿用原实现，失败时报告运行时错误。
同一类型的转换直接保留原值；对象因此保留引用，不会隐式深复制。
``(类型)null`` 按该类型选择空值生成器，``null`` 自身仍不是类型。

数值转 byte 与转字节列表不同：``(byte)42`` 是单个字节，
``(List<byte>)42`` 是整数的二进制编码。
``(List<byte>)"42"S`` 则得到文本的 UTF-8 字节。
SDK 1.28.0 移除 object 转换空间；string 构造函数继续可用。转换统一使用此语法。

注册转换函数
------------------------------------------------------------

转换函数名写作 ``(目标类型)``，返回类型必须包含 ``operator``，且与括号内的已知具体类型相同。
不能使用 void 或 auto 作为目标类型。旧源码声明 ``func ()`` 需要改为明确目标类型；
字节码和符号表中的内部转换名称仍为 ``()``。
自由函数接收一个有类型的参数；成员转换只接收 self：

.. code-block:: text

   class Box {
       value number:private int;
       func init:public void(n:int){self.number=n;}
       func (int):public operator int(self){return self.number;}
   }
   func main:int(){
       value box:Box=Box(42);
       return (int)box;
   }

也可以在文件或命名空间中注册自由转换：

.. code-block:: text

   func (int):operator int(value:bool){
       if value;{return 42;}
       return 0;
   }

这一片段未导入 std，因而不会重复注册 std 已有的 bool 到 int 转换。
同一源类型可以注册不同目标类型，转换语法按目标类型区分这些重载。
同一次转换有多个匹配项时报告二义性；不存在匹配项时报告源类型和目标类型。
访问权限、泛型实例化及 const 函数的编译期求值要求继续适用。
内置转换沿用运行时原生实现，不把原生资源调用放宽为 const 调用。

成员赋值操作符
------------------------------------------------------------

.. code-block:: text

   class Box {
       value number:public int;
       func init:public void(n:int){self.number=n;}
       func =:public operator void(self,n:int){self.number=n;}
   }
   func main:int(){
       value box:Box=Box(1);
       value alias:Box=box;
       box=42;
       return alias.number;
   }

结果为 42：``box=42`` 调用左侧已有对象的 ``=`` 成员，修改该对象。
alias 仍引用同一个对象，因此可以观察修改。
``=`` 必须是实例成员，第一个参数为 self，另有一个值参数，返回类型为
``operator void``。不能声明自由或静态赋值操作符。
声明时的初始化 ``value box:Box=Box(1)`` 不调用它。

赋值目标仍须可写且已初始化，const 变量、只读成员和未经授权的 handle 写入
仍会被拒绝。列表元素、对象成员等目标也可调用赋值重载。
有匹配成员时不会把左侧变量替换成新的引用；无赋值操作符的类型沿用原有赋值规则。
``+=`` 等复合赋值继续遵守现有运算与写回规则，不等同于显式调用 ``=``。
赋值成员的简记符号使用 ``$assign`` 作为函数名编码，再附加 self 位置和类型编码，
以避免原生链接器把 ``=`` 当作导出别名分隔符；源码函数名仍为 ``=``。

输入输出名称迁移
------------------------------------------------------------

SDK 1.28.0 恢复 ``ioput``（包括 ``std::ioput`` 限定形式），
同时保留兼容名称 ``oiput``。两者提供 printf、input、byte_int 和 int_byte。
输入输出示例：

.. code-block:: text

   import std;
   func main:int(){
       value line:string=ioput::input("Number: "S);
       ioput::printf(line);
       return (int)line;
   }

删除的是虚拟标准库 ``object`` 转换空间，类与对象、GC 和运行时对象表示不变。
把旧的 ``object::int_string(x)`` 改为 ``(string)x``，
``object::bytes_int(data)`` 改为 ``(int)data``，
``object::int_bytes(x)`` 改为 ``(List<byte>)x``。
原生函数编号保持不变，已有带符号字节码中的旧转换入口继续可执行。

受检查的隐式 byte 转换
-------------------------

在要求 byte 的上下文中，int 可隐式转为 byte，无需显式转换或导入标准库。编译器优先使用精确匹配的函数重载，随后考虑受检查的 int 到 byte 转换。

.. code-block:: text

   func choose:int(n:int) { return n; }
   func choose:int(n:byte) { return 0; }
   func main:int() {
       value n:int = 42;
       value b:byte = n;
       return choose(n);
   }

编译期已知的越界值报编译错误，运行期越界产生 Error；即使转换结果未使用或者开启 AOT -O，检查仍会执行。
