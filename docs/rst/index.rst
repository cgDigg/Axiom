Axiom 教程与参考
==============================

Axiom 是静态类型语言，源文件使用 .ax 扩展名。SDK 可以执行字节码，也可以通过 JIT 或 AOT 使用本机机器码。
初学者从阅读指南和源码实验开始；需要排错时，直接进入错误与异常或诊断逐条索引。
本文档按学习、使用、排错和实现分层组织。完整实验包含命令和预期结果，局部片段需要放入相应上下文。

快速入口
--------------------

* 第一次运行：:doc:`getting-started`。
* 观察错误并修复：:doc:`source-labs`。
* 查询报错原文：:doc:`diagnostic-reference`。
* 了解当前可用模块：:doc:`utility-libraries` 和 :doc:`standard-library-build`。

开始学习
----------------------------------------

.. toctree::
   :maxdepth: 2

   reading-guide
   getting-started
   source-repl
   source-labs
   editor-plugins

语言与类型
----------------------------------------

.. toctree::
   :maxdepth: 2

   values-and-types
   control-flow
   functions
   declaration-moves
   inline-and-const
   classes
   global-constants
   caller-qualifiers
   type-qualifiers
   enums
   generics
   operator-overloading
   casts-and-assignment
   lists
   containers
   handles
   null
   nullable
   string-interpolation
   errors
   diagnostic-reference

库与系统接口
----------------------------------------

.. toctree::
   :maxdepth: 2

   libraries
   dynamic-import
   standard-library
   string
   utility-libraries
   python-style-stdlib
   pathlib
   os-library
   system-library
   entity-standard-library
   practical-standard-library
   ini-library

编译、运行与 SDK 集成
----------------------------------------

.. toctree::
   :maxdepth: 2

   bytecode-and-aot
   language-lto
   bytecode-assembly
   protection-and-cpp-aot
   annotations-and-jit
   adaptive-jit
   register-allocation
   dynamic-library

构建与源码维护
----------------------------------------

.. toctree::
   :maxdepth: 2

   ci-cd

   make-build
   runtime-build
   standard-library-build
   cpp-style

历史性能实验
----------------------------------------

.. toctree::
   :maxdepth: 2

   performance
   performance-vm-aot-jit-20261011
   performance-adaptive-jit-20261014
   performance-background-jit-20261016
   performance-register-allocation-20261016
   performance-runtime-kernels-20261024
   performance-toolchain-20261124

许可证
----------------------------------------

.. toctree::
   :maxdepth: 2

   license

命令约定
--------------------

示例路径默认以仓库根目录为工作目录。Windows 工具带 .exe 后缀，Linux/macOS 使用同名无后缀工具。
运行模式选项写在输入文件之前；编译失败后停止，不运行旧产物。
具体 SDK 与平台支持范围以相应章节及配套源码为依据，历史性能报告按原始环境阅读。
