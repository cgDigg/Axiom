动态导入与显式签名
==================

本章按“声明签名、选择库、运行时加载”解释延迟导入。编译成功只说明声明与调用匹配，不能据此保证运行机器上存在对应库。

``dimport`` 声明调用接口，编译器不查找库文件，也不读取其源码、头文件、AXBIN 或符号表。
``import(path)`` 和 ``import(path, alias)`` 是运行时函数，执行到调用时才加载库。
普通 ``import name;`` 仍按原有方式在编译时导入声明。

AXI 声明文件
------------

没有源码时，可以把显式接口单独放在 ``math.axi`` 中：

.. code-block:: text

   func add:int(a:int, b:int);

使用方 main.ax：

.. code-block:: text

   from local import math;
   func main:int() {
       return add(20, 22);
   }

编译器只读取 math.axi 检查函数调用，不读取或检查 math.axbin、math.symbol、
DLL 或共享库是否存在。接口中的函数是自由函数，也可以用 ``lib_math$add`` 指定调用来源。
函数声明必须以分号结束，不能包含函数体；参数和返回类型沿用下文的 dimport 标量限制。
AXI 只写函数签名，不写 export、class、全局变量、导入语句或泛型实现。

默认运行时库名是 math.axbin；首次调用才加载，并需要其公开 .symbol 导出表。
也可以在调用前执行 ``import(运行时路径, "math")``，改为加载其他 AXBIN 或原生动态库。
原生 AOT 的默认库格式限制与下文一致，加载原生库时应显式提供 DLL/so/dylib 路径。

声明文件遵循 import、from local import、from std import 和 -I 的原有搜索目录。
同名 .ax 源文件存在时不读取 .axi，继续原有源码/符号导入流程；直接提供 .ax 源码
无需制作 AXI。明确使用 ``from file import math;`` 会直接链接 math.ax，也不会读取 AXI。
这样可以在交付源码与仅交付接口之间切换，保持 add(...) 的调用写法一致。
同一个 AXI 文件重复导入不会重复声明，格式错误会显示该 .axi 文件及对应代码位置。
std 目录中的 .axi 文件随 CMake 和 Make 安装流程一起打包；声明文件不作为可执行源文件编译。

声明接口
--------

.. code-block:: text

   dimport plugin {
       func add:int(a:int, b:int);
       func label:str(a:int);
   }

   func main:int() {
       return plugin::add(20, 22);
   }

这里 ``plugin`` 是接口别名，也是默认库名。未指定路径时默认尝试 ``plugin.axbin``。
库缺失不影响编译或创建运行实例；首次真正调用 ``plugin::add`` 时才自动加载。
未使用的声明不会加载库，也不会执行库代码。

可以在声明时给出固定路径：

.. code-block:: text

   dimport plugin = "plugins/math.axbin" {
       func add:int(a:int, b:int);
   }

   dimport native = "math.dll" {
       func add:int(a:int, b:int);
   }

别名必须是标识符。等号后的路径必须是编译期字符串字面量，不能为空或包含 NUL、竖线。
路径随字节码保存，不再有旧的 512 字节上限；相对路径在运行时解析，不是相对于编译器工作目录固定下来。
无接口成员的 ``dimport plugin;`` 也合法，但不会自动得知任何函数签名。

接口只允许以分号结束的函数声明，不能写函数体、泛型、inline、const、self、init 或操作符。
参数支持 ``int``、``float``、``bool``、``byte``、``str``，最多四个；返回值还允许 ``void``。
本版使用这组统一的标量 ABI，不跨动态库接口传递类对象、List、handle 或 fhandle。
参数数量、参数类型和重载选择仍在编译时检查；声明同名重载时按完整签名选择。

运行时决定路径
--------------

.. code-block:: text

   import os;

   dimport plugin {
       func add:int(a:int, b:int);
   }

   func main:int() {
       value arguments:List<str> = os::argv();
       import(arguments[0], "plugin");
       return plugin::add(20, 22);
   }

.. code-block:: console

   axiomc main.ax -o main.axbin
   axiom main.axbin plugins/math.axbin

``import`` 返回 ``void``。它的路径参数是 ``str``，可以来自形参、变量、文件或程序参数，
编译时不需要知道值。第二个 ``str`` 参数将实际文件绑定到声明中的别名。
在本例中，接口默认名虽然是 plugin.axbin，实际加载文件可以是 math.axbin。
第一次调用前执行 ``import`` 就能覆盖默认文件选择。

只传路径时从文件名推断别名：math.axbin、math.dll 对应 math；libmath.so、
libmath.dylib 对应 math。需要无歧义绑定时使用两个参数。
同一别名重复加载同一个规范化路径是无操作；重新绑定到其他文件会报错。
不提供卸载接口，函数执行期间不会因别名重绑而失去指向的库。
VM 中的别名由同一运行实例及其动态依赖共享；原生 AOT 中由同一运行线程共享。

VM 从主字节码所在目录及 SDK 库搜索目录查找相对路径。
原生 AOT 先检查工作目录，再检查可执行文件所在目录及其 std 子目录。
需要明确定位时传入绝对路径。
普通 import 的编译期 ``-I`` 搜索路径不会自动变成运行时搜索路径。

库文件与错误
------------

VM 和混合 JIT 支持 AXBIN、DLL、so、dylib。
AXBIN 库使用 ``axiomc library.ax --library`` 生成，并部署同名 ``.symbol`` 导出表：

.. code-block:: text

   export;
   func add:public int(a:int, b:int) {
       return a + b;
   }

加载器仅允许通过接口调用导出表中公开的自由函数，按参数和返回值的完整符号匹配。
私有函数不因动态加载而变成公开函数。
缺少文件、损坏的字节码、缺少导出表、没有匹配的公开签名，均在运行时报告错误。
声明返回 int 而库只导出 float 版本时，也属于签名不匹配。
AXBIN 库内部的普通依赖在加载时解析；动态依赖仍保持延迟加载。

原生动态库必须导出 Axiom 简记符号，例如 ``add(int,int):int`` 对应 ``_Faddiii``。
``int`` 对应有符号 64 位整数，float 对应 double，byte 对应 8 位无符号整数，
bool 对应 C++ bool，str 对应以 NUL 结束的 const char*，void 无返回值。
str 返回值会复制到 Axiom 值中，长度受内存预算约束；原生库需保证该指针在返回时有效。
原生导出符号必须与真实 C ABI 一致；动态加载器无法从机器码证明 C 函数签名正确。
原生扩展是受信任的宿主代码，不能当作字节码沙盒使用。

原生 AOT 与 JIT
---------------

原生 AOT 及 ``--cpp-allow`` 使用 AxiomStd 的动态加载桥接，实际执行原生函数调用，
不嵌入 AXBIN 或 VM。部署时需要配套版本的 AxiomStd 动态库。
AOT 的 import() 只接受 DLL/so/dylib；要动态使用 Axiom 写的库，先将其 AOT 编译为原生库。
MSVC 的 C++ AOT 库同时导出完整简记符号及兼容的 axiom_export_N 入口。
跨两种运行方式的动态接口应使用上述标量 C ABI；本版 Axiom AOT 的原生导出直接兼容
int、float、bool、byte、void，str 接口需由 C/C++ 包装为上述 const char* ABI。

混合 JIT 在动态调用处使用 VM 桥接，外围受支持的热点区域仍可 JIT。
``--just-jit`` 不会为动态加载绕过其禁止 VM 回退的规则。
import() 是运行时外部操作，不能出现在必须编译期求值的 const 函数中；inline 展开后
仍在运行时执行它，不会在编译时加载库。
原生 AOT 加载错误沿用原生标准库的错误退出路径；不会跨汇编帧抛出宿主 C++ 异常。
