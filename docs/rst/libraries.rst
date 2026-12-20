创建和使用库
============

需要把库文件检查延迟到运行时，或从程序参数取得库路径时，见 :doc:`dynamic-import`。

从 1.30.0 起，普通库的自由函数按直接导入关系可见。
例如 A 导入 B，应用只导入 A 时，可以调用 A 的公开函数，但不能直接调用 B 的函数，
也不能通过 ``lib_B$`` 或函数地址绕过这一边界。要直接使用 B，应再写一条 import B。
A 内部调用 B 仍正常执行；编译器保留必要依赖，剔除未引用的依赖函数，
包括保留函数指针、操作符和 null 生成器引用的实现。
库的符号表只列出该库自己的公开接口，不转导出导入库的接口。
``from file import`` 是同一编译单元的源码拼接，仍按原有方式共享声明。
旧版本已经生成的符号表不会自动修正，需要重新编译库。

源码库
------

可导入的库必须以 ``export`` 开头。创建 ``math.ax``：

.. code-block:: text

   export

   func add:public int(int left, int right) {
       return left + right;
   }

   func helper:static int() {
       return 7;
   }

应用通过 ``import`` 使用公开声明：

.. code-block:: text

   import math;

   func main:int() {
       return add(20, 22);
   }

``axiomc`` 会先搜索可执行文件旁边的 ``std`` 目录，然后搜索 ``-I`` 或
``--library-path`` 指定的目录，最后搜索当前源文件目录。这样随编译器发布的标准实体库
在查找同一类型的导入文件时，会优先于项目中的同名库：

.. code-block:: powershell

   axiomc.exe app.ax -I libs -I vendor -o app.axbin

同名文件的优先级
----------------

编译应用或使用 ``--library`` 编译库时，可以指定一种导入文件优先查找：

* ``--source-first`` 优先读取 ``name.ax`` 源码。
* ``--header-first`` 优先读取 ``name.axi`` 接口声明。
* ``--cheader-first`` 优先读取 ``name.h`` 或 ``name.hpp`` 和配套的原生动态库。
* ``--symbol-first`` 优先读取 ``name.symbol`` 和配套的 ``name.axbin``。

例如 ``axiomc app.ax --header-first -I libs`` 会先在所有允许的目录查找 AXI。
这四项互斥。找不到指定类型时，按默认规则查找其余类型；选中的文件有错误时会直接报告。
默认规则是：没有同名源码时先查 AXI，然后查符号表、C 头文件及源码。
该选项适用于间接导入，也适用于 ``from std`` 和 ``from local`` 允许的目录。
``from file import`` 始终直接链接源码，内置库和动态导入使用各自的规则。

限定导入来源
------------

``from`` 可以限制库的查找来源：

.. code-block:: text

   from std import collections;
   from local import project_math;
   from file import helpers;

``std`` 只查询编译器旁边的 ``std`` 目录；``local`` 只查询当前源文件目录，并要求目标
库以 ``export`` 开头；``file`` 直接链接当前目录下的 ``helpers.ax``，不要求 ``export``，
其效果相当于项目源文件的一部分。原有的 ``import name;`` 保持兼容，并按完整搜索顺序
查询。

多源文件编译
------------

``axiomc`` 可以一次接收多个 ``.ax`` 文件：

.. code-block:: powershell

   axiomc.exe main.ax helpers.ax -o application

编译器先生成 ``application.ax``，内容由传入的源文件依次拼接而成，再编译为
``application.axbin``。没有 ``-o`` 时生成 ``output.ax`` 和 ``output.axbin``。也可以将
``-o`` 写成 ``application.ax`` 或 ``application.axbin``；编译器会自动推导另一个文件名。

多文件工程可在入口中写 ``from file import helpers;``。当 ``helpers.ax`` 同时作为命令行
输入参与拼接时，生成文件会把这条链接声明转换成注释，避免重复载入同一份声明。

二进制库
--------

使用库模式生成 ``.axbin`` 和 ``.symbol``：

.. code-block:: powershell

   axiomc.exe math.ax --library

部署时，库的 ``.axbin`` 必须与应用字节码位于同一目录。编译应用时，如果搜索路径中
同时存在 ``math.symbol`` 与 ``math.axbin``，编译器会使用它们而不读取 ``math.ax``。

公开接口
--------

顶层 ``public`` 函数和 ``public class`` 会写入符号表；顶层 ``static`` 声明只在库内
可见。类成员仍遵守各自的 ``public``、``private``、``static`` 和 ``override`` 规则。

符号表格式
----------

``.symbol`` 每行包含五个以 ``|`` 分隔的字段。符号种类统一使用英文 ASCII 标签，
不会输出中文标签；名称与简记符号的编码规则不变：

.. code-block:: text

   <name>|<kind>|<symbol>|<type>|<metadata>
   std|namespace||void|
   add|function|_Faddiii|int|int,int
   nsp_std_Group|class|_Cnsp_std_Group|nsp_std_Group|
   nsp_std_Group.key|member|_Cnsp_std_Group_____Vkey|List<string>|private,0
   nsp_std_Group.getkey|method|_Cnsp_std_Group_____Fgetkeysl|List<str>|
   Tools::answer|static_method|_NI_CTools_____Fansweri|int|

符号种类与补充信息：

.. list-table::
   :header-rows: 1
   :widths: 45 55

   * - ``kind``
     - ``type`` 与 ``metadata``
   * - ``namespace``
     - 完整命名空间名称，类型为 void，简记符号及 metadata 为空。
   * - ``function``、``free_operator``
     - 返回类型与逗号分隔的形参类型。
   * - ``global``
     - 常量类型与命名空间、已编码字面值；字符串内容使用十六进制编码。
   * - ``class``、``enum``
     - 类或枚举自身的类型名与基类名（没有基类时为空）。
   * - ``member``、``override_member``
     - 成员类型与访问级别、const 标志；枚举成员另带整数值。
   * - ``method``、``static_method``、``private_method``、``private_static_method``、``override_method``
     - 返回类型与逗号分隔的形参类型。
   * - ``operator_left``、``operator_right``、``private_operator_left``、``private_operator_right``
     - 操作符返回类型与形参类型；left/right 表示隐式 self 的位置。
   * - ``friend_function``、``friend_class``、``friend_method``
     - 类型字段为 ``void``，简记符号字段为空，补充信息为友元绝对目标的规范化名称。

``class`` 同时记录类型空间与非类型空间；是否有可访问的 ``init`` 决定其能否实例化。
实例方法名称使用 ``.``，静态方法使用 ``::``。成员布局仍可包含私有字段，但导出记录
不授予私有访问权。编译器仍可读取旧版本使用中文种类标签的符号表；重新编译库后，
新生成的符号表全部采用上述英文标签。

C 扩展
------

``import sample;`` 也可以导入配套头文件和 DLL/共享库组成的 C 扩展。头文件中的函数
使用 ``AXIOM_C_EXPORT`` 或 ``extern "C"`` 声明，语言侧通过 ``sample::function(...)``
调用。当前 C ABI 支持基础类型，单个函数最多四个参数；数组和类对象不能跨 C ABI 传递。

VM 与 AOT 后端按函数简记符号的 ``_F...`` 部分调用动态库。例如语言接口
``sample::add(int,int):int`` 对应导出名 ``_Faddiii``。动态库可以继续额外导出 ``add``
供旧调用方使用，但 Axiom 不再依赖原始函数名。头文件中的 ``_F...`` ABI 声明不会被
重复导入为语言函数。

省略库与命名空间前缀
----------------------

先通过 import 或 from std import 取得库的声明，再使用 using。使用 std 可以省略 std:: 前缀，使用 std::math 可以直接调用 math 中的公开函数；使用 C 库名同样可省略 C 库限定名。

.. code-block:: text

   from std import math;
   import AxiomStd;
   using std::math;
   using AxiomStd;

   func main:int() {
       if sqrt(81.0)==axmath_sqrt(81.0); { return 42; }
       return 0;
   }

using 是当前源码的名称查找设置。导入的源库使用自己的指令，因此不会将 using 传递给调用方，也不会把依赖库的声明转导出。符号表包含 namespace 记录（名称、namespace、空简记符号、void、空元数据），保留真实命名空间名称；旧符号表仍可读取。
