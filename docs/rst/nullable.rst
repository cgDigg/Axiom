可空类型与 None
====================

本章说明 T?、None、显式读取和空值比较。先运行实验 C05 与 R03，区分“类型不允许直接转换”和“当前值为空”这两类失败。

声明与单向转换
--------------------

在类型后加 ``?`` 表示可空，例如 ``int?``、``string?``、``List<int>?``。
局部变量、成员、全局常量、形参和返回值均使用同一套类型检查。
``None`` 是空值字面量，不是类型，也不是现有的 ``null`` 操作符。

.. code-block:: text

   func find:int?(found:bool) {
       if found; { return 42; }
       return None;
   }

   func main:int() {
       value result:int? = find(true);
       if result != None; { return result.value; }
       return 0;
   }

允许 ``T -> T?``、``T? -> T?`` 和 ``None -> T?``。不允许
``T? -> T``、``None -> T`` 或不同基础类型之间的转换。
这些规则也适用于函数实参、返回值和成员赋值。示例：

.. code-block:: text

   value a:int? = 42;
   value b:int? = None;
   // value c:int = a;     // 编译错误，即使 a 当前有值
   // value d:int = None;  // 编译错误
   // value e:float? = a;  // 编译错误

``void?``、重复的 ``int??`` 和 ``handle<int>?`` 不合法；后者避免绕过
handle 的所有权与写权限规则。可空声明仍须初始化，未初始化变量不等于 None。
``List<int?>`` 的元素可以为空；``List<int>?`` 表示整个列表可以为空。

检查、读取和运算
--------------------

``x == None``、``x != None`` 和 ``x.has_value`` 只检查是否有值，不会解引用。
同一基础类型的可空值可以比较：两个空值相等，一个空值和一个实值不等；
都有值时使用原有的相等运算（包括匹配的重载）。比较的两侧各求值一次。

``value`` 和 ``has_value`` 是只读属性。``x.value`` 显式读取基础类型的值，并在运行时检查 None。
算术、位运算、逻辑运算、下标和实例成员访问会先进行同样的检查，
然后按基础类型的规则计算；运算结果采用原来的结果类型。
例如 ``int? + int`` 成功时返回 ``int``，空值不会默认为零。
``if x != None`` 不会改变变量的声明类型，向非可空参数传值时应显式使用 ``x.value``。
可空数值的自增与复合赋值目前仍按原有的目标类型要求检查，使用
``x = x + 1`` 可明确表达检查、计算和重新赋值。

.. code-block:: text

   func main:int() {
       value x:int? = None;
       try {
           return x + 1;
       } catch(NullReferenceException) {
           // 与其他 catch 一样，错误信息统一从 Error.message 读取。
           return 0;
       }
   }

``NullReferenceException`` 是内置 ``Error`` 子类，VM 与混合 JIT 可以按类型捕获。
原生 AOT 的非空路径使用原生指令；空值路径输出 ``NullReferenceException`` 并以失败码退出。
原生 AOT 沿用现有的异常展开限制，不提供 VM 的类型化 catch；
不能把原生退出当作可以继续执行的异常处理。``-O`` 仍保留空值检查。
严格 ``--just-jit`` 沿用现有的受支持指令限制，可空对象路径使用普通或混合执行模式。

与 null、泛型和库的关系
----------------------------

``null`` 仍表示对应类型的默认值生成操作，可重载；它不代表 None。
函数签名和符号表保留 ``?``，因此导入后仍会阻止可空值传入非可空形参。
``auto`` 可以绑定完整的可空类型；不根据裸 ``None`` 推断泛型的基础类型。
动态 C ABI 接口仍只支持既有标量签名，可空值不能直接穿过该接口。

可空类型的 TypeKind 编号为 ``13``；符号编码为
``__axiom_nullable_`` 加基础编码的长度、下划线和基础编码，
例如 ``int?`` 是 ``__axiom_nullable_1_i``。这是编译器保留的内部名称前缀。
运行时使用独立的存在标记和值保存空值，既不占用整数的有效数值，也不混淆未初始化状态。
包含可空值的程序使用 AXBIN 1.9，旧运行器会拒绝该版本，避免把空值当成占位数据继续计算。
