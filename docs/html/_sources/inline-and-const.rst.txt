inline 与 const 函数教程
========================

本章分别解释展开函数体与计算编译期常量。实验 C07 和 C12 可以验证外部资源限制，以及修饰符任意排列但不能重复的规则。

``inline`` 和 ``const`` 都由编译器处理，但含义不同：
``inline`` 展开函数体，实参可以在运行时变化；
``const`` 必须在编译期算出调用结果，不能退回运行时。
本章所有完整程序示例的 ``main`` 都返回 42。

声明位置
--------

冒号之后、参数表之前，返回类型和 ``public``、``inline``、``const``、``static``
等函数修饰符可以任意排列。例如 ``func digit:const public inline str()``、
``func digit:str inline public const()`` 与 ``func digit:public const inline str()`` 等价。
这里的“类型”是实际返回类型，也支持 ``List<int>``、``type$int`` 等完整类型写法，
并不是新增一个单独的 ``type`` 修饰符。必须且只能声明一个返回类型；重复修饰符会报错。
``public static`` 与 ``static public`` 均可用，表示公开静态方法；
``public/private/override`` 不能重复或混用，``static`` 不能与 ``private`` 或 ``override`` 组合，
以免混淆当前的访问权限和继承规则。可以组合 ``inline const``。
``function`` 关键字和 ``int number`` 形式的参数同样可用。

* ``inline``：支持自由函数、命名空间函数、成员函数和操作符；实例成员函数可以使用 ``self``。
* ``const``：支持自由函数、类方法、静态方法和非类型空间方法；不能修饰 ``main`` 或 ``init``。
* 变量声明中的 ``const`` 只表示变量只读，不保证其初值可以编译期计算；函数声明中的 ``const`` 则要求每次调用都能编译期求值。

inline：展开而不是预先算出结果
--------------------------------------------------

成员函数的接收者只求值一次，然后从左到右求值实参；展开体保留定义处的
私有访问权限。静态成员、初始化方法和成员操作符也可以展开。
递归和展开数量限制仍适用。导出含内联成员的库时，调用端需要配套源码。

.. code-block:: text

   class Counter {
       value count:private int = 40;
       func init:public void() { return; }
       func add:public inline int(n:int) { return self.count + n; }
   }
   func main:int() {
       value counter:Counter = Counter();
       return counter.add(2);
   }


.. code-block:: text

   func twice:inline int(number:int) {
       return number + number;
   }

   func calculate:int(number:int) {
       return twice(number);
   }

   func main:int() {
       return calculate(21);
   }

编译 ``calculate`` 时，``number`` 可以是运行时参数。
编译器把 ``twice`` 的函数体放入调用处，而不是要求提前知道 ``number`` 的值。
该调用不再生成对 ``twice`` 的 ``CALL`` 或 ``LCALL``，VM 和汇编 AOT 共用展开结果。

实参从左到右各求值一次；例如 ``twice(number++)`` 不会把自增执行两遍。
参数和局部变量拥有独立变量槽，不会覆盖调用者的同名变量。
展开中的 ``return`` 只结束本次展开，不会直接退出调用者。
``inline`` 函数体仍可调用普通函数或外部资源，这些调用不会自动成为 ``const``。

支持重载、``auto``、控制流、自由操作符及 ``void``：

.. code-block:: text

   func observe:inline void(number:int) {
       if number > 0; {
           return;
       }
   }

   func main:int() {
       observe(1);
       return 42;
   }

内联可能增加代码体积，不保证一定更快。函数表里仍可能保留函数本身，
函数体中的其他调用也仍可能出现 ``CALL``；检查反汇编时应关注具体调用处。
``try`` / ``catch`` 可以在 VM 中内联，但目前原生 AOT 仍会拒绝异常处理指令。

const：调用必须在编译期完成
--------------------------------------------------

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

编译器计算 ``sum(8)`` 为 36，并选择 ``compif`` 的真分支。
调用结果替换为常量，``const`` 函数体不写入运行时字节码。
全局常量的原始调用仍经过重载和类型检查，不能靠提前求值绕过规则。

支持局部标量赋值、自增减、分支、循环、``switch``、递归和重载。
可以改变自己的局部标量及按值传入的标量参数。
结果可物化为 ``int``、``byte``、``float``、``bool``、``str``、数组和 ``List``；
目前不能返回自定义对象常量，也不在编译期执行原生 ``string`` 构造或成员函数。

调用限制
^^^^^^^^

* 只能调用有源码定义的其他 ``const`` 函数，包括相应的操作符重载；普通函数即使看起来没有副作用，也不能调用。
* 不能访问文件、IO、OS、C/C++ 扩展等外部资源；``os::argv``、``os::platform``、``os::command``、``os::radom`` 和 ``os::sleep`` 都不能在 ``const`` 函数中调用。
* 不能修改实例成员、静态成员、全局变量、数组元素或其他引用指向的值，不能读取可变静态成员。
* 不能使用 ``handle``、``free``、``throw`` 或 ``try``。
* 未调用的非泛型 ``const`` 函数也会检查这些限制；泛型在实例化后检查。

参数、所依赖的局部值、全局常量以及读取的实例状态必须在调用处可确定。
例如普通函数的参数 ``number`` 是运行时值时，调用 ``sum(number)`` 会报错，
即使当前调用者恰好传入了字面量，也不能依赖未来的运行时调用来满足这个要求。

const 类方法：允许读取，不允许修改
--------------------------------------------------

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

``add`` 可以按普通访问权限读取私有成员 ``base``，但不能赋值、自增、
通过别名修改成员，或调用非 ``const`` 方法间接修改它。
这不是只保证“运行时只读”的方法：调用结果仍必须在编译期确定。

编译器可以根据已知构造实参、成员初值，以及构造方法对 ``self`` 的初始化计算实例状态，
不会执行外部代码。实例来自运行时输入、构造需要外部资源、实例后来被修改，
或被交给可能修改它的普通函数后，都不能视为已知实例。
运行时分支和循环会保守地清除局部已知值；无法证明时明确报错。
``init`` 本身不是 ``const``；类型空间中的 ``static const`` 方法和非类型空间方法也受同样的求值限制。

auto 泛型与组合修饰符
---------------------

泛型先按实际类型生成具体代码，再进行类型检查和编译期求值：

.. code-block:: text

   func square:const auto(number:auto) {
       return number * number;
   }

   func main:int() {
       value floating:float = square(2.);
       return square(6) + 6;
   }

``square`` 分别实例化为 ``float`` 和 ``int`` 版本；诊断中的求值调用链会显示
实际参数类型和 ``auto`` 绑定。``inline`` 泛型同样在具体化后展开。

.. code-block:: text

   func answer:inline const int() {
       return 42;
   }

   func main:int() {
       return answer();
   }

``inline const`` 优先遵守 ``const``：必须算出常量，而不是保留运行时代码。
在普通或 ``inline`` 函数体里调用 ``const`` 时，也必须在那个调用处知道实参，
不能依赖日后的内联调用者传入的值。

限制和常见报错
--------------

内联展开深度最多 32，每个被编译函数最多展开 4096 次；展开链的直接或间接循环会报错。
编译期求值每次最多 100000 步，递归深度最多 32。
死循环、超深递归、除零、越界或整数溢出都会在编译时报告，不会拖到运行时。

* ``inline is only supported on free functions``：将 ``inline`` 写在了类方法上。
* ``const call must be computable at compile time``：实参或实例状态未知，或结果不能物化为常量；查看后续原因和调用链。
* ``const function may only call const functions``：调用了普通函数或外部资源。
* ``const function cannot modify members, globals or referenced values``：修改了成员、全局或引用数据。
* ``recursive inline expansion or expansion limit exceeded``：内联链循环，或展开规模超限。
* ``const evaluation exceeded 100000 steps`` / ``const evaluation exceeded recursion depth 32``：编译期计算超过保护上限。

报错会指明处理中的函数和调用位置；求值链显示具体参数、返回类型及泛型绑定，
应从调用点检查哪些输入不是编译期已知值，而不是把变量简单改成只读就认为它是常量。

库、反汇编和验证
----------------

含 ``inline`` 或 ``const`` 声明的库会在 ``.symbol`` 中写入
``__compile_time__|source_required||void|``。导入需要同目录的 ``.ax``，
以便读取修饰符、泛型和函数体；没有源码会报错，不会退回普通运行时调用。
普通二进制库的导入规则不变。

.. code-block:: console

   axiomc demo.ax -o demo.axbin
   axbin-dump demo.axbin
   axiom demo.axbin
   axiom-aot demo.axbin -o demo.exe

仓库也提供 ``src/examples/compile_time.ax``。
``inline_and_const_functions`` 和 ``compile_time_aot_execution`` 验证语言语义及真实 AOT 执行；
``inline_const_documentation`` 编译并运行本章完整示例，检查 RST 与 Markdown 的代码一致。

相关章节：:doc:`functions`、:doc:`generics`、:doc:`classes` 和 :doc:`libraries`。
