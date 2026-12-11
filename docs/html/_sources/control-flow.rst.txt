条件与控制流
============

本章说明条件、分支、循环与空语句的执行顺序。先写出各条路径的返回值，再用实验 C03 检查初始化是否覆盖所有读取路径。

条件必须得到 bool。分支决定执行路径，循环重复执行路径；每条路径仍需遵守初始化和返回值规则。

无操作语句 pass
---------------

``pass;`` 是空语句，可在函数、方法和任何语句块中占位：

.. code-block:: text

   func placeholder:void(){
       pass;
   }
   func main:int(){
       if true;{pass;}else{pass;}
       pass;
       return 0;
   }

必须带分号；不接受参数，不是表达式，也不能直接放在文件或类的声明区域。
pass 不读取或修改变量，不结束循环或函数，不等同于 break、continue 或 return。
只有 pass 的 void 函数正常返回；非 void 函数仍需要 return，pass 也不能初始化变量。
支持泛型、inline、const 和 compif；编译时移除，不为 pass 单独生成 NOP 或运行指令，
因此调试映射没有 pass 对应的独立指令。所在 if/while 的条件仍正常求值，
``while true;{pass;}`` 仍是无限循环，不会自动休眠或让出线程。

运算规则
--------

比较运算符包括 ``==``、``!=``、``<``、``>``、``<=`` 和 ``>=``。
逻辑运算使用 ``and``、``or`` 和 ``not``；内置 ``and`` 与 ``or`` 仍短路，但两者同级，
从左到右结合。算术强于位运算，位运算强于比较，比较强于 ``not``，最后是 ``and/or``。``!`` 是单目位取反，不是逻辑 ``not`` 的别名。
``not a == b`` 是 ``not (a == b)``；``true or false and false`` 为 false。
函数参数保留括号边界，完整优先级和兼容性见 :doc:`operator-overloading`。
``&`` / ``|`` 已不再是逻辑别名，``&`` / ``|`` / ``^`` / ``<<`` / ``>>`` 为同级的二元位运算。

条件分支
--------

注意 ``if`` 和 ``elif`` 的条件后需要分号：

.. code-block:: text

   if score >= 90; {
       grade = 3;
   } elif score >= 60; {
       grade = 2;
   } else {
       grade = 1;
   }

循环
----

``while`` 在每次迭代前检查条件，``loop`` 创建无限循环：

.. code-block:: text

   value index:int = 0;
   while index < 10; {
       index = index + 1;
       if index == 5; {
           continue;
       }
       if index == 8; {
           break;
       }
   }

``break`` 可结束最近的循环或 ``switch``，``continue`` 进入最近循环的下一次迭代。

选择语句
--------

.. code-block:: text

   switch(value) {
       case 1 { return 10; }
       case 2 { return 20; }
       case default { return 0; }
   }

每个 ``case`` 的类型必须与 ``switch`` 值一致。

从 1.29.1 起，编译器会保留 ``switch`` 隐式使用的相等重载，即使程序中没有其他
显式 ``==`` 表达式。此规则也适用于库及库内静态函数。旧版本若在字符串 ``switch``
编译时报告 ``invalid unordered_map<K, T> key``，应升级编译器后重新编译；
这是编译器依赖收集缺陷，不需要在源码中额外添加比较语句。

值类型重载了 ``==`` 运算符时（例如标准 ``string`` 类），``case`` 通过该运算符
比较，因此可以直接匹配 ``"..."S`` 文本内容：

.. code-block:: text

   func describe:string(name:string) {
       switch(name) {
           case "int"S { return "integer"S; }
           case "str"S { return "text"S; }
           case default { return "other"S; }
       }
       return ""S;
   }

没有 ``==`` 重载的类型按标量值比较。

自增、自减与复合赋值
--------------------

``++``、``--`` 支持可写的 ``int`` 和 ``float`` 目标。前置形式返回更新后的值，
后置形式返回更新前的值；二者都可以作为表达式使用。

.. code-block:: text

   value count:int = 1;
   value old:int = count++;
   value current:int = ++count;
   count--;
   --count;

``+=``、``-=``、``*=``、``/=``、``//=`` 是复合赋值语句，要求结果类型与目标类型
一致。前四种使用对应二元运算的类型规则和已有重载（例如 ``str += str`` 使用拼接，
类的 ``+=`` 使用其 ``+`` 重载）。``/`` 总是产生 ``float``，所以 ``int /= int``
会报类型错误；需要整除时使用 ``//=``。

.. code-block:: text

   count += 2;
   count -= 1;
   count *= 3;
   count //= 2;
   value fraction:float = 7.;
   fraction /= 2;

``//=`` 两侧必须为 ``int``，结果向下取整，例如 ``7 //= 2`` 得到 ``3``，
``-7 //= 2`` 得到 ``-4``。除零和整数越界会产生运行错误，失败时不写入目标。
``//=`` 优先识别为运算符，其余 ``//`` 仍表示单行注释；独立的 ``//`` 并未成为
二元运算符。

目标可以是局部变量、形参、可写成员、静态成员、数组或 ``List`` 元素以及允许写入
的 handle 解引用。接收者、下标只求值一次，然后读取旧值、计算右侧并写回。
const、全局 const、私有访问、handle 写权限、未初始化值的限制全部保留。
VM 和原生 AOT 均支持数值更新；类或字符串运算的 AOT 支持仍受现有原生后端限制。
