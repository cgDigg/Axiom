操作符重载
============

本章先给出运算优先级，再说明如何按完整签名选择重载。请同时核对返回类型的 operator 标记、参数个数以及成员 self 的位置。

Axiom 允许在类、文件顶层或命名空间中定义二元操作符。操作符本身就是函数名，返回
类型前必须写 ``operator`` 标记：

.. code-block:: text

   class Number {
       value amount:private int;

       func init:public void(int value) {
           member$amount = value;
           return;
       }

       func +:operator int(self, int right) {
           return member$amount + right;
       }

       func *:operator int(int left, self) {
           return left * member$amount;
       }
   }

   func main:int() {
       value number:Number = Number(6);
       return 7 * number;
   }

这里的返回类型分别是 ``operator int``。如果只写 ``:int``，编译器会报告错误；
``operator`` 不能用于普通函数的返回类型。

``self`` 的位置
-----------------

二元操作符方法必须有且只有一个裸 ``self`` 和一个普通参数。``self`` 不需要类型和名称，
它的位置决定当前实例位于表达式哪一侧：

* ``func +:operator int(self, int right)`` 匹配 ``number + 1``；
* ``func *:operator int(int left, self)`` 匹配 ``7 * number``。

方法体中的 ``self`` 仍表示当前实例，也可以使用 ``member$`` 访问其成员。静态方法没有
实例，因此不能使用这种成员形式。

自由函数和命名空间操作符
--------------------------

类外操作符写成普通的二参数函数，不使用 ``self``。两个参数的声明顺序就是表达式的
左、右操作数顺序：

.. code-block:: text

   namespace arithmetic {
       func +:operator int(Number left, int right) {
           return left.get() + right;
       }
   }

   func *:operator int(int left, Number right) {
       return left * right.get();
   }

顶层和命名空间声明都会参加操作符查找。自由操作符必须恰好有两个带类型的普通参数；
裸 ``self`` 只对类实例操作符有意义。公开的自由操作符也会写入库的 ``.symbol`` 文件，
因此导入实体库后可以直接参与表达式匹配。

查找与匹配
----------

编译器检查二元表达式时，会同时寻找匹配的成员操作符和自由操作符，再使用内置操作
规则。成员查找遵循 ``self`` 的方向；自由函数按两个参数的位置匹配。精确类型优先于
泛型匹配。如果成员和自由函数或多个自由函数同样合适，编译器会报告二义性，而不会
任意选择一个。

继承的方法也参与查找，并继续遵守成员可见性规则。私有操作符只能在允许访问该类私有
成员的上下文中使用。

当前支持的操作符名为：``+``、``-``、``*``、``/``、``%``、``==``、``!=``、
``<``、``>``、``<=``、``>=``、``=<``、``=>``、``[]``、``&``、``|``、``^``、``<<``、``>>``、``and``、``or``、一元 ``not`` 和单目位取反 ``!``。

一元正负号
--------------------------------------

``+value`` 返回数值本身，``-value`` 取相反数，支持 ``int``、``float`` 和 ``byte``。
一元正号保留类型；``byte`` 的一元负号返回 ``int``，以便表示负数。
负号保留整数溢出检查，并保留浮点负零语义。
正负号优先于乘除，支持嵌套；连续两个相同符号会被识别为 ``++`` 或 ``--``，
需要嵌套时可写 ``-(-value)`` 或 ``+(+value)``。

一元与二元加减按参数数量区分，可以同时声明：
自由一元重载只接收一个带类型参数；成员一元重载只接收裸 ``self``。
返回类型必须包含 ``operator``，继续遵守可见性、泛型和二义性规则。
内置行为只在没有匹配重载时使用。操作数只求值一次。

.. code-block:: text

   class Number {
       value value:private int;
       func init:public void(x:int){member$value=x;}
       func +:public operator int(self){return member$value;}
       func -:public operator int(self){return 0-member$value;}
   }
   func main:int(){
       value n:Number=Number(21);
       return +n - -n;
   }

符合既有 ``const`` 限制的重载可以参与编译期求值，``inline`` 重载可展开。
VM、JIT 和 AOT 复用现有取负和函数调用指令，无需新增字节码版本。

逻辑操作符重载
--------------------------------------

``and`` 和 ``or`` 是二元操作符，沿用两个普通参数或 ``self`` 加一个参数的声明规则。
``not`` 是一元操作符：自由函数必须恰好有一个带类型参数；实例方法只写一个裸 ``self``。
三个操作符的返回类型都必须包含 ``operator`` 标记；可以返回 ``bool`` 或其他合法类型，
但用于 ``if``、``while``、``compif`` 条件时，整个条件仍必须是 ``bool``。
``not value`` 查询逻辑 ``not`` 重载；``!value`` 现在是独立的单目位取反，见下文。

.. code-block:: text

   class Flag {
       value value:private int;

       func init:public void(value:int) {
           member$value = argv$value;
       }

       func not:public operator bool(self) {
           return member$value == 0;
       }

       func and:public operator bool(self, right:int) {
           return member$value != 0 and right != 0;
       }
   }

   func main:int() {
       value off:Flag = Flag(0);
       value on:Flag = Flag(1);
       if not off and (on and 1); {
           return 42;
       }
       return 0;
   }

自由函数示例为 ``func not:operator bool(value:int)``、
``func and:operator bool(left:int, right:int)`` 和 ``func or:operator int(left:int, right:int)``。
它们也可以声明在命名空间中。精确匹配优先于泛型，成员与自由函数同样适合时报告二义性；
私有访问和继承仍遵守已有规则。

短路与求值顺序
^^^^^^^^^^^^^^

没有匹配重载时，``and`` / ``or`` 只接受 ``bool``，仍按内置规则短路：
``false and expr`` 不执行右侧，``true or expr`` 不执行右侧。
``not`` 没有匹配重载时也只接受 ``bool``。声明匹配 ``bool`` 的重载可以覆盖内置行为。

匹配重载后，它们是普通函数调用，不进行短路：左、右操作数从左到右各求值一次，
即使左侧值在内置规则下会短路，也必须执行右侧。
``self`` 在右边只改变调用参数的排列，不改变操作数的求值顺序。
一元 ``not`` 的操作数只求值一次。若需要短路副作用，应使用普通布尔表达式或显式 ``if``。
优先级见下文的新分组表：``and`` / ``or`` 同级，从左到右，``not`` 在算术、位运算和比较之后。
括号可明确组合顺序。

泛型、编译期和后端
^^^^^^^^^^^^^^^^^^

支持 ``auto`` 泛型及自由函数 ``inline``；``const operator`` 仍必须能编译期求值，
不能调用非 ``const`` 函数或外部资源，不能修改成员或引用数据。
值表达式中的 ``compif`` 会按逻辑重载规则选择操作符，无法编译期计算时报告错误。
继承的成员操作符和导入库的操作符也参加查找；公开的自由 ``not`` 按 ``free_operator``
记录进 ``.symbol``，其中只有一个参数，成员 ``not`` 使用 ``operator_left`` 和零个普通参数。

VM、汇编 AOT、内联展开及 ``const`` 求值都按实际操作数数量调用：
``not`` 一个，``and`` / ``or`` 两个。不新增字节码指令，不改变原有内置逻辑指令。
后端原有的类型限制仍适用：VM 可以调用继承的操作符；目前 AOT 对派生实例
传给基类方法的 ``self`` 类型严格检查，可能报告 ``call argument type does not match native signature``，
不会自动退回 VM。
``logical_operator_overloads`` 与 ``logical_operator_aot_execution`` 验证自由/成员重载、
泛型、``inline``、``const``、二义性、权限、短路、副作用次序、库导入及原生执行。
仓库完整示例为 ``src/examples/logical_overloads.ax``。

按位运算与优先级（1.4.0）
-------------------------

``&`` 为按位和，``|`` 为按位或，``^`` 为按位异或。内置操作数只能是
``int`` 或 ``byte``，两个 ``byte`` 返回 ``byte``，其余组合返回 ``int``。
位运算不短路，左右操作数从左到右各求值一次。
``int`` 按 64 位二进制补码位模式计算，但结果仍必须位于
``-4294967296..4294967296``，越界报错，不回绕、不截断；
``byte`` 的有效数值为 0～255。

.. code-block:: text

   func main:int() {
       value a:int = 12;
       value b:int = 10;
       value both:int = a & b;
       value either:int = a | b;
       value different:int = a ^ b;
       return both + either + different;
   }

上例三个结果分别是 8、14、6。负数示例：``-1 & 255`` 为 255，
``-1 ^ 255`` 为 -256；``4294967296 | 1`` 超出 ``int`` 范围，运行时报告错误，
在必须编译期求值的 ``const`` / ``compif`` 中报告编译错误。

分组顺序从强到弱
^^^^^^^^^^^^^^^^

括号先确定表达式边界；算术（乘除、加减）强于位运算，位运算强于逻辑判断。
函数不是可与二元运算符竞争的运算符：``f(...)`` 始终形成一个完整操作数，
参数在自己的括号内计算后再调用，函数结果再参与外部运算。
``f(2) * 3`` 是先调用 ``f(2)`` 再乘 3，绝不改写成 ``f(2 * 3)``。

.. list-table::
   :header-rows: 1

   * - 强 → 弱
     - 内容
     - 分组方式
   * - 1
     - 括号、函数参数边界、成员访问和下标
     - 先确定完整操作数
   * - 2
     - 一元负号 ``-``
     - 作用于紧随的完整操作数
   * - 3
     - ``*``、``/``、``%``
     - 同级，从左到右
   * - 4
     - ``+``、``-``；函数结果作为完整操作数参与算术
     - 同级二元算术从左到右
   * - 5
     - ``&``、``|``、``^``、``<<``、``>>``；单目 ``!`` 的操作数止于同组二元符号
     - 三者同级，从左到右
   * - 6
     - 比较 ``== != < > <= >= =< =>`` 及重载专用 ``->``
     - 同级，从左到右；不展开链式比较
   * - 7
     - 逻辑取反 ``not``
     - 包含右侧算术、位运算和比较，止于 ``and/or``
   * - 8
     - ``and``、``or``
     - 两者同级，从左到右，内置版本仍短路

例如 ``20 - 3 - 2`` 为 15，``24 / 3 / 2`` 为 4.0；
``1 | 2 & 4`` 按 ``(1 | 2) & 4`` 得到 0，不按 C/C++ 的位运算优先级解析。
``6 & 3 == 2`` 按 ``(6 & 3) == 2`` 为 true；
``not 6 & 3 == 0`` 按 ``not ((6 & 3) == 0)`` 为 true。
``true or false and false`` 按 ``(true or false) and false`` 为 false。
需要其他组合时显式加括号，例如 ``a | (b & c)``、``a or (b and c)``。

“从左到右”表示同级左结合及操作数的求值顺序，优先级决定分组，不要求先执行
文本中靠右的函数。例如 ``f(1) + f(2) * f(3)`` 依次调用 f(1)、f(2)、f(3)，
但算术分组为 ``f(1) + (f(2) * f(3))``。
比较是逻辑判断层，链式比较不会自动变为两个条件；应写 ``a < b and b < c``。

兼容性与重载
^^^^^^^^^^^^

以前 ``&`` / ``|`` 是 ``and`` / ``or`` 的别名，现在只表示位运算。
原来的布尔表达式必须改写为 ``and`` / ``or``，或者自行提供对应的布尔重载。
以前 ``and`` 高于 ``or``、``not`` 高于所有二元操作，现在按上表的新分组规则。
新规则只影响重新编译的源码，既有字节码的执行规则不变。

三个符号沿用现有重载规则，可以在自由函数、命名空间或类中声明，
返回类型必须包含 ``operator`` 标记；类方法使用一个 ``self`` 和一个普通参数，
精确匹配优先于泛型，同等适合候选会报二义性。左右操作数仍依次求值，右侧 ``self``
不改变求值次序。支持自由函数 ``inline``、``const``、泛型及编译期 ``compif``。

.. code-block:: text

   func ^:operator int(a:int, b:int) {
       return a + b;
   }

``.symbol`` 仍是五列竖线分隔；名字及简记符号中的操作符 ``|`` 用 ``%7C`` 转义，
例如 ``%7C|free_operator|_F%7Ciii|int|int,int``。编译器和 AOT 读取时还原，
不会把符号拆成额外的列，字节码和原生导出的真正函数名仍包含 ``|``。

执行与测试
^^^^^^^^^^

动态位运算使用 AXBIN 1.5 的 ``BITAND``、``BITOR``、``BITXOR``，
以及 16 槽版本 ``LBITAND a b c``、``LBITOR``、``LBITXOR``：
前两个槽执行运算，结果写到第三个槽，槽号为 0～15。优化器可合并栈形式为槽形式。
常量表达式可以直接折叠，不新增运行时指令；含函数指针及动态位运算时使用较新的 1.5。
VM、编译期求值和汇编 AOT 行为一致；AOT 使用真实的 ``and``、``or``、``xor`` 指令，
不回退 VM。读取旧版 1.2 / 1.3 / 1.4 字节码仍受支持。

``bitwise_operators`` 与 ``bitwise_aot_execution`` 覆盖内置类型、负数、溢出、
同级优先级、函数边界、不短路、16 槽优化、重载、泛型、编译期求值、转义和二进制库。
语言功能版本标签为 ``1.4.0``，字节码指令集版本为 ``AXBIN 1.5``。

单目位取反 !（1.5.0）
----------------------

``!`` 已改为位运算符，不再是逻辑 ``not`` 的别名。内置 ``!int`` 返回 ``int``，
按 64 位补码翻转每一位，继续检查 ``int`` 的 ``-4294967296..4294967296`` 范围。
例如 ``!0`` 为 -1、``!1`` 为 -2、``!-1`` 为 0、``!!42`` 为 42。
``!4294967296`` 的结果为 -4294967297，越界时运行时或编译期求值报错。

``!byte`` 只翻转 8 位并返回 ``byte``：0→255、255→0、213→42，不会生成负值。
``bool``、``float`` 等类型必须自行提供重载，否则拒绝；逻辑取反写 ``not flag``。
旧源码的 ``!flag`` 或 ``!value`` 调用 ``not`` 重载的用法应迁移为 ``not flag``、
``not value``，已经编译好的旧字节码不会改变行为。

.. code-block:: text

   import std;
   func main:int() {
       value input:byte = oiput::int_byte(213);
       value result:byte = !input;
       return oiput::byte_int(result);
   }

``!`` 属于位运算组。算术强于它，比较与逻辑弱于它，函数和括号保持原有边界。
``!a + b`` 按 ``!(a + b)`` 计算；``!a & b`` 按 ``(!a) & b`` 计算；
``!a == b`` 按 ``(!a) == b``，重复前缀 ``!!a`` 从内向外执行。
``!a`` 的操作数只求值一次，且不会查询 ``not`` 的重载。

``!`` 可在自由函数、命名空间和类中重载，返回类型须含 ``operator``。
自由函数恰好一个参数，类实例方法只写 ``self``，例如：

.. code-block:: text

   func !:operator int(value:int) {
       return value + 1;
   }

类方法写成 ``func !:public operator int(self)``。
支持泛型、``inline``、``const`` 和 ``compif``；权限和二义性仍按现有规则检查。
导出自由函数的 ``.symbol`` 标签为 ``free_operator``，类方法为 ``operator_left``。

动态单目位取反使用 AXBIN 1.6：``BITNOT`` 为栈形式；
``LBITNOT a 0 c`` 从槽 a 读取并写入槽 c，两槽必须在 0～15。
两条指令的 ``flags`` 位 0 表示按 byte 的 8 位执行；无该位则按 int 执行。
AOT 的 int 版本使用真实 ``not rax``，byte 版本检查输入后使用 ``xor rax,255``。
与二元位运算或函数指针混用时采用最高需要的字节码版本，不降级到 1.4/1.5。
不使用单目位取反时，旧版 1.2～1.5 字节码继续受支持。

``bitwise_not`` 和 ``bitnot_aot_execution`` 覆盖宽度、范围、优先级、一次求值、
自由/类重载、泛型、编译期、槽形式、版本校验与真实原生执行。
语言功能标签为 ``1.5.0``，最新字节码为 ``AXBIN 1.6``。

按位移位 << 和 >>（1.6.0）
---------------------------

``<<`` 左移，``>>`` 逻辑右移，空位补零，移出位宽的部分直接丢弃，不做循环移位。
右操作数必须是非负 ``int`` 或 ``byte``；负计数可静态确定时是编译错误，否则运行时错误。
两侧从左到右各求值一次，返回类型与左操作数一致。

.. list-table::
   :header-rows: 1

   * - 左操作数
     - 位宽 / 编译警告阈值
     - 结果规则
   * - ``int``
     - 64 位（8 字节）
     - 64 位补码位模式，右移补零；结果仍检查 int 范围
   * - ``float``
     - 64 位（8 字节）
     - IEEE-754 原始位模式，不是数值乘除
   * - ``bool``
     - 8 位（1 字节）
     - 零归为 false，非零归为 true
   * - ``byte``
     - 8 位（1 字节）
     - 结果保留 8 位，范围 0～255
   * - ``str``
     - max(512, 文本字节数) × 8 位
     - 宽度为 max(512, 文本字节数)，尾部补零；首字节是高位

计数大于等于位宽时，结果全部为零；``str`` 保留当前移位宽度的零字节。
例如 ``1 << 64`` 为 0，``true << 1`` 为 true，``true >> 1`` 为 false。
布尔结果每次都会归一化，连续移位不是保留一个隐藏的原始字节。
整数采用无符号位模式移动后解释回有符号整数，``-1 >> 1`` 会超出当前 int 范围并报错；
``1 << 33`` 同样报错，不改变已有的 ``-4294967296..4294967296`` 值域。

.. code-block:: text

   func move:int(value:int, count:int) {
       return value << count;
   }

   func main:int() {
       return move(21, 1);
   }

浮点移位可以产生无穷、NaN、非规格化值，其位模式会保留，不能把它当作乘 2 或除 2。
字符串结果是原始字节数据，可能包含零字节或无效 UTF-8。
``"ABC" << 8`` 返回以 ``B、C、0`` 开头的 512 字节，
``"ABC" >> 8`` 返回以 ``0、A、B、C`` 开头的 512 字节。
可以用 ``(List<byte>)value`` 获取全部字节；它不是标准库 ``string`` 对象的隐式移位。

优先级、重载与警告
^^^^^^^^^^^^^^^^^^

``<<``、``>>`` 与 ``&``、``|``、``^`` 同级，从左到右。
算术高于移位，比较和逻辑低于移位：``1 + 2 << 3`` 为 24，
``8 >> 1 << 1`` 为 8。``!a << b`` 是 ``(!a) << b``。
三个以上的泛型闭合尖括号仍可连续书写，词法的 ``>>`` 不破坏嵌套 ``fhandle/List`` 类型。

可以声明自由、命名空间、类操作符重载，返回类型必须包含 ``operator``。
类方法按原规则写一个 ``self`` 和一个普通参数；支持泛型、``inline``、``const``。
自定义重载不受内置位宽警告规则限制。

编译器能确定右值**严格大于**对应位宽时显示 warning，指出文件、行、操作符位置和函数，
泛型还显示具体实例化类型；不会因为 warning 而停止编译。
可确定的值包括字面量、常量表达式、编译期函数、全局/局部常量及保守分析的直线已知值。
无法确定的运行时右值不会警告；运行时仍正常执行丢位规则。
等于位宽也会清零，但不符合“严格大于”的警告条件：``1 << 64`` 不警告，``1 << 65`` 警告。

.. code-block:: text

   func main:int() {
       value count:const int = 64 + 1;
       return 1 << count;
   }

编译器会报告类似 ``warning: shift count 65 exceeds 64-bit width of int``，
并使用 ``^^`` 标示移位符号；仍生成可运行的字节码，结果为 0。
C++ 的 ``compile_source``、``compile_file``、``compile_library_file`` 可传入
``std::vector<SourceWarning>*`` 获取警告；``axiomc`` 会将警告写入 stderr，成功仍返回 0。

后端与版本
^^^^^^^^^^

动态移位采用 AXBIN 1.7 的 ``SHL/SHR`` 和 16 槽 ``LSHL/LSHR``，
flags 分别表示 int=0、byte=1、float=2、bool=3、str=4。
槽形式为输入槽 a、计数槽 b、输出槽 c，全部为 0～15；混用旧指令采用最高需要的版本。
VM、常量折叠和编译期求值共用同一移位规则。
汇编 AOT 的数值类型使用真实 ``shl/shr`` 并检查计数，避免 x86 自动按低 6 位取模；
str 使用实体标准库 ``axiom_native_str_shl/shr``，不通过 VM 模拟。
需要同步更新编译器、VM、AOT 和 ``AxiomStd`` 实体库。

``shift_operators`` / ``shift_aot_execution`` 验证五类输入、丢位、位模式、优先级、
过大/负计数、泛型警告、警告位置、槽形式与真实原生执行。
语言功能标签为 ``1.6.0``，最新字节码为 ``AXBIN 1.7``，旧版 1.2～1.6 仍可读取。


箭头操作符
----------

``->`` 是仅用于重载的二元操作符，支持自由函数与成员函数。
其优先级与比较操作符相同，同级从左到右结合。
未找到匹配的重载时编译失败。它没有内置的指针或成员访问行为。

.. code-block:: text

   func ->:operator int(left:int,right:int){
       return left+right;
   }
   func main:int(){
       return 40->2;
   }

运行退出码为 42。成员重载可将任一操作数声明为 self，
并遵守现有的可见性、泛型和二义性检查。
