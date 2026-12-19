标准库与 C++ 包装
=================

本章区分虚拟标准库接口、Axiom 实体包装和 C++ 动态库实现。先确认当前使用哪一层，再查相应导入语法、类型和部署文件。

``std``、``cpp`` 和 ``os`` 是运行时直接提供的原生库，不需要外部 ``.ax`` 文件。
``src/std`` 另外提供位于 ``std`` 命名空间中的 Axiom 实体包装，详见
:doc:`entity-standard-library`。操作系统参数和平台信息参见 :doc:`os-library`。

原生运行库
----------

当前 SDK 自行构建单个 AxiomStd 动态库，提供运行时 C ABI 与系统操作。
旧 ``stdlib/`` 实体库已经退休；不要使用旧 entity.hpp 包装作为当前 SDK 的公开接口。
``str`` 和 ``List<T>`` 是内置能力，使用它们本身不要求导入 std 或 cpp。

字符串对象
----------

完整的虚拟标准库字符串使用说明参见 :doc:`string`。

从 1.29.2 起，``str`` 与 ``string`` 是同一动态字符串类型，不受原来的 512 字节限制。
两种类型名及普通、s、S 后缀字面量可以互换。构造、size/index、upper/lower、cut、bytes、
重初始化、转换和拼接的完整说明见 :doc:`string`。
字符串使用值语义；公开旧 string 对象接口的库需要重新编译，以统一 ABI 与符号编码。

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

导入 ``std`` 后，用 ``(List<byte>)value`` 编码，用 ``(目标类型)data`` 解码。
SDK 1.28.0 移除了 object 转换空间；下述格式继续保持不变。

* ``int`` 与 ``List<byte>``：8 字节，小端序、有符号二进制补码；整数范围仍为 ``-9223372036854775808..9223372036854775807``。
* ``float`` 与 ``List<byte>``：8 字节小端 IEEE 754 binary64，按原始位转换。
* ``bool`` 与 ``List<byte>``：1 字节，只允许 0 或 1。
* ``byte`` 与 ``List<byte>``：1 字节，值在 0..255。
* ``str``（别名 ``string``）与 ``List<byte>``：原始字节，受列表的 65536 元素容量约束。
* ``string`` 与 ``List<byte>``：原始 UTF-8 字节，最多 65536 字节；正向接口与 ``text.bytes()`` 相同。

.. code-block:: text

   import std;

   func main:int() {
       value data:List<byte> = (List<byte>)(42);
       value restored:int = (int)(data);
       return restored;
   }

例如 ``(List<byte>)(258)`` 的元素依次是 ``2, 1, 0, 0, 0, 0, 0, 0``，
``(List<byte>)(-1)`` 为八个 255。编码与宿主机器的字节序无关。
浮点转换不是十进制字符串转换，保留负零、无穷和 NaN 原始位（包括载荷）；
得到这些值后再进行运算仍按普通浮点规则处理。

列表中不携带类型标签或长度前缀，解码时需要调用者选择正确的目标类型。
整数和浮点解码必须恰好 8 字节，布尔和单字节解码必须恰好 1 字节；
整数越界、布尔值不是 0/1、字节越界或错误长度会报运行时错误，不截断、不补零。
``str`` 和 ``string`` 使用相同转换规则；字节列表容量仍为 65536。

文本转换不添加末尾零，保留内嵌 ``\0``。按原始字节复制，不进行字符集重编码、
Unicode 归一化或 UTF-8 合法性验证；解码后的字节与输入一致。
编码每次产生新的列表，解码产生独立文本值，均不修改输入。
``(str)value`` 是文本转换，``(List<byte>)value`` 是二进制编码，两者用途不同。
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

也可以写 ``cpp::crc32((List<byte>)(text))``。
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
