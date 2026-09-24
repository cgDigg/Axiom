``os`` 操作系统库
=================

``os`` 是非类型空间，使用前需要导入：

.. code-block:: text

   import os;

   func main:int() {
       value arguments:List<str> = os::argv();
       value system:str = os::platform();
       return arguments.size();
   }

``os::argv(): List<str>``
-------------------------

返回传给 Axiom 程序的参数，不包含运行器、字节码文件或 AOT 可执行文件自身的路径。
字节码程序可以这样接收参数：

.. code-block:: console

   axiom program.axbin first second

此时 ``os::argv()`` 返回 ``{"first", "second"}``。AOT 程序的行为相同：

.. code-block:: console

   program.exe first second

每次调用都会返回一个新的 ``List<str>``，修改该列表不会影响后续调用。

``os::platform(): str``
----------------------

返回编译或运行目标的平台标识：

* Windows：``"windows"``；
* Linux：``"linux"``；
* macOS：``"macos"``；
* 其他平台：``"unknown"``。

返回值是内置 ``str``，不需要导入 ``std``。单独导入 ``os`` 时，编译器也会提供
``List`` 类型，以便声明 ``argv()`` 的返回值。
