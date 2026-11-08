C++ 源码格式
==============================

本章规定项目自有 C++ 源码的排版与校验方式，供 SDK 维护者使用。示例中的格式约束与 Axiom 语言语法是两件事。

项目自有 C++ 使用仓库根目录 ``.clang-format`` 统一排版：
4 空格缩进，建议行宽 100；连续语句拆行，短函数、条件体和循环体不挤在一行。
这样可以逐行阅读、定位错误和评审修改，不改变运行语义。

.. code-block:: cpp

   int example(int count) {
       int result = 0;
       for (int i = 0; i < count; ++i) {
           result += i;
       }
       return result;
   }

不是直接对字符 ``;`` 做替换：``for`` 头部的分号属于同一个语法结构，
字符串、原始字符串里的分号属于数据，多行宏也必须保持预处理语义。
嵌入的 Axiom 源码、生成汇编和错误消息不应被当成 C++ 语句改写。
保留 include 顺序，不拆分字符串字面量，不重排或改写注释内容。

格式化和检查
------------

使用 clang-format 22，工具本身不是运行 Axiom SDK 的依赖。

.. code-block:: powershell

   ./tools/format-cpp.ps1
   ./tools/format-cpp.ps1 -Check
   ./tools/format-cpp.ps1 -ListFiles
   ./tools/format-cpp.ps1 -Formatter 'C:/path/to/clang-format.exe'

脚本选择 Git 跟踪的 ``src``、``stdlib``、``tools-refuse`` 下的
``.cpp``、``.hpp``、``.h``，首轮整理覆盖 93 个文件，数量随新文件加入而增长。
第三方 ``src/libs``、安装目录 ``dist``、构建目录和未跟踪的 ``src/tools/tools`` 不参与。
不通过机械换行修改第三方源代码，也不直接修改已经生成的安装头文件副本。
新增 C++ 文件应加入版本控制后再运行格式检查。
``-Check`` 不修改文件，排版不符合配置时返回失败。

``cpp_format_policy`` 验证格式配置和目标文件范围；提交前再运行格式工具的完整检查，
并重新编译、执行测试，确保大量排版变化没有隐藏行为修改。
本次也修复了旧工具工程的过期分支指令名称和旧符号分隔符兼容，
并用不同变量名消除遮蔽警告；这些兼容修复有独立分支显示和所属类回归。
