开始使用
========

构建工具链
----------

使用 PowerShell 7，在仓库根目录先检查环境，再构建 Release SDK：

.. code-block:: powershell

   ./build.ps1 --release -j 4 -Check
   ./build.ps1 --release -j 4

Linux/macOS 使用 Bash 入口：

.. code-block:: console

   bash build.sh --release -j 4 --check
   bash build.sh --release -j 4

构建成功后，可执行文件位于 ``src/dist/bin/``。需要支持 C++20 的编译器，
Windows 可使用 Visual Studio 2022 Build Tools 或更新版本。
总构建优先选择 CMake/CTest，独立 Make 备用方案和依赖要求见 :doc:`make-build`。
``-j 4`` 表示最多使用四个并行构建任务，可根据机器资源调整。
``-Check``/``--check`` 只检查环境，不执行编译和安装；第二条命令才开始实际构建。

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

   ./src/dist/bin/axiomc.exe hello.ax -o hello.axbin
   if ($LASTEXITCODE -eq 0) { ./src/dist/bin/axiom.exe --vm hello.axbin }
   $LASTEXITCODE  # 预期为 42

``main`` 是程序入口。它返回的 ``int`` 或 ``byte`` 会成为进程退出码；
``void`` 对应退出码 0。上面的程序因此以 42 退出。

编译器的非零退出码表示本次编译未完成，不能继续运行同名旧产物。
运行器的模式选项位于输入文件之前；文件之后的选项会作为程序参数传入。
Linux/macOS 使用相同的无 ``.exe`` 后缀工具，并用 ``echo $?`` 查看退出码。
接着运行 :doc:`source-labs` 中的 C01：先观察类型错误，再运行修复版。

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
