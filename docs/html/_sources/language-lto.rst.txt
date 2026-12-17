Axiom 库合并与 LTO
============================================================

学习目标
------------------------------------------------------------

使用 ``axiomc --lto`` 合并普通字节码库，删除未引用的函数实现，
并了解可执行程序、库和动态导入的不同保留规则。该功能从 SDK 1.26.0 开始提供。

编译程序
------------------------------------------------------------

在程序目录创建 ``provider.ax``：

.. code-block:: text

   export;
   func add:public int(x:int){return x+2;}
   func unused:public int(){return 100;}
   func hidden:private int(){return 200;}

再创建 ``main.ax``：

.. code-block:: text

   import provider;
   func main:int(){return lib_provider$add(40);}

执行以下命令：

.. code-block:: text

   axiomc provider.ax --library
   axiomc --lto main.ax /asm -o main.axbin
   axbin-dump main.axbin
   axiom --vm main.axbin

程序返回退出码 42。dump 中保留 main 和 add 的实现，删除 unused、hidden，
不再依赖 provider.axbin。编译时仍然需要 provider 的符号表和字节码；
编译完成后可以移走 provider.axbin 再运行主程序。保留源码后可重新生成库。
``/asm`` 输出优化后的字节码文本，函数和跳转编号可能与未优化版本不同。

哪些内容会保留
------------------------------------------------------------

可执行程序以入口函数为根，递归保留直接调用、槽调用以及函数指针引用的目标。
被保留函数引用的其他普通 AXBIN 库也会按需合并。没有从入口到达的函数，
即使是原库的 public 函数，也可以从最终可执行程序中删除。
只有保存进 ``fhandle`` 的函数也会保留；分析不猜测函数名字符串的用途。

同时重新编号函数、常量、静态槽、跳转和类型字符串引用，删除未使用的常量。
不同库的静态槽保持隔离，同一个库只合并一次。类布局和成员编号保持原样，
不会通过删除字段改变对象 ABI。异常处理、GC 标记、注解和可用的 AXDB 源位置
随保留的代码迁移。缺失或过期的可选调试文件不影响代码链接。

这是基于函数可达性的裁剪，不承诺跨函数内联、跨函数常量传播或消除函数内部的所有死代码。
已有编译优化仍然先执行。语法、类型和权限错误在裁剪前检查，
不能用 ``--lto`` 隐藏未使用函数中的源码错误。

库模式与 public
------------------------------------------------------------

.. code-block:: text

   axiomc --lto --library provider.ax

库模式把 public 接口作为根：上述例子保留 add 和 unused，删除未引用的 hidden，
输出的公开符号表保持不变。public 类方法及其依赖也会保留；
友元可以访问的成员按原有导出规则保留。泛型按照已经实例化的具体函数分析。

库仍可能被尚未编译的程序使用。因此，库模式保留普通二进制依赖边界及其外部接口声明，
不会把外部库私有复制进当前库。这避免两个库分别复制同一依赖后产生两份静态状态。
通过源码或 ``from file`` 已经合并进当前模块的代码，仍按 public 根规则裁剪。
最终编译可执行程序时再使用 ``--lto``，即可跨普通二进制库合并和裁剪。

动态导入与原生库
------------------------------------------------------------

``dimport``、运行时 ``import()`` 及其显式接口不参与静态合并，
包括由 ``.axi`` 声明产生的延迟依赖。它们的加载和签名检查继续在运行时执行。
普通 DLL、so、dylib 的机器码也不会被读回字节码；被引用的原生接口继续保留外部调用。

原生库的裸文件名继续保留，方便整体移动 SDK。不同来源需要同名原生库时，
编译器会报告依赖名称冲突，避免静默加载错误的库。
从被合并库导入的显式相对路径及动态依赖路径按原库目录定位，可能记录为绝对路径；
部署时应检查这些资源路径，或通过运行时 ``import(path,alias)`` 指定实际部署位置。

组合使用与限制
------------------------------------------------------------

.. code-block:: text

   axiomc --lto main.ax helper.ax -o combined.axbin
   axiomc --lto --nosymbol main.ax -o anonymous.axbin
   axiom-aot main.axbin -O -o main.exe

多源码模式沿用 ``from file import`` 规则。``--nosymbol`` 在链接分析之后执行，
因此本次输出可以隐藏名称；输入的预编译库必须保留链接需要的函数符号。
保留调试文件时，调试器仍可还原对应名称和源位置。

输出沿用现有 AXBIN 格式，可交给 VM、混合 JIT 和 AOT。
严格 JIT 的指令与签名支持范围不因此扩大；不支持的调用仍按该模式的原有规则报错。
若以宿主 API 按名字调用主程序的非入口函数，应使用库模式保留公开入口，
或关闭 LTO；可执行模式无法从宿主的字符串推断需要哪些额外入口。

``build --lto`` 优化 SDK 的 C/C++ 构建，``axiomc --lto`` 裁剪 Axiom 模块，
``axiom-aot -O`` 控制原生代码生成检查，三者各自独立。
体积和速度收益取决于程序：少量函数的程序可能没有明显变化，
构建时还需承担跨库读取和分析的成本。

显式链接 AXBIN
------------------------------------------------------------

.. code-block:: text

   axiomc main.ax provider.axbin -o main.axbin
   axiomc --lto main.ax provider.axbin -o main.axbin
   axiomc --nosymbol main.ax provider.axbin -o main.axbin

编译命令中可以直接加入 `.axbin`。provider.axbin 所在目录会加入导入搜索路径，
编译器自动链接它，并用其中同签名的已定义函数替换主程序里的外部空声明（导入的库函数），
输出不再依赖该文件。未开启 `--lto` 时保留所有已链接函数；开启后以入口为根再次剔除不可达函数。
`--nosymbol` 会在链接后同时抹去 AXBIN 的函数符号。若输入的 AXBIN 已没有符号而未指定
`--nosymbol`，编译报错；已匿名的 AXBIN 无法按符号替换声明，仅随程序合并。
库模式（`--library`）不接受 `.axbin` 输入。

纯 AXBIN 链接
------------------------------------------------------------

.. code-block:: text

   axiomc main.axbin provider.axbin -o linked.axbin
   axiomc --lto main.axbin provider.axbin -o linked.axbin

不提供 ``.ax`` 时，第一个 ``.axbin`` 是主程序，其余文件链接进主程序，规则与显式链接相同：
同签名的外部空声明被替换，``--lto`` 再次剔除，``--nosymbol`` 去除符号。
主程序已匿名且还要链接其他文件时报错。未用 ``-o`` 时输出 ``linked.axbin``；
输出路径与任一输入相同时报错，避免覆盖输入。

