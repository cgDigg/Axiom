Axiom 教程
==========

Axiom 是一门静态类型语言。源文件使用 ``.ax`` 扩展名，编译器生成
``.axbin`` 字节码，再由虚拟机运行。工具链以 C++20 实现，部分 Release 运行时内核由 Axiom AOT 编译。

这套教程以可以直接编译的短程序为主，建议按目录顺序阅读。

.. toctree::
   :maxdepth: 2
   :numbered:

   getting-started
   editor-plugins
   cpp-style
   runtime-build
   values-and-types
   containers
   handles
   type-qualifiers
   global-constants
   lists
   enums
   control-flow
   functions
   inline-and-const
   annotations-and-jit
   adaptive-jit
   register-allocation
   operator-overloading
   null
   nullable
   generics
   caller-qualifiers
   classes
   errors
   libraries
   dynamic-import
   standard-library
   string
   string-interpolation
   entity-standard-library
   system-library
   pathlib
   utility-libraries
   standard-library-build
   make-build
   performance-runtime-kernels-20261024
   ini-library
   os-library
   performance
   performance-vm-aot-jit-20261011
   performance-adaptive-jit-20261014
   performance-background-jit-20261016
   performance-register-allocation-20261016
   bytecode-and-aot
   bytecode-assembly
   protection-and-cpp-aot
   dynamic-library
   practical-standard-library
   license

快速索引
--------

* 编译源码：``axiomc program.ax -o program.axbin``
* 运行字节码：``axiom program.axbin``
* 查看反汇编：``axbin-dump program.axbin``
* 生成汇编并构建 AOT 产物：``axiom-aot program.axbin -o program.exe``
* 完整语言规范仍可在仓库的 ``md/`` 目录中查阅。
