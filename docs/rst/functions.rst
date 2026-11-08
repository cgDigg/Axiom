函数
====

本章从函数签名解释调用、重载、inline、const 和函数句柄。配套实验 C06、C07、C08、C12、C13 展示了这些规则如何在错误输入上生效。

``inline`` 展开与 ``const`` 编译期求值的完整示例、只读实例规则和常见报错，
参见 :doc:`inline-and-const`。

声明与调用
----------

.. code-block:: text

   func add:int(left:int, right:int) {
       return left + right;
   }

   func main:int() {
       return add(20, 22);
   }

编译器也接受 ``function`` 关键字，以及 ``int left`` 形式的参数声明。
非 ``void`` 函数的所有有效执行路径都必须返回兼容类型的值。

无返回值函数
------------

.. code-block:: text

   func observe:void(value:int) {
       if value == 0; {
           return;
       }
   }

``void`` 调用可以作为独立语句，但不能用于赋值、运算或返回值表达式。

重载
----

函数可以按参数类型重载；只有返回类型不同不能构成重载：

.. code-block:: text

   func twice:int(value:int) {
       return value * 2;
   }

   func twice:float(value:float) {
       return value * 2;
   }

数组和自定义类也可以作为参数类型。数组参数仍需写明长度，例如 ``int[4]``。

inline 函数
-----------

冒号之后、参数表之前，``inline``、其他修饰符与返回类型可任意排列。
它支持自由函数、成员函数、初始化方法和成员操作符。编译器将函数体展开到调用处，
该调用不生成 ``CALL`` 或 ``LCALL``，VM 和汇编 AOT 使用相同的展开结果。
实参可以是运行时的值，按从左到右的顺序各求值一次；参数和局部变量拥有
独立的槽，提前 ``return`` 只结束这次展开，不结束调用者。

.. code-block:: text

   func twice:inline int(number:int) {
       return number + number;
   }

   func calculate:int(number:int) {
       return twice(number);
   }

允许重载、``auto`` 泛型、控制流、``void`` 和自由操作符。
展开链中的直接或间接循环会报错；最大展开深度为 32，
每个被编译函数最多展开 4096 次。``inline`` 不意味着必须产生常量，
也不会自动把普通函数变成 ``const``。
展开不改变后端原有的支持范围：例如 ``try`` / ``catch`` 可以在 VM
中内联，但汇编 AOT 目前仍会明确拒绝异常处理指令。

const 编译期函数
----------------

``const`` 自由函数和类方法必须在编译期求值，不能退回运行时执行。
参数、局部变量、全局常量，以及读取的实例成员必须在调用处可确定。
调用结果替换为常量，``const`` 函数体不写入运行时字节码。
可以组合 ``inline const``；此时优先执行 ``const`` 的编译期求值规则。

.. code-block:: text

   func sum:const int(count:int) {
       value total:int = 0;
       while count > 0; {
           total = total + count;
           count = count - 1;
       }
       return total;
   }

   value answer:const int = sum(8);

   func main:int() {
       compif sum(2) == 3; {
           return answer + 6;
       } else {
           return 0;
       }
   }

支持局部计算、赋值、自增减、分支、循环、``switch``、递归、重载和
具体化后的 ``auto``。计算结果可物化为 ``int``、``byte``、``float``、
``bool``、``str``、数组或 ``List``；目前不支持返回自定义对象常量，
也不在编译期运行原生 ``string`` 的构造或成员函数。
全局常量初始化可以调用可确定的 ``const`` 自由函数；原始调用仍会经过
普通的重载和类型检查，不会因为提前求值而绕过语言规则。

``const`` 的函数体只能调用有源码定义的其他 ``const`` 函数，
包括相应的操作符重载。禁止文件、IO、OS、C/C++ 扩展或其他外部资源；
普通函数也不能调用，哪怕它看起来没有副作用。
禁止修改实例成员、静态成员、全局变量、数组元素或其他引用指向的值；
可以改变自己的局部标量和按值传入的标量参数。
不能读取可变静态成员，不能使用 ``handle``、``free``、``throw`` 或 ``try``。
未调用的非泛型 ``const`` 函数也会接受这些只读和调用限制检查；
泛型函数在实例化后检查。
``main`` 和 ``init`` 不能声明为 ``const``。

只读实例方法
------------

``const`` 方法可以读取私有或公开实例成员，仍遵守普通访问权限，
但不能修改它们，也不能调用非 ``const`` 方法。

.. code-block:: text

   class Box {
       value base:private int = 0;

       func init:public void(number:int) {
           member$base = number;
       }

       func add:public const int(number:int) {
           return member$base + number;
       }
   }

   func main:int() {
       value box:Box = Box(40);
       return box.add(2);
   }

这里的实例状态可以通过确定的构造实参、成员初值，以及构造方法内
对 ``self`` 的初始化计算出来；编译期分析不会执行外部代码。
如果构造需要外部资源、实例来自运行时输入，或实例后来被修改或传给
可能修改它的普通函数，就不能把它当作编译期已知实例。
运行时分支和循环会保守地清除局部已知值，无法证明时明确报错。
类型空间的 ``static const`` 方法、非类型空间的 ``const`` 方法也受相同规则约束。

每次编译期求值最多 100000 步，函数递归深度最多 32；超限、除零、越界、
整数溢出或未知实参会在编译阶段报告调用位置、处理中的函数和求值调用链，
泛型链包含 ``auto`` 的具体类型。
在普通或 ``inline`` 函数体内调用 ``const`` 时，也必须能在该处确定实参；
不能依赖日后内联调用者传入的值来满足这个要求。

库和测试
--------

含 ``inline`` 或 ``const`` 声明的库，其 ``.symbol`` 带有
``__compile_time__|source_required||void|`` 记录。
导入时使用同目录的 ``.ax``，保留修饰符、泛型和函数体；只分发
``.symbol`` / ``.axbin`` 而不带源码会报错。
普通库的二进制导入方式不变。

``inline_and_const_functions`` 验证语义、错误位置、只读规则、库导入和
字节码展开；``compile_time_aot_execution`` 用真实汇编器和链接器
执行相同案例，验证 AOT 与 VM 一致。

函数指针 fhandle
----------------

``fhandle<返回类型,参数类型...>`` 是显式签名的函数指针类型。
第一个类型是返回类型，后续类型依次对应参数；无参数函数写成 ``fhandle<int>``，
无返回值函数可以写成 ``fhandle<void,int>``。参数不能是 ``void``，签名不能含 ``auto``。

绝对函数地址以 ``::`` 从根开始，例如 ``::calculate``、``::math::calculate``
或 ``::Ops::calculate``。签名用于选择重载；不存在匹配或存在多个匹配时报告错误。
局部变量和形参不能遮蔽绝对地址，函数名称本身不是整数地址，不能通过整数伪造函数指针。

.. code-block:: text

   func first:int(x:int) {
       return x + 1;
   }

   func second:int(x:int) {
       return x + 2;
   }

   func main:int() {
       value callback:fhandle<int,int> = ::first;
       value a:int = callback.call(20);
       callback = ::second;
       return a + callback.call(19);
   }

普通 ``value`` 可以改变指向；``const`` 局部变量不能重新赋值。
新目标必须与原签名完全一致，不能改变返回类型、参数数量或参数类型。
未初始化的函数指针不能读取或调用，也没有默认的 ``null`` 函数指针。

``.call(...)`` 在编译时检查参数数量和类型，参数从左到右求值一次。
调用先读取函数指针当前值，再计算参数；参数求值期间即使修改原变量，也不改变本次调用目标。
调用结果类型是签名中的返回类型；``void`` 结果不能用于赋值。
函数指针可以作为参数、返回值、实例成员和 ``List`` 元素使用，例如：

.. code-block:: text

   func invoke:int(callback:fhandle<int,int>, x:int) {
       return callback.call(x);
   }

   func select:fhandle<int,int>() {
       return ::first;
   }

当前可取地址的目标是具体自由函数、命名空间自由函数、静态类方法和非类型空间方法。
实例方法需要接收者，不会自动绑定对象，因此不能直接取地址；未实例化的泛型和
仅允许编译期求值的 ``const`` 函数也不能取地址。
运行时指针不能在 ``const`` 函数或 ``compif`` 中间接执行。
全局常量及成员声明的初始化仍受现有自包含初始化表达式规则限制，不能直接填写函数地址；
实例成员可在 ``init`` 中赋值。外部库是否能调用仍取决于原有后端支持的库类型和签名。

字节码含函数指针时使用 AXBIN 1.4：``function_ref a`` 加载函数表引用；
``call_indirect a b c`` 使用栈上的函数引用，``a`` 为签名字串索引，
``b`` 为参数数，``c`` 为返回类型编号。VM 运行时再次检查目标签名；
汇编 AOT 生成真实函数地址和 ``call r11``，不生成 VM 模拟调用。
库链接会重定位函数引用和签名字串，反汇编器显示目标函数及调用签名。
没有函数指针或动态位运算指令的程序仍使用原有 AXBIN 1.3，工具可读取 1.2、1.3、1.4、1.5、1.6、1.7。
二元位运算使用 AXBIN 1.5，单目 ``!`` 使用 1.6，移位使用 1.7；含函数指针及位运算时采用较新版本。

``function_handles`` 和 ``fhandle_aot_execution`` 覆盖签名匹配、重新赋值、
高阶函数、重载、成员、参数寄存器/栈传递、库重定位和真实原生执行。
完整示例为 ``src/examples/fhandle.ax``。本次功能更新标记为 ``1.3.0``。
