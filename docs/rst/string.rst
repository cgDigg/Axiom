内置动态字符串 str
==================

从 1.29.2 起，``str`` 是统一的动态字符串类型，``string`` 是它的等价别名。
两种名称不区分重载、泛型实参或列表元素类型；编译器统一生成 ``str`` 类型及编码 ``s``。
``str``、``string`` 和 ``List<T>`` 都无需导入；输入输出和文件操作仍需 ``import std``。

创建、长度与赋值
----------------

.. code-block:: text

   func main:int() {
       value text:str = "hello";
       value number:string = str(-37);
       value empty:str = null;
       text.init(42);
       value parts:List<str> = "a,b,".cut(",");
       if text == "42" and parts.size() == 3; { return 0; }
       return 1;
   }

``str()`` 返回空字符串；``str(text)`` 复制文本；``str(int)`` 使用十进制表示。
``string(...)`` 的含义完全相同。``init(str):int``、``init(int):int`` 更新可写变量、
成员、列表元素或获得写权限的 handle 目标，成功返回 0；不能修改只读存储。
``bool`` 和 ``float`` 不会隐式匹配整数构造，但可以通过显式转换 ``(str)value`` 转成文本。

无后缀、``s`` 和 ``S`` 后缀字面量现在都产生 ``str``。内插字符串也遵守同一规则。
取消原来的 512 字节上限，文本可以动态增长；实际长度仍受可用内存、后端分配预算和
目标接口约束。长度和下标按字节计算，允许内嵌 NUL，不保证一个下标对应一个 Unicode 字符。

字符串采用值语义。``value b:str=a; b.init("new");`` 不会修改 a。
``List<str>`` 仍是共享的可变列表：修改列表元素会影响该列表的其他引用。

成员和操作符
------------

* ``size():int``：字节数，空文本为 0。
* ``index(i:int):str`` 或 ``text[i]``：复制指定字节为长度 1 的字符串；负下标和越界报错。
* ``upper():str``、``lower():str``：返回 ASCII 大小写转换后的新值，不修改接收者，不做 Unicode 大小写折叠。
* ``cut(separator:str):List<str>``：按一个完整 UTF-8 字符切分，保留首尾及连续分隔符产生的空项；空分隔符或多个字符报错。
* ``bytes():List<byte>``：复制全部字节，不附加终止零，保留内嵌 NUL。列表容量仍为 65536。

``+`` 拼接；``==``、``!=`` 按内容比较，不进行 Unicode 归一化。
``str::paste(left,right)`` 等价于拼接，``str::int_str(value)`` 等价于整数构造；
``string::paste``、``string::int_str`` 是兼容写法。
其他类型没有匹配重载时，相等比较返回 false，不等比较返回 true。

``(List<byte>)text`` 与 ``text.bytes()`` 都得到独立字节列表；``(str)bytes`` 反向复制文本。
列表长度超过容量会失败，这不等于字符串本身恢复了 512 字节限制。
按位移位保留旧短字符串的补零行为：宽度为 ``max(512, text.size())`` 字节，长字符串不会被截断到 512 字节。

迁移与部署
----------

旧源码中的 ``string``、``List<string>`` 和 ``"text"S`` 可以保留；新增代码建议使用 ``str``。
原来仅以 str/string 区分的两个重载现在是重复声明，必须合并。``string`` 不再是可继承的类。
旧的共享对象别名写入应改为显式共享容器或 handle；普通字符串赋值是值拷贝。

公开 string 接口的旧库需要重新编译，并重新生成符号表、AXI 对应产物及 C/汇编头文件。
新的原生 AOT 接口使用 ``axiom_native_str`` 和原有 ``s`` 编码；不再使用旧对象字符串包装。
旧字节码的原生编号与运行时对象处理仍保留，但不能把旧对象 ABI 与新值 ABI 混合传参。

VM、混合 JIT 和原生 AOT 支持本章接口。混合 JIT 对不支持的字符串区域继续回退 VM；
本次不承诺强制 JIT 模式能编译所有字符串代码。原生 AOT 部署需要同版本 AxiomStd 动态库。
