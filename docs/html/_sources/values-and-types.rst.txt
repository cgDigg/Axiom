值、类型与数组
==============

本章建立类型、初始化、只读与数组的基本规则。建议先运行实验 C01、C03、C04，再观察 R02 的越界保护。

变量声明
--------

变量使用 ``value`` 声明，类型写在名称后面：

.. code-block:: text

   value count:int = 3;
   value ratio:float = 0.5;
   value message:str = "hello";
   value ready:bool = true;
   value flag:byte = 255;

内置基础类型包括 ``int``、``float``、``str``、``bool`` 和 ``byte``。
从 1.29.2 起，``string`` 是 ``str`` 的等价别名，两者为同一动态文本类型，
不再有 512 字节上限；``str`` 与 ``List<T>`` 无需导入。详见 :doc:`string`。
``void`` 只能作为函数返回类型。``byte`` 的范围是 0 到 255。
需要显式验证类型类别时，可以使用 ``type$``、``class$`` 和 ``enum$``；完整规则参见
:doc:`type-qualifiers`。

浮点字面量可以省略小数点一侧的零。``.5`` 等价于 ``0.5``，``2.`` 等价于
``2.0``。单独的 ``.`` 仍然是成员访问符，因此 ``item.value`` 的含义不变。

整数采用完整的有符号 64 位数值范围 -9223372036854775808 到 9223372036854775807。
加减乘、取负和整除的溢出均会报错。unsigned int 使用完整无符号 64 位范围；
有符号和无符号整数的二进制值及调试显示分别保留其类型。

无符号数值和类
----------------

``unsigned int`` 的值域是 0 到 18446744073709551615。``unsigned float`` 使用
64 位 IEEE 754 表示，接受从零到最大有限值的浮点数。无符号整数和浮点数
分别拥有独立的类型，函数签名可以区分它们与对应的有符号类型。

.. code-block:: text

   class unsigned Counter {
       value count:unsigned int = 4294967296;
       func init:void() {}
       func next:unsigned int() { self.count++; return self.count; }
   }

   func main:int() {
       value counter:Counter = Counter();
       value n:unsigned int = counter.next();
       value half:unsigned float = n / 2;
       if half == 2147483648.5; { return 0; }
       return 1;
   }

初始化、赋值、返回值和同类型运算可以直接使用相应的非负字面量。
有符号变量通过 ``unsigned int(x)`` 或 ``unsigned float(x)`` 显式转换。
转换时检查值域。调用无符号形参的函数时，可以用这个转换指定重载。

两个相同无符号类型支持加减乘除和比较，除法结果为 ``unsigned float``。
``unsigned int`` 还支持余数 ``%``、整除赋值 ``//=`` 以及 ``&``、``|``、``^``。
产生负值、整数溢出、浮点非有限值或除零会在运行时报错。
AOT 的 ``-O`` 仍执行无符号范围检查，完整 JIT 和区域 JIT 直接执行上述无符号算术、比较及位运算，并保留溢出、下溢和除零检查。

``class unsigned Counter`` 将类标记为 unsigned。字段仍按各自声明的
类型检查，类可以在自己的方法中实现额外的取值约束。

类型别名
--------

``rmtype 新名称 = 已有类型;`` 为类型声明一个等价名称。声明可放在文件或
命名空间中，并在使用别名之前完成。原类型名称仍可继续使用。

.. code-block:: text

   import cpp;
   rmtype Count = int;
   rmtype Counts = List<Count>;

   func next:Count(n:Count) {
       return n + 1;
   }

   func main:int() {
       value n:Count = 41;
       return next(n);
   }

无符号、可空、定长数组、函数句柄和
自定义类、枚举也可以作为别名目标，例如 ``rmtype MaybeCount = Count?;``
和 ``rmtype Callback = fhandle<Count,Count>;``。
命名空间中声明的别名可在外部用 ``空间名::别名`` 引用。

类的别名可以用于构造与静态方法访问，枚举别名可以用于枚举成员访问。
``List`` 和 ``handle`` 的别名沿用它们的构造方式。
别名和原类型可以相互赋值、传参、返回；以两者分别声明相同函数重载会被视为重复。
``Type()`` 等类型查询得到原类型，生成的字节码和函数符号也使用原类型。

带 ``export;`` 的库会在 ``.symbol`` 中保存别名声明。
通过源码导入或预编译库导入后，可以直接使用这些别名。
重复别名、覆盖内置类型、与类重名、自引用及未知目标会导致编译错误。

整数字面量的进制
----------------

普通整数使用十进制。用 ``0x`` 或 ``0X`` 开头表示十六进制，可使用
``0`` 至 ``9`` 和大小写 ``A`` 至 ``F``。多位整数以 ``0`` 开头时使用八进制，
可使用 ``0`` 至 ``7``。单独的 ``0`` 表示零。

.. code-block:: text

   value color:int = 0xAAA;     # 十进制 2730
   value permissions:int = 0755; # 十进制 493
   value offset:int = -0x10;   # 十进制 -16
   value items:int[0x2] = {010, 0X10}; # 长度为 2，元素为 8 和 16

这些写法也适用于枚举的显式整数值。三种进制使用相同的整数范围检查。
``0x`` 缺少数字，``0x1G`` 包含非法十六进制数字，``089`` 包含非法八进制数字，
都会在编译时指出字面量的位置。需要十进制整数时请省略前导零，例如将
``010`` 写成 ``10``。带小数点的 ``010.5`` 仍是十进制浮点数 ``10.5``。

初始化与读取
------------

变量可以先声明后赋值，但读取之前必须在所有可能的控制流路径上完成初始化：

.. code-block:: text

   value answer:int;
   answer = 42;
   return answer;

常量与释放
----------

``const`` 变量必须立即初始化，之后不能重新赋值：

.. code-block:: text

   const limit:int = 10;

``const 名称:类型`` 适用于局部、全局、命名空间和类成员声明。类成员仍可在
冒号后指定可见性，例如 ``const limit:public int = 10;``。已有源码中的
``value limit:const int`` 仍可编译。

``free`` 显式结束局部变量的生命周期。释放后不能继续读写，但可以重新声明同名变量：

.. code-block:: text

   value buffer:byte[3] = {1, 2, 3};
   free buffer;
   value buffer:int = 42;

模块顶层也可以声明变量，但只能是立即初始化的 ``const``。完整规则参见
:doc:`global-constants`。

自动管理对象
------------

``gc`` 是局部变量声明中的限定符，适用于类对象、定长数组和 ``List<T>``。
它不属于函数签名、成员类型或全局类型。一个声明只限定它声明的变量。

.. code-block:: text

   class Box {
       value amount:public int;
       func init:void(n:int) { self.amount = n; }
   }
   func make:Box() {
       value box:gc Box = Box(42);
       return box;
   }
   func main:int() {
       value shared:Box = make();
       return shared.amount;
   }

含 ``gc`` 的程序使用 AXBIN 1.10 并启用托管堆。变量可以共享对象，
也可以把对象传给函数或返回。解除一个变量的引用不会影响其他引用。
VM 使用引用计数和周期性循环引用检测。原生 AOT 可执行程序生成分配和收集器调用，
保守扫描活动栈帧、静态槽和托管堆，可能延后释放仍有疑似指针的对象。
原生 AOT 的托管堆适用于独立可执行程序，原生库导出及外部库调用会报告编译错误。

定长数组
--------

源码中的数组必须写明大于零的固定长度：

.. code-block:: text

   value numbers:int[4] = {10, 20, 30, 40};
   value second:int = numbers[1];
   numbers[1] = 22;
   value length:int = numbers.size();

下标从零开始。越界访问由虚拟机在运行时拒绝。也可以先创建数组，再逐项初始化：

.. code-block:: text

   value pair:int[2];
   pair[0] = 40;
   pair[1] = 2;

使用变量下标读取时，编译器要求数组的所有元素都已初始化。

字符串转义
----------

字符串转义 ``\n``、``\t``、``\r``、``\0`` 分别生成换行、制表符、回车和
NUL 字节，适用于普通 str 字面量与 ``"..."s``、``"..."S``。例如
``"A\0B"`` 的长度为 3，不会把 NUL 当成字符串结束位置；向系统 C 字符串接口
传递时必须进行相应检查，``os::command`` 会拒绝含 NUL 的命令并返回 -1。

运算
----

数值支持 ``+``、``-``、``*``、``/`` 和 ``%``。``int`` 与 ``float`` 可以混合
参与数值运算，除法结果总是 ``float``。两个 ``str`` 可以使用 ``+`` 拼接，
但不会把数字隐式转换成字符串。

``==`` 和 ``!=`` 会优先查询操作符重载。没有匹配重载且两边类型不同时，编译器直接将
``==`` 折叠为 ``false``、将 ``!=`` 折叠为 ``true``，不会在运行时尝试错误的类型转换。

批量变量声明
--------------

多个变量共用类型和限定符时，可以在冒号前使用逗号分隔名称。等号后可提供逐一对应的初始化表达式。每个变量仍有独立的槽和初始化状态，按从左到右的源码顺序声明和求值。

.. code-block:: text

   func main:int() {
       value a,b:int;
       a=20;
       b=22;
       value x,y:int=1,2;
       value m,n:int=x,y;
       return a+b;
   }

初始化列表提供时，其表达式数必须等于变量名数，名称不得重复。未提供初始值时，各变量遵循原有类型初始化规则。类成员可以共用可见性、类型和 const；文件级批量声明仍要求 const 且每项都有初始值。

隐式 int 到 byte 转换
----------------------

在声明、赋值、形参和返回值要求 byte 时，可以提供 int 表达式。编译期可确定的整数字面量或常量表达式必须在 0 至 255 内；其他 int 表达式在执行时检查范围，超出范围抛出 Error。bool、float 和 unsigned int 不适用此转换。

.. code-block:: text

   func take:byte(n:int) { return n; }
   func main:int() {
       value n:int = 42;
       value b:byte = n;
       b = take(n);
       value expected:byte = 42;
       if b == expected; { return 42; }
       return 0;
   }

无需导入 std 或 cpp。编译器在需要转换的位置插入现有受检查的字节转换调用；精确匹配的重载优先。VM、混合 JIT、AOT 及 -O 均保留越界保护。
