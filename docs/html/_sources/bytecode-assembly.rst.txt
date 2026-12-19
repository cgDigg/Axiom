字节码汇编与内联 asm
======================================

本章面向需要阅读或编写 Axiom 字节码的读者。先掌握函数、代码块和操作数栈，再尝试内联 asm；这里的文本指令不是 CPU 汇编。

Axiom 1.11.0 提供文本字节码汇编器 axbin-as，以及函数内的 asm 语句。
它们生成普通 AXBIN 指令，不是 CPU 原生汇编；VM、JIT 和 AOT 使用同一份字节码。
本功能不更改运行模式参数的位置要求。
编译器生成 handle 访问时，``load_index`` 和 ``store_index`` 的 ``b`` 操作数
用作空值检查标记：1 表示解引用访问，2 表示 free，3 表示 point；0 保持普通列表语义。
反汇编和重新汇编必须保留这些标记，不能把它们作为无用操作数删除。
JIT 保留既有指令支持范围：例如 LNEG 可回退 VM，严格 JIT 模式遇到不支持的指令仍报错，
不会因其来自 asm 就绕过原生执行检查。

编译时附加输出字节码文本
--------------------------------------

.. code-block:: text

   axiomc main.ax /asm
   axiomc /asm main.ax -o out/program.axbin
   axiomc library.ax --library --asm -o out/library.axbin
   axbin-as out/program.axasm -o out/rebuilt.axbin

``/asm`` 和 ``--asm`` 等价，可以放在源码前或后；它们不改变运行器的参数规则。
原有 axbin、symbol 和 axdb 产物仍按原规则生成，另外在 axbin 同目录生成同名 axasm。
例如输出 out/program.axbin 时，文本路径就是 out/program.axasm。
多源码合并编译同样按最终输出名称生成一份文本；没有该选项时不生成或清理文本文件。
这是 Axiom 字节码，不是 MASM/GAS 原生汇编，不调用原生汇编器或链接器。

编译器输出使用完整的 ``.axasm 1`` 格式，保留全部函数、字符串表、依赖、
常量、指令字段和调试记录，能够覆盖调用、类、异常等普通编译结果。
axbin-as 自动识别此格式，经过 AXBIN 校验后回编译，不进行改变指令布局的额外优化。
因此，未编辑的编译器文本回编译后与原 axbin 的内容相同。
调试记录也保留在文本中，但 axbin-as 不生成 axdb；需要调试时仍需原来的匹配 axdb 和源文件。

.. code-block:: text

   .axasm 1
   .program 1 7 0 0
   .constant int 42
   .function "main" "_Fmaini" 0 0 0 64 0 2 0
   .code
   func main:
       entry:
           constant const=0
           RET returns=1

文件头：.axasm 与 .program
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

这两行是文件头元数据，不是运行时执行的指令：

.. code-block:: text

   .axasm 1
   .program 1 7 0 0
   #        │ │ │ └─ entry_function：入口函数表索引
   #        │ │ └─── flags：整个程序的标志位
   #        │ └───── minor：AXBIN 次版本
   #        └─────── major：AXBIN 主版本

``.axasm 1`` 表示“这是第 1 版 Axiom 汇编文本格式”。
这里的 1 只决定文本该怎样解析，例如元数据、func、命名操作数和代码块的语法；
它不是程序入口，也不是 Axiom SDK 的发行版本。
完整格式以这行开头，axbin-as 据此区别于旧的标量简写格式；目前只接受文本格式版本 1。

``.program`` 后面固定有四个十进制整数，顺序不能交换：

.. list-table:: .program 1 7 0 0 的字段含义
   :header-rows: 1
   :widths: 12 23 65

   * - 位置与值
     - 字段
     - 含义
   * - 第 1 个：1
     - major
     - AXBIN 指令集主版本。
   * - 第 2 个：7
     - minor
     - AXBIN 指令集次版本，与前一个字段组合成 AXBIN 1.7。
   * - 第 3 个：0
     - flags
     - 程序级标志位为零，即没有设置任何程序级标志。通常保留编译器生成的值，不要自行猜测位含义。
   * - 第 4 个：0
     - entry_function
     - 入口函数是函数表中的第 0 项，即第一条 .function 元数据定义的函数。

``.axasm 1`` 的文本格式版本与 ``.program 1 7`` 的 AXBIN 版本是两件事，
它们也都不等于 SDK 的 1.11.0 等发行版本。
当前 AXBIN 校验支持 1.2 到 1.13，实际指令必须满足对应版本要求；
例如移位指令需要 1.7，不能只把 7 改成较小数字来“降级”程序。

flags 不是函数的 flags，也不是指令的 flags；``--library`` 也不表示这里必须填 1。
entry_function 是从零开始的函数表索引，不是代码地址、指令编号、局部槽编号或代码块名。
例如入口元数据为 1 时，指向第二条 .function；只有一条 .function 却填 1 会校验失败。
编译器会为可执行程序填写 main 所在的函数表索引，不保证 main 总排在第一项；
当前命令行运行器仍按 main 名称调用，不应把修改此字段当成重命名 main 的方式。

这两条文件头在完整文本中都只能声明一次；.program 必须出现在表项和 .code 之前。
手写时可使用示例中的值作为兼容 1.7 的起点；查看编译器输出时应保留它们，
把精力放在 .code 下的函数和代码块上。

函数与指令的书写方式
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

生成可导入的字节码库
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``axbin-as --lib`` 同时生成 AXBIN 和同名的 .symbol 文件。
这里只处理 Axiom 字节码，不是原生汇编占位工具 axiom-as。
只有以 ``public func 名称:`` 声明函数体的自由函数会进入符号表；
普通 ``func 名称:`` 仍留在字节码中供内部调用，但不会导出。

.. code-block:: text

   .axasm 1
   .program 1 7 0 0
   .function "identity" "_Fidentityii" 0 1 1 64 0 2 0
   .signature "int" "int"
   .code
   public func identity:
       LLCL local=0
       RET a=1

.. code-block:: console

   axbin-as --lib identity.axasm -o identity.axbin

生成 identity.symbol，其中一行为 ``identity|function|_Fidentityii|int|int``。
把这两个文件放在一起即可通过 ``from local import identity;`` 导入。
``--lib`` 可放在输入文件前后；没有这个选项时使用 public func 会报错。

``.signature`` 放在对应 .function 后、下一个 .function 前，且必须位于 .code 前。
第一个带引号的类型是返回类型，随后每个类型按顺序对应一个参数。
例如 ``.signature "List<byte>" "str"`` 表示接收 str 并返回 List<byte>。
类型使用语言本身的写法，支持内置类型、类名、数组、List、handle、container、fhandle 等；
类和枚举的定义仍须由相应库提供，签名不会自动生成类型定义。
声明的参数数目、返回类型大类和完整符号编码必须与 .function 一致，否则报错。

无参数且返回内置类型（int、float、bool、str、byte、void）的导出函数可省略 .signature；
其余导出函数必须提供，避免从有歧义的符号文本推测签名。
此功能导出已定义的自由函数，不支持导出外部函数占位声明或类方法。
函数名有重载时，func 后可使用完整符号来唯一指定函数。
函数体声明必须与 .function 的 code_offset 一致；元数据的指令范围仍需准确填写。

.function 的九个字段
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. code-block:: text

   .function "main" "_Fmaini" 0 0 0 64 0 2 0
   #         name   symbol   │ │ │  │ │ │ └─ flags
   #                        │ │ │  │ │ └─── code_count
   #                        │ │ │  │ └───── code_offset
   #                        │ │ │  └─────── max_stack
   #                        │ │ └────────── local_count
   #                        │ └──────────── parameter_count
   #                        └────────────── return_type

这是一条函数表记录，不是函数调用，也不会执行函数体。它的九个字段固定按下面顺序排列：

.. list-table:: .function 字段对照
   :header-rows: 1
   :widths: 25 18 57

   * - 字段
     - 示例值
     - 含义
   * - name
     - "main"
     - 函数名称，运行器可以按这个名称查找 main。
   * - symbol
     - "_Fmaini"
     - 编译器生成的完整符号，用于区分和链接函数。此处 _F 表示自由函数符号前缀，main 是名称，末尾 i 表示返回 int；没有参数类型编码。
   * - return_type
     - 0
     - 返回类型编号。当前 0 表示 int，不是 void；void 的编号是 7。
   * - parameter_count
     - 0
     - 字节码形参数量，此例没有参数；成员函数可能包含隐含 self。
   * - local_count
     - 0
     - 局部槽总数，此例不用局部槽。形参、self 和编译器临时槽也计入，不能只统计源码中的局部变量声明。
   * - max_stack
     - 64
     - 计算栈容量信息，以值的个数计，不是 64 字节，也不是局部槽个数。VM 用它预留栈容量，不表示一定会使用 64 项，也不是当前 VM 的硬上限。
   * - code_offset
     - 0
     - 函数第一条指令在整个程序指令流中的零起始索引，不是机器地址或文件字节偏移。
   * - code_count
     - 2
     - 函数包含两条指令，即示例中的 constant 和 RET。标签、func、注释和元数据行都不计数。
   * - flags
     - 0
     - 函数级标志为零：此例是普通自由函数字节码，没有隐含 self、内置或外部函数标记。不要与 .program 的程序级标志或指令 flags 混淆。

因此，这条记录整体表示：“名为 main、符号为 _Fmaini 的无参数 int 函数，
不用局部槽，栈容量信息为 64，从全局第 0 条指令开始，共有 2 条指令，函数标志为零”。
其指令范围为 ``[code_offset, code_offset + code_count)``，此例即 ``[0, 2)``，
只包含索引 0 和 1，不包含索引 2。
64 是该示例采用的容量值，编译器优化后可能写出更小的实际栈深度，不必手工改回 64。

``.function`` 负责签名、槽数量和指令范围；下面的 ``func main:`` 负责函数体的可读组织和块名作用域。
后者不替代前者，也不算作一条指令；增加一条真实指令时，必须同步 code_count，
必要时同步后续函数的 code_offset 和调试范围。它们不会因为缩进或块名而自动重算。
如果这个函数是第一条 .function 记录，那么它在函数表中的索引为 0；
该函数表索引与本行 code_offset 恰好同为 0 只是巧合，两者不是同一个字段。

类型编号与符号类型编码
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

汇编里有两套不同的类型表示：.function 的 return_type 使用数字编号，
而 _Fmaini 等函数符号使用字符串编码。数字 0 和字母 i 都能表示 int，
但位置和用途不同，不能互换。

.. list-table:: 当前 TypeKind 编号与类型编码
   :header-rows: 1
   :widths: 12 28 60

   * - 数字编号
     - 类型
     - 函数符号中的编码
   * - 0
     - int
     - i
   * - 1
     - float
     - f
   * - 2
     - bool
     - b
   * - 3
     - str
     - s
   * - 4
     - byte
     - y
   * - 5
     - 自定义类型
     - 类型的内部名称，例如 string、Box 或 nsp_std_String。
   * - 6
     - 数组
     - 元素类型编码后加 a。
   * - 7
     - void
     - v
   * - 8
     - List
     - 元素类型编码后加 l（小写字母 L）。
   * - 9
     - auto
     - 没有未绑定 auto 的符号编码；泛型实例化后使用具体类型编码。
   * - 10
     - handle
     - 指向类型编码后加 h。
   * - 11
     - container
     - c 开头、z 结尾，中间保存允许类型名称的长度和名称。
   * - 12
     - fhandle
     - q 开头、z 结尾，中间保存签名中各类型编码的长度和内容。
   * - 13
     - 可空类型 T?
     - __axiom_nullable_ 加基础编码长度、下划线和基础编码；例如 int? 为 __axiom_nullable_1_i。

数字编号只说明类型大类，不包含所有类型信息。
AXBIN 1.11 的 ``unsigned int`` 和 ``unsigned float`` 分别使用编号 0 和 1，
在简记符号中用 ``__axiom_unsigned_i`` 和 ``__axiom_unsigned_f`` 区分。
无符号运算使用 ``checked_unsigned``。它的 ``operation`` 操作数指定基本运算的
操作码，0 表示转换并检查栈顶；其他操作码从栈取两个数。``floating=1``
表示浮点结果，省略则表示整数结果。通过检查后，结果压回求值栈。
例如 Box 和枚举都属于自定义类型，return_type 都可能是 5，
不能只凭这个数字恢复完整签名；还要结合函数符号、类型名称和其他元数据。
编号 9 是编译器的泛型类型类别，不意味着未实例化的 auto 可以直接作为运行时类型使用。
null 是操作符，不是类型，因此没有单独的类型编号或类型编码。

从 1.29.2 起，源码中的 str 与 string 均为类型编号 3、编码 s。
旧字节码中的对象字符串仍可能为编号 5、编码 string，不能当作新值 ABI 使用。
std::String 等用户封装类还会带命名空间的内部名称，不自动变成编码 s。

自由函数符号按这个顺序拼接：

.. code-block:: text

   _F + 函数名 + 各显式参数的类型编码 + 返回类型编码

例如 func add:int(a:int,b:int) 按 ``_F + add + i + i + i`` 拼成 ``_Faddiii``：
add 后面的前两个 i 是两个参数，最后一个 i 是返回类型。
``_Fmaini`` 没有参数编码，最后的 i 表示返回 int。
``_Fprintsv`` 则可以表示 print 接收一个 str 参数并返回 void。
类方法还带所属类型的符号前缀；self 等成员调用规则应结合完整符号和 parameter_count 查看，
不能把所有类方法都当作自由函数来拆解。

复合类型编码的例子：

* List<int> 为 il；List<str> 与 List<string> 均为 sl。旧对象字符串列表的编码 stringl 仅用于旧字节码兼容。
* int[4] 为 ia，int[] 也为 ia；数组符号编码本身不保存固定长度，不能从 ia 还原 4。
* handle<int> 为 ih。
* 无限制 container 为 cz；container<int,bool> 为 c3_int4_boolz。
* fhandle<int,int,bool> 为 q1_i1_i1_bz：第一个类型是返回 int，后面是 int 和 bool 两个参数。

fhandle 的每一段是“类型编码的字节长度、下划线、类型编码”。
例如 List<byte> 编码为 yl，所以 fhandle<int,List<byte>> 编码为 q1_i2_ylz。
container 的每一段使用允许类型名称的字节长度和名称；名称里的非字母数字字符会替换为下划线。
长度不是类型编号，也不是形参数量；允许类型的顺序会反映在编码里。
这些是当前工具链的内部符号规则，不表示任意组合都能绕过语言本身的类型限制。

阅读函数体
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

完整格式使用 ``func 名称:`` 分隔函数，块名单独占一行，指令缩进书写；
不再为每条指令生成 L1 一类地址标签。
操作数使用有含义的名称，例如 ``constant const=0``、``LLCL local=0`` 和 ``call function=2 args=1``。
省略的字段默认为零；非零 format/flags 才会显示，特殊低层字段仍可使用 a/b/c 名称。
jump、BR、LIFJUMP 和 try_begin 都引用本函数内的块名，例如 ``jump target=loop``、
``BR true=success false=failure``、``LIFJUMP local=2 true=loop false=exit``。
不同函数可以复用 entry、loop 等块名；函数显示名遇到同名重载时会附加编号，符号表仍保留真实符号。
``func`` 声明函数体的块名作用域；签名和调用索引仍由 .function 元数据决定，改显示名不会改真实函数符号。
自动生成的 loop/true/false/catch 名称只是控制流提示，不是恢复出来的源码变量或 if/while 名称。
为兼容早期文本，读取器仍接受 a/b/c/format/flags 五字段位置语法，但编译器不再生成它。
常量和调用附有以 # 开头的说明注释，便于对应常量内容和函数符号。
字符串使用双引号，反斜线与双引号需要转义，控制字节写作十六进制转义，例如 ``\x0a``。
浮点常量保存其 64 位位模式的无符号十进制数，避免小数格式化损失精度。

``.program`` 保存版本、程序标志和入口函数编号；``.string``、``.dependency``、
``.constant`` 按出现次序定义各表项，索引从零开始。
``.function`` 保存名称、符号及返回类型、形参数量、局部槽数量、最大栈、
指令起点、指令数量、函数标志；``.debug`` 保存路径、符号、注解、行列、范围和源码指纹。
手工增删指令时，函数范围及调试范围等元数据也需保持一致，否则可能校验失败。
此低层格式遵循现有 AXBIN 校验规则，不具备内联 asm 的源码变量权限信息；
不能用它绕过源码编译阶段的权限要求来声明“安全的内联汇编”。

从零读懂函数、栈和代码块
--------------------------------------

先读 ``.code`` 后面的函数体，表格元数据可以稍后查看。
``constant const=0`` 的 0 是常量表索引，不是整数零；
``LLCL local=0`` 的 0 是局部槽编号，不是常量索引。
源码变量名通常已经丢失，不能把槽号当成源码变量名称。

* constant 将常量压入计算栈；LLCL 将槽中的值压栈。
* SLCL 将栈顶写入槽；flags=1 表示写入后仍保留栈顶，未设置时取走栈顶。
* ADD 取走两个栈顶数值并压入它们的和；pop 丢弃一个栈顶值。
* RET returns=1 取走栈顶作为返回值，RET returns=0 返回 void。
* LADD left=0 right=1 dest=0 直接操作局部槽，不经过计算栈。

BR 会取走栈顶 bool：true 时进入 true 指定的块，false 时进入 false 指定的块。
LIFJUMP 从 local 指定的 bool 槽读取条件，不取走栈顶；jump 无条件进入 target 块。
它们都不接受原生机器地址，完整格式也不使用指令编号作为跳转操作数。

下面是可保存为 count.axasm 并交给 axbin-as 的完整示例。
仓库中对应的可运行文件是 ``src/examples/count.axasm``，已纳入命令行回归测试。
槽 0 保存计数，槽 1 保存步长 1，槽 2 保存上限 42，最终返回 42。

.. code-block:: text

   .axasm 1
   .program 1 7 0 0
   .constant int 0
   .constant int 1
   .constant int 42
   .function "main" "_Fmaini" 0 0 3 64 0 13 0
   .code
   func main:
       entry:
           constant const=0
           SLCL local=0
           constant const=1
           SLCL local=1
           constant const=2
           SLCL local=2

       loop:
           LADD left=0 right=1 dest=0
           LLCL local=0
           LLCL local=2
           less
           BR true=loop false=exit

       exit:
           LLCL local=0
           RET returns=1

.. code-block:: text

   axbin-as count.axasm -o count.axbin
   axiom --vm count.axbin

运行器将使用 main 的返回值作为进程退出码，因此这里得到退出码 42，不会自动打印 42。
函数调用的 function 字段是函数表索引，args 包含字节码调用约定要求的实参个数，
成员调用可能包含 self；优先查看行尾生成的函数名注释，不要仅凭数字猜测签名。
修改普通指令内容不需要计算跳转地址；增删指令仍需同步 .function 中的指令范围，
以及已有 .debug 记录的范围。本格式目前不会自动重算这些元数据。

独立汇编
--------------------

.. code-block:: text

   constant 40;
   SLCL 0;
   constant 2;
   SLCL 1;
   jump sum;
   sum:
       LADD 0 1 0;
       LLCL 0;
       RET;

保存为 example.axasm，执行：

.. code-block:: text

   axbin-as example.axasm -o example.axbin
   axiom --vm example.axbin
   axiom --just-jit example.axbin
   axiom-aot example.axbin -o example.exe

上述简写格式定义一个无参数、返回 int 的 main，提供编号 0 到 15 的 int 槽。
槽最初未初始化，使用前必须在所有可达路径上写入。
RET 不带操作数，从栈顶取得一个 int 返回，返回前栈内必须恰有一个值。
简写格式不支持定义多个函数、对象布局或外部符号；完整格式用于保留编译器的这些信息。

内联 asm
--------------------

.. code-block:: text

   func main:int(){
       value a:int=0;
       value one:int=1;
       value limit:int=42;
       value more:bool=false;
       asm {
       loop:
           LADD a one a;
           LLT a limit more;
           LIFJUMP more loop done;
       done:
       }
       return a;
   }

内联槽使用当前函数的 int/bool 局部变量或形参名称，不接受裸槽号。
不能读取对象内部成员、全局变量、非标量值或未初始化的局部变量，不能写 const。
建议所有参与汇编的变量先在 Axiom 中初始化；汇编内初始化不会把变量标记为
Axiom 后续语句可读取的已初始化变量。
每个 asm 有独立标签作用域，只能跳到同一块内的标签；块尾标签表示离开该块。
入口栈为空，所有可达出口必须保持空栈，不允许 RET、call、LCALL、异常处理或裸内存操作。
普通函数、类方法和 inline 函数可以使用；const 函数不能使用。
汇编写入会使后续编译期求值缓存失效，不会把运行时计算误当作常量。

指令及语法
--------------------

指令名称不区分大小写，标签与变量名称区分大小写。
每条指令以换行或分号分隔，操作数以空白或逗号分隔，可使用双斜线行注释。
简写文件和内联块使用相同的受限指令集：

* constant 后面是 int 或 true/false 字面量，不是常量池索引。
* LLCL 槽名将值压栈；SLCL 槽名取走栈顶并写入槽，不保留栈顶副本。
* pop、nop 无操作数；negate、BITNOT 处理栈顶 int。
* ADD、multiply、divide、modulo、BITAND、BITOR、BITXOR 取出两个 int 并压入结果。
* equal、not_equal 比较同类型 int/bool；less、less_equal、greater、greater_equal 比较 int，结果为 bool。
* LADD、LSUB、LMUL、LDIV、LMOD 使用“源槽 源槽 目标槽”，处理 int。
* LNEG 使用“源槽 目标槽”，处理 int，编码时目标放入 c 字段。
* LEQ、LNE、LLT、LLE、LGT、LGE 比较两个 int 源槽，写入 bool 目标槽。
* LAND、LOR 读取两个 bool 源槽并写入 bool 目标槽。
* jump 标签无条件跳转；BR 真标签 假标签取走栈顶 bool。
* LIFJUMP bool槽 真标签 假标签从槽读取条件，不改变栈。

槽运算指令的物理槽必须位于 0 到 15；LLCL/SLCL 可以引用编译器分配的更大槽号。
实际槽号由编译器决定，inline 展开后会再次验证限制。
未列出的指令明确报错，而不是自动猜测操作数含义。

检查与优化
--------------------

汇编器自动把标签转换成指令索引，并在最终字节码优化后更新跳转目标。
重复/未定义标签、错误操作数数量、非法槽、写 const、类型冲突、栈下溢、
超过 64 项的栈、不同路径的栈形状不一致，以及可达的未初始化槽读取均拒绝编译。
汇编块最多包含 65535 条指令。

独立汇编器报告不可达指令和从未读取的槽写入；从未读取的 SLCL 会安全改为 pop，
保留其输入计算及溢出、除零等运行时检查，不擅自删除可能报错的运算。
随后使用现有字节码优化器消除无操作、冗余跳转和安全的重复槽搬运。
内联块的局部变量可能在块外读取，不会仅因为块内没读而删除写入。
带调试映射的源码遵循现有策略，保留映射范围，不执行改变指令索引的后置优化。
内联 asm 的调试范围对应整个语句，而不是为每条文本指令生成独立源码映射。

64 位整数（AXBIN 1.13）
----------------------

有符号常量 int 和新的无符号常量 uint 分别保存 int64 和 uint64。
subtract 消耗栈顶两个操作数并计算左值减右值，检查有符号溢出。
checked_unsigned 使用无符号算术和比较；uint 常量与 subtract 要求 AXBIN 1.13。
