受控引用 ``handle``
=====================

本章说明 handle 的读取、操作者权限与写授权。把“持有引用”与“获得写权限”分开理解，再检查 point/free 和 @agree 的适用范围。

创建与读取
----------

``handle<T>`` 是目标类型固定为 ``T`` 的受控共享引用。使用 ``handle<T>(value)`` 创建，
使用前缀 ``*`` 解引用：

.. code-block:: text

   value target:handle<int> = handle<int>(40);
   value current:int = *target;

handle 作为参数传递时仍然指向同一个目标。所有接收 handle 的函数默认只有读取权限。
handle 不能作为函数或方法的返回值，也不能存入全局变量或类成员；这样创建者和权限边界
在编译期始终明确。

写权限与 ``@agree``
-------------------

创建 handle 的函数称为该 handle 的操作者。操作者可以直接通过解引用写入：

.. code-block:: text

   *target = 41;

其他函数默认不能写入。操作者在本地 handle 变量声明前使用 ``@agree(函数名)``，授予该函数写权限：

.. code-block:: text

   func increase:void(handle<int> target) {
       *target = *target + 1;
   }

   func main:int() {
       @agree(increase)
       value target:handle<int> = handle<int>(40);
       increase(target);
       return *target;
   }

``@agree`` 的参数必须是一个真实函数名，而且该函数必须至少有一个类型相同的 handle
参数。未获许可的函数尝试通过 ``*``、成员或下标赋值时，编译器会拒绝程序。

多个授权累积生效：``@agree(write) @agree(reset)`` 同时授权两个函数，重复同一授权不会报错。
注解只能用于显式 handle 类型、以 ``handle<T>(value)`` 创建的本地变量；不能标记其他变量、
参数、函数或代码块。目标可以是自由函数的限定名称，也可在命名空间内按当前作用域查找。
同名重载中只授权具有该 handle 参数类型的签名。授权按编译期函数签名检查，
不是运行时按某个 handle 实例维护的权限表。
1.29.2 起移除 ``target.agree(func)``，请把授权移到该变量声明前。

``free`` 与 ``point``
---------------------

只有操作者可以使用这两个成员：

* ``target.free()`` 将共享目标置为 ``None``；重复调用也是安全的。
  所有引用此 handle 的调用者随后读取或写入 ``*target``，都会触发
  ``NullReferenceException``，而不是未初始化变量错误。
* ``target.point(value)`` 指向一个新目标；新值的类型必须仍然是原来的 ``T``。

.. code-block:: text

   target.free();
   target.point(42);
   return *target;

即使某个函数通过 ``@agree`` 获得写权限，它仍不能调用 ``free`` 或 ``point``。

.. code-block:: text

   func main:int() {
       value target:handle<int> = handle<int>(42);
       target.free();
       try { return *target; }
       catch(NullReferenceException) {
           target.point(42);
           return *target;
       }
       return 0;
   }

捕获时通过 ``Error.message`` 查看空值错误。恢复目标必须使用操作者的 ``point``，
不能用 ``*target = value`` 绕过空值检查。原生 AOT 保留同样的空值检查，
沿用其现有异常限制：打印异常并退出，不执行 VM 的 catch 展开。

实现说明
--------

handle 在字节码中使用共享引用表示，因此传参不会复制目标对象。权限规则由编译器静态
检查；``free`` 后的悬空读取则由虚拟机和 AOT 运行时检查。
