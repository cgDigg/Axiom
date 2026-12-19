字节码、反汇编与 AOT
====================

本章按“字节码检查 → 原生汇编 → 目标文件 → 链接产物”说明 AOT 流程。遇到失败时，先确认停止在哪个阶段，再核对该阶段需要的输入和工具。

通用输出选项
------------

SDK 的八个命令行工具 ``axiomc``、``axiom``、``axiom-aot``、``axbin-as``、
``axbin-dump``、``axiom-debug``、``axiom-as`` 和 ``axiom-ld`` 均支持以下选项：

* ``--version``：输出工具名称和 SDK 版本后成功退出，不要求提供输入文件。
  与 ``--silent`` 同用时仍显示版本。所有工具使用同一个版本配置。
* ``--silent``：隐藏进度、生成成功等提示，保留结果数据与错误退出码。
  编译警告和错误仍然显示。它不是屏蔽所有标准输出的重定向选项。

建议把通用选项写在输入文件之前：

.. code-block:: powershell

   axiomc --version
   axiomc --silent program.ax -o program.axbin
   axiom --silent --vm program.axbin
   axiom-aot --silent program.axbin -o program.exe
   axbin-dump --silent --list program.axbin --file program.h
   axiom-debug --silent --run program.axbin

``axiom`` 的选项只在输入文件前解析；文件后的 ``--silent`` 和 ``--version``
原样传给 ``os::argv()``。Axiom 程序本身的输出不受静默模式影响。
``axiom-debug`` 的通用选项也应放在输入文件或 ``--run`` 前；交互模式隐藏
``debug>``、暂停位置提示和完成提示，仍显示指令执行结果、查询结果及错误追踪。
``dump`` 的反汇编和 C 数组、调试器的源码映射都是请求的结果，因此仍会输出。

AOT 静默模式会暂存外部汇编器、链接器的标准输出，成功时丢弃，失败时将其重放到
标准错误，随后报告失败退出码；外部工具的标准错误始终保留。
显式设置 ``--cmd`` 时仍会打印工作命令。

查看 AXBIN
----------

``axiomc`` 通常生成 AXBIN 1.3，包含函数指针指令时生成 AXBIN 1.4，
包含动态二元位运算指令时生成 AXBIN 1.5（含 16 槽版本），
单目 ``!`` 指令使用 AXBIN 1.6（``BITNOT/LBITNOT``）。
移位指令 ``SHL/SHR/LSHL/LSHR`` 使用 AXBIN 1.7。
保护栈指令 ``push local=槽`` / ``pop local=槽`` 使用 AXBIN 1.8。
可空值 ``T?`` 与 ``None`` 使用 AXBIN 1.9。当前工具仍可读取 AXBIN 1.2～1.8；
旧版工具不能读取超出自身支持范围的版本，
因此编译器、VM、AOT 和反汇编器需要一同更新。
可以使用反汇编器检查函数和指令：

.. code-block:: powershell

   src\dist\bin\axbin-dump.exe program.axbin

反汇编器会在引用型指令后附加解析结果。``constant`` 显示常量池索引、类型和值，
``call`` 和 ``LCALL`` 显示函数表索引、函数名与完整简记符号。例如：

.. code-block:: text

        2  constant          1 0 0  ; constant[1] = int(20)
        4  call              2 2 0  ; function[2] first _Ffirstifi

字符串中的换行、制表符、反斜杠和双引号会转义显示，避免破坏每条指令一行的格式。

常见指令包括：

* ``constant``：把常量池中的值压栈。
* ``LLCL`` / ``SLCL``：读取或写入局部变量槽。
* ``call`` / ``RET``：调用和返回。
* ``BR`` / ``jump``：条件分支和无条件跳转。
* ``new_object``、``load_member``、``store_member``：对象操作。
* ``make_array``、``load_index``、``store_index``：数组操作。
* ``try_begin``、``try_end``、``throw_value``：异常处理。
* ``floor_divide``：整数向下整除，供 ``//=`` 使用，原生后端生成真实 ``idiv``。

生成后的优化与校验
------------------

编译器在完成指令生成后自动执行多轮优化，直到指令不再变化；VM 和 AOT 使用
同一份优化结果，不需要额外命令行开关。这一阶段不改变源码语法。

``SLCL a`` 弹出栈顶并写槽，``LLCL a`` 读取槽并压栈，所以写后读不能直接全部
删除。AXBIN 1.3 为 ``SLCL.flags`` 增加位 0：保留栈顶的写槽，并检查该值已经
初始化。检查失败时仍保留已经发生的写槽，随后按原规则进入异常处理。例如：

.. code-block:: text

   SLCL 0 0 0          ; flags=0: 写槽并弹栈
   LLCL 0 0 0          ; 检查槽并压栈
   -> SLCL 0 0 0       ; flags=1: 写槽，保留栈顶并检查初始化

反汇编会显示 ``local[0] = stack.top (keep, checked)``，而不是把它显示成普通写槽。
原生 AOT 也支持该标记，保留对应的表达式临时槽。

当前优化包括：

* 同槽 ``SLCL; LLCL`` 合并为保留栈顶的写槽。
* 同槽 ``LLCL; SLCL`` 仅在所有到达路径都能证明该槽已初始化时删除。
* 删除无标记 ``nop``、不可达指令，以及安全的 ``constant; pop``、``LLCL; pop``。
* 保留栈顶的写槽后接 ``pop``，仅在栈顶已初始化时还原为普通写槽。
* 布尔常量分支只保留选中的路径；删除跳到下一条的跳转，简化非异常函数的跳转链。
* ``call; SLCL`` 融合为 ``LCALL``，``LLCL; BR`` 融合为 ``LIFJUMP``。
* 局部槽读取、基础二元运算、写槽融合为对应直达指令；取负融合为 ``LNEG``。

读未初始化的槽、除零、越界、调用和异常等可观察行为不会被当作冗余操作删除。
直达指令仍受前 16 槽的限制。优化窗口不能跨越跳转入口或异常处理边界；带异常
处理的函数不进行跳转链穿透。压缩后统一重定位函数范围、条件分支、循环和
``catch`` 入口，重新计算每个函数的最大栈深度。

优化前、每轮修改后和优化结束都会检查函数范围、索引、局部槽、调用参数数、
栈下溢和控制流合并时的栈深度。额外的指令校验错误包含函数名、简记符号及指令
位置，例如 ``function main (_Fmaini), instruction 0: operand stack underflow``。
未初始化读取仍是运行时错误，而不是一律在编译时拒绝。

回归测试 ``bytecode_post_generation_optimizer`` 对比优化前后的 VM 结果，覆盖
相邻读写、未初始化与释放后的读取、分支入口、循环、类型捕获、调用重定位、
超过 16 槽、随机算术输入、两万个元素的初始化和重复优化的幂等性。

异常类型元数据
--------------

AXBIN 1.2 的 ``try_begin`` 使用 ``flags`` 位 0 表示类型捕获、位 1 表示同一
``try`` 的首分支。``a`` 是捕获入口，``b`` 是错误类型字符串索引（``UINT32_MAX``
表示捕获全部），``c`` 是保存 ``Error.message`` 的局部槽。连续的捕获入口组成
有序处理器组，``try_end`` 退出整组。反汇编会显示捕获类型和消息槽。

``new_object`` 的 ``flags`` 位 0 表示带继承信息，``c`` 指向用换行分隔的基类名
字符串。链接时重定位两种指令中的类型字符串索引；读取器检查捕获入口、消息槽
以及继承字符串索引。新运行时仍支持这些指令的旧零标记形式。

16 槽直达优化
-------------

每个函数的前 16 个局部变量槽可以由优化指令直接寻址，槽编号范围是 0 到 15。
当表达式两侧和结果都位于这个窗口内时，编译器会把读取、运算和写回融合成一条
指令。例如 ``LADD 0 1 2`` 表示读取槽 0 和槽 1，执行加法并把结果写入槽 2。

所有基础运算都有对应形式：``LADD``、``LSUB``、``LMUL``、``LDIV``、``LMOD``、
``LNEG``、``LEQ``、``LNE``、``LLT``、``LLE``、``LGT``、``LGE``、``LAND`` 和
``LOR``。此外：

* ``LCALL function argc result`` 从栈上取得参数，但将调用结果直接写入 ``result`` 槽。
* ``LIFJUMP condition true_target false_target`` 直接读取布尔槽并选择跳转目标。

槽编号超过 15、操作数不是局部变量或必须保留短路求值时，编译器自动使用原有栈
指令，因此 16 槽窗口不会限制函数可拥有的局部变量总数。

每条指令固定为 16 字节。文件包含 CRC32 校验；运行器在执行前验证版本、节边界、
索引、函数范围和控制流目标。

可选的未检查整数优化
--------------------

``axiom-aot -O input.axbin`` 在现有寄存器与指令优化之外，省略原生整数运算的
``jo axiom_native_trap`` 和整数范围比较，也可与 ``--asm``、``--object`` 或库模式组合。
不指定 -O 时保持原有检查；VM 和 JIT 不受此选项影响。
这不是证明溢出不会发生，而是用户明确选择不检查整数溢出。
溢出后的结果不保证符合 Axiom 的整数范围；机器指令可能截断或产生原生异常，
调用方必须保证输入和中间结果处于有效范围。
类型、对象访问、下标、调用深度和除零等独立检查不会因此关闭。
对不可信输入或依赖溢出错误的程序不要使用 -O。

.. code-block:: console

   axiom-aot -O input.axbin --asm -o input.asm
   axiom-aot -O input.axbin --object -o input.obj

生成原生汇编并调用工具链
------------------------

``axiom-aot`` 接受已经编译并验证的 ``.axbin``，将可达函数逐条降低为 x86-64
机器指令。输出不再嵌入 AXBIN 数据，不调用 ``axiom_aot_execute``，也没有解释器循环。

* ``call`` / ``LCALL`` 生成真实 ``call axiom_fn_N``，返回使用 CPU 的 ``ret``。
* ``jump`` 生成 ``jmp axiom_pc_N``。
* ``BR`` / ``LIFJUMP`` 生成 ``test``、条件跳转和 ``jmp``。
* 局部变量与表达式临时值放进原生栈帧；临时槽位置在编译时确定，不是运行时 VM 栈。
* 整数运算使用 ``add/sub/imul/idiv`` 等指令；浮点运算使用 SSE2。

例如：

.. code-block:: text

   func add:int(a:int,b:int) {
       return a+b;
   }
   func main:int() {
       value answer:int = add(40,2);
       if answer==42; {
           return answer;
       }
       return 1;
   }

.. code-block:: powershell

   axiomc program.ax -o program.axbin
   axiom-aot program.axbin -o program.exe

生成结果包含汇编源文件、目标文件和 ``-o`` 指定的链接产物。可以使用
``--assembly``、``--object-output``、``--assembler`` 和 ``--linker`` 覆盖路径；
三种输出必须互不相同。语法、类型、访问控制、重载和泛型实例化仍由前端检查。

只执行到指定阶段
^^^^^^^^^^^^^^^^^^

.. code-block:: powershell

   axiom-aot program.axbin --asm
   axiom-aot program.axbin --asm -o program.asm
   axiom-aot program.axbin --object
   axiom-aot program.axbin -obj -o program.obj

``--asm`` 只生成原生汇编，不调用汇编器或链接器；Windows/MASM 默认输出同名 .asm，
GAS 默认输出 .s。它与 axiomc 的 /asm 不同：后者输出 AXASM 字节码文本。
``--object`` 和 ``-obj`` 等价，生成目标文件后停止，不验证或调用链接器，
也不查找仅链接阶段需要的原生运行库；Windows 默认 .obj，其他平台默认 .o。
目标文件模式的临时汇编会清理，除非通过 ``--assembly 路径`` 显式要求保留它。
``-o`` 指定当前阶段的最终输出，不能覆盖输入 axbin；不同停止阶段不能同时指定。
这些模式也支持 ``--library`` 或 ``-LIB``，但不会实际链接共享库。

兼容旧拼写 ``--object 路径``，但现在它也表示目标文件生成后停止，不再继续链接。
若要保留完整流水线并仅修改中间目标文件路径，改用 ``--object-output 路径``：

.. code-block:: powershell

   axiom-aot program.axbin --object-output intermediate.obj -o program.exe

加上 ``--cmd`` 可以在每次调用外部工具前打印实际命令，包括带引号的路径和参数。
例如 ``axiom-aot program.axbin --cmd -o program.exe`` 会依次打印汇编和链接命令，
然后照常生成可执行文件。``--object --cmd`` 只打印汇编命令。

``--asm-outdir``、``--obj-outdir``、``--exe-outdir`` 分别指定原生汇编、
目标文件和链接产物的输出目录。链接产物包括可执行文件和 ``--library``
生成的库。目录不存在时会自动创建。目录选项替换产物路径的目录部分，
保留默认文件名或由 ``-o``、``--assembly``、``--object-output`` 指定的文件名。

.. code-block:: text

   axiom-aot program.axbin --asm-outdir build/asm --obj-outdir build/obj --exe-outdir build/bin

``--asm`` 只接受汇编输出目录。``--object`` 可指定目标文件目录；同时传入
``--asm-outdir`` 会保留中间汇编。``--cpp-allow`` 模式用 ``-o``
指定 C++ 输出路径，MSVC 伴随汇编与 C++ 文件放在同一目录。
``--asm`` 和 ``--cpp-allow`` 在进程内生成文本，因此没有外部命令可打印。

没有阶段选项时仍执行完整的生成、汇编和链接。停止阶段不会删除以前已存在的其他产物。
汇编器仍由 ``--assembler`` 或平台默认位置选择；目标文件模式需要可用的汇编器，
但不需要链接器。使用系统 as、ld 的 Linux/macOS 规则保持不变。

构建目标与支持范围
^^^^^^^^^^^^^^^^^^

汇编语法在构建 AOT 编译器时确定：

.. code-block:: console

   cmake -S src -B src/build-masm -DAXIOM_AOT_ASSEMBLY_SYNTAX=MASM
   cmake -S src -B src/build-gas -DAXIOM_AOT_ASSEMBLY_SYNTAX=GAS

``MASM`` 输出 ``.asm``；``GAS`` 输出带 ``.intel_syntax noprefix`` 的 ``.s``。
两者都使用 x86-64 指令。MSVC 默认选择 MASM，其他编译器默认选择 GAS；
ARM64 尚未实现，生成器会明确拒绝该目标，不生成假的入口代码。

当前原生后端支持 ``int``、``byte``、``bool``、``float``、``str``、已知类和 ``void`` 函数签名，
标量常量、局部变量、标量全局常量、算术/比较/布尔运算、条件分支、循环、递归、
多参数调用，以及使用这些操作的具体泛型实例。整数除法仍返回 ``float``，
不是截断整数除法；整数范围仍为 -9223372036854775808 到 9223372036854775807。

基础类方法、构造函数、``new_object``、``load_member`` 和 ``store_member`` 也直接
生成原生指令。实例方法的隐式 ``self`` 是第一个指针参数，不包含在简记符号的显式
参数列表中。例如 ``FileNotFoundError.init(message:str)`` 的机器函数实际接收
``(self, message)``，而符号仍以 ``_Finitsv`` 结尾。继承字段沿用前端的成员布局。
成员类型从可达写入推导；无法推导或跨类签名转换不匹配时，明确报错，不猜测布局。

只降低程序入口和公开库函数能到达的函数。``str`` 支持常量、参数、返回值、
复制、成员存取、拼接和比较。``string`` 支持构造、空值、拼接、比较、索引、
``size``、``index``、``paste``、``int_str``、``upper``、``lower`` 和 ``cut``。
字符串比较按字节内容进行，保留内嵌 NUL；``size()`` 与 VM 一致返回字节数。
``string[i]`` 返回 ``string``；``string.index(i)`` 保持返回 ``str``。
``List<int/byte/float/bool/str/string/已知类>`` 支持构造、空值、索引读写、
``size``、``new``、``delete``、参数和返回值；已初始化的定长数组也可降低。
``Error(str)`` 和 Error 派生类的消息构造函数也生成原生代码，因此包含这些操作的
``Group`` 库可以运行 ``axiom-aot group.axbin -LIB``。

未捕获的 ``throw`` 降低为 ``ud2`` 终止进程，不向宿主传递可捕获异常，也不输出
VM 错误消息。``try``/``catch``、未初始化的定长数组、handle、container、
嵌套聚合元素和任意 C 扩展库函数仍会在
生成阶段报错，指出函数名、简记符号、指令序号和不支持的操作。不会回退到 VM。

``native_abi.h`` 定义 ``axiom_native_string``（对象头加一个标签为 5 的 str 成员）
和 ``axiom_native_string_list``（``size``、``capacity``、``data`` 三个字段）。
所有类型化列表使用同样布局，通用声明为 ``axiom_native_list``；元素槽保存整数、
布尔、double 的原始位或对应类型的指针。列表最多容纳 65536 个元素，
追加时在模块 arena 中扩容；边界、空指针、
非法容量和字符串成员标签受到检查。列表保存字符串对象的共享引用，宿主元素
存储必须覆盖所有使用它的列表的生命周期。同一个列表不支持并发修改。
``Group.init`` 复制列表并共享字符串对象；修改输入列表长度不改变内部列表长度。

原生保护检查整数溢出/越界、除零、取模零和最多 32 层调用深度。触发保护会执行
``ud2`` 终止进程，当前不提供 VM 的可捕获 SourceError 或调用链。
单函数栈帧不能超过 4096 字节；超过时生成器报错。

os、cpp、std 的原生实体库
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

当前内置标准库函数均支持原生 AOT，不通过 VM 解释执行：

- ``os.argv()`` 返回 ``List<str>``，只包含用户参数，不包含本机程序路径；
  保留空参数与空格。Windows 参数从 UTF-16 转为 UTF-8。
- ``os.platform()`` 返回 ``windows``、``linux``、``macos`` 或 ``unknown``。
- ``cpp`` 支持 ``abs``、``sqrt``、``pow``、``min``、``max``、``sin``、``cos``、
  ``to_string``、``stoi``、``stod`` 及已有整数/浮点重载。
- ``std`` 内置实体支持上述字符串操作、``Error.init``、显式类型转换、
  ``oiput.printf``、``input`` 和文件全部成员：``init``、``read``、``write``、
  ``overwrite``、``size``、``binary``、``bread``、``bwrite``、``boverwrite``。
  二进制读写使用 ``List<byte>``，字节范围为 0 到 255。

这些函数调用独立的 ``AxiomStd`` 实体库，每个函数生成普通 CPU ``call``，
不嵌入字节码，不依赖 ``AxiomCore`` 或 VM 指令分派。
Windows 发布时将 ``AxiomStd.dll`` 和 ``AxiomStd.lib`` 放在 ``axiom-aot.exe``
旁；Linux/macOS 分别使用 ``libAxiomStd.so`` / ``libAxiomStd.dylib``。
系统工具链自动链接实体库，并将运行库复制到输出 EXE/DLL 旁。部署产物时必须携带
对应实体库；不使用实体库函数的纯计算程序不增加此依赖。
实体库在项目构建时编译，使用者无需安装 C++ SDK 来运行它。

编译器产生的 ``.axbin`` 库依赖在 AOT 时加载、重定位并生成原生函数调用，
不要求保留库源码；依赖路径相对输入字节码文件或其所属库解析。
用户编写的 ``std`` 封装仍须遵守上述原生语言支持范围，包含 ``try/catch`` 或
handle 等尚未支持操作的封装不会因此自动获得支持。

实体库内部错误（文件打开失败、非法转换、错误切割字符等）打印
``AOT runtime error: ...``，随后以状态 1 终止，不让 C++ 异常穿过生成的汇编栈帧。
这不是 Axiom ``catch`` 异常处理；原生 ``try/catch`` 仍未实现。
实体库累计分配上限为 64 MiB，存储直到实体库卸载或进程退出，不单独回收。
从 1.29.2 起，``str`` 与 ``string`` 统一为动态值类型，仍受分配预算约束。
生成模块自身的对象/列表 arena 仍为 1 MiB。

新编译器为 ``make_array`` 写入元素类型：``flags`` 位 0 表示 ``b`` 是字符串表中
元素简记类型的索引，``a`` 仍表示元素数量；VM 忽略这个类型提示。
旧字节码的非空数组按元素推导类型，旧空列表保持 ``List<string>`` 兼容默认。
使用其他类型空列表的旧 ``.axbin`` 必须用新版 ``axiomc`` 重新编译。

调用约定与库模式
^^^^^^^^^^^^^^^^

Windows 使用 x64 调用约定（包含 32 字节 shadow space），Linux/macOS 使用
System V x86-64 调用约定。整数值使用 64 位寄存器，浮点值使用 XMM 寄存器，
多余参数使用栈传递。原生库的宿主参数类型对应 C/C++ 的 ``int64_t``、
``uint8_t``、``bool`` 和 ``double``。导出函数内部的调用深度管理不占用用户参数。

Linux 的 GNU ld 会把类方法简记符号中的 ``@`` 解释为 ELF 符号版本；简记符号改用
四个下划线 ``____`` 作为分隔符后不再存在该问题。链接器直接以 ``-shared`` 导出完整
符号名，宿主用 ``dlsym(handle, "_Cnsp_std_Group_____Ffindstringstring")`` 查找类方法，
不需要 ``dlvsym`` 与版本脚本；Windows 仍用 ``GetProcAddress`` 查找完整简记符号。

对象与 str 的宿主 ABI
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

公开布局见 ``include/axiom/native_abi.h``。``str`` 是指向长度头的指针：头部为
``uint64_t size``，后面紧接 ``size`` 字节，长度动态，不依赖 NUL 结束。
对象是指向 ``uint64_t member_count`` 头的指针，后面紧接对应数量的成员槽；每槽
包含 ``uint64_t value`` 和 ``uint64_t tag``。标签 0 表示未初始化，1/2/3 表示
int/float/bool，5 表示 str 指针，6 表示对象指针。浮点槽保存 double 的原始位。

宿主可以提供这样的构造函数参数存储（调用前必须正确设置长度并初始化槽）：

.. code-block:: c

   struct Message {
       axiom_native_str header;
       unsigned char bytes[512];
   } message;
   struct ErrorInstance {
       axiom_native_object header;
       axiom_native_member members[1];
   } error;

``init`` 的宿主原型为 ``void (*)(axiom_native_object*, const axiom_native_str*)``。
宿主指针必须指向足够的有效内存；生成代码检查空指针、str 长度、成员索引和初始化
标签，但不能判断任意宿主地址是否真的可读写。普通 str 参数/返回值可引用调用者的
存储；该存储须覆盖使用期间。写入 str 成员时会复制长度和全部字节，因此对象不会
借用调用者即将失效或被修改的消息缓冲区，也会保留内嵌 NUL。

原生对象与成员 str 副本分配在每个模块的 1 MiB arena 中，使用原子分配计数。
模块拥有的指针直到 DLL 卸载或进程退出才失效，宿主不得自行 free。
目前 arena 不单独回收；``free_local`` 只解除局部引用，重复构造/赋值仍会消耗 arena。
空间耗尽、访问未初始化成员或标签不符时执行 ``ud2``；这不是可捕获的 Axiom 异常。

库模式使用 ``--library`` 或 ``-LIB``，要求输入旁有同名 ``.symbol``。
公开函数以简记符号直接导出，例如 ``add(int,int):int`` 导出为 ``_Faddiii``，
宿主取得该地址后调用的就是本机函数，不是 AXBIN 加载描述符。
类/枚举的元数据记录不会作为函数导出。
``axiom_aot_library_entry()`` 现在只返回原生 ABI 版本标记 ``1``，不再返回旧描述符；
旧的描述符调用方式不兼容。

程序的 ``main`` 必须无参数并返回 ``int`` 或 ``void``。入口真实调用 main，
随后使用 Windows ``ExitProcess`` 或 Unix 系统调用退出；返回值作为进程退出状态，
受平台退出状态宽度限制。

工具链选择
^^^^^^^^^^

Windows 默认调用软件旁 ``tools/axiom-as.exe`` 与 ``tools/axiom-ld.exe``。
MASM 参数为 ``/nologo /c /Fo...`` ；MSVC 参数使用 ``/OUT:...`` ，
程序添加 ``/ENTRY:axiom_aot_entry``，DLL 添加 ``/DLL /NOENTRY`` 和公开函数导出。
生成的 DLL 自身不链接 CRT；EXE 需要 x64 ``kernel32.lib`` （优先查找链接器旁的文件，否则由
链接器的 LIB 搜索路径查找）。完整工具链由用户提供，无需安装整个 SDK。

复制工具时选择 x64 主机目录中的 ``ml64.exe`` 与 ``link.exe``，并把链接器需要的
``mspdbcore.dll`` 一起复制；否则可能遇到 ``0xC000007B`` 或 ``LNK1171``。
也可以用 ``--assembler``、``--linker`` 指向已安装的原始工具。

Linux 默认使用 ``as --64`` 和 ``ld -e axiom_aot_entry``，库模式使用 ``ld -shared``；
macOS 默认使用系统 ``as -arch x86_64`` 与 ``ld``，库模式使用 ``-dylib``。
链接阶段不再使用 ``ld -r``。Windows GAS 需要支持 x86-64 的 GNU 工具链，
只有 i686 支持的汇编器不能处理该输出。

仓库构建的同名工具仍是占位实现，仅验证参数与流程，其输出带
``AXIOM_FAKE_OBJECT`` / ``AXIOM_FAKE_LINKED`` 标记，不能执行。
替换为真实工具后才能得到机器码。可以用 ``--placeholder-tools`` 显式选择占位协议。

验证与排查
^^^^^^^^^^

原生 AOT 先迭代推断对象成员类型，再检查每个控制流入口的槽类型。
推断期间，从成员读取的值可能暂时没有确定类型。循环重新分析同一条指令时，
这种暂时未知的类型会保守地传播，待成员类型收敛后再执行严格检查。
例如，循环内将对象的字符串成员赋给已有的字符串变量，并在短路条件中读取它，
可以正常生成原生汇编，普通模式和 ``-O`` 使用相同的类型检查规则。

``incompatible operand slots at control-flow merge`` 仍会拒绝求值栈深度不同，
或同一栈位置具有两个不同的已知类型的输入字节码。

新增 ``aot_native_lowering`` 测试检查真实控制流、无 VM 映像和不支持功能的诊断。
构建环境能找到原生工具时，``aot_native_execution`` 会汇编、链接并执行本机库，
对比 VM 结果；Windows 存在 kernel32 导入库时还测试 EXE 和异常保护。
``aot_object_lowering`` 和 ``aot_object_execution`` 回归测试覆盖 Error 派生类构造、
对象成员、原生分配、str 复制与长度边界，并在子进程中验证保护指令。
``aot_group_lowering`` 和 ``aot_group_execution`` 覆盖 Group 构造/查找、列表扩容、
宿主 ABI、内嵌 NUL 比较，以及长度不匹配、空键、缺失键和非法宿主存储的终止路径。
本次在 Windows x64 的真实 MASM/MSVC 工具链验证了 DLL、EXE；
Linux/macOS 的平台链接行为尚未在对应系统验证。

生成的汇编注释保留函数、指令、调用目标和常量说明，可与 ``axbin-dump`` 对照。
动态库 C API ``axiom_core_generate_aot`` 复用同一原生生成器和工具调用流程。

AXBIN 1.13 增加无符号 64 位常量标记和 subtract 栈减法指令，使用完整整数值域；
旧版 AXBIN 仍可解码。使用无符号指令的混合 JIT 可以安全回退到 VM。
