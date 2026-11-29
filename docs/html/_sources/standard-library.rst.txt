标准库与 C++ 包装
=================

本章区分虚拟标准库接口、Axiom 实体包装和 C++ 动态库实现。先确认当前使用哪一层，再查相应导入语法、类型和部署文件。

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

完整的虚拟标准库字符串使用说明参见 :doc:`string`。

基础 ``str`` 最多 512 个字符。需要对象式字符串操作时导入 ``std`` 并使用 ``string``：

.. code-block:: text

   import std;

   func main:int() {
       value text:string = string("hello");
       value number:string = string::int_str(37);
       return text.size() + object::string_int(number);
   }

``string`` 的 ``init`` 支持 ``str`` 和 ``int`` 两个重载。现在可以直接使用
``string(37)``，其结果为 ``string`` 对象，内容是十进制文本 ``"37"``；
``string(0)`` 为 ``"0"``，``string(-37)`` 为 ``"-37"``，不会补零、添加正号或使用科学计数法。
支持整个 ``int`` 范围 ``-4294967296..4294967296``，运行时变量和整数表达式也可以传入。

.. code-block:: text

   import std;
   func main:int() {
       value n:int = -37;
       value text:string = string(n);
       return text.size();
   }

``text.init(42)`` 可将已有实例重新初始化为 ``"42"``；原有 ``string("hello")``、
字符串后缀和 ``string::int_str(int)`` 继续可用。新结果不是内置 ``str``。
``bool`` 和 ``float`` 不会隐式转换来匹配整数构造重载。
VM 和汇编 AOT 使用一致的十进制转换；新增原生入口编号 80，不改变旧入口编号，
部署时需要一起更新编译器、VM、AOT 与 ``AxiomStd.dll``。
``string_integer_constructor`` 与 ``string_integer_aot_execution`` 测试零、负数、
上下界、运行时参数、重新初始化和已有文本构造行为。

``string`` 还提供以下实例成员：

* ``upper(): string``：返回 ASCII 字母转为大写后的新字符串；
* ``lower(): string``：返回 ASCII 字母转为小写后的新字符串；
* ``cut(separator:string): List<string>``：按单个字符分割字符串。
* ``bytes(): List<byte>``：复制字符串的原始 UTF-8 字节，返回新的字节列表。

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

``text.bytes()`` 与 ``object::string_bytes(text)`` 是相同的显式转换入口，
参数使用对象类型 ``string``，不是内置 ``str``。要转换 ``str``，先用 ``string(text)``。
转换不会追加末尾零，内嵌 ``\0`` 会保留；多字节字符按 UTF-8 字节复制，不进行字符集转换或归一化。
每次返回独立的列表，修改列表不会修改原字符串或其他转换结果。
最多复制 65536 个字节，超出 ``List`` 容量时报告运行时错误；空字符串得到空列表。
原有 ``object::string_byte`` 仍是单个 ``byte`` 的数值转换，不是这个字节列表接口。
现有类型名是 ``byte``，``bte`` 不是类型别名。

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

``oiput::printf(string)`` 输出文本，``oiput::input(string)`` 显示提示并读取一行。
SDK 1.27.0 已删除 ``ioput`` 空间，输入输出统一使用 ``oiput``，见 :doc:`casts-and-assignment`。

``oiput::byte_int(value:byte):int`` 返回字节对应的无符号整数值（0～255），
``oiput::int_byte(value:int):byte`` 进行反向转换，超出 0～255 时报告运行时错误，
不截断、不取模，也不是字符编码转换。这两个旧转换入口保留以兼容既有 ``oiput`` 源码，
与 ``object::byte_int`` / ``object::int_byte`` 使用相同转换实现。

.. code-block:: text

   import std;
   func main:int() {
       value data:byte = (byte)255;
       return (int)data;
   }

``byte_int`` 不接受 ``bool``、``str`` 或普通 ``int`` 参数；先用
``int_byte`` 将整数转换成 ``byte``。函数也可赋给相应显式签名的 ``fhandle``。
``ioput_byte_conversions`` 和 ``ioput_byte_aot_execution`` 验证边界、
类型错误、旧名称及 VM / 汇编 AOT 执行，不改变原有原生函数编号。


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

object 与字节列表的双向转换
------------------------------------------

导入 ``std`` 后，``object`` 非类型空间支持基本类型与 ``List<byte>`` 的显式二进制转换。
``bytes`` 是转换函数名中的后缀，不是新增的数据类型。

* ``int_bytes(int): List<byte>`` / ``bytes_int(List<byte>): int``：8 字节，小端序、有符号二进制补码；整数范围仍为 ``-4294967296..4294967296``。
* ``float_bytes(float): List<byte>`` / ``bytes_float(List<byte>): float``：8 字节小端 IEEE 754 binary64，按原始位转换。
* ``bool_bytes(bool): List<byte>`` / ``bytes_bool(List<byte>): bool``：1 字节，只允许 0 或 1。
* ``byte_bytes(byte): List<byte>`` / ``bytes_byte(List<byte>): byte``：1 字节，值在 0..255。
* ``str_bytes(str): List<byte>`` / ``bytes_str(List<byte>): str``：原始 UTF-8 字节，最多 512 字节。
* ``string_bytes(string): List<byte>`` / ``bytes_string(List<byte>): string``：原始 UTF-8 字节，最多 65536 字节；正向接口与 ``text.bytes()`` 相同。

.. code-block:: text

   import std;

   func main:int() {
       value data:List<byte> = object::int_bytes(42);
       value restored:int = object::bytes_int(data);
       return restored;
   }

例如 ``object::int_bytes(258)`` 的元素依次是 ``2, 1, 0, 0, 0, 0, 0, 0``，
``object::int_bytes(-1)`` 为八个 255。编码与宿主机器的字节序无关。
浮点转换不是十进制字符串转换，保留负零、无穷和 NaN 原始位（包括载荷）；
得到这些值后再进行运算仍按普通浮点规则处理。

列表中不携带类型标签或长度前缀，解码时需要调用者选择正确的目标类型。
整数和浮点解码必须恰好 8 字节，布尔和单字节解码必须恰好 1 字节；
整数越界、布尔值不是 0/1、字节越界或错误长度会报运行时错误，不截断、不补零。
``bytes_str`` 超过 512 字节也会拒绝，``bytes_string`` 最多 65536 字节。

文本转换不添加末尾零，保留内嵌 ``\0``。按原始字节复制，不进行字符集重编码、
Unicode 归一化或 UTF-8 合法性验证；解码后的字节与输入一致。
编码每次产生新的列表，解码产生独立文本值，均不修改输入。
原有 ``object::int_str`` 等数值/文本转换不变，这些二进制接口不替代它们。
所有入口都有静态类型检查，不接受 ``List<int>`` 或固定数组代替 ``List<byte>``。
这些原生入口是运行时函数，不能在 ``const`` 函数中调用。

VM 和原生汇编 AOT 均支持。新 ID 按顺序追加为 69..79：
69..73 对应 ``int/float/bool/byte/str_bytes``，74..79 对应
``bytes_int/float/bool/byte/str/string``；已有 ``string_bytes`` 仍用 ID 68。
旧 ID 不变，AOT 需部署新版 AxiomStd，入口为 ``axiom_native_builtin_69`` 到 ``axiom_native_builtin_79``。
``binary_byte_conversions`` 与 ``binary_bytes_aot_execution`` 测试验证格式、边界、
双向往返、浮点原始位和真实 VM / 原生 EXE / 动态库执行。

CRC32 与字符串字节转换
----------------------

``cpp::crc32(a:List<byte>): int`` 计算整个列表的 CRC-32/IEEE 校验值，只接收一个参数，
不接收第二个列表、种子或查找表。使用前导入 ``cpp``；需要字符串转换时另外导入 ``std``。

.. code-block:: text

   import cpp;
   import std;

   func main:int() {
       value text:string = "123456789"S;
       value data:List<byte> = text.bytes();
       value checksum:int = cpp::crc32(data);
       if checksum == 3421780262; {
           return 0;
       }
       return 1;
   }

也可以写 ``cpp::crc32(object::string_bytes(text))``。
函数按元素顺序读取，每个 ``byte`` 值只作为一个字节参与校验，不修改列表。
空列表返回 0。结果在 ``0..4294967295`` 范围内，用 Axiom ``int`` 表示，
不会错误地转成负的有符号 32 位数。标准测试文本 ``123456789`` 的结果为
``0xCBF43926``，即 3421780262。

采用反向多项式 ``0xEDB88320``（正向 ``0x04C11DB7``）、
初值 ``0xFFFFFFFF``、最终异或 ``0xFFFFFFFF``，与 gzip 的 CRC32 约定一致，
不是 CRC32C。算法参数参考 https://www.rfc-editor.org/rfc/rfc1952.txt 。
CRC32 用于检测意外数据损坏，不是加密或身份认证，不能作为安全防篡改保证。

只接受 ``List<byte>``；``List<int>``、固定数组、``str`` 或 ``string`` 不会自动转换。
参数个数或类型错误在编译阶段报告；宿主传入的非字节元素、越界值或超容量列表
在运行时拒绝。输入最多 65536 个元素，字符串转换也受相同的容量限制。
这两个原生入口是运行时函数，不能在 ``const`` 函数中调用。

VM 和汇编 AOT 共享 CRC32 实现，不依赖额外 zlib 安装，也不使用 VM 模拟 AOT。
新增内置 ID 67 为 CRC32、68 为字符串字节转换，原有 ID 不变。
简记符号分别为 ``_NI_Ccpp_____Fcrc32yli``、``_Cstring_____Fbytesyl``，
转换空间的别名为 ``_NI_Cobject_____Fstring_bytesstringyl``。
部署 AOT 产物需要新版 ``AxiomStd.dll`` / ``.so`` / ``.dylib``，
实体入口为 ``axiom_native_builtin_67`` 与 ``axiom_native_builtin_68``。

``crc32_and_string_bytes`` 和 ``crc32_aot_execution`` 覆盖标准向量、空输入、
高位字节、内嵌 NUL、UTF-8、65536 字节边界、列表独立性、参数检查、
宿主非法数据和真实 VM / AOT EXE / 动态库执行。

动态列表
--------

实体标准库文件维护
~~~~~~~~~~~~~~~~~~

``src/std`` 中的源码和 ``build.ps1`` 是标准库测试与打包的必要输入，
不属于可以删除的构建缓存。特别是 ``text.ax``、``numbers.ax``、
``collections.ax`` 和 ``process.ax`` 必须保留；构建脚本测试会先检查这些文件，
缺失时报告完整路径。误删后应从版本控制恢复，不应跳过相关测试。

导入 ``cpp`` 后可以使用泛型动态数组 ``List<T>``。``new(value)`` 追加元素，
``delete(index)`` 删除元素，``size()`` 返回当前长度，并可通过 ``list[index]``
读取或修改元素。``T`` 不能是另一个 ``List``，嵌套列表会在编译期被拒绝。
完整用法参见 :doc:`lists`。
