创建和使用库
============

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

编译器先搜索当前源文件目录，再依次搜索 ``-I`` 或 ``--library-path`` 指定的目录：

.. code-block:: powershell

   axiomc.exe app.ax -I libs -I vendor -o app.axbin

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

C 扩展
------

``import sample;`` 也可以导入配套头文件和 DLL/共享库组成的 C 扩展。头文件中的函数
使用 ``AXIOM_C_EXPORT`` 或 ``extern "C"`` 声明，语言侧通过 ``sample::function(...)``
调用。当前 C ABI 支持基础类型，单个函数最多四个参数；数组和类对象不能跨 C ABI 传递。

VM 与 AOT 后端按函数简记符号的 ``_F...`` 部分调用动态库。例如语言接口
``sample::add(int,int):int`` 对应导出名 ``_Faddiii``。动态库可以继续额外导出 ``add``
供旧调用方使用，但 Axiom 不再依赖原始函数名。头文件中的 ``_F...`` ABI 声明不会被
重复导入为语言函数。
