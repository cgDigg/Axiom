开始使用
========

构建工具链
----------

在 Windows PowerShell 中进入仓库根目录，然后运行：

.. code-block:: powershell

   src\build.bat --check
   src\build.bat

构建成功后，可执行文件位于 ``src/dist/bin/``。要求 CMake 3.24 或更高版本，
并安装支持 C++20 的编译器；Windows 推荐 Visual Studio 2022 Build Tools 或更新版本。

第一个程序
----------

新建 ``hello.ax``：

.. code-block:: text

   func main:int() {
       value answer:int = 40 + 2;
       return answer;
   }

编译并运行：

.. code-block:: powershell

   src\dist\bin\axiomc.exe hello.ax -o hello.axbin
   src\dist\bin\axiom.exe hello.axbin
   $LASTEXITCODE

``main`` 是程序入口。它返回的 ``int`` 或 ``byte`` 会成为进程退出码；
``void`` 对应退出码 0。上面的程序因此以 42 退出。

源码基本规则
------------

* 源文件采用 UTF-8 编码，但标识符只能使用 ASCII 字母、数字和下划线。
* 标识符区分大小写，且不能以数字开头。
* 普通语句以分号结束，代码块由 ``{`` 和 ``}`` 包围。
* 语句过长时，可以在行末写 ``/`` 后换行；``/`` 后允许有空格或制表符。

例如，下面仍然是一条完整的返回语句：

.. code-block:: text

   return calculate(first, second) + /
       calculate(third, fourth);

行末 ``/`` 和随后的换行不会进入语法分析。位于其他位置的 ``/`` 仍是除法运算符。
因此需要除法时，应把右操作数写在同一行，例如 ``total / count``。
* ``//`` 开始行注释。
* 编译诊断采用 ``line:column: error: message`` 格式。
