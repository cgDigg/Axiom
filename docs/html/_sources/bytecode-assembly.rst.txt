字节码汇编与内联 asm
======================================

Axiom 1.11.0 提供文本字节码汇编器 axbin-as，以及函数内的 asm 语句。
它们生成普通 AXBIN 指令，不是 CPU 原生汇编；VM、JIT 和 AOT 使用同一份字节码。
本功能不更改运行模式参数的位置要求。
JIT 保留既有指令支持范围：例如 LNEG 可回退 VM，严格 JIT 模式遇到不支持的指令仍报错，
不会因其来自 asm 就绕过原生执行检查。

独立汇编
--------------------

.. code-block:: text

   constant 40;
   SLCL 0;
   constant 2;
   SLCL 1;
   jump sum;
   sum:
       LADD 0 1 0;
       LLCL 0;
       RET;

保存为 example.axasm，执行：

.. code-block:: text

   axbin-as example.axasm -o example.axbin
   axiom --vm example.axbin
   axiom --just-jit example.axbin
   axiom-aot example.axbin -o example.exe

独立文件定义一个无参数、返回 int 的 main，提供编号 0 到 15 的 int 槽。
槽最初未初始化，使用前必须在所有可达路径上写入。
RET 不带操作数，从栈顶取得一个 int 返回，返回前栈内必须恰有一个值。
不支持在文件中定义多个函数、对象布局或外部符号。

内联 asm
--------------------

.. code-block:: text

   func main:int(){
       value a:int=0;
       value one:int=1;
       value limit:int=42;
       value more:bool=false;
       asm {
       loop:
           LADD a one a;
           LLT a limit more;
           LIFJUMP more loop done;
       done:
       }
       return a;
   }

内联槽使用当前函数的 int/bool 局部变量或形参名称，不接受裸槽号。
不能读取对象内部成员、全局变量、非标量值或未初始化的局部变量，不能写 const。
建议所有参与汇编的变量先在 Axiom 中初始化；汇编内初始化不会把变量标记为
Axiom 后续语句可读取的已初始化变量。
每个 asm 有独立标签作用域，只能跳到同一块内的标签；块尾标签表示离开该块。
入口栈为空，所有可达出口必须保持空栈，不允许 RET、call、LCALL、异常处理或裸内存操作。
普通函数、类方法和 inline 函数可以使用；const 函数不能使用。
汇编写入会使后续编译期求值缓存失效，不会把运行时计算误当作常量。

指令及语法
--------------------

指令名称不区分大小写，标签与变量名称区分大小写。
每条指令以换行或分号分隔，操作数以空白或逗号分隔，可使用双斜线行注释。
独立文件和内联块使用相同的指令集：

* constant 后面是 int 或 true/false 字面量，不是常量池索引。
* LLCL 槽名将值压栈；SLCL 槽名取走栈顶并写入槽，不保留栈顶副本。
* pop、nop 无操作数；negate、BITNOT 处理栈顶 int。
* ADD、multiply、divide、modulo、BITAND、BITOR、BITXOR 取出两个 int 并压入结果。
* equal、not_equal 比较同类型 int/bool；less、less_equal、greater、greater_equal 比较 int，结果为 bool。
* LADD、LSUB、LMUL、LDIV、LMOD 使用“源槽 源槽 目标槽”，处理 int。
* LNEG 使用“源槽 目标槽”，处理 int，编码时目标放入 c 字段。
* LEQ、LNE、LLT、LLE、LGT、LGE 比较两个 int 源槽，写入 bool 目标槽。
* LAND、LOR 读取两个 bool 源槽并写入 bool 目标槽。
* jump 标签无条件跳转；BR 真标签 假标签取走栈顶 bool。
* LIFJUMP bool槽 真标签 假标签从槽读取条件，不改变栈。

槽运算指令的物理槽必须位于 0 到 15；LLCL/SLCL 可以引用编译器分配的更大槽号。
实际槽号由编译器决定，inline 展开后会再次验证限制。
未列出的指令明确报错，而不是自动猜测操作数含义。

检查与优化
--------------------

汇编器自动把标签转换成指令索引，并在最终字节码优化后更新跳转目标。
重复/未定义标签、错误操作数数量、非法槽、写 const、类型冲突、栈下溢、
超过 64 项的栈、不同路径的栈形状不一致，以及可达的未初始化槽读取均拒绝编译。
汇编块最多包含 65535 条指令。

独立汇编器报告不可达指令和从未读取的槽写入；从未读取的 SLCL 会安全改为 pop，
保留其输入计算及溢出、除零等运行时检查，不擅自删除可能报错的运算。
随后使用现有字节码优化器消除无操作、冗余跳转和安全的重复槽搬运。
内联块的局部变量可能在块外读取，不会仅因为块内没读而删除写入。
带调试映射的源码遵循现有策略，保留映射范围，不执行改变指令索引的后置优化。
内联 asm 的调试范围对应整个语句，而不是为每条文本指令生成独立源码映射。
