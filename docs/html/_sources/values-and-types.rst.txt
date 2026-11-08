值、类型与数组
==============

本章建立类型、初始化、只读与数组的基本规则。建议先运行实验 C01、C03、C04，再观察 R02 的越界保护。

变量声明
--------

变量使用 ``value`` 声明，类型写在名称后面：

.. code-block:: text

   value count:int = 3;
   value ratio:float = 0.5;
   value message:str = "hello";
   value ready:bool = true;
   value flag:byte = 255;

内置基础类型包括 ``int``、``float``、``str``、``bool`` 和 ``byte``。
``void`` 只能作为函数返回类型。``byte`` 的范围是 0 到 255。
需要显式验证类型类别时，可以使用 ``type$``、``class$`` 和 ``enum$``；完整规则参见
:doc:`type-qualifiers`。

浮点字面量可以省略小数点一侧的零。``.5`` 等价于 ``0.5``，``2.`` 等价于
``2.0``。单独的 ``.`` 仍然是成员访问符，因此 ``item.value`` 的含义不变。

变量可以先声明后赋值，但读取之前必须在所有可能的控制流路径上完成初始化：

.. code-block:: text

   value answer:int;
   answer = 42;
   return answer;

常量与释放
----------

``const`` 变量必须立即初始化，之后不能重新赋值：

.. code-block:: text

   value limit:const int = 10;

``free`` 显式结束局部变量的生命周期。释放后不能继续读写，但可以重新声明同名变量：

.. code-block:: text

   value buffer:byte[3] = {1, 2, 3};
   free buffer;
   value buffer:int = 42;

模块顶层也可以声明变量，但只能是立即初始化的 ``const``。完整规则参见
:doc:`global-constants`。

定长数组
--------

源码中的数组必须写明大于零的固定长度：

.. code-block:: text

   value numbers:int[4] = {10, 20, 30, 40};
   value second:int = numbers[1];
   numbers[1] = 22;
   value length:int = numbers.size();

下标从零开始。越界访问由虚拟机在运行时拒绝。也可以先创建数组，再逐项初始化：

.. code-block:: text

   value pair:int[2];
   pair[0] = 40;
   pair[1] = 2;

使用变量下标读取时，编译器要求数组的所有元素都已初始化。

字符串转义
----------

字符串转义 ``\n``、``\t``、``\r``、``\0`` 分别生成换行、制表符、回车和
NUL 字节，适用于普通 str 字面量与 ``"..."s``、``"..."S``。例如
``"A\0B"`` 的长度为 3，不会把 NUL 当成字符串结束位置；向系统 C 字符串接口
传递时必须进行相应检查，``os::command`` 会拒绝含 NUL 的命令并返回 -1。

运算
----

数值支持 ``+``、``-``、``*``、``/`` 和 ``%``。``int`` 与 ``float`` 可以混合
参与数值运算，除法结果总是 ``float``。两个 ``str`` 可以使用 ``+`` 拼接，
但不会把数字隐式转换成字符串。

``==`` 和 ``!=`` 会优先查询操作符重载。没有匹配重载且两边类型不同时，编译器直接将
``==`` 折叠为 ``false``、将 ``!=`` 折叠为 ``true``，不会在运行时尝试错误的类型转换。
