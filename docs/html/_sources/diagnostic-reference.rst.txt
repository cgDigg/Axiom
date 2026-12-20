编译与运行诊断逐条索引
============================================

阅读方法
--------------------

先按 :doc:`errors` 识别失败阶段，再用本章的英文原文片段搜索。每条包含来源、原因和处理方法；
动态名称、数值和路径在实际输出中会变化，``…`` 表示消息由多段文本或表达式组成。
``DX-`` 是本教程的稳定索引编号，不是 SDK 已实现的错误码。

当前索引包含 994 个去重后的显式诊断发出点。覆盖编译器、VM、JIT、AOT、
字节码/汇编工具、公开 SDK 头文件和实体标准库中的 throw、error、binary_error、fail、require、write_error，
系统 C ABI 的 error_text 赋值，
以及直接输出的原生错误文本；重复的同文件、同发出方式和同消息表达式合并。
只枚举项目自有 C++/头文件/inc 源码，不枚举测试代码、第三方库、构建脚本和操作系统
可能返回的无限种文本。宏的不同平台分支都参与索引，因此出现条目不代表当前平台能触发它。
传播条目没有固定原文时，保留生成消息的源码表达式，继续查最早的具体原因。

普通源码实验不能安全触发所有损坏文件、ABI 和内部状态错误；:doc:`source-labs` 提供
可执行的常见错误及修复对照。索引覆盖检查不等于已执行每条故障路径。

维护命令：``python tools/docs/diagnostics.py`` 重新生成；
``python tools/docs/diagnostics.py --check`` 检查源码是否新增或改变了诊断。

命令行
--------------------------------------------

**DX-E0E499069B**

.. code-block:: text

   return belongs inside a declared function in --code mode

来源：``src/apps/axiom.cpp:186``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-F6AAD437DD**

.. code-block:: text

   unknown runtime option:  … ; runtime options must precede the input file

来源：``src/apps/axiom.cpp:430``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-0DC6B7714B**

.. code-block:: text

   --vm and --jit-only are mutually exclusive

来源：``src/apps/axiom.cpp:435``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-A3E55993E5**

.. code-block:: text

   --code cannot be combined with an input file or --jit-only

来源：``src/apps/axiom.cpp:438``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-2F7079B4FC**

.. code-block:: text

   Axiom requires an .axbin input file

来源：``src/apps/axiom.cpp:448``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-B35FD808FD**

.. code-block:: text

   --asm and --object/-obj cannot be combined; --cpp-allow is also exclusive

来源：``src/apps/axiom_aot.cpp:101``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-284EE1B8A3**

.. code-block:: text

   -o requires an output path

来源：``src/apps/axiom_aot.cpp:119``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-E567EA4B53**

.. code-block:: text

   --assembly requires a path

来源：``src/apps/axiom_aot.cpp:124``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-AB5DB94693**

.. code-block:: text

   --object-output requires a path

来源：``src/apps/axiom_aot.cpp:141``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-AF91DAFB09**

.. code-block:: text

   requires a directory

来源：``src/apps/axiom_aot.cpp:148``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-74553B0818**

.. code-block:: text

   --assembler requires a path or command name

来源：``src/apps/axiom_aot.cpp:156``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-8442C0EFCE**

.. code-block:: text

   --linker requires a path or command name

来源：``src/apps/axiom_aot.cpp:161``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-11E52EDDBC**

.. code-block:: text

   unexpected argument:

来源：``src/apps/axiom_aot.cpp:171``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-7DF7671E9B**

.. code-block:: text

   --assembly/--object-output are not used with --cpp-allow

来源：``src/apps/axiom_aot.cpp:186``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-1D64EF72F4**

.. code-block:: text

   assembly, object and linked output directories are not used with --cpp-allow

来源：``src/apps/axiom_aot.cpp:189``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-34B8934F0C**

.. code-block:: text

   use either -o or --assembly for assembly-only output

来源：``src/apps/axiom_aot.cpp:206``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-40F84CB2D7**

.. code-block:: text

   object output is not used with --asm

来源：``src/apps/axiom_aot.cpp:215``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-9B5CF11AC1**

.. code-block:: text

   --exe-outdir requires the link stage

来源：``src/apps/axiom_aot.cpp:217``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-03B3414756**

.. code-block:: text

   import priority options are mutually exclusive

来源：``src/apps/axiomc.cpp:68``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-BD48F829E0**

.. code-block:: text

   -o requires a path

来源：``src/apps/axiomc.cpp:100``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-93DA619B16**

.. code-block:: text

   requires a directory

来源：``src/apps/axiomc.cpp:104``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-FE832CBA38**

.. code-block:: text

   --nosymbol requires an executable; libraries need exported function names

来源：``src/apps/axiomc.cpp:114``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-987566203C**

.. code-block:: text

   linking .axbin inputs requires an executable, not --library

来源：``src/apps/axiomc.cpp:133``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-D9546B8872**

.. code-block:: text

   linked AXBIN has no function symbols; recompile it with  … symbols or pass --nosymbol:

来源：``src/apps/axiomc.cpp:137``（``throw axiom::SourceError``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-26DC598603**

.. code-block:: text

   public func requires --lib

来源：``src/tool/axbin_as.cpp:87``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-D44FC580BA**

.. code-block:: text

   --lib requires complete .axasm metadata

来源：``src/tool/axbin_as.cpp:102``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-626BA58C05**

.. code-block:: text

   usage: axbin-as [--silent] [--version] [--lib] input.axasm -o output.axbin

来源：``src/tool/axbin_as.cpp:124``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-FAB8B77E80**

.. code-block:: text

   requires an output filename

来源：``src/tool/axbin_dump.cpp:25``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-7C30D6AC20**

.. code-block:: text

   unknown option:

来源：``src/tool/axbin_dump.cpp:30``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-31F708EF36**

.. code-block:: text

   unexpected argument:

来源：``src/tool/axbin_dump.cpp:34``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-57954D7526**

.. code-block:: text

   usage: axbin-dump [--silent] [--version] [--list] <file.axbin> [--file program.h|-o program.h]

来源：``src/tool/axbin_dump.cpp:37``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-B32C7A7716**

.. code-block:: text

   --symbols requires an .axdb path

来源：``src/tool/axiom_debug.cpp:544``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-2D979B7A32**

.. code-block:: text

   expected --line

来源：``src/tool/axiom_debug.cpp:562``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-5290683C8F**

.. code-block:: text

   -o requires an object path

来源：``src/tool/fake_assembler.cpp:63``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-3767D08A8B**

.. code-block:: text

   --syntax requires masm or gas

来源：``src/tool/fake_assembler.cpp:68``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-02E2995214**

.. code-block:: text

   -arch requires a target architecture

来源：``src/tool/fake_assembler.cpp:75``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-0854A75CB0**

.. code-block:: text

   unexpected argument:

来源：``src/tool/fake_assembler.cpp:82``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-3026FF30DD**

.. code-block:: text

   usage: axiom-as [--silent] [--version] <input> -o <object> [--syntax <masm|gas>] or MASM /Fo<object>

来源：``src/tool/fake_assembler.cpp:86``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-79F5B2DFFA**

.. code-block:: text

   assembly syntax marker does not match --syntax

来源：``src/tool/fake_assembler.cpp:103``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-8B0AE78B74**

.. code-block:: text

   -o requires an output path

来源：``src/tool/fake_linker.cpp:52``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-63DFCAE8EC**

.. code-block:: text

   --kind requires executable or library

来源：``src/tool/fake_linker.cpp:57``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-9A2E55AB36**

.. code-block:: text

   requires a value

来源：``src/tool/fake_linker.cpp:70``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-1B20BF12F5**

.. code-block:: text

   unexpected argument:

来源：``src/tool/fake_linker.cpp:86``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

**DX-AE2F74213A**

.. code-block:: text

   usage: axiom-ld [--silent] [--version] <object> -o <output> --kind <executable|library>

来源：``src/tool/fake_linker.cpp:90``（``throw std::runtime_error``）。

原因：工具没有收到符合其命令行协议的输入、选项或输出目标。

处理：核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。

校验与状态
--------------------------------------------

**DX-0E46CE328C**

.. code-block:: text

   REPL lost a retained function:

来源：``src/apps/axiom.cpp:286``（``throw std::runtime_error``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-15A1B79B45**

.. code-block:: text

   native string/object arithmetic is not yet supported

来源：``src/src/cpp/aot/aot_native.cpp:1238``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-76735F17C8**

.. code-block:: text

   str and string are reserved builtin type names

来源：``src/src/cpp/language/class.cpp:28``（``error``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-7EA9188735**

.. code-block:: text

   class base must be a class type

来源：``src/src/cpp/language/class.cpp:51``（``error``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-4D27340CD2**

.. code-block:: text

   a declaration cannot be both @database and @datamove

来源：``src/src/cpp/language/class.cpp:407``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-2240EBB414**

.. code-block:: text

   @datamove class must have no implementation

来源：``src/src/cpp/language/class.cpp:419``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-FD3A739015**

.. code-block:: text

   @datamove class attributes must match the base

来源：``src/src/cpp/language/class.cpp:433``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-B6EB365752**

.. code-block:: text

   @datamove function must have no implementation

来源：``src/src/cpp/language/class.cpp:480``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-F832C49040**

.. code-block:: text

   class and model have the same name:

来源：``src/src/cpp/language/model_classes.hpp:147``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-BBC78CBEAE**

.. code-block:: text

   model parameter must have its own type name

来源：``src/src/cpp/language/parser.cpp:269``（``error``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-2900FF0371**

.. code-block:: text

   type alias cannot refer to itself:

来源：``src/src/cpp/language/parser.cpp:388``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-03B9183D0C**

.. code-block:: text

   function using declarations must precede statements

来源：``src/src/cpp/language/parser.cpp:560``（``error``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-CF7731FA1F**

.. code-block:: text

   variable declaration initializer count must match name count

来源：``src/src/cpp/language/parser.cpp:595``（``error``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-1B9FE3E750**

.. code-block:: text

   type alias target is a non-type namespace:

来源：``src/src/cpp/language/type_checker.cpp:216``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-D0750FC39E**

.. code-block:: text

   @agree target must be a function accepting  … :

来源：``src/src/cpp/language/type_checker.cpp:677``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-31BDE438E1**

.. code-block:: text

   unsigned values cannot be negated

来源：``src/src/cpp/language/type_checker.cpp:2329``（``binary_error``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-C675B1C4C7**

.. code-block:: text

   operation is unavailable for unsigned operands

来源：``src/src/cpp/language/type_checker.cpp:2492``（``binary_error``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-6482342364**

.. code-block:: text

   unsigned float result is out of range

来源：``src/src/cpp/language/type_helpers.cpp:161``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-6F9D29CAA2**

.. code-block:: text

   static member is not initialized

来源：``src/src/cpp/vm/vm_execute.cpp:478``（``throw SourceError``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

**DX-E9D1043D51**

.. code-block:: text

   function body does not start at .function code_offset:

来源：``src/tool/axbin_as.cpp:83``（``throw std::runtime_error``）。

原因：该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。

处理：结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。

返回值与入口
--------------------------------------------

**DX-38EE37E054**

.. code-block:: text

   main exit value is outside the process exit-code range

来源：``src/apps/axiom.cpp:461``（``throw std::runtime_error``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-4819FB977E**

.. code-block:: text

   main must return int, byte, or void

来源：``src/apps/axiom.cpp:464``（``throw std::runtime_error``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-C3ED10D8D3**

.. code-block:: text

   main AXBIN has no function symbols and cannot link other binaries:

来源：``src/apps/axiomc.cpp:147``（``throw axiom::SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-CFE95682FF**

.. code-block:: text

   signature and return type disagree

来源：``src/src/cpp/aot/aot_native.cpp:480``（``fail``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-11C3B3C950**

.. code-block:: text

   return type does not match native signature

来源：``src/src/cpp/aot/aot_native.cpp:971``（``fail``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-733053B28A**

.. code-block:: text

   executable main must take no parameters and return int or void

来源：``src/src/cpp/aot/aot_native.cpp:2965``（``fail``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-40B2F0DBFC**

.. code-block:: text

   RET is not allowed inside inline asm; use Axiom return

来源：``src/src/cpp/bytecode/assembler.cpp:172``（``fail``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-E6BF933EB0**

.. code-block:: text

   program has no functions

来源：``src/src/cpp/bytecode/bytecode.cpp:124``（``throw FormatError``）。

原因：输入没有可执行的函数表或入口。

处理：编译完整的带 main 的应用；库与接口声明应按库模式处理，不能作为普通程序直接运行。

**DX-D6BA895B18**

.. code-block:: text

   module contains no functions

来源：``src/src/cpp/language/compiler.cpp:268``（``throw SourceError``）。

原因：输入没有可执行的函数表或入口。

处理：编译完整的带 main 的应用；库与接口声明应按库模式处理，不能作为普通程序直接运行。

**DX-F58035E533**

.. code-block:: text

   dimport return type must be int, float, bool, byte, str or void

来源：``src/src/cpp/language/function.cpp:69``（``error``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-360BC7FA76**

.. code-block:: text

   assembly export requires a concrete return type

来源：``src/src/cpp/language/library.cpp:1053``（``throw SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-337B513011**

.. code-block:: text

   conversion target type must match the return type

来源：``src/src/cpp/language/type_checker.cpp:29``（``throw SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-43F540B125**

.. code-block:: text

   main cannot be const

来源：``src/src/cpp/language/type_checker.cpp:53``（``throw SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-4F814A5603**

.. code-block:: text

   missing main function

来源：``src/src/cpp/language/type_checker.cpp:616``（``throw SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-B1D4BF4D77**

.. code-block:: text

   void function cannot return a value:

来源：``src/src/cpp/language/type_checker.cpp:3059``（``throw SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-1BECA2E971**

.. code-block:: text

   return type mismatch:

来源：``src/src/cpp/language/type_checker.cpp:3062``（``throw SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-5E92BE2DFB**

.. code-block:: text

   function requires return:

来源：``src/src/cpp/language/type_checker.cpp:3290``（``throw SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-7408D20652**

.. code-block:: text

   dynamic function returned a null str pointer

来源：``src/src/cpp/runtime/native_stdlib.cpp:521``（``require``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-F72E21257A**

.. code-block:: text

   main must return int, byte, or void

来源：``src/src/cpp/runtime/runtime.cpp:114``（``throw axiom::SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

**DX-25AF14D05D**

.. code-block:: text

   function ended without return

来源：``src/src/cpp/vm/vm_execute.cpp:978``（``throw SourceError``）。

原因：入口、返回路径、返回类型或进程退出值不符合要求。

处理：为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。

原生后端与 ABI
--------------------------------------------

**DX-2FDC38BD75**

.. code-block:: text

   cannot create temporary AOT assembly directory

来源：``src/apps/axiom_aot.cpp:27``（``throw axiom::SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-354CBB2984**

.. code-block:: text

   AOT assembly and object output paths must be different

来源：``src/apps/axiom_aot.cpp:264``（``throw axiom::SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-C4C95C4D8F**

.. code-block:: text

   cannot create temporary AOT tool output directory

来源：``src/src/cpp/aot/aot.cpp:99``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-C6F61FD702**

.. code-block:: text

   AOT library mode requires symbol file:

来源：``src/src/cpp/aot/aot.cpp:159``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-93047C7C72**

.. code-block:: text

   AOT assembly, object, and linked output paths must be different

来源：``src/src/cpp/aot/aot.cpp:190``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-A59ECDFE16**

.. code-block:: text

   native standard library is missing: deploy  …  and  …  beside axiom-aot

来源：``src/src/cpp/aot/aot.cpp:236``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-155783AE52**

.. code-block:: text

   Axiom-AOT assembly output must use

来源：``src/src/cpp/aot/aot.cpp:293``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-0B676B3D26**

.. code-block:: text

   cannot write AOT assembly:

来源：``src/src/cpp/aot/aot.cpp:314``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-300FCD675B**

.. code-block:: text

   cannot finish AOT assembly:

来源：``src/src/cpp/aot/aot.cpp:318``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-A7DE5F48C3**

.. code-block:: text

   cannot write C++ AOT artifact:

来源：``src/src/cpp/aot/aot.cpp:347``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-C323A01EB4**

.. code-block:: text

   AOT object output must use

来源：``src/src/cpp/aot/aot.cpp:361``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-54F155794A**

.. code-block:: text

   AOT assembler did not create object file:

来源：``src/src/cpp/aot/aot.cpp:396``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-817EE2C857**

.. code-block:: text

   AOT linker did not create output:

来源：``src/src/cpp/aot/aot.cpp:523``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-07AB02E565**

.. code-block:: text

   circular AOT binary dependency:

来源：``src/src/cpp/aot/aot_link.cpp:47``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-F8953C64B4**

.. code-block:: text

   missing AOT library dependency:

来源：``src/src/cpp/aot/aot_link.cpp:54``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-F27B4EFA83**

.. code-block:: text

   unsupported native signature

来源：``src/src/cpp/aot/aot_native.cpp:323``（``fail``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-CF428A9C95**

.. code-block:: text

   incompatible native slot types

来源：``src/src/cpp/aot/aot_native.cpp:689``（``fail``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-FA4BB9F9C0**

.. code-block:: text

   inconsistent native member type

来源：``src/src/cpp/aot/aot_native.cpp:901``（``fail``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-25BE55AE97**

.. code-block:: text

   native member type cannot be inferred from reachable member stores

来源：``src/src/cpp/aot/aot_native.cpp:915``（``fail``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-77A2AC0C47**

.. code-block:: text

   call argument type does not match native signature

来源：``src/src/cpp/aot/aot_native.cpp:939``（``fail``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-D750AE801C**

.. code-block:: text

   native AOT: logical operands must be bool

来源：``src/src/cpp/aot/aot_native.cpp:1308``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-58349C75F5**

.. code-block:: text

   native AOT: unsupported bool operands

来源：``src/src/cpp/aot/aot_native.cpp:1315``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-C694615CAD**

.. code-block:: text

   native AOT: unsupported floating operation

来源：``src/src/cpp/aot/aot_native.cpp:1341``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-DF2094D977**

.. code-block:: text

   native AOT: unsupported integer operation

来源：``src/src/cpp/aot/aot_native.cpp:1400``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-E57FED5BF4**

.. code-block:: text

   static value has no known initialized native type

来源：``src/src/cpp/aot/aot_native.cpp:1984``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-EB0FFFF6D7**

.. code-block:: text

   native AOT currently requires an x86-64 compiler target

来源：``src/src/cpp/aot/aot_native.cpp:2541``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-F5F3D46FA4**

.. code-block:: text

   native AOT requires a function

来源：``src/src/cpp/aot/aot_native.cpp:2589``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-75FB14B4AD**

.. code-block:: text

   native/external library function is not yet supported by native AOT

来源：``src/src/cpp/aot/aot_native.cpp:2630``（``fail``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-1D3D06C3D2**

.. code-block:: text

   native member slot limit exceeded

来源：``src/src/cpp/aot/aot_native.cpp:2663``（``fail``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-DF7597D48C**

.. code-block:: text

   AOT runtime error: %s

来源：``src/src/cpp/runtime/native_stdlib.cpp:140``（``fprintf``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-095FB6BFE1**

.. code-block:: text

   invalid dynamic native signature

来源：``src/src/cpp/runtime/native_stdlib.cpp:556``（``throw std::runtime_error``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-98FABC1A23**

.. code-block:: text

   invalid dynamic native signature

来源：``src/src/cpp/runtime/native_stdlib.cpp:579``（``require``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-C8855C67DD**

.. code-block:: text

   invalid dynamic native result signature

来源：``src/src/cpp/runtime/native_stdlib.cpp:608``（``throw std::runtime_error``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-8B3666A967**

.. code-block:: text

   native string object has no text member

来源：``src/src/cpp/runtime/native_stdlib.cpp:1368``（``require``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

**DX-105293FB7B**

.. code-block:: text

   invalid anonymous native signature

来源：``src/src/cpp/vm/vm.cpp:406``（``throw SourceError``）。

原因：当前原生后端、宿主签名或存储布局不能安全执行该操作。

处理：逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。

文件格式
--------------------------------------------

**DX-E418EC30E6**

.. code-block:: text

   missing input bytecode file

来源：``src/apps/axiom_aot.cpp:178``（``throw axiom::SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-A828241EF3**

.. code-block:: text

   Axiom-AOT accepts precompiled .axbin files; compile source with axiomc first

来源：``src/apps/axiom_aot.cpp:181``（``throw axiom::SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-89C72DB2FB**

.. code-block:: text

   AOT output must not overwrite input bytecode

来源：``src/apps/axiom_aot.cpp:242``（``throw axiom::SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-252339C44E**

.. code-block:: text

   Axiom inputs must use the .ax or .axbin extension:

来源：``src/apps/axiomc.cpp:125``（``throw axiom::SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-98B2E573E1**

.. code-block:: text

   Axiom bytecode output must use the .axbin extension

来源：``src/apps/axiomc.cpp:153``（``throw axiom::SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-A66194B72C**

.. code-block:: text

   output would overwrite an input AXBIN:

来源：``src/apps/axiomc.cpp:157``（``throw axiom::SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-7F457EA319**

.. code-block:: text

   multi-source -o must name a base, .ax source, or .axbin output

来源：``src/apps/axiomc.cpp:219``（``throw axiom::SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-DF39A60868**

.. code-block:: text

   int/float conversion requires exactly 8 bytes

来源：``src/include/axiom/binary_bytes.hpp:42``（``throw std::invalid_argument``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-7147DD4471**

.. code-block:: text

   bool/byte conversion requires exactly 1 byte

来源：``src/include/axiom/binary_bytes.hpp:72``（``throw std::invalid_argument``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-E09A169E57**

.. code-block:: text

   text exceeds binary conversion capacity

来源：``src/include/axiom/binary_bytes.hpp:80``（``throw std::length_error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-6A467A5609**

.. code-block:: text

   Axiom-AOT input must use the .axbin extension

来源：``src/src/cpp/aot/aot.cpp:289``（``throw SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-F82C632053**

.. code-block:: text

   symbol file found beside AXBIN; generate this library with --library or -LIB:

来源：``src/src/cpp/aot/aot.cpp:299``（``throw SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-F44DF5FAC2**

.. code-block:: text

   C++ AOT requires .axbin input and .cpp output

来源：``src/src/cpp/aot/aot.cpp:326``（``throw SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-A61961B3D3**

.. code-block:: text

   AOT output must not overwrite input bytecode

来源：``src/src/cpp/aot/aot.cpp:333``（``throw SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-EBC7D6FEC0**

.. code-block:: text

   symbol file found beside AXBIN; use --library or -LIB

来源：``src/src/cpp/aot/aot.cpp:338``（``throw SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-E6839B2669**

.. code-block:: text

   unexpected end of bytecode

来源：``src/src/cpp/bytecode/bytecode.cpp:62``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-353A6B9A93**

.. code-block:: text

   section contains trailing bytes

来源：``src/src/cpp/bytecode/bytecode.cpp:80``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-964BA9E483**

.. code-block:: text

   uint64 constants require AXBIN 1.13

来源：``src/src/cpp/bytecode/bytecode.cpp:128``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-209553319D**

.. code-block:: text

   managed heap requires AXBIN 1.10

来源：``src/src/cpp/bytecode/bytecode.cpp:130``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-AF33AFCA8C**

.. code-block:: text

   stripped functions require AXBIN 1.12

来源：``src/src/cpp/bytecode/bytecode.cpp:132``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-9031F830FA**

.. code-block:: text

   SLCL keep requires AXBIN 1.3

来源：``src/src/cpp/bytecode/bytecode.cpp:177``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-AAE064A403**

.. code-block:: text

   unsigned operations require AXBIN 1.11

来源：``src/src/cpp/bytecode/bytecode.cpp:189``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-D6672A2B55**

.. code-block:: text

   subtract requires AXBIN 1.13

来源：``src/src/cpp/bytecode/bytecode.cpp:203``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-02B01C3E2A**

.. code-block:: text

   file is smaller than AXBIN header

来源：``src/src/cpp/bytecode/bytecode.cpp:456``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-1528B62934**

.. code-block:: text

   invalid AXBIN magic

来源：``src/src/cpp/bytecode/bytecode.cpp:458``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-E21E2947A5**

.. code-block:: text

   invalid section table

来源：``src/src/cpp/bytecode/bytecode.cpp:476``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-B2643B994C**

.. code-block:: text

   section outside file

来源：``src/src/cpp/bytecode/bytecode.cpp:495``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-4E8CFD0F29**

.. code-block:: text

   section CRC32 mismatch

来源：``src/src/cpp/bytecode/bytecode.cpp:498``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-8C92F3BB03**

.. code-block:: text

   overlapping sections

来源：``src/src/cpp/bytecode/bytecode.cpp:507``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-F185914CA1**

.. code-block:: text

   missing required section

来源：``src/src/cpp/bytecode/bytecode.cpp:513``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-1138348606**

.. code-block:: text

   invalid code section length

来源：``src/src/cpp/bytecode/bytecode.cpp:587``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-E633F767C5**

.. code-block:: text

   cannot write bytecode file

来源：``src/src/cpp/bytecode/bytecode.cpp:605``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-52796C34FC**

.. code-block:: text

   cannot open bytecode file

来源：``src/src/cpp/bytecode/bytecode.cpp:611``（``throw FormatError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-AD8074F71E**

.. code-block:: text

   missing, invalid or stale .axdb file

来源：``src/src/cpp/debug/debug.cpp:79``（``throw std::runtime_error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-AE0995ABD5**

.. code-block:: text

   unsigned conversion requires int or float

来源：``src/src/cpp/language/parser.cpp:941``（``error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-0FB757B75A**

.. code-block:: text

   invalid conversion target:

来源：``src/src/cpp/language/type_checker.cpp:2253``（``binary_error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-CEE9F81C76**

.. code-block:: text

   no matching conversion from  …  to

来源：``src/src/cpp/language/type_checker.cpp:2324``（``binary_error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-AB274604D0**

.. code-block:: text

   unsupported native conversion source

来源：``src/src/cpp/runtime/native_stdlib.cpp:322``（``throw std::runtime_error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-3A0986683E**

.. code-block:: text

   native AOT import() requires a native DLL/so/dylib; compile AXBIN libraries with AOT first

来源：``src/src/cpp/runtime/native_stdlib.cpp:480``（``require``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-7DCCD2E9EC**

.. code-block:: text

   invalid INI section or key

来源：``src/src/cpp/runtime/native_system.cpp:44``（``throw Error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-75002349FE**

.. code-block:: text

   invalid INI section at line

来源：``src/src/cpp/runtime/native_system.cpp:264``（``throw Error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-A32D400C6F**

.. code-block:: text

   dynamic AXBIN library requires an export .symbol file:

来源：``src/src/cpp/vm/vm_library.cpp:179``（``throw SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-546F949A34**

.. code-block:: text

   import() requires an .axbin, .dll, .so or .dylib library

来源：``src/src/cpp/vm/vm_library.cpp:201``（``throw SourceError``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-9D10914D76**

.. code-block:: text

   input, bytecode and symbol paths must be different

来源：``src/tool/axbin_as.cpp:137``（``throw std::runtime_error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-332F81DD04**

.. code-block:: text

   cannot read bytecode bytes

来源：``src/tool/axbin_dump.cpp:49``（``throw std::runtime_error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

**DX-C25BC7374A**

.. code-block:: text

   -platform_version requires platform, minimum and SDK versions

来源：``src/tool/fake_linker.cpp:75``（``throw std::runtime_error``）。

原因：字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。

处理：用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。

文件与系统资源
--------------------------------------------

**DX-95D2E0D71B**

.. code-block:: text

   use either -o or an explicit object output path

来源：``src/apps/axiom_aot.cpp:211``（``throw axiom::SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-65B17AA0F6**

.. code-block:: text

   cannot open source file:

来源：``src/apps/axiomc.cpp:19``（``throw axiom::SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-2F6D4C2194**

.. code-block:: text

   cannot write text output file:

来源：``src/apps/axiomc.cpp:28``（``throw axiom::SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-2A7A0B4B2F**

.. code-block:: text

   cannot finish text output file:

来源：``src/apps/axiomc.cpp:31``（``throw axiom::SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-5000142085**

.. code-block:: text

   missing input source file

来源：``src/apps/axiomc.cpp:112``（``throw axiom::SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-AD1F48CCAE**

.. code-block:: text

   tool path contains an unsupported character:

来源：``src/src/cpp/aot/aot.cpp:32``（``throw SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-937B87F13F**

.. code-block:: text

   path is empty

来源：``src/src/cpp/aot/aot.cpp:73``（``throw SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-5071275F59**

.. code-block:: text

   cannot write const local:

来源：``src/src/cpp/bytecode/assembler.cpp:201``（``fail``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-A3559ECEFD**

.. code-block:: text

   declared file size does not match

来源：``src/src/cpp/bytecode/bytecode.cpp:471``（``throw FormatError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-1BE665AE21**

.. code-block:: text

   cannot open output file

来源：``src/src/cpp/bytecode/bytecode.cpp:601``（``throw FormatError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-BA826D4F2D**

.. code-block:: text

   cannot read debug source:

来源：``src/src/cpp/debug/debug.cpp:31``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-02FA35BA04**

.. code-block:: text

   cannot write debug file:

来源：``src/src/cpp/debug/debug.cpp:50``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-A93672BE21**

.. code-block:: text

   cannot finish debug file

来源：``src/src/cpp/debug/debug.cpp:66``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-AD4A4F0925**

.. code-block:: text

   cannot open source file:

来源：``src/src/cpp/language/library.cpp:515``（``throw SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-6492DAFBA9**

.. code-block:: text

   linked source file not found:

来源：``src/src/cpp/language/library.cpp:590``（``throw SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-A8EF945D74**

.. code-block:: text

   from source must be local, std, or file

来源：``src/src/cpp/language/parser.cpp:322``（``error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-04AFA0A11A**

.. code-block:: text

   file path is empty or contains NUL

来源：``src/src/cpp/runtime/native_stdlib.cpp:246``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-934DF18E71**

.. code-block:: text

   cannot read file

来源：``src/src/cpp/runtime/native_stdlib.cpp:253``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-CA5D251B49**

.. code-block:: text

   file exceeds native allocation limit

来源：``src/src/cpp/runtime/native_stdlib.cpp:257``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-52366D2B84**

.. code-block:: text

   file read failed

来源：``src/src/cpp/runtime/native_stdlib.cpp:261``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-9EB4F41B97**

.. code-block:: text

   cannot write file

来源：``src/src/cpp/runtime/native_stdlib.cpp:279``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-C09509BF48**

.. code-block:: text

   file write failed

来源：``src/src/cpp/runtime/native_stdlib.cpp:282``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-BADA9E78EA**

.. code-block:: text

   cannot read process arguments

来源：``src/src/cpp/runtime/native_stdlib.cpp:348``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-01EC61D0C4**

.. code-block:: text

   cannot convert process argument

来源：``src/src/cpp/runtime/native_stdlib.cpp:363``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-F514282FAB**

.. code-block:: text

   cannot read process arguments from /proc/self/cmdline

来源：``src/src/cpp/runtime/native_stdlib.cpp:377``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-F92E7A5016**

.. code-block:: text

   file object has no path storage

来源：``src/src/cpp/runtime/native_stdlib.cpp:637``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-97CEDB39AB**

.. code-block:: text

   cannot initialize file

来源：``src/src/cpp/runtime/native_stdlib.cpp:640``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-5505949396**

.. code-block:: text

   output failed

来源：``src/src/cpp/runtime/native_stdlib.cpp:705``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-D72E529AB8**

.. code-block:: text

   input failed

来源：``src/src/cpp/runtime/native_stdlib.cpp:716``（``require``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-6F5165B017**

.. code-block:: text

   INI file exceeds 1 MiB

来源：``src/src/cpp/runtime/native_system.cpp:232``（``throw Error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-EA096BA19D**

.. code-block:: text

   cannot open INI file

来源：``src/src/cpp/runtime/native_system.cpp:239``（``throw Error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-796F1D4E45**

.. code-block:: text

   cannot read INI file

来源：``src/src/cpp/runtime/native_system.cpp:245``（``throw Error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-05AC794210**

.. code-block:: text

   cannot create temporary INI file

来源：``src/src/cpp/runtime/native_system.cpp:305``（``throw Error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-617CABCC1B**

.. code-block:: text

   cannot write temporary INI file

来源：``src/src/cpp/runtime/native_system.cpp:336``（``throw Error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-1681199FBA**

.. code-block:: text

   cannot reserve temporary INI file

来源：``src/src/cpp/runtime/native_system.cpp:341``（``throw Error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-459BB67796**

.. code-block:: text

   cannot replace INI file:

来源：``src/src/cpp/runtime/native_system.cpp:352``（``throw Error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-6B5830C3B5**

.. code-block:: text

   cannot encode directory entry

来源：``src/src/cpp/runtime/native_system_abi.cpp:345``（``throw axiom::native_system::Error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-FDA2820F79**

.. code-block:: text

   cannot read environment variable

来源：``src/src/cpp/runtime/native_system_abi.cpp:360``（``throw axiom::native_system::Error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-EA069C1A8F**

.. code-block:: text

   path is empty

来源：``src/src/cpp/runtime/runtime.cpp:61``（``throw axiom::SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-6D2272F0CC**

.. code-block:: text

   file object required

来源：``src/src/cpp/vm/vm_native.cpp:177``（``throw SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-18E23EC3CC**

.. code-block:: text

   file is not initialized

来源：``src/src/cpp/vm/vm_native.cpp:179``（``throw SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-5E94F79A00**

.. code-block:: text

   cannot initialize file:

来源：``src/src/cpp/vm/vm_native.cpp:189``（``throw SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-A479C73BAC**

.. code-block:: text

   cannot read file

来源：``src/src/cpp/vm/vm_native.cpp:195``（``throw SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-B07F129277**

.. code-block:: text

   cannot write file

来源：``src/src/cpp/vm/vm_native.cpp:204``（``throw SourceError``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-911025C9CF**

.. code-block:: text

   cannot open assembly source

来源：``src/tool/axbin_as.cpp:140``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-AE9A1C2239**

.. code-block:: text

   output filename specified more than once

来源：``src/tool/axbin_dump.cpp:27``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-79FAC2C087**

.. code-block:: text

   output must not overwrite input

来源：``src/tool/axbin_dump.cpp:45``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-FFC40F6094**

.. code-block:: text

   cannot read source

来源：``src/tool/axiom_debug.cpp:573``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-B01D6C3F3A**

.. code-block:: text

   cannot open assembly input:

来源：``src/tool/fake_assembler.cpp:14``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-3047E2FA75**

.. code-block:: text

   cannot open object input:

来源：``src/tool/fake_linker.cpp:13``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-C1E1849497**

.. code-block:: text

   cannot create placeholder linked output:

来源：``src/tool/fake_linker.cpp:25``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-9E259F6FAE**

.. code-block:: text

   cannot finish placeholder linked output:

来源：``src/tool/fake_linker.cpp:32``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

**DX-840BE10A24**

.. code-block:: text

   unsupported placeholder output kind:

来源：``src/tool/fake_linker.cpp:97``（``throw std::runtime_error``）。

原因：路径、访问权限、输入格式或外部资源状态不能满足请求。

处理：检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。

导入与链接
--------------------------------------------

**DX-1CF09A2423**

.. code-block:: text

   cannot write symbol file:

来源：``src/apps/axiomc.cpp:261``（``throw axiom::SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-71101F6320**

.. code-block:: text

   cannot finish symbol file:

来源：``src/apps/axiomc.cpp:264``（``throw axiom::SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-7D1E546C45**

.. code-block:: text

   invalid dynamic import alias or library path

来源：``src/include/axiom/dynamic_import.hpp:37``（``throw std::invalid_argument``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-445E726F63**

.. code-block:: text

   invalid dynamic import dependency

来源：``src/include/axiom/dynamic_import.hpp:44``（``throw std::invalid_argument``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-2E8C487973**

.. code-block:: text

   dynamic imports support at most four scalar parameters

来源：``src/src/cpp/aot/aot_native.cpp:2400``（``fail``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-095090E30E**

.. code-block:: text

   invalid dynamic function signature

来源：``src/src/cpp/aot/aot_native.cpp:2570``（``fail``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-38D47F8B56**

.. code-block:: text

   unsupported native export symbol:

来源：``src/src/cpp/aot/aot_native.cpp:2613``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-6099214EDC**

.. code-block:: text

   native gc does not support calls into the native standard library

来源：``src/src/cpp/aot/aot_native.cpp:2808``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-8D0B11D3AC**

.. code-block:: text

   constant must be an Axiom int or bool literal

来源：``src/src/cpp/bytecode/assembler.cpp:191``（``fail``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-94630DFEFF**

.. code-block:: text

   file and local imports require compile_file

来源：``src/src/cpp/language/compile.cpp:23``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-C83DB8A94D**

.. code-block:: text

   external imports require compile_file

来源：``src/src/cpp/language/compile.cpp:31``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-5BD03E33B1**

.. code-block:: text

   missing compiled function dependency:

来源：``src/src/cpp/language/compiler.cpp:344``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-8A0CFD507E**

.. code-block:: text

   space symbol requires a name

来源：``src/src/cpp/language/function.cpp:13``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-2193D50B0C**

.. code-block:: text

   function symbol requires a name

来源：``src/src/cpp/language/function.cpp:24``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-823C0ABF64**

.. code-block:: text

   cannot generate symbol for  … :

来源：``src/src/cpp/language/function.cpp:48``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-736D75DF64**

.. code-block:: text

   dimport parameters must be int, float, bool, byte or str

来源：``src/src/cpp/language/function.cpp:72``（``error``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-C68E4472F4**

.. code-block:: text

   dimport supports at most four parameters

来源：``src/src/cpp/language/function.cpp:74``（``error``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-253AC24313**

.. code-block:: text

   invalid hex text in symbol file

来源：``src/src/cpp/language/library.cpp:134``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-B7F13CAC68**

.. code-block:: text

   cannot open symbol file:

来源：``src/src/cpp/language/library.cpp:204``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-BAE45D984E**

.. code-block:: text

   invalid symbol line in  … :

来源：``src/src/cpp/language/library.cpp:215``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-63FA467C0A**

.. code-block:: text

   invalid global symbol:

来源：``src/src/cpp/language/library.cpp:235``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-C8E7CB0088**

.. code-block:: text

   invalid member symbol name:

来源：``src/src/cpp/language/library.cpp:317``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-E57430ADF8**

.. code-block:: text

   member appears before its space symbol:

来源：``src/src/cpp/language/library.cpp:325``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-9023D822EB**

.. code-block:: text

   missing shorthand symbol:

来源：``src/src/cpp/language/library.cpp:354``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-C0AB24A099**

.. code-block:: text

   invalid method symbol name:

来源：``src/src/cpp/language/library.cpp:376``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-2DEF0C4D32**

.. code-block:: text

   invalid @withobj method symbol:

来源：``src/src/cpp/language/library.cpp:384``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-CEDC0F437F**

.. code-block:: text

   method appears before its space symbol:

来源：``src/src/cpp/language/library.cpp:403``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-06CD794A04**

.. code-block:: text

   circular import detected at:

来源：``src/src/cpp/language/library.cpp:541``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-4C9E3321E8**

.. code-block:: text

   imported library does not begin with export:

来源：``src/src/cpp/language/library.cpp:551``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-8C29954F1B**

.. code-block:: text

   inline/const library requires source body:

来源：``src/src/cpp/language/library.cpp:645``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-C62EF2FCD4**

.. code-block:: text

   library binary missing beside symbol file:

来源：``src/src/cpp/language/library.cpp:650``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-1C353D6207**

.. code-block:: text

   standard library not found:  … local library not found:  … library not found:

来源：``src/src/cpp/language/library.cpp:735``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-69CB3E5568**

.. code-block:: text

   library source must begin with export

来源：``src/src/cpp/language/library.cpp:995``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-CFA2AB61CB**

.. code-block:: text

   assembly export requires concrete non-void parameters

来源：``src/src/cpp/language/library.cpp:1051``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-3ACDD0E5EC**

.. code-block:: text

   LTO requires named function symbols

来源：``src/src/cpp/language/lto.cpp:44``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-69FAFA6834**

.. code-block:: text

   missing LTO library dependency:

来源：``src/src/cpp/language/lto.cpp:128``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-58ECA29EED**

.. code-block:: text

   LTO library requires named function symbols:

来源：``src/src/cpp/language/lto.cpp:132``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-C4DBCA8C23**

.. code-block:: text

   cyclic LTO external symbol resolution

来源：``src/src/cpp/language/lto.cpp:167``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-11C9D82A2D**

.. code-block:: text

   LTO library signature mismatch:

来源：``src/src/cpp/language/lto.cpp:183``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-5BA2C87422**

.. code-block:: text

   LTO native dependency name collision:

来源：``src/src/cpp/language/lto.cpp:290``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-E2ACEF30A8**

.. code-block:: text

   dimport library path exceeds compiler size limit

来源：``src/src/cpp/language/parser.cpp:292``（``error``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-96A28D4B02**

.. code-block:: text

   imports and export are only valid at file scope

来源：``src/src/cpp/language/parser.cpp:409``（``error``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-FFE8D0735B**

.. code-block:: text

   unsupported symbol type:

来源：``src/src/cpp/language/type.cpp:311``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-B2D79C3C4A**

.. code-block:: text

   using requires a namespace or C library:

来源：``src/src/cpp/language/using_namespaces.hpp:104``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-BC1B3AD705**

.. code-block:: text

   import() requires a non-empty library path without NUL bytes

来源：``src/src/cpp/runtime/native_stdlib.cpp:414``（``require``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-2815EB9D50**

.. code-block:: text

   import() alias must be an identifier

来源：``src/src/cpp/runtime/native_stdlib.cpp:443``（``require``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-FEB783A1C4**

.. code-block:: text

   dynamic library not found:

来源：``src/src/cpp/runtime/native_stdlib.cpp:483``（``require``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-1976B0A435**

.. code-block:: text

   cannot load dynamic library:

来源：``src/src/cpp/runtime/native_stdlib.cpp:491``（``require``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-5169566CFE**

.. code-block:: text

   dynamic shorthand symbol is not exported:

来源：``src/src/cpp/runtime/native_stdlib.cpp:589``（``require``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-234D963321**

.. code-block:: text

   invalid Axiom text match result

来源：``src/src/cpp/runtime/runtime_primitives.cpp:133``（``throw std::logic_error``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-069594E47A**

.. code-block:: text

   invalid Axiom text match sentinel

来源：``src/src/cpp/runtime/runtime_primitives.cpp:137``（``throw std::logic_error``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-75AD2FAB1C**

.. code-block:: text

   circular binary dependency:

来源：``src/src/cpp/vm/vm.cpp:94``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-8FD53DAAB4**

.. code-block:: text

   missing library dependency:

来源：``src/src/cpp/vm/vm.cpp:100``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-4AD8E93C6F**

.. code-block:: text

   unresolved external symbol:

来源：``src/src/cpp/vm/vm.cpp:277``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-C7A0C62AB9**

.. code-block:: text

   import() requires a non-empty library path without NUL bytes

来源：``src/src/cpp/vm/vm_library.cpp:151``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-930F1341FC**

.. code-block:: text

   import() alias must be an identifier

来源：``src/src/cpp/vm/vm_library.cpp:162``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-5E6FC24B4E**

.. code-block:: text

   dynamic library not found:

来源：``src/src/cpp/vm/vm_library.cpp:170``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-A37C1FE369**

.. code-block:: text

   cannot load dynamic library:

来源：``src/src/cpp/vm/vm_library.cpp:199``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-8FC3B5132A**

.. code-block:: text

   invalid dynamic function signature:

来源：``src/src/cpp/vm/vm_library.cpp:216``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-0D3BEE7B09**

.. code-block:: text

   dynamic library has no matching exported signature:

来源：``src/src/cpp/vm/vm_library.cpp:219``（``throw SourceError``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-2906A8B5BE**

.. code-block:: text

   only defined free functions can be exported

来源：``src/tool/axbin_as.cpp:162``（``throw std::runtime_error``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-F34FE5120C**

.. code-block:: text

   cannot write symbol file:

来源：``src/tool/axbin_as.cpp:184``（``throw std::runtime_error``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

**DX-1CB0F4E3F2**

.. code-block:: text

   cannot open debug symbols:

来源：``src/tool/axiom_debug.cpp:548``（``throw std::runtime_error``）。

原因：声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。

处理：核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。

集合容量
--------------------------------------------

**DX-A585D4BCFB**

.. code-block:: text

   byte list exceeds 65536 elements

来源：``src/include/axiom/binary_bytes.hpp:22``（``throw std::length_error``）。

原因：请求超过列表或字节列表的容量。

处理：将输入拆成允许大小的批次；字节列表上限按接口规定核对，不要把动态 str 的内存预算与 List 的元素上限混淆。

**DX-BEEBA3E85D**

.. code-block:: text

   byte list exceeds target text capacity

来源：``src/include/axiom/binary_bytes.hpp:91``（``throw std::length_error``）。

原因：请求超过列表或字节列表的容量。

处理：将输入拆成允许大小的批次；字节列表上限按接口规定核对，不要把动态 str 的内存预算与 List 的元素上限混淆。

**DX-9E9C469112**

.. code-block:: text

   crc32 List<byte> exceeds 65536 elements

来源：``src/include/axiom/crc32.hpp:32``（``throw std::length_error``）。

原因：请求超过列表或字节列表的容量。

处理：将输入拆成允许大小的批次；字节列表上限按接口规定核对，不要把动态 str 的内存预算与 List 的元素上限混淆。

**DX-0E5E206F97**

.. code-block:: text

   invalid native List size/capacity

来源：``src/src/cpp/runtime/native_stdlib.cpp:222``（``require``）。

原因：请求超过列表或字节列表的容量。

处理：将输入拆成允许大小的批次；字节列表上限按接口规定核对，不要把动态 str 的内存预算与 List 的元素上限混淆。

**DX-2528CB665C**

.. code-block:: text

   native List capacity exceeded

来源：``src/src/cpp/runtime/native_stdlib.cpp:232``（``require``）。

原因：请求超过列表或字节列表的容量。

处理：将输入拆成允许大小的批次；字节列表上限按接口规定核对，不要把动态 str 的内存预算与 List 的元素上限混淆。

**DX-13BE0211EE**

.. code-block:: text

   string.bytes exceeds List<byte> capacity of 65536

来源：``src/src/cpp/runtime/native_stdlib.cpp:1065``（``require``）。

原因：请求超过列表或字节列表的容量。

处理：将输入拆成允许大小的批次；字节列表上限按接口规定核对，不要把动态 str 的内存预算与 List 的元素上限混淆。

**DX-C12EAF1D9A**

.. code-block:: text

   byte list exceeds 65536 elements

来源：``src/src/cpp/vm/vm_native.cpp:121``（``throw SourceError``）。

原因：请求超过列表或字节列表的容量。

处理：将输入拆成允许大小的批次；字节列表上限按接口规定核对，不要把动态 str 的内存预算与 List 的元素上限混淆。

**DX-DD81CDE310**

.. code-block:: text

   string.bytes exceeds List<byte> capacity of 65536

来源：``src/src/cpp/vm/vm_native.cpp:149``（``throw SourceError``）。

原因：请求超过列表或字节列表的容量。

处理：将输入拆成允许大小的批次；字节列表上限按接口规定核对，不要把动态 str 的内存预算与 List 的元素上限混淆。

字节转换
--------------------------------------------

**DX-7020FBA407**

.. code-block:: text

   byte list values must be in 0..255

来源：``src/include/axiom/binary_bytes.hpp:25``（``throw std::invalid_argument``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-B51509F9B5**

.. code-block:: text

   byte value outside 0..255

来源：``src/include/axiom/bitwise.hpp:20``（``throw std::out_of_range``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-9425CCBA83**

.. code-block:: text

   crc32 requires byte values in 0..255

来源：``src/include/axiom/crc32.hpp:39``（``throw std::invalid_argument``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-660AF55019**

.. code-block:: text

   byte value outside 0..255

来源：``src/src/cpp/language/compile_time.hpp:536``（``throw SourceError``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-F48BA144D5**

.. code-block:: text

   byte literal is out of range:

来源：``src/src/cpp/language/type_checker.cpp:336``（``throw SourceError``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-5CAE8C4A72**

.. code-block:: text

   byte value outside 0..255

来源：``src/src/cpp/language/type_helpers.cpp:250``（``throw SourceError``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-F50822D6E3**

.. code-block:: text

   byte value out of range

来源：``src/src/cpp/runtime/native_stdlib.cpp:271``（``require``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-B370A5F306**

.. code-block:: text

   byte value outside 0..255

来源：``src/src/cpp/runtime/native_stdlib.cpp:1093``（``require``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-ED777F4440**

.. code-block:: text

   bytecode list element must be in 0..255

来源：``src/src/cpp/runtime/runtime.cpp:143``（``throw axiom::SourceError``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-909FC50F1C**

.. code-block:: text

   byte list values must be in 0..255

来源：``src/src/cpp/vm/vm_native.cpp:126``（``throw SourceError``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-D8EFC9558B**

.. code-block:: text

   crc32 requires List<byte> containing byte values

来源：``src/src/cpp/vm/vm_native.cpp:164``（``throw SourceError``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

**DX-76FE29C1A7**

.. code-block:: text

   byte value out of range

来源：``src/src/cpp/vm/vm_native.cpp:232``（``throw SourceError``）。

原因：输入不能表示为一个有效字节。

处理：先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。

二进制与布尔转换
--------------------------------------------

**DX-46B4A83494**

.. code-block:: text

   binary bool must be 0 or 1

来源：``src/include/axiom/binary_bytes.hpp:74``（``throw std::invalid_argument``）。

原因：二进制标量的标签、长度或布尔表示不符合接口约定。

处理：按声明类型编码和解码；二进制 bool 仅使用 0/1，文本 bool 使用 true/false，并保留正确的字节数。

**DX-DE6C02C687**

.. code-block:: text

   binary float argument required

来源：``src/src/cpp/runtime/native_stdlib.cpp:1083``（``require``）。

原因：二进制标量的标签、长度或布尔表示不符合接口约定。

处理：按声明类型编码和解码；二进制 bool 仅使用 0/1，文本 bool 使用 true/false，并保留正确的字节数。

**DX-10AC484248**

.. code-block:: text

   binary bool must be 0 or 1

来源：``src/src/cpp/runtime/native_stdlib.cpp:1087``（``require``）。

原因：二进制标量的标签、长度或布尔表示不符合接口约定。

处理：按声明类型编码和解码；二进制 bool 仅使用 0/1，文本 bool 使用 true/false，并保留正确的字节数。

位运算
--------------------------------------------

**DX-EF5CCA36F1**

.. code-block:: text

   unknown bitwise operation

来源：``src/include/axiom/bitwise.hpp:39``（``throw std::invalid_argument``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-C6FAA3F28E**

.. code-block:: text

   shift count cannot be negative

来源：``src/include/axiom/shifts.hpp:16``（``throw std::invalid_argument``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-A61BDED3A3**

.. code-block:: text

   native AOT: bitwise operands must be integers

来源：``src/src/cpp/aot/aot_native.cpp:610``（``throw SourceError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-256EE07E30**

.. code-block:: text

   shift count must be integer

来源：``src/src/cpp/aot/aot_native.cpp:994``（``fail``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-1791467808**

.. code-block:: text

   shift input type does not match encoded kind

来源：``src/src/cpp/aot/aot_native.cpp:996``（``fail``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-9C4F3E2905**

.. code-block:: text

   ! operand must be integer

来源：``src/src/cpp/aot/aot_native.cpp:1024``（``fail``）。

原因：位取反输入不是已初始化的整数或 byte。

处理：逻辑取反使用 not；! 用于整数/字节位模式，先完成初始化并核对实际类型。

**DX-A523F27517**

.. code-block:: text

   shift instructions require AXBIN 1.7

来源：``src/src/cpp/bytecode/bytecode.cpp:157``（``throw FormatError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-0D15E38B48**

.. code-block:: text

   invalid shift kind

来源：``src/src/cpp/bytecode/bytecode.cpp:159``（``throw FormatError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-CA4E6DC2EE**

.. code-block:: text

   shift slot must be in 0..15

来源：``src/src/cpp/bytecode/bytecode.cpp:161``（``throw FormatError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-2E777F97A6**

.. code-block:: text

   bitwise not requires AXBIN 1.6

来源：``src/src/cpp/bytecode/bytecode.cpp:165``（``throw FormatError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-E31CBE3DD0**

.. code-block:: text

   invalid BITNOT width flag

来源：``src/src/cpp/bytecode/bytecode.cpp:167``（``throw FormatError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-99564D7922**

.. code-block:: text

   local bitwise slot must be in 0..15

来源：``src/src/cpp/bytecode/bytecode.cpp:169``（``throw FormatError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-9D8B9076BF**

.. code-block:: text

   bitwise instructions require AXBIN 1.5

来源：``src/src/cpp/bytecode/bytecode.cpp:172``（``throw FormatError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-FEEFA891FB**

.. code-block:: text

   shift count must be int or byte

来源：``src/src/cpp/language/compile_time.hpp:259``（``throw SourceError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-E53D0D37DB**

.. code-block:: text

   ! operand must be int or byte

来源：``src/src/cpp/language/compile_time.hpp:489``（``throw SourceError``）。

原因：位取反输入不是已初始化的整数或 byte。

处理：逻辑取反使用 not；! 用于整数/字节位模式，先完成初始化并核对实际类型。

**DX-88E8FC9A70**

.. code-block:: text

   ! operand must be int or byte or have a matching overload

来源：``src/src/cpp/language/type_checker.cpp:2339``（``binary_error``）。

原因：位取反输入不是已初始化的整数或 byte。

处理：逻辑取反使用 not；! 用于整数/字节位模式，先完成初始化并核对实际类型。

**DX-5E3B93385C**

.. code-block:: text

   shift count must be int or byte

来源：``src/src/cpp/language/type_checker.cpp:2502``（``binary_error``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-ABC5AEDD5F**

.. code-block:: text

   shift operand must be int, byte, float, bool or str

来源：``src/src/cpp/language/type_checker.cpp:2505``（``binary_error``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-E119B5DA21**

.. code-block:: text

   shift count cannot be negative

来源：``src/src/cpp/language/type_checker.cpp:2516``（``binary_error``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-2EE1E41472**

.. code-block:: text

   shift count cannot be negative

来源：``src/src/cpp/language/type_helpers.cpp:240``（``throw SourceError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-1545415584**

.. code-block:: text

   invalid shift operand kind

来源：``src/src/cpp/language/type_helpers.cpp:262``（``throw SourceError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-460B2E05B1**

.. code-block:: text

   shift count must be an initialized integer

来源：``src/src/cpp/language/type_helpers.cpp:268``（``throw SourceError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-7904FE0A14**

.. code-block:: text

   bitwise operands must be integers

来源：``src/src/cpp/vm/vm_execute.cpp:646``（``throw SourceError``）。

原因：操作数类别、位宽标记或移位计数不符合指令约定。

处理：核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。

**DX-F6F3CE2523**

.. code-block:: text

   ! operand must be an initialized integer

来源：``src/src/cpp/vm/vm_execute.cpp:795``（``throw SourceError``）。

原因：位取反输入不是已初始化的整数或 byte。

处理：逻辑取反使用 not；! 用于整数/字节位模式，先完成初始化并核对实际类型。

数值范围
--------------------------------------------

**DX-0C1DB8D2D3**

.. code-block:: text

   os.radom bound must be in 1..4294967295

来源：``src/include/axiom/os_radom.hpp:21``（``throw std::invalid_argument``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

**DX-B179FE65B3**

.. code-block:: text

   os.sleep milliseconds must be in 0..4294967296

来源：``src/include/axiom/os_sleep.hpp:17``（``throw std::invalid_argument``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

**DX-4700AC894B**

.. code-block:: text

   int value out of range

来源：``src/src/cpp/language/compile_time.hpp:269``（``throw SourceError``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

**DX-000FF6DCE1**

.. code-block:: text

   const float is not finite

来源：``src/src/cpp/language/compile_time.hpp:280``（``throw SourceError``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

**DX-F7DBB0B9FF**

.. code-block:: text

   int literal out of range:

来源：``src/src/cpp/language/lexer.cpp:274``（``throw SourceError``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

**DX-102FC96A21**

.. code-block:: text

   int literal out of range:

来源：``src/src/cpp/language/type_helpers.cpp:109``（``throw SourceError``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

**DX-FB09411091**

.. code-block:: text

   unsigned int operand is out of range

来源：``src/src/cpp/language/type_helpers.cpp:170``（``throw SourceError``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

**DX-D4C5B95C8A**

.. code-block:: text

   unsigned int result is out of range

来源：``src/src/cpp/language/type_helpers.cpp:215``（``throw SourceError``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

**DX-5474CADB36**

.. code-block:: text

   int value out of range

来源：``src/src/cpp/language/type_helpers.cpp:220``（``throw SourceError``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

**DX-0792B4E7CF**

.. code-block:: text

   int value out of range

来源：``src/src/cpp/runtime/native_stdlib.cpp:724``（``require``）。

原因：数值、计数或计算结果超出该接口允许的范围。

处理：按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。

工具链路径
--------------------------------------------

**DX-82265FF92E**

.. code-block:: text

   argument contains a null byte

来源：``src/src/cpp/aot/aot.cpp:51``（``throw SourceError``）。

原因：传给子进程的路径或参数含协议禁止的 NUL 或引号。

处理：使用真实工具路径和不含这些字符的参数；不要通过拼接 shell 转义来掩盖参数验证。

**DX-4C551312ED**

.. code-block:: text

   argument contains a quote

来源：``src/src/cpp/aot/aot.cpp:55``（``throw SourceError``）。

原因：传给子进程的路径或参数含协议禁止的 NUL 或引号。

处理：使用真实工具路径和不含这些字符的参数；不要通过拼接 shell 转义来掩盖参数验证。

工具链
--------------------------------------------

**DX-F0163DD145**

.. code-block:: text

   does not exist:

来源：``src/src/cpp/aot/aot.cpp:76``（``throw SourceError``）。

原因：外部阶段未完成，或执行所需的文件/系统装载器不存在。

处理：检查前一阶段的完整输出、工具路径和目标架构；占位 object 只能验证流程，不能作为真实程序运行。

**DX-69840B7309**

.. code-block:: text

   could not start (Windows status 0xC000007B); use the x64 tool and keep  … its required DLLs, including mspdbcore.dll, beside a copied MSVC linker

来源：``src/src/cpp/aot/aot.cpp:146``（``throw SourceError``）。

原因：汇编器、链接器、架构或原生依赖不符合本阶段的调用协议。

处理：使用同一架构的真实工具链；核对工具路径、MSVC/GAS 参数和 AxiomStd 部署；占位工具只用于流程验证。

**DX-2C099DD1E7**

.. code-block:: text

   failed with exit code

来源：``src/src/cpp/aot/aot.cpp:152``（``throw SourceError``）。

原因：外部阶段未完成，或执行所需的文件/系统装载器不存在。

处理：检查前一阶段的完整输出、工具路径和目标架构；占位 object 只能验证流程，不能作为真实程序运行。

**DX-CD4BD10C4D**

.. code-block:: text

   AOT assembly input does not exist:

来源：``src/src/cpp/aot/aot.cpp:358``（``throw SourceError``）。

原因：外部阶段未完成，或执行所需的文件/系统装载器不存在。

处理：检查前一阶段的完整输出、工具路径和目标架构；占位 object 只能验证流程，不能作为真实程序运行。

**DX-0B72A3F428**

.. code-block:: text

   cannot find the x86-64 system ELF interpreter for native libraries

来源：``src/src/cpp/aot/aot.cpp:482``（``throw SourceError``）。

原因：外部阶段未完成，或执行所需的文件/系统装载器不存在。

处理：检查前一阶段的完整输出、工具路径和目标架构；占位 object 只能验证流程，不能作为真实程序运行。

**DX-5225E8EF3D**

.. code-block:: text

   cannot create placeholder object:

来源：``src/tool/fake_assembler.cpp:35``（``throw std::runtime_error``）。

原因：外部阶段未完成，或执行所需的文件/系统装载器不存在。

处理：检查前一阶段的完整输出、工具路径和目标架构；占位 object 只能验证流程，不能作为真实程序运行。

**DX-18B76D38C0**

.. code-block:: text

   cannot finish placeholder object:

来源：``src/tool/fake_assembler.cpp:43``（``throw std::runtime_error``）。

原因：外部阶段未完成，或执行所需的文件/系统装载器不存在。

处理：检查前一阶段的完整输出、工具路径和目标架构；占位 object 只能验证流程，不能作为真实程序运行。

**DX-A377C1A766**

.. code-block:: text

   input was not produced by the placeholder assembler

来源：``src/tool/fake_linker.cpp:101``（``throw std::runtime_error``）。

原因：汇编器、链接器、架构或原生依赖不符合本阶段的调用协议。

处理：使用同一架构的真实工具链；核对工具路径、MSVC/GAS 参数和 AxiomStd 部署；占位工具只用于流程验证。

资源与预算
--------------------------------------------

**DX-075EC303AB**

.. code-block:: text

   cannot choose C++ assembly literal delimiter

来源：``src/src/cpp/aot/aot_cpp.cpp:98``（``throw SourceError``）。

原因：请求超过内存、容量、递归深度或执行预算。

处理：减少单次数据规模或递归，分批处理；检查死循环与意外增长，保留安全上限。

**DX-855D92CF01**

.. code-block:: text

   object member count exceeds native arena capacity

来源：``src/src/cpp/aot/aot_native.cpp:886``（``fail``）。

原因：请求超过内存、容量、递归深度或执行预算。

处理：减少单次数据规模或递归，分批处理；检查死循环与意外增长，保留安全上限。

**DX-413A0ED539**

.. code-block:: text

   native static slot limit exceeded

来源：``src/src/cpp/aot/aot_native.cpp:2659``（``fail``）。

原因：请求超过内存、容量、递归深度或执行预算。

处理：减少单次数据规模或递归，分批处理；检查死循环与意外增长，保留安全上限。

**DX-7A0F2B63A3**

.. code-block:: text

   is too large

来源：``src/src/cpp/bytecode/bytecode.cpp:111``（``throw FormatError``）。

原因：请求超过内存、容量、递归深度或执行预算。

处理：减少单次数据规模或递归，分批处理；检查死循环与意外增长，保留安全上限。

**DX-F7F638281B**

.. code-block:: text

   recursive inline expansion or expansion limit exceeded:

来源：``src/src/cpp/language/compiler.cpp:482``（``throw SourceError``）。

原因：请求超过内存、容量、递归深度或执行预算。

处理：减少单次数据规模或递归，分批处理；检查死循环与意外增长，保留安全上限。

**DX-07D3C1DBA5**

.. code-block:: text

   native allocation is too large

来源：``src/src/cpp/runtime/native_stdlib.cpp:126``（``require``）。

原因：请求超过内存、容量、递归深度或执行预算。

处理：减少单次数据规模或递归，分批处理；检查死循环与意外增长，保留安全上限。

**DX-B1ADA69A72**

.. code-block:: text

   native entity allocation limit exceeded

来源：``src/src/cpp/runtime/native_stdlib.cpp:128``（``require``）。

原因：请求超过内存、容量、递归深度或执行预算。

处理：减少单次数据规模或递归，分批处理；检查死循环与意外增长，保留安全上限。

**DX-F0802D2B35**

.. code-block:: text

   native string is too large

来源：``src/src/cpp/runtime/native_stdlib.cpp:202``（``require``）。

原因：请求超过内存、容量、递归深度或执行预算。

处理：减少单次数据规模或递归，分批处理；检查死循环与意外增长，保留安全上限。

下标与边界
--------------------------------------------

**DX-94F274DF7D**

.. code-block:: text

   invalid AOT library dependency index:

来源：``src/src/cpp/aot/aot_link.cpp:78``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-9259BD49B9**

.. code-block:: text

   native indexing requires int

来源：``src/src/cpp/aot/aot_native.cpp:831``（``fail``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-C65DE7411E**

.. code-block:: text

   native indexing requires List/array or string

来源：``src/src/cpp/aot/aot_native.cpp:840``（``fail``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-17304E8601**

.. code-block:: text

   native indexed assignment type mismatch

来源：``src/src/cpp/aot/aot_native.cpp:853``（``fail``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-AEA537FF77**

.. code-block:: text

   section is outside file bounds

来源：``src/src/cpp/bytecode/bytecode.cpp:56``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-4853767661**

.. code-block:: text

   entry function index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:144``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-EFB8292756**

.. code-block:: text

   constant index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:210``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-BF23A00F81**

.. code-block:: text

   function index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:213``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-BD6A2B2B77**

.. code-block:: text

   object type string index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:222``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-4D16054B6C**

.. code-block:: text

   array element type string index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:225``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-4A903DE967**

.. code-block:: text

   object ancestry string index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:229``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-7B5CEB54E6**

.. code-block:: text

   catch type string index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:233``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-415144B76A**

.. code-block:: text

   container type string index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:248``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-720272CF54**

.. code-block:: text

   dependency string index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:530``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-76E8A8578A**

.. code-block:: text

   constant string index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:554``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-2296D00764**

.. code-block:: text

   function string index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:573``（``throw FormatError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-84B29B1CE8**

.. code-block:: text

   const slice bounds are out of range

来源：``src/src/cpp/language/compile_time.hpp:603``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-4D51033C64**

.. code-block:: text

   const index body is unavailable

来源：``src/src/cpp/language/compile_time.hpp:613``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-2A4F730624**

.. code-block:: text

   const array index is out of bounds

来源：``src/src/cpp/language/compile_time.hpp:619``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-AD58C2F1E1**

.. code-block:: text

   List.delete index must be int

来源：``src/src/cpp/language/type_checker.cpp:1839``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-5D6D2BFC2C**

.. code-block:: text

   slice bounds must be int

来源：``src/src/cpp/language/type_checker.cpp:1952``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-08FADDA778**

.. code-block:: text

   index must be int

来源：``src/src/cpp/language/type_checker.cpp:2034``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-06E0E7C98D**

.. code-block:: text

   index update requires an array or List

来源：``src/src/cpp/language/type_checker.cpp:2727``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-7BBC0CEE53**

.. code-block:: text

   index assignment requires an array

来源：``src/src/cpp/language/type_checker.cpp:2960``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-9B80AAB327**

.. code-block:: text

   array index must be int

来源：``src/src/cpp/language/type_checker.cpp:2967``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-628C49A11E**

.. code-block:: text

   string index out of bounds

来源：``src/src/cpp/runtime/native_stdlib.cpp:616``（``require``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-CB88297E46**

.. code-block:: text

   str index out of bounds

来源：``src/src/cpp/runtime/native_stdlib.cpp:1447``（``require``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-D86EFA3281**

.. code-block:: text

   array index must be a non-negative int

来源：``src/src/cpp/vm/vm_execute.cpp:159``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-26D3153CA8**

.. code-block:: text

   string index out of bounds

来源：``src/src/cpp/vm/vm_execute.cpp:342``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-186EC09968**

.. code-block:: text

   array index out of bounds

来源：``src/src/cpp/vm/vm_execute.cpp:351``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-5FBD6F578A**

.. code-block:: text

   List.delete index out of bounds

来源：``src/src/cpp/vm/vm_execute.cpp:407``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

**DX-3764DBEE8C**

.. code-block:: text

   object member index out of bounds

来源：``src/src/cpp/vm/vm_execute.cpp:461``（``throw SourceError``）。

原因：下标、槽索引或目标位置不在当前对象/表的有效范围内。

处理：采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。

重载与泛型
--------------------------------------------

**DX-023869E46E**

.. code-block:: text

   unresolved … ambiguous …  AOT library symbol:

来源：``src/src/cpp/aot/aot_link.cpp:197``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-86ADB9AFC8**

.. code-block:: text

   unsupported or ambiguous native type signature

来源：``src/src/cpp/aot/aot_native.cpp:455``（``fail``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-19DAA0ECB7**

.. code-block:: text

   ambiguous compiled function scope:

来源：``src/src/cpp/language/compiler.cpp:334``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-86A06C33DF**

.. code-block:: text

   cannot clone generic expression

来源：``src/src/cpp/language/generic.cpp:211``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-F452996087**

.. code-block:: text

   cannot clone generic statement

来源：``src/src/cpp/language/generic.cpp:332``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-2DFDE7FED3**

.. code-block:: text

   generic specialization has no primary binding

来源：``src/src/cpp/language/generic.cpp:376``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-EFD37E10C9**

.. code-block:: text

   unresolved or ambiguous LTO library symbol:

来源：``src/src/cpp/language/lto.cpp:209``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-1FEE4D602E**

.. code-block:: text

   auto constraint must be a concrete non-void type

来源：``src/src/cpp/language/parser.cpp:189``（``error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-DF7D2C5760**

.. code-block:: text

   auto constraint list cannot be empty

来源：``src/src/cpp/language/parser.cpp:195``（``error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-DFEF6759E1**

.. code-block:: text

   operator overload requires exactly one self parameter and one value parameter:  … .

来源：``src/src/cpp/language/type_checker.cpp:266``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-30D46CF3D8**

.. code-block:: text

   auto member requires an initializer:  … .

来源：``src/src/cpp/language/type_checker.cpp:451``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-F9A82A5CD2**

.. code-block:: text

   auto member type is outside its allowed set:

来源：``src/src/cpp/language/type_checker.cpp:466``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-3CBF29222F**

.. code-block:: text

   auto global type is outside its allowed set:

来源：``src/src/cpp/language/type_checker.cpp:513``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-F4489C4A9E**

.. code-block:: text

   free operator overload requires exactly two typed value parameters:

来源：``src/src/cpp/language/type_checker.cpp:557``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-4501EDDA7C**

.. code-block:: text

   operator marker and self parameter are only valid for operator overloads:

来源：``src/src/cpp/language/type_checker.cpp:571``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-081C373DCD**

.. code-block:: text

   duplicate function overload:

来源：``src/src/cpp/language/type_checker.cpp:607``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-6B0E9B44F6**

.. code-block:: text

   main must have exactly one zero-parameter overload

来源：``src/src/cpp/language/type_checker.cpp:618``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-E6A933BAE1**

.. code-block:: text

   ambiguous variable reference:

来源：``src/src/cpp/language/type_checker.cpp:851``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-920C5790BE**

.. code-block:: text

   ambiguous generic null operator for type:

来源：``src/src/cpp/language/type_checker.cpp:902``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-7D2100B1C4**

.. code-block:: text

   ambiguous null operator for type:

来源：``src/src/cpp/language/type_checker.cpp:909``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-300E681849**

.. code-block:: text

   ambiguous function reference:

来源：``src/src/cpp/language/type_checker.cpp:1486``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-2CB149D935**

.. code-block:: text

   ambiguous generic init overload:

来源：``src/src/cpp/language/type_checker.cpp:1524``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-F06ECE0FB3**

.. code-block:: text

   ambiguous init overload:

来源：``src/src/cpp/language/type_checker.cpp:1530``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-5E560FBB72**

.. code-block:: text

   ambiguous generic function reference:

来源：``src/src/cpp/language/type_checker.cpp:1582``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-49C9B9195A**

.. code-block:: text

   ambiguous generic method call:

来源：``src/src/cpp/language/type_checker.cpp:1646``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-2807FF437F**

.. code-block:: text

   ambiguous method call:

来源：``src/src/cpp/language/type_checker.cpp:1652``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-ED334A352E**

.. code-block:: text

   ambiguous generic method call:  … .

来源：``src/src/cpp/language/type_checker.cpp:1873``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-A1AED9C30D**

.. code-block:: text

   ambiguous method call:  … .

来源：``src/src/cpp/language/type_checker.cpp:1880``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-8120E5AC8A**

.. code-block:: text

   ambiguous index operator overload

来源：``src/src/cpp/language/type_checker.cpp:1993``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-799158B892**

.. code-block:: text

   indexing requires an array, List, string, or matching [] overload

来源：``src/src/cpp/language/type_checker.cpp:2031``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-47DB6C50A1**

.. code-block:: text

   ambiguous  …  operator overload

来源：``src/src/cpp/language/type_checker.cpp:2306``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-11A8E7A2BF**

.. code-block:: text

   sign operand must be int, float or byte or have a matching overload

来源：``src/src/cpp/language/type_checker.cpp:2333``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-B48A3CEAC6**

.. code-block:: text

   not operand must be bool or have a matching overload

来源：``src/src/cpp/language/type_checker.cpp:2344``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-3027A1EDFD**

.. code-block:: text

   ambiguous operator overload

来源：``src/src/cpp/language/type_checker.cpp:2381``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-9EFADE2884**

.. code-block:: text

   ambiguous operator overload between a member and a free function

来源：``src/src/cpp/language/type_checker.cpp:2435``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-832AF07868**

.. code-block:: text

   ambiguous generic operator overload

来源：``src/src/cpp/language/type_checker.cpp:2444``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-5805B2E3C1**

.. code-block:: text

   ambiguous generic operator overload between a member and a free function

来源：``src/src/cpp/language/type_checker.cpp:2446``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-2A2DE26428**

.. code-block:: text

   no matching operator overload for ->:  …  and

来源：``src/src/cpp/language/type_checker.cpp:2477``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-6359AA1796**

.. code-block:: text

   logical operands must be bool or have a matching overload

来源：``src/src/cpp/language/type_checker.cpp:2496``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-E1BB622FE8**

.. code-block:: text

   bitwise operands must be int or byte, or have a matching overload

来源：``src/src/cpp/language/type_checker.cpp:2555``（``binary_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-1E77F1BF9E**

.. code-block:: text

   auto variable requires an initializer:

来源：``src/src/cpp/language/type_checker.cpp:2839``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-9FCE13D08A**

.. code-block:: text

   auto variable type is outside its allowed set:

来源：``src/src/cpp/language/type_checker.cpp:2847``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-2F20B14DDA**

.. code-block:: text

   ambiguous external symbol:

来源：``src/src/cpp/vm/vm.cpp:285``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-061C9255EC**

.. code-block:: text

   ambiguous dynamic library signature:

来源：``src/src/cpp/vm/vm_library.cpp:228``（``throw SourceError``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

**DX-736A0928EE**

.. code-block:: text

   unknown, ambiguous or duplicate function body:

来源：``src/tool/axbin_as.cpp:81``（``throw std::runtime_error``）。

原因：当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。

处理：对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。

指令与代码块
--------------------------------------------

**DX-30ADE5C677**

.. code-block:: text

   native AOT: function  …  ( … ), instruction  … :

来源：``src/src/cpp/aot/aot_native.cpp:297``（``throw SourceError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-E343DB2F01**

.. code-block:: text

   control flow escapes function

来源：``src/src/cpp/aot/aot_native.cpp:661``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-EF48926B48**

.. code-block:: text

   branch requires bool

来源：``src/src/cpp/aot/aot_native.cpp:955``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-74440E0905**

.. code-block:: text

   branch requires initialized bool slot

来源：``src/src/cpp/aot/aot_native.cpp:963``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-80973787AE**

.. code-block:: text

   unsupported opcode  … ; native AOT never falls back to VM execution

来源：``src/src/cpp/aot/aot_native.cpp:1047``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-B47ED498CE**

.. code-block:: text

   invalid or excessive native local slot count

来源：``src/src/cpp/aot/aot_native.cpp:2634``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-7762DE08EA**

.. code-block:: text

   local slot is outside function frame

来源：``src/src/cpp/aot/aot_native.cpp:2642``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-8BD7702269**

.. code-block:: text

   assembly block exceeds 65535 instructions

来源：``src/src/cpp/bytecode/assembler.cpp:156``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-51CEEC7B3C**

.. code-block:: text

   unsupported instruction:

来源：``src/src/cpp/bytecode/assembler.cpp:167``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-F9E3F3341B**

.. code-block:: text

   undefined label:

来源：``src/src/cpp/bytecode/assembler.cpp:180``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-FD5E08CF9E**

.. code-block:: text

   incompatible stack at label

来源：``src/src/cpp/bytecode/assembler.cpp:243``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-441017C3B5**

.. code-block:: text

   unsupported AXBIN instruction-set version

来源：``src/src/cpp/bytecode/bytecode.cpp:121``（``throw FormatError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-83B53312C3**

.. code-block:: text

   unknown opcode

来源：``src/src/cpp/bytecode/bytecode.cpp:206``（``throw FormatError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-A2906799C6**

.. code-block:: text

   branch target is outside code

来源：``src/src/cpp/bytecode/bytecode.cpp:253``（``throw FormatError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-57887D90E5**

.. code-block:: text

   LIFJUMP operand is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:256``（``throw FormatError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-B26E843E92**

.. code-block:: text

   bytecode verification: function  …  ( … ), instruction  … :

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:81``（``throw FormatError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-ABBDE9C0E9**

.. code-block:: text

   parameter count exceeds local slots

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:143``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-92E9BA4658**

.. code-block:: text

   local slot is outside function

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:158``（``fail``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-1C4EC9F19C**

.. code-block:: text

   LTO jump crosses a function boundary:

来源：``src/src/cpp/language/lto.cpp:325``（``throw SourceError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-EA1F4341FB**

.. code-block:: text

   unterminated block

来源：``src/src/cpp/language/parser.cpp:558``（``error``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-6A981776E3**

.. code-block:: text

   expected closing brace for asm block

来源：``src/src/cpp/language/parser.cpp:640``（``throw SourceError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-E6F2E26264**

.. code-block:: text

   in function  … ,  … unary … binary …  instruction ' … ':

来源：``src/src/cpp/language/type_checker.cpp:2232``（``throw SourceError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-7D3CED28BE**

.. code-block:: text

   unsupported local opcode

来源：``src/src/cpp/vm/vm_execute.cpp:758``（``throw SourceError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

**DX-52353F5160**

.. code-block:: text

   unsupported opcode

来源：``src/src/cpp/vm/vm_execute.cpp:928``（``throw SourceError``）。

原因：指令名、操作数、代码块目标或局部槽布局不满足校验规则。

处理：使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。

操作符
--------------------------------------------

**DX-90EC7A7765**

.. code-block:: text

   invalid class method owner/self parameter

来源：``src/src/cpp/aot/aot_native.cpp:347``（``fail``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-FF09788ACD**

.. code-block:: text

   const  …  operator body is unavailable

来源：``src/src/cpp/language/compile_time.hpp:493``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-26C1C13EA4**

.. code-block:: text

   const operator body is unavailable

来源：``src/src/cpp/language/compile_time.hpp:506``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-AEF6DBF584**

.. code-block:: text

   dimport requires concrete, non-operator function signatures

来源：``src/src/cpp/language/function.cpp:63``（``error``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-A88C3C6E36**

.. code-block:: text

   conversion operator requires a target type in its name

来源：``src/src/cpp/language/function.cpp:139``（``error``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-3E42954F77**

.. code-block:: text

   expected function name or operator

来源：``src/src/cpp/language/function.cpp:146``（``error``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-47057BAAC0**

.. code-block:: text

   operator may contain only one self parameter

来源：``src/src/cpp/language/function.cpp:202``（``error``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-80D3D2A9F0**

.. code-block:: text

   conversion operator requires a concrete value result type

来源：``src/src/cpp/language/type_checker.cpp:26``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-AF938E688F**

.. code-block:: text

   conversion operator requires a value result

来源：``src/src/cpp/language/type_checker.cpp:46``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-0FD704E265**

.. code-block:: text

   operator return type must include the operator marker:  … .

来源：``src/src/cpp/language/type_checker.cpp:236``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-215F131E1E**

.. code-block:: text

   operator method requires only self

来源：``src/src/cpp/language/type_checker.cpp:241``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-7216691C65**

.. code-block:: text

   operator must be an instance method:  … .

来源：``src/src/cpp/language/type_checker.cpp:244``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-1364308DAC**

.. code-block:: text

   null operator method requires operator, no parameters and a value result; self is forbidden

来源：``src/src/cpp/language/type_checker.cpp:254``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-A8019A346E**

.. code-block:: text

   index operator requires self as its first parameter:  … .[]

来源：``src/src/cpp/language/type_checker.cpp:271``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-E1E1DA2600**

.. code-block:: text

   assignment operator requires self first and void result

来源：``src/src/cpp/language/type_checker.cpp:276``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-185E6C072B**

.. code-block:: text

   operator marker and self parameter are only valid for operator methods:

来源：``src/src/cpp/language/type_checker.cpp:284``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-C911043338**

.. code-block:: text

   assignment operator must be a class instance method

来源：``src/src/cpp/language/type_checker.cpp:535``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-FE70734BA6**

.. code-block:: text

   null return type must include the operator marker

来源：``src/src/cpp/language/type_checker.cpp:542``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-AC3CE321EF**

.. code-block:: text

   null operator must be a zero-parameter function with a value result

来源：``src/src/cpp/language/type_checker.cpp:546``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-8C299DFCD9**

.. code-block:: text

   operator return type must include the operator marker:

来源：``src/src/cpp/language/type_checker.cpp:553``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-7BBC81E6E6**

.. code-block:: text

   free  …  operator requires exactly one typed parameter

来源：``src/src/cpp/language/type_checker.cpp:567``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

**DX-F6CE5BD95B**

.. code-block:: text

   no null operator for type:

来源：``src/src/cpp/language/type_checker.cpp:926``（``throw SourceError``）。

原因：操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。

处理：检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。

栈与控制流
--------------------------------------------

**DX-4314CA4754**

.. code-block:: text

   incompatible operand slots at control-flow merge

来源：``src/src/cpp/aot/aot_native.cpp:670``（``fail``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-7E7573A5B1**

.. code-block:: text

   incompatible protection stack types at control-flow merge

来源：``src/src/cpp/aot/aot_native.cpp:673``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-2BFA25C76D**

.. code-block:: text

   operand stack underflow

来源：``src/src/cpp/aot/aot_native.cpp:709``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-59E067277F**

.. code-block:: text

   native stack frame exceeds 4096 bytes

来源：``src/src/cpp/aot/aot_native.cpp:1495``（``fail``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-C14AC43B62**

.. code-block:: text

   incompatible protection stack at label

来源：``src/src/cpp/bytecode/assembler.cpp:246``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-0E48A12888**

.. code-block:: text

   inline asm must leave an empty stack

来源：``src/src/cpp/bytecode/assembler.cpp:266``（``fail``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-7D6FC77893**

.. code-block:: text

   inline asm must leave an empty protection stack

来源：``src/src/cpp/bytecode/assembler.cpp:268``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-3957B6D171**

.. code-block:: text

   stack underflow

来源：``src/src/cpp/bytecode/assembler.cpp:278``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-115114DEBA**

.. code-block:: text

   protection stack exceeds 256 values

来源：``src/src/cpp/bytecode/assembler.cpp:289``（``fail``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-EA43665464**

.. code-block:: text

   protection stack underflow

来源：``src/src/cpp/bytecode/assembler.cpp:293``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-B837DEECD1**

.. code-block:: text

   RET requires an empty protection stack

来源：``src/src/cpp/bytecode/assembler.cpp:310``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-D52E222CCD**

.. code-block:: text

   assembly stack exceeds 64 values

来源：``src/src/cpp/bytecode/assembler.cpp:337``（``fail``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-041BCBC530**

.. code-block:: text

   protection stack instructions require AXBIN 1.8

来源：``src/src/cpp/bytecode/bytecode.cpp:151``（``throw FormatError``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-16095F1B6F**

.. code-block:: text

   invalid protection stack instruction fields

来源：``src/src/cpp/bytecode/bytecode.cpp:153``（``throw FormatError``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-B84DA84AE4**

.. code-block:: text

   control-flow target is outside code

来源：``src/src/cpp/bytecode/bytecode.cpp:251``（``throw FormatError``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-93BD31FE15**

.. code-block:: text

   local operation slot is outside the 16-slot window

来源：``src/src/cpp/bytecode/bytecode.cpp:259``（``throw FormatError``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-7C655691C5**

.. code-block:: text

   LNEG slot is outside the 16-slot window

来源：``src/src/cpp/bytecode/bytecode.cpp:261``（``throw FormatError``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-41AF01DFC6**

.. code-block:: text

   control-flow target is outside function

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:152``（``fail``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-ACD94D1EA1**

.. code-block:: text

   inconsistent stack depth at control-flow merge

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:209``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-CBFDCAC307**

.. code-block:: text

   inconsistent protection stack depth at control-flow merge

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:213``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-8340121B67**

.. code-block:: text

   operand stack underflow

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:243``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-7700E01B6D**

.. code-block:: text

   protection stack exceeds 256 values

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:251``（``fail``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-5C5B4C71ED**

.. code-block:: text

   protection stack underflow

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:257``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-C89CA57875**

.. code-block:: text

   RET requires an empty protection stack

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:369``（``fail``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-A5CDBA989B**

.. code-block:: text

   overlapping function code ranges

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:629``（``fail``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-E2B47A70BC**

.. code-block:: text

   stack underflow

来源：``src/src/cpp/vm/vm_execute.cpp:132``（``throw SourceError``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

**DX-A839DE79AE**

.. code-block:: text

   protection stack exceeds 256 values

来源：``src/src/cpp/vm/vm_execute.cpp:288``（``throw SourceError``）。

原因：指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。

处理：逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。

**DX-429064AB72**

.. code-block:: text

   protection stack underflow

来源：``src/src/cpp/vm/vm_execute.cpp:293``（``throw SourceError``）。

原因：操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。

处理：对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。

变量与生命周期
--------------------------------------------

**DX-F27A069DA5**

.. code-block:: text

   protection push reads an uninitialized local

来源：``src/src/cpp/aot/aot_native.cpp:719``（``fail``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-39ADA1F47E**

.. code-block:: text

   native AOT: use of uninitialized or void operand

来源：``src/src/cpp/aot/aot_native.cpp:1235``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-37AD57F302**

.. code-block:: text

   use of uninitialized local variable

来源：``src/src/cpp/aot/aot_native.cpp:1752``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-0C4C44DF97**

.. code-block:: text

   read of uninitialized slot

来源：``src/src/cpp/bytecode/assembler.cpp:275``（``fail``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-7A406E2848**

.. code-block:: text

   use of uninitialized variable:

来源：``src/src/cpp/language/type_checker.cpp:845``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-4135D5FEF5**

.. code-block:: text

   undefined variable:

来源：``src/src/cpp/language/type_checker.cpp:859``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-B4320FB99D**

.. code-block:: text

   use of uninitialized array element:  … [ … ]

来源：``src/src/cpp/language/type_checker.cpp:2043``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-2A8C598903**

.. code-block:: text

   array may contain uninitialized elements:

来源：``src/src/cpp/language/type_checker.cpp:2048``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-A8E6A81946**

.. code-block:: text

   cannot free undefined variable:

来源：``src/src/cpp/language/type_checker.cpp:2923``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-2C39D57B36**

.. code-block:: text

   shift operand is uninitialized or unsupported

来源：``src/src/cpp/language/type_helpers.cpp:279``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-99DC829BD2**

.. code-block:: text

   native string/file object is uninitialized

来源：``src/src/cpp/runtime/native_stdlib.cpp:193``（``require``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-2A5958C79F**

.. code-block:: text

   use of uninitialized local variable

来源：``src/src/cpp/vm/vm_execute.cpp:277``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-9E24437169**

.. code-block:: text

   use of uninitialized array element

来源：``src/src/cpp/vm/vm_execute.cpp:363``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

**DX-CC09B94A01**

.. code-block:: text

   use of uninitialized object member

来源：``src/src/cpp/vm/vm_execute.cpp:463``（``throw SourceError``）。

原因：当前作用域没有可用、已初始化且尚未释放的值。

处理：检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。

函数句柄
--------------------------------------------

**DX-F764FEAFB5**

.. code-block:: text

   indirect call argument type mismatch

来源：``src/src/cpp/aot/aot_native.cpp:739``（``fail``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-B59AF27543**

.. code-block:: text

   indirect call requires fhandle

来源：``src/src/cpp/aot/aot_native.cpp:743``（``fail``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-83FD4F93E2**

.. code-block:: text

   fhandle instructions require AXBIN 1.4

来源：``src/src/cpp/bytecode/bytecode.cpp:175``（``throw FormatError``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-93A0E7D473**

.. code-block:: text

   indirect call signature index is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:208``（``throw FormatError``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-775D4D03F6**

.. code-block:: text

   fhandle signature requires concrete types and non-void parameters

来源：``src/src/cpp/language/type.cpp:131``（``throw SourceError``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-24AF98ECBC**

.. code-block:: text

   ambiguous function address: ::

来源：``src/src/cpp/language/type_checker.cpp:981``（``throw SourceError``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-F65497C6B5**

.. code-block:: text

   fhandle only supports .call()

来源：``src/src/cpp/language/type_checker.cpp:1770``（``throw SourceError``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-8BD210D388**

.. code-block:: text

   fhandle.call argument type mismatch at parameter  … : expected

来源：``src/src/cpp/language/type_checker.cpp:1790``（``throw SourceError``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-F35A0114DA**

.. code-block:: text

   function address requires fhandle type

来源：``src/src/cpp/language/type_checker.cpp:2602``（``throw SourceError``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-28454949F6**

.. code-block:: text

   invalid fhandle value

来源：``src/src/cpp/vm/vm_execute.cpp:265``（``throw SourceError``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

**DX-EF0427C8DA**

.. code-block:: text

   fhandle runtime signature mismatch

来源：``src/src/cpp/vm/vm_execute.cpp:271``（``throw SourceError``）。

原因：函数地址、完整签名、参数或目标索引不匹配。

处理：声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。

语法与约定
--------------------------------------------

**DX-2687741A8A**

.. code-block:: text

   unsupported constant:

来源：``src/src/cpp/aot/aot_native.cpp:764``（``fail``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-4BE11CD310**

.. code-block:: text

   member store requires an object and initialized value

来源：``src/src/cpp/aot/aot_native.cpp:895``（``fail``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-28F6DEA5E5**

.. code-block:: text

   member load requires an object

来源：``src/src/cpp/aot/aot_native.cpp:911``（``fail``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-8CC082C84C**

.. code-block:: text

   invalid unsigned scalar operands

来源：``src/src/cpp/aot/aot_native.cpp:1012``（``fail``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-BAB69DB383**

.. code-block:: text

   negation requires initialized numeric operand

来源：``src/src/cpp/aot/aot_native.cpp:2184``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-E0688219D2**

.. code-block:: text

   unsupported native str operation

来源：``src/src/cpp/aot/aot_native.cpp:2199``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-DEC4B071C3**

.. code-block:: text

   native gc requires a standalone executable without external libraries

来源：``src/src/cpp/aot/aot_native.cpp:2547``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-B4BC3FD3D2**

.. code-block:: text

   slot operation requires a slot in 0..15

来源：``src/src/cpp/bytecode/assembler.cpp:203``（``fail``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-7FF0DBFD91**

.. code-block:: text

   reachable end of program requires RET

来源：``src/src/cpp/bytecode/assembler.cpp:264``（``fail``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-2007699C08**

.. code-block:: text

   RET requires exactly one int on stack

来源：``src/src/cpp/bytecode/assembler.cpp:313``（``fail``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-F775381F91**

.. code-block:: text

   function code range is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:147``（``throw FormatError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-E0D12AB3F8**

.. code-block:: text

   invalid checked_unsigned operands

来源：``src/src/cpp/bytecode/bytecode.cpp:200``（``throw FormatError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-9D68DCE24D**

.. code-block:: text

   LCALL operand is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:218``（``throw FormatError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-15C90D3F81**

.. code-block:: text

   RET value flag is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:220``（``throw FormatError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-A2CA28053A**

.. code-block:: text

   cannot strip an invalid function signature

来源：``src/src/cpp/bytecode/bytecode.cpp:291``（``throw FormatError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-569BE0A931**

.. code-block:: text

   unknown constant tag

来源：``src/src/cpp/bytecode/bytecode.cpp:564``（``throw FormatError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-4368D5FDD7**

.. code-block:: text

   invalid debug record

来源：``src/src/cpp/debug/debug.cpp:89``（``throw std::runtime_error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-5CE4D640BA**

.. code-block:: text

   unknown native function:

来源：``src/src/cpp/language/builtins.cpp:67``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-495246DD5D**

.. code-block:: text

   @datamove requires one @database function with identical signature and attributes:

来源：``src/src/cpp/language/class.cpp:502``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-082079AF48**

.. code-block:: text

   @datamove requires source-defined function bodies

来源：``src/src/cpp/language/class.cpp:509``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-356396A23B**

.. code-block:: text

   expected function declaration

来源：``src/src/cpp/language/function.cpp:124``（``error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-47BB1C401A**

.. code-block:: text

   identifier cannot start with a digit:

来源：``src/src/cpp/language/lexer.cpp:257``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-98B302D6EB**

.. code-block:: text

   invalid hexadecimal integer literal:

来源：``src/src/cpp/language/lexer.cpp:270``（``throw SourceError``）。

原因：十六进制整数在 0x 或 0X 后缺少数字，或含有不属于十六进制的字符。

处理：在前缀后填写至少一位 0–9、a–f 或 A–F，例如 0x2A。

**DX-A8A28485AF**

.. code-block:: text

   invalid octal integer literal:

来源：``src/src/cpp/language/lexer.cpp:271``（``throw SourceError``）。

原因：带前导零的多位整数按八进制读取，但字面量含有 8 或 9。

处理：八进制整数只能使用 0–7。若要表示十进制，去掉前导零。

**DX-FE5A3E0650**

.. code-block:: text

   unterminated string

来源：``src/src/cpp/language/lexer.cpp:306``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-3CA18ECCA1**

.. code-block:: text

   identifier names must use ASCII letters, digits, or '_'

来源：``src/src/cpp/language/lexer.cpp:325``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-008853BCBB**

.. code-block:: text

   invalid global literal tag:

来源：``src/src/cpp/language/library.cpp:272``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-7A0BF69E8C**

.. code-block:: text

   invalid member metadata:

来源：``src/src/cpp/language/library.cpp:329``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-D7F66468A9**

.. code-block:: text

   invalid assembly function signature

来源：``src/src/cpp/language/library.cpp:1043``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-6D06EAE8A4**

.. code-block:: text

   unknown model class:

来源：``src/src/cpp/language/model_classes.hpp:28``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-2888AF200B**

.. code-block:: text

   expected ' … '

来源：``src/src/cpp/language/parser.cpp:74``（``error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-E41DCCC33F**

.. code-block:: text

   expected identifier

来源：``src/src/cpp/language/parser.cpp:80``（``error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-D458407861**

.. code-block:: text

   reserved identifier

来源：``src/src/cpp/language/parser.cpp:85``（``error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-531ED7D613**

.. code-block:: text

   expected '>'

来源：``src/src/cpp/language/parser.cpp:117``（``error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-FDF0AD295D**

.. code-block:: text

   unsigned requires int or float

来源：``src/src/cpp/language/parser.cpp:226``（``error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-C53609C527**

.. code-block:: text

   @datamove requires an absolute target beginning with '::'

来源：``src/src/cpp/language/parser.cpp:522``（``error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-AAD90D8FC6**

.. code-block:: text

   case requires a literal or enum member

来源：``src/src/cpp/language/parser.cpp:793``（``error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-CEF5EAB43D**

.. code-block:: text

   expected expression

来源：``src/src/cpp/language/parser.cpp:1142``（``error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-D84A45B342**

.. code-block:: text

   unknown caller qualifier:

来源：``src/src/cpp/language/type_checker.cpp:832``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-DD6B28EEC5**

.. code-block:: text

   typed null does not match contextual type: expected  … , got

来源：``src/src/cpp/language/type_checker.cpp:887``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-556F2FC2EF**

.. code-block:: text

   increment/decrement requires int or float

来源：``src/src/cpp/language/type_checker.cpp:1336``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-14F191CA40**

.. code-block:: text

   class$ requires a class:

来源：``src/src/cpp/language/type_checker.cpp:1502``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-1856B12217**

.. code-block:: text

   class$ requires a class:

来源：``src/src/cpp/language/type_checker.cpp:1620``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-25DEE7E3E8**

.. code-block:: text

   @withobj method requires an object:

来源：``src/src/cpp/language/type_checker.cpp:1659``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-3CFEC32F4B**

.. code-block:: text

   str.init requires one value

来源：``src/src/cpp/language/type_checker.cpp:1712``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-5C87EB98F2**

.. code-block:: text

   str.init requires str or int

来源：``src/src/cpp/language/type_checker.cpp:1715``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-FD7A24941B**

.. code-block:: text

   unknown str member:

来源：``src/src/cpp/language/type_checker.cpp:1730``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-FDD5C7DF21**

.. code-block:: text

   unknown handle member:

来源：``src/src/cpp/language/type_checker.cpp:1766``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-A03519FBA0**

.. code-block:: text

   method call requires a space object

来源：``src/src/cpp/language/type_checker.cpp:1847``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-6C99C0345A**

.. code-block:: text

   @withobj method requires an object:  … .

来源：``src/src/cpp/language/type_checker.cpp:1905``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-F29F0308D7**

.. code-block:: text

   class$ requires a class:

来源：``src/src/cpp/language/type_checker.cpp:2113``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-A1BE96FA54**

.. code-block:: text

   update requires an assignable target

来源：``src/src/cpp/language/type_checker.cpp:2739``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-E13EC123B0**

.. code-block:: text

   unknown caller qualifier:

来源：``src/src/cpp/language/type_checker.cpp:2918``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-AB6FC3221F**

.. code-block:: text

   invalid assignment target

来源：``src/src/cpp/language/type_checker.cpp:2970``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-79DBAA9FCC**

.. code-block:: text

   delayed initialization requires a space variable

来源：``src/src/cpp/language/type_checker.cpp:2994``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-EFD158B779**

.. code-block:: text

   invalid JSON

来源：``src/src/cpp/runtime/native_json.cpp:26``（``throw std::runtime_error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-67ADA367B0**

.. code-block:: text

   invalid INI entry at line

来源：``src/src/cpp/runtime/native_system.cpp:271``（``throw Error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-C7997A2FB9**

.. code-block:: text

   invalid INI integer

来源：``src/src/cpp/runtime/native_system.cpp:374``（``throw Error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-0C059F80B4**

.. code-block:: text

   invalid INI boolean

来源：``src/src/cpp/runtime/native_system.cpp:386``（``throw Error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-B588A04B34**

.. code-block:: text

   unknown function

来源：``src/src/cpp/vm/vm.cpp:384``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-B391FC534B**

.. code-block:: text

   unknown anonymous native function

来源：``src/src/cpp/vm/vm.cpp:416``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-5466ACA378**

.. code-block:: text

   unsupported integer operation

来源：``src/src/cpp/vm/vm_execute.cpp:126``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-86968D36A5**

.. code-block:: text

   invalid try handler stack

来源：``src/src/cpp/vm/vm_execute.cpp:538``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-7ABF4AEB2E**

.. code-block:: text

   invalid Error message

来源：``src/src/cpp/vm/vm_execute.cpp:551``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-8066780805**

.. code-block:: text

   unsupported string operation

来源：``src/src/cpp/vm/vm_execute.cpp:688``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-3E5DCE3049**

.. code-block:: text

   unsupported bool operation

来源：``src/src/cpp/vm/vm_execute.cpp:694``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-8ADE070A5B**

.. code-block:: text

   native function requires an object

来源：``src/src/cpp/vm/vm_native.cpp:44``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-92E85A54E0**

.. code-block:: text

   unsupported native function:

来源：``src/src/cpp/vm/vm_native.cpp:382``（``throw SourceError``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-026B9A208B**

.. code-block:: text

   invalid .function declaration

来源：``src/tool/axbin_as.cpp:35``（``throw std::runtime_error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-CAD2A87850**

.. code-block:: text

   invalid .function metadata

来源：``src/tool/axbin_as.cpp:39``（``throw std::runtime_error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-F1DA4EE460**

.. code-block:: text

   expected public func name: inside .code

来源：``src/tool/axbin_as.cpp:64``（``throw std::runtime_error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-9BE9A36150**

.. code-block:: text

   expected func name: on its own line

来源：``src/tool/axbin_as.cpp:68``（``throw std::runtime_error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-C6E4398B85**

.. code-block:: text

   invalid line number

来源：``src/tool/axiom_debug.cpp:566``（``throw std::runtime_error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

**DX-638A9100D4**

.. code-block:: text

   unsupported placeholder assembly syntax:

来源：``src/tool/fake_assembler.cpp:98``（``throw std::runtime_error``）。

原因：输入不符合诊断中明确指出的语法、名称或接口约定。

处理：逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。

集合与存储
--------------------------------------------

**DX-1E867A9534**

.. code-block:: text

   native array capacity exceeded

来源：``src/src/cpp/aot/aot_native.cpp:788``（``fail``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-6C4F6DEA31**

.. code-block:: text

   unsupported native array element type:

来源：``src/src/cpp/aot/aot_native.cpp:807``（``fail``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-DE7077C2E9**

.. code-block:: text

   native array element type mismatch

来源：``src/src/cpp/aot/aot_native.cpp:815``（``fail``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-AC8FC94E27**

.. code-block:: text

   native size requires List/array

来源：``src/src/cpp/aot/aot_native.cpp:823``（``fail``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-04036189EB**

.. code-block:: text

   native delete requires List and int

来源：``src/src/cpp/aot/aot_native.cpp:864``（``fail``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-B39D2AC538**

.. code-block:: text

   native append element type mismatch

来源：``src/src/cpp/aot/aot_native.cpp:874``（``fail``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-8CB584D869**

.. code-block:: text

   invalid symbol array type:

来源：``src/src/cpp/language/library.cpp:79``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-B423387CFF**

.. code-block:: text

   List requires an element type

来源：``src/src/cpp/language/parser.cpp:144``（``error``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-3773CB94DA**

.. code-block:: text

   container constraint must be a concrete storable type

来源：``src/src/cpp/language/parser.cpp:169``（``error``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-C8797EF7FF**

.. code-block:: text

   duplicate container constraint type

来源：``src/src/cpp/language/parser.cpp:173``（``error``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-1778607BAE**

.. code-block:: text

   container constraint list cannot be empty

来源：``src/src/cpp/language/parser.cpp:179``（``error``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-72A7713C90**

.. code-block:: text

   array length is required

来源：``src/src/cpp/language/parser.cpp:238``（``error``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-2C6501CCF1**

.. code-block:: text

   invalid array length

来源：``src/src/cpp/language/parser.cpp:242``（``error``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-018411DF24**

.. code-block:: text

   void array is invalid

来源：``src/src/cpp/language/type.cpp:75``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-872519CDC3**

.. code-block:: text

   void list is invalid

来源：``src/src/cpp/language/type.cpp:88``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-9D917E3404**

.. code-block:: text

   nested List is not allowed

来源：``src/src/cpp/language/type.cpp:90``（``throw SourceError``）。

原因：类型声明产生了当前不允许的嵌套 List。

处理：使用单层 List 和显式索引，或把一组元素封装进具有明确成员的类，再保存类实例。

**DX-4A43E0ECC0**

.. code-block:: text

   type has no element type

来源：``src/src/cpp/language/type.cpp:162``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-C1393C210C**

.. code-block:: text

   invalid array element type

来源：``src/src/cpp/language/type.cpp:193``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-F058CF55C2**

.. code-block:: text

   List requires import cpp and a known element type

来源：``src/src/cpp/language/type_checker.cpp:385``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-F04432C641**

.. code-block:: text

   cannot infer empty initializer array

来源：``src/src/cpp/language/type_checker.cpp:390``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-05EE21DE09**

.. code-block:: text

   initializer array type mismatch

来源：``src/src/cpp/language/type_checker.cpp:394``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-ECC84A1C97**

.. code-block:: text

   List initializer element type mismatch

来源：``src/src/cpp/language/type_checker.cpp:428``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-A469D6CF84**

.. code-block:: text

   List.new element type mismatch

来源：``src/src/cpp/language/type_checker.cpp:1830``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-5116527E1C**

.. code-block:: text

   cannot infer empty array type

来源：``src/src/cpp/language/type_checker.cpp:1933``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-0B935725B7**

.. code-block:: text

   array elements must have one type

来源：``src/src/cpp/language/type_checker.cpp:1942``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-A043E5C0DF**

.. code-block:: text

   slice requires a List or array

来源：``src/src/cpp/language/type_checker.cpp:1950``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-324E0F3927**

.. code-block:: text

   size() requires an array

来源：``src/src/cpp/language/type_checker.cpp:2056``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-2E02280841**

.. code-block:: text

   unknown container member:

来源：``src/src/cpp/language/type_checker.cpp:2096``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-A1DBA4641A**

.. code-block:: text

   caller qualifier cannot select container.type

来源：``src/src/cpp/language/type_checker.cpp:2098``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-546CDFACA9**

.. code-block:: text

   gc requires a class, array or List variable

来源：``src/src/cpp/language/type_checker.cpp:2860``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-0DF50AAB84**

.. code-block:: text

   native List storage is null

来源：``src/src/cpp/runtime/native_stdlib.cpp:224``（``require``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-254A9BED92**

.. code-block:: text

   bytecode list is empty

来源：``src/src/cpp/runtime/runtime.cpp:127``（``throw axiom::SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-90A9A00456**

.. code-block:: text

   bytecode list exceeds 64 MiB

来源：``src/src/cpp/runtime/runtime.cpp:130``（``throw axiom::SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-06C97E6129**

.. code-block:: text

   invalid argument list

来源：``src/src/cpp/runtime/runtime.cpp:132``（``throw axiom::SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-80A45B9903**

.. code-block:: text

   array value required

来源：``src/src/cpp/vm/vm_execute.cpp:147``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-93C7BCDBE0**

.. code-block:: text

   container value required

来源：``src/src/cpp/vm/vm_execute.cpp:441``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-49FFAA004B**

.. code-block:: text

   binary conversion requires List<byte>

来源：``src/src/cpp/vm/vm_native.cpp:119``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-B9A1883881**

.. code-block:: text

   crc32 requires List<byte>

来源：``src/src/cpp/vm/vm_native.cpp:159``（``throw SourceError``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-88A3C1FF5F**

.. code-block:: text

   cannot open list output

来源：``src/tool/axbin_dump.cpp:54``（``throw std::runtime_error``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

**DX-79C4E21327**

.. code-block:: text

   cannot write list output

来源：``src/tool/axbin_dump.cpp:67``（``throw std::runtime_error``）。

原因：元素类型、初始化状态、长度或容器存储方式不符合约定。

处理：核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。

异常处理
--------------------------------------------

**DX-FA98E0C8CA**

.. code-block:: text

   native throw requires an Error object

来源：``src/src/cpp/aot/aot_native.cpp:881``（``fail``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

**DX-CA12391903**

.. code-block:: text

   catch message slot is invalid

来源：``src/src/cpp/bytecode/bytecode.cpp:241``（``throw FormatError``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

**DX-38AAD683F6**

.. code-block:: text

   catch target is outside function

来源：``src/src/cpp/bytecode/bytecode.cpp:244``（``throw FormatError``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

**DX-5C149A9575**

.. code-block:: text

   reachable function end without RET or throw

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:405``（``fail``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

**DX-4AB445CF45**

.. code-block:: text

   Error.message is only available inside catch

来源：``src/src/cpp/language/type_checker.cpp:2064``（``throw SourceError``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

**DX-954AB1DB59**

.. code-block:: text

   throw expression must be Error or a derived type

来源：``src/src/cpp/language/type_checker.cpp:3067``（``throw SourceError``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

**DX-9D3A247800**

.. code-block:: text

   unknown catch error type:

来源：``src/src/cpp/language/type_checker.cpp:3087``（``throw SourceError``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

**DX-AFEA4A3117**

.. code-block:: text

   catch type must be Error or a derived type:

来源：``src/src/cpp/language/type_checker.cpp:3091``（``throw SourceError``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

**DX-717E52E155**

.. code-block:: text

   invalid catch handler group

来源：``src/src/cpp/vm/vm_execute.cpp:517``（``throw SourceError``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

**DX-6C074129B3**

.. code-block:: text

   invalid Error object

来源：``src/src/cpp/vm/vm_execute.cpp:548``（``throw SourceError``）。

原因：抛出值、catch 类型、消息访问位置或处理器结构不合法。

处理：只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。

调用签名
--------------------------------------------

**DX-A032D979E4**

.. code-block:: text

   call argument count does not match native signature

来源：``src/src/cpp/aot/aot_native.cpp:934``（``fail``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-355E147ED7**

.. code-block:: text

   CALL argument count does not match target function

来源：``src/src/cpp/bytecode/bytecode_optimize.cpp:178``（``fail``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-E877509600**

.. code-block:: text

   const argument count mismatch

来源：``src/src/cpp/language/compile_time.hpp:400``（``throw SourceError``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-AC21B0B2FA**

.. code-block:: text

   assembly signature parameter count mismatch:

来源：``src/src/cpp/language/library.cpp:1031``（``throw SourceError``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-06358573DC**

.. code-block:: text

   assembly signature does not match .function:

来源：``src/src/cpp/language/library.cpp:1048``（``throw SourceError``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-BE4A2A7337**

.. code-block:: text

   str method argument count mismatch:

来源：``src/src/cpp/language/type_checker.cpp:1734``（``throw SourceError``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-E5A9DAC4C1**

.. code-block:: text

   fhandle.call argument count mismatch

来源：``src/src/cpp/language/type_checker.cpp:1772``（``throw SourceError``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-A768885A04**

.. code-block:: text

   argument count mismatch

来源：``src/src/cpp/vm/vm_execute.cpp:38``（``throw SourceError``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-DBFA821DE3**

.. code-block:: text

   .signature must follow .function metadata

来源：``src/tool/axbin_as.cpp:43``（``throw std::runtime_error``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-9ED6E45D03**

.. code-block:: text

   .signature types must be quoted

来源：``src/tool/axbin_as.cpp:48``（``throw std::runtime_error``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-95D3F35098**

.. code-block:: text

   invalid .signature type

来源：``src/tool/axbin_as.cpp:51``（``throw std::runtime_error``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-0E3C76A359**

.. code-block:: text

   empty or duplicate .signature

来源：``src/tool/axbin_as.cpp:56``（``throw std::runtime_error``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

**DX-7AAB8DC95B**

.. code-block:: text

   export requires .signature:

来源：``src/tool/axbin_as.cpp:171``（``throw std::runtime_error``）。

原因：调用参数数量或汇编声明的完整签名与目标函数元数据不一致。

处理：逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。

传播与动态消息
--------------------------------------------

**DX-14653EA46A**

.. code-block:: text

   [动态消息] error . message ( )

来源：``src/src/cpp/aot/aot_native.cpp:2265``（``fail``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-89E10B613D**

.. code-block:: text

   [动态消息] error . what ( )

来源：``src/src/cpp/aot/aot_native.cpp:2585``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-9A882663A6**

.. code-block:: text

   [动态消息] line

来源：``src/src/cpp/bytecode/bytecode_text.cpp:52``（``error``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-A2F58803F5**

.. code-block:: text

   [动态消息] fixup . line

来源：``src/src/cpp/bytecode/bytecode_text.cpp:488``（``error``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-D7537E62E6**

.. code-block:: text

   [动态消息] warning . message

来源：``src/src/cpp/debug/diagnostic.cpp:13``（``error``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-DFEA50C98C**

.. code-block:: text

   [动态消息] message

来源：``src/src/cpp/language/compile_time.hpp:226``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-AD1C16C8B8**

.. code-block:: text

   [动态消息] error . what ( )

来源：``src/src/cpp/language/compiler.cpp:1585``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-3F7C8B1FE5**

.. code-block:: text

   [动态消息] error . message ( )

来源：``src/src/cpp/language/lexer.cpp:175``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-120941CE1E**

.. code-block:: text

   [动态消息] format_source_diagnostic ( read ( declaration_file ) , error , declaration_file . string ( ) )

来源：``src/src/cpp/language/library.cpp:610``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-22B0C29708**

.. code-block:: text

   [动态消息] std :: string ( msg )

来源：``src/src/cpp/language/parser.cpp:122``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-DC43E3D499**

.. code-block:: text

   [动态消息] exception . what ( )

来源：``src/src/cpp/language/parser.cpp:296``（``error``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-7CD4678E9B**

.. code-block:: text

   [动态消息] overload_message ( source_name , x - > arguments , named_candidates )

来源：``src/src/cpp/language/type_checker.cpp:1610``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-D894999DBB**

.. code-block:: text

   [动态消息] error . message ( ) + "\n  " + e . using_hint

来源：``src/src/cpp/language/type_checker.cpp:2590``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-362B47C192**

.. code-block:: text

   [动态消息] message

来源：``src/src/cpp/language/using_namespaces.hpp:156``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-178056539D**

.. code-block:: text

   [动态消息] '"'

来源：``src/src/cpp/runtime/native_json.cpp:90``（``require``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-1622B8226D**

.. code-block:: text

   [动态消息] '\\'

来源：``src/src/cpp/runtime/native_json.cpp:162``（``require``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-FD0102C67B**

.. code-block:: text

   [动态消息] 'u'

来源：``src/src/cpp/runtime/native_json.cpp:163``（``require``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-90E3716D86**

.. code-block:: text

   [动态消息] ':'

来源：``src/src/cpp/runtime/native_json.cpp:229``（``require``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-E1173374DD**

.. code-block:: text

   [动态消息] close

来源：``src/src/cpp/runtime/native_json.cpp:234``（``require``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-B8789E913B**

.. code-block:: text

   [动态消息] message

来源：``src/src/cpp/runtime/native_stdlib.cpp:118``（``throw std::runtime_error``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-9C91517ADC**

.. code-block:: text

   AOT runtime error: unknown native failure

来源：``src/src/cpp/runtime/native_stdlib.cpp:142``（``fputs``）。

原因：捕获边界没有获得标准异常的详细消息，只能报告通用失败。

处理：保存原始输入、SDK/扩展版本、调用位置和 C ABI 错误缓冲区；从更靠近故障的日志定位原因，不把此提示当作完整根因。

**DX-9989BE12F0**

.. code-block:: text

   [动态消息] error . what ( )

来源：``src/src/cpp/runtime/native_system_abi.cpp:31``（``error_text assignment``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-2AE72F561B**

.. code-block:: text

   unknown system library error

来源：``src/src/cpp/runtime/native_system_abi.cpp:37``（``error_text assignment``）。

原因：捕获边界没有获得标准异常的详细消息，只能报告通用失败。

处理：保存原始输入、SDK/扩展版本、调用位置和 C ABI 错误缓冲区；从更靠近故障的日志定位原因，不把此提示当作完整根因。

**DX-B845BEAFA6**

.. code-block:: text

   [动态消息] error . message ( )

来源：``src/src/cpp/runtime/native_system_abi.cpp:98``（``throw axiom::native_system::Error``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-FF89E4696E**

.. code-block:: text

   [动态消息] error . what ( )

来源：``src/src/cpp/runtime/runtime.cpp:51``（``write_error``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

**DX-02FC924945**

.. code-block:: text

   unknown AxiomCore failure

来源：``src/src/cpp/runtime/runtime.cpp:54``（``write_error``）。

原因：捕获边界没有获得标准异常的详细消息，只能报告通用失败。

处理：保存原始输入、SDK/扩展版本、调用位置和 C ABI 错误缓冲区；从更靠近故障的日志定位原因，不把此提示当作完整根因。

**DX-29F6108969**

.. code-block:: text

   [动态消息] * message

来源：``src/src/cpp/vm/vm_execute.cpp:552``（``throw SourceError``）。

原因：此处接收上游生成的错误文本，而不是一条固定消息。

处理：沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。

字节码汇编
--------------------------------------------

**DX-BA0FAA8011**

.. code-block:: text

   asm line  … :

来源：``src/src/cpp/bytecode/assembler.cpp:28``（``throw FormatError``）。

原因：汇编行、操作数个数或可用槽数量不符合文本格式。

处理：从诊断中的 asm 行号开始，核对指令拼写、命名操作数和局部槽数量；继续阅读后接的具体消息。

**DX-5228A5BB3C**

.. code-block:: text

   expects  …  operands

来源：``src/src/cpp/bytecode/assembler.cpp:170``（``fail``）。

原因：汇编行、操作数个数或可用槽数量不符合文本格式。

处理：从诊断中的 asm 行号开始，核对指令拼写、命名操作数和局部槽数量；继续阅读后接的具体消息。

**DX-16004DBF62**

.. code-block:: text

   assembly program supports 0..16 int slots

来源：``src/src/cpp/bytecode/assembler.cpp:382``（``throw FormatError``）。

原因：汇编行、操作数个数或可用槽数量不符合文本格式。

处理：从诊断中的 asm 行号开始，核对指令拼写、命名操作数和局部槽数量；继续阅读后接的具体消息。

**DX-91A1729F95**

.. code-block:: text

   axasm line  … :

来源：``src/src/cpp/bytecode/bytecode_text.cpp:19``（``throw FormatError``）。

原因：汇编行、操作数个数或可用槽数量不符合文本格式。

处理：从诊断中的 asm 行号开始，核对指令拼写、命名操作数和局部槽数量；继续阅读后接的具体消息。

重复声明
--------------------------------------------

**DX-9FDB048CFA**

.. code-block:: text

   invalid or duplicate label:

来源：``src/src/cpp/bytecode/assembler.cpp:134``（``fail``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-0F819BF7B5**

.. code-block:: text

   duplicate data annotation

来源：``src/src/cpp/language/class.cpp:211``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-620DEEA6B0**

.. code-block:: text

   duplicate compiled symbol:

来源：``src/src/cpp/language/compiler.cpp:366``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-3C06DD4C2A**

.. code-block:: text

   duplicate model parameter declaration

来源：``src/src/cpp/language/function.cpp:111``（``error``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-7E2B341381**

.. code-block:: text

   duplicate model class:

来源：``src/src/cpp/language/model_classes.hpp:18``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-0241D72B59**

.. code-block:: text

   duplicate type alias:

来源：``src/src/cpp/language/parser.cpp:24``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-006058F0FB**

.. code-block:: text

   type alias cannot redefine a built-in type

来源：``src/src/cpp/language/parser.cpp:380``（``error``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-B087A9881E**

.. code-block:: text

   duplicate type alias:

来源：``src/src/cpp/language/parser.cpp:391``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-4BB452DBF9**

.. code-block:: text

   duplicate annotation: @

来源：``src/src/cpp/language/parser.cpp:532``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-455E90D19B**

.. code-block:: text

   conflicting annotations

来源：``src/src/cpp/language/parser.cpp:537``（``error``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-A536046128**

.. code-block:: text

   duplicate variable in declaration:

来源：``src/src/cpp/language/parser.cpp:581``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-7BE03761E6**

.. code-block:: text

   duplicate switch default

来源：``src/src/cpp/language/parser.cpp:785``（``error``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-41B662FC88**

.. code-block:: text

   duplicate space:

来源：``src/src/cpp/language/type_checker.cpp:61``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-B3EF00B614**

.. code-block:: text

   duplicate member:  … .

来源：``src/src/cpp/language/type_checker.cpp:74``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-81138D2D1E**

.. code-block:: text

   duplicate method:

来源：``src/src/cpp/language/type_checker.cpp:89``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-ED98A21D5D**

.. code-block:: text

   duplicate type alias or class:

来源：``src/src/cpp/language/type_checker.cpp:209``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-66A1990044**

.. code-block:: text

   duplicate global variable:

来源：``src/src/cpp/language/type_checker.cpp:484``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-0A74202201**

.. code-block:: text

   global variable conflicts with space:

来源：``src/src/cpp/language/type_checker.cpp:487``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-2E0FD40F4A**

.. code-block:: text

   duplicate parameter:

来源：``src/src/cpp/language/type_checker.cpp:783``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-E6BB5F6928**

.. code-block:: text

   duplicate variable:

来源：``src/src/cpp/language/type_checker.cpp:2832``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-0976CA6034**

.. code-block:: text

   dynamic import alias is already bound to another library:

来源：``src/src/cpp/runtime/native_stdlib.cpp:476``（``require``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

**DX-1912CA482C**

.. code-block:: text

   dynamic import alias is already bound to another library:

来源：``src/src/cpp/vm/vm_library.cpp:166``（``throw SourceError``）。

原因：同一位置出现重复或相互冲突的声明、标志或名称。

处理：保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。

访问范围
--------------------------------------------

**DX-7A099F0E1A**

.. code-block:: text

   unknown or inaccessible local slot:

来源：``src/src/cpp/bytecode/assembler.cpp:199``（``fail``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-25A425C127**

.. code-block:: text

   friend requires func, class, or method

来源：``src/src/cpp/language/class.cpp:72``（``error``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-451C7862CD**

.. code-block:: text

   friend target must use an absolute address beginning with '::'

来源：``src/src/cpp/language/class.cpp:75``（``error``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-0C215BC9DC**

.. code-block:: text

   friend method requires an absolute class and method address

来源：``src/src/cpp/language/class.cpp:82``（``error``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-8454DC2823**

.. code-block:: text

   @withobj requires an ordinary instance method

来源：``src/src/cpp/language/class.cpp:141``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-5AFEE5FB00**

.. code-block:: text

   @withobj requires a class instance method

来源：``src/src/cpp/language/function.cpp:118``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-0373F2D96F**

.. code-block:: text

   friend appears before its space symbol:

来源：``src/src/cpp/language/library.cpp:296``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-0F040B95E6**

.. code-block:: text

   invalid friend method symbol:

来源：``src/src/cpp/language/library.cpp:306``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-8D2765CB79**

.. code-block:: text

   expected visibility

来源：``src/src/cpp/language/parser.cpp:261``（``error``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-1D9327EAAE**

.. code-block:: text

   duplicate friend declaration in

来源：``src/src/cpp/language/type_checker.cpp:67``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-4F9BC353CF**

.. code-block:: text

   no matching accessible init:

来源：``src/src/cpp/language/type_checker.cpp:1539``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-957D2C90E8**

.. code-block:: text

   private method access:

来源：``src/src/cpp/language/type_checker.cpp:1665``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-966F01DD14**

.. code-block:: text

   null … null operator cannot access self or instance members … member$ requires an instance space method

来源：``src/src/cpp/language/type_checker.cpp:1692``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-F2C5A7EF42**

.. code-block:: text

   str method requires the correct instance or type access

来源：``src/src/cpp/language/type_checker.cpp:1726``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-C755F353D2**

.. code-block:: text

   space access requires '::' … instance access requires '.'

来源：``src/src/cpp/language/type_checker.cpp:1844``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-548BD796E7**

.. code-block:: text

   private method access:  … .

来源：``src/src/cpp/language/type_checker.cpp:1909``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-DD1A5EA07A**

.. code-block:: text

   instance method requires an object:  … .

来源：``src/src/cpp/language/type_checker.cpp:1913``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-E2F0DD7746**

.. code-block:: text

   static or non-type method requires space access:  … .

来源：``src/src/cpp/language/type_checker.cpp:1916``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-3195F9B8C9**

.. code-block:: text

   private index operator access:  … .[]

来源：``src/src/cpp/language/type_checker.cpp:2017``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-9859E110E5**

.. code-block:: text

   container.type requires instance access

来源：``src/src/cpp/language/type_checker.cpp:2094``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-FB9A8A5A84**

.. code-block:: text

   member access requires a space object

来源：``src/src/cpp/language/type_checker.cpp:2106``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-77625331E4**

.. code-block:: text

   private member access:  … .

来源：``src/src/cpp/language/type_checker.cpp:2125``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-AA8F286B48**

.. code-block:: text

   instance member requires an object:  … .

来源：``src/src/cpp/language/type_checker.cpp:2127``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-A5BCFE27E0**

.. code-block:: text

   static member requires space access:  … .

来源：``src/src/cpp/language/type_checker.cpp:2130``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-07F66DD83B**

.. code-block:: text

   private operator access:  … .

来源：``src/src/cpp/language/type_checker.cpp:2312``（``binary_error``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-A51B83CC6E**

.. code-block:: text

   private operator access:  … .

来源：``src/src/cpp/language/type_checker.cpp:2462``（``binary_error``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

**DX-1BE1EBAD9F**

.. code-block:: text

   no matching accessible init:

来源：``src/src/cpp/language/type_checker.cpp:3016``（``throw SourceError``）。

原因：可见性、实例/静态访问方式或友元声明与目标不匹配。

处理：检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。

类型检查
--------------------------------------------

**DX-B40A17CF59**

.. code-block:: text

   instruction operand type mismatch (int/bool)

来源：``src/src/cpp/bytecode/assembler.cpp:285``（``fail``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-587F639D46**

.. code-block:: text

   unknown native type

来源：``src/src/cpp/language/builtins.cpp:88``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-1443349071**

.. code-block:: text

   model class requires an explicit type argument:

来源：``src/src/cpp/language/model_classes.hpp:33``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-41ED25CAB5**

.. code-block:: text

   model class requires an explicit type argument:

来源：``src/src/cpp/language/model_classes.hpp:55``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-32DCE6B134**

.. code-block:: text

   type alias requires a concrete type

来源：``src/src/cpp/language/parser.cpp:384``（``error``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-F55E94717E**

.. code-block:: text

   invalid model type encoding

来源：``src/src/cpp/language/type.cpp:34``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-62B6BA8F42**

.. code-block:: text

   model requires a non-void type argument

来源：``src/src/cpp/language/type.cpp:55``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-2EC0CC8E64**

.. code-block:: text

   class$ requires a class type:

来源：``src/src/cpp/language/type_checker.cpp:197``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-BE8E2ABAE2**

.. code-block:: text

   unknown type alias target:

来源：``src/src/cpp/language/type_checker.cpp:212``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-C385B41ADE**

.. code-block:: text

   unknown member type:

来源：``src/src/cpp/language/type_checker.cpp:229``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-6AA29B1914**

.. code-block:: text

   unknown method result type:

来源：``src/src/cpp/language/type_checker.cpp:292``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-5C1A4A9195**

.. code-block:: text

   unknown parameter type:

来源：``src/src/cpp/language/type_checker.cpp:299``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-C8522A3E85**

.. code-block:: text

   member initializer type mismatch:  … .

来源：``src/src/cpp/language/type_checker.cpp:471``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-5BE9920BA4**

.. code-block:: text

   unknown global variable type:

来源：``src/src/cpp/language/type_checker.cpp:499``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-515CA21040**

.. code-block:: text

   unknown function result type:

来源：``src/src/cpp/language/type_checker.cpp:579``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-B14722A11E**

.. code-block:: text

   null requires a concrete contextual type or null:<type>

来源：``src/src/cpp/language/type_checker.cpp:890``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-945FD6FEA7**

.. code-block:: text

   null requires a contextual type or null:<type>

来源：``src/src/cpp/language/type_checker.cpp:1367``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-29B5807C2C**

.. code-block:: text

   unsigned conversion requires the corresponding numeric type

来源：``src/src/cpp/language/type_checker.cpp:1413``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-DBE07ED64A**

.. code-block:: text

   str method argument type mismatch:

来源：``src/src/cpp/language/type_checker.cpp:1738``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-5F84D2FB1F**

.. code-block:: text

   unknown space type:

来源：``src/src/cpp/language/type_checker.cpp:1850``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-C4F9987EF7**

.. code-block:: text

   unknown member:  … .

来源：``src/src/cpp/language/type_checker.cpp:2120``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-9BAB1E2F95**

.. code-block:: text

   unsigned arithmetic requires matching operand types

来源：``src/src/cpp/language/type_checker.cpp:2484``（``binary_error``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-95B1680E81**

.. code-block:: text

   invalid operand types:  …  and

来源：``src/src/cpp/language/type_checker.cpp:2582``（``binary_error``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-392389F5C7**

.. code-block:: text

   unknown variable type:

来源：``src/src/cpp/language/type_checker.cpp:2836``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-F02E5E9C5B**

.. code-block:: text

   initializer type mismatch:

来源：``src/src/cpp/language/type_checker.cpp:2869``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-D7B2114C1B**

.. code-block:: text

   assignment type mismatch

来源：``src/src/cpp/language/type_checker.cpp:3026``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

**DX-112B3BC99A**

.. code-block:: text

   switch case type mismatch

来源：``src/src/cpp/language/type_checker.cpp:3268``（``throw SourceError``）。

原因：名称、参数、赋值或运算的实际类型与声明不一致。

处理：先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。

文本与编码
--------------------------------------------

**DX-FEBA59370E**

.. code-block:: text

   truncated UTF-8 string

来源：``src/src/cpp/bytecode/bytecode.cpp:72``（``throw FormatError``）。

原因：文本编码或切分分隔符不符合接口所要求的字符边界。

处理：使用合法 UTF-8；需要单个字符的接口传一个 Unicode 字符，不传空文本或多个字符。

**DX-03B3BB1645**

.. code-block:: text

   invalid UTF-16 process argument

来源：``src/src/cpp/runtime/native_stdlib.cpp:361``（``require``）。

原因：文本编码或切分分隔符不符合接口所要求的字符边界。

处理：使用合法 UTF-8；需要单个字符的接口传一个 Unicode 字符，不传空文本或多个字符。

**DX-C7673F5ADC**

.. code-block:: text

   string.cut separator must contain exactly one character

来源：``src/src/cpp/runtime/native_stdlib.cpp:989``（``require``）。

原因：文本编码或切分分隔符不符合接口所要求的字符边界。

处理：使用合法 UTF-8；需要单个字符的接口传一个 Unicode 字符，不传空文本或多个字符。

**DX-AFF30CCDE5**

.. code-block:: text

   str.cut separator must contain exactly one character

来源：``src/src/cpp/runtime/native_stdlib.cpp:1411``（``require``）。

原因：文本编码或切分分隔符不符合接口所要求的字符边界。

处理：使用合法 UTF-8；需要单个字符的接口传一个 Unicode 字符，不传空文本或多个字符。

**DX-64DD4FF4EF**

.. code-block:: text

   invalid UTF-8 text

来源：``src/src/cpp/runtime/native_system.cpp:106``（``throw Error``）。

原因：文本编码或切分分隔符不符合接口所要求的字符边界。

处理：使用合法 UTF-8；需要单个字符的接口传一个 Unicode 字符，不传空文本或多个字符。

**DX-67E0E9AFA8**

.. code-block:: text

   string.cut separator must contain exactly one character

来源：``src/src/cpp/vm/vm_native.cpp:297``（``throw SourceError``）。

原因：文本编码或切分分隔符不符合接口所要求的字符边界。

处理：使用合法 UTF-8；需要单个字符的接口传一个 Unicode 字符，不传空文本或多个字符。

可空值
--------------------------------------------

**DX-C3443E9E07**

.. code-block:: text

   nullable values require AXBIN 1.9

来源：``src/src/cpp/bytecode/bytecode.cpp:142``（``throw FormatError``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

**DX-D48DF5907C**

.. code-block:: text

   None requires a nullable contextual type

来源：``src/src/cpp/language/compiler.cpp:581``（``throw SourceError``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

**DX-F723F8BEA4**

.. code-block:: text

   None global requires nullable type:

来源：``src/src/cpp/language/library.cpp:245``（``throw SourceError``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

**DX-D7A6EC1D43**

.. code-block:: text

   nullable requires a non-void, non-handle, non-nullable type

来源：``src/src/cpp/language/type.cpp:148``（``throw SourceError``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

**DX-92AA63A1EC**

.. code-block:: text

   checked read requires nullable type

来源：``src/src/cpp/language/type_checker.cpp:1326``（``throw SourceError``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

**DX-0C63C35D9B**

.. code-block:: text

   nullable equality requires matching value types

来源：``src/src/cpp/language/type_checker.cpp:2177``（``throw SourceError``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

**DX-EE71C743AF**

.. code-block:: text

   nullable properties are read-only

来源：``src/src/cpp/language/type_checker.cpp:2717``（``throw SourceError``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

**DX-95D37FA7D5**

.. code-block:: text

   NullReferenceException: cannot use None as a value

来源：``src/src/cpp/runtime/native_stdlib.cpp:1310``（``fputs``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

**DX-ED89065211**

.. code-block:: text

   NullReferenceException: cannot dereference a None handle

来源：``src/src/cpp/vm/vm_execute.cpp:359``（``throw SourceError``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

**DX-9ADA22E1D3**

.. code-block:: text

   NullReferenceException: cannot use None as a value

来源：``src/src/cpp/vm/vm_execute.cpp:457``（``throw SourceError``）。

原因：空值上下文、可空赋值方向或空值读取不合法。

处理：使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。

JIT 后端
--------------------------------------------

**DX-BF8CB023A2**

.. code-block:: text

   native JIT unsupported or native safety check failed; VM fallback disabled:

来源：``src/src/cpp/jit/jit.cpp:572``（``throw SourceError``）。

原因：当前架构、函数或指令不在 JIT 支持范围，或机器码生成失败。

处理：先以 --vm 在文件名前运行作对照；允许回退时使用默认混合模式，严格 JIT 需只使用受支持的函数和指令。

字符串内插
--------------------------------------------

**DX-E51DD55D36**

.. code-block:: text

   interpolation requires int, float, bool, byte, str or string

来源：``src/src/cpp/language/builtins.cpp:351``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

**DX-D180D75401**

.. code-block:: text

   unterminated string in interpolation

来源：``src/src/cpp/language/lexer.cpp:53``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

**DX-01817FB999**

.. code-block:: text

   interpolation nesting exceeds 64

来源：``src/src/cpp/language/lexer.cpp:57``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

**DX-A41D7AAB06**

.. code-block:: text

   unescaped '}' in interpolation

来源：``src/src/cpp/language/lexer.cpp:76``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

**DX-A30AF0EE2D**

.. code-block:: text

   unterminated interpolated string

来源：``src/src/cpp/language/lexer.cpp:78``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

**DX-26D5218143**

.. code-block:: text

   unterminated interpolation expression

来源：``src/src/cpp/language/lexer.cpp:101``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

**DX-5BABB82B9A**

.. code-block:: text

   interpolation text exceeds compiler size limit

来源：``src/src/cpp/language/lexer.cpp:132``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

**DX-F0771FB2FF**

.. code-block:: text

   interpolation expression cannot be empty

来源：``src/src/cpp/language/lexer.cpp:179``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

**DX-681D60DC50**

.. code-block:: text

   interpolation requires exactly one expression

来源：``src/src/cpp/language/type_checker.cpp:359``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

**DX-CA2E3523E9**

.. code-block:: text

   unsupported interpolation value type:

来源：``src/src/cpp/language/type_checker.cpp:364``（``throw SourceError``）。

原因：内插的表达式、花括号或文本容量不符合要求。

处理：先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。

类与继承
--------------------------------------------

**DX-0CE8E0B633**

.. code-block:: text

   space can inherit only one base

来源：``src/src/cpp/language/class.cpp:47``（``error``）。

原因：继承结构、基类或初始化方法不符合类模型。

处理：使用 extends 声明已存在的单一基类，消除继承环；派生类声明自己的 init，不依赖继承 init。

**DX-3C44625B74**

.. code-block:: text

   class inheritance uses extends, not override

来源：``src/src/cpp/language/class.cpp:58``（``error``）。

原因：继承结构、基类或初始化方法不符合类模型。

处理：使用 extends 声明已存在的单一基类，消除继承环；派生类声明自己的 init，不依赖继承 init。

**DX-8ADD428678**

.. code-block:: text

   @datamove requires one matching @database class:

来源：``src/src/cpp/language/class.cpp:427``（``throw SourceError``）。

原因：继承结构、基类或初始化方法不符合类模型。

处理：使用 extends 声明已存在的单一基类，消除继承环；派生类声明自己的 init，不依赖继承 init。

**DX-E9212C4FF6**

.. code-block:: text

   unknown base space:

来源：``src/src/cpp/language/type_checker.cpp:94``（``throw SourceError``）。

原因：继承结构、基类或初始化方法不符合类模型。

处理：使用 extends 声明已存在的单一基类，消除继承环；派生类声明自己的 init，不依赖继承 init。

**DX-795E7577A5**

.. code-block:: text

   circular space inheritance:

来源：``src/src/cpp/language/type_checker.cpp:104``（``throw SourceError``）。

原因：继承结构、基类或初始化方法不符合类模型。

处理：使用 extends 声明已存在的单一基类，消除继承环；派生类声明自己的 init，不依赖继承 init。

**DX-F0CAF93828**

.. code-block:: text

   init method cannot be inherited:  … .init

来源：``src/src/cpp/language/type_checker.cpp:249``（``throw SourceError``）。

原因：继承结构、基类或初始化方法不符合类模型。

处理：使用 extends 声明已存在的单一基类，消除继承环；派生类声明自己的 init，不依赖继承 init。

枚举
--------------------------------------------

**DX-116143E7E9**

.. code-block:: text

   enum value must be an integer literal

来源：``src/src/cpp/language/class.cpp:174``（``error``）。

原因：枚举取值、比较类型或继承方式不符合枚举规则。

处理：使用合法枚举成员和整数取值范围；比较同一枚举类型，不把枚举当作可继承类或普通算术数值。

**DX-63EBA9EA8A**

.. code-block:: text

   enum value is out of range

来源：``src/src/cpp/language/class.cpp:178``（``error``）。

原因：枚举取值、比较类型或继承方式不符合枚举规则。

处理：使用合法枚举成员和整数取值范围；比较同一枚举类型，不把枚举当作可继承类或普通算术数值。

**DX-2BCED17AD8**

.. code-block:: text

   enum cannot be inherited:

来源：``src/src/cpp/language/type_checker.cpp:97``（``throw SourceError``）。

原因：枚举取值、比较类型或继承方式不符合枚举规则。

处理：使用合法枚举成员和整数取值范围；比较同一枚举类型，不把枚举当作可继承类或普通算术数值。

**DX-AF62181481**

.. code-block:: text

   enum value must be an integer literal

来源：``src/src/cpp/language/type_checker.cpp:460``（``throw SourceError``）。

原因：枚举取值、比较类型或继承方式不符合枚举规则。

处理：使用合法枚举成员和整数取值范围；比较同一枚举类型，不把枚举当作可继承类或普通算术数值。

**DX-B5B7296B1D**

.. code-block:: text

   enum operands must have the same type

来源：``src/src/cpp/language/type_checker.cpp:2563``（``binary_error``）。

原因：枚举取值、比较类型或继承方式不符合枚举规则。

处理：使用合法枚举成员和整数取值范围；比较同一枚举类型，不把枚举当作可继承类或普通算术数值。

**DX-CCFEDDB060**

.. code-block:: text

   enum values only support comparison

来源：``src/src/cpp/language/type_checker.cpp:2568``（``binary_error``）。

原因：枚举取值、比较类型或继承方式不符合枚举规则。

处理：使用合法枚举成员和整数取值范围；比较同一枚举类型，不把枚举当作可继承类或普通算术数值。

编译期计算
--------------------------------------------

**DX-E4C8BE7EB4**

.. code-block:: text

   const function requires a source body

来源：``src/src/cpp/language/compile_time.hpp:154``（``fail``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-63164F746B**

.. code-block:: text

   const evaluation exceeded 100000 steps

来源：``src/src/cpp/language/compile_time.hpp:234``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-DCC6AF8DF0**

.. code-block:: text

   const result cannot be materialized as a scalar constant

来源：``src/src/cpp/language/compile_time.hpp:246``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-0A36A8AEC0**

.. code-block:: text

   const condition must be bool

来源：``src/src/cpp/language/compile_time.hpp:253``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-B565250AB5**

.. code-block:: text

   const str exceeds 512 bytes

来源：``src/src/cpp/language/compile_time.hpp:278``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-950A73290A**

.. code-block:: text

   unknown compile-time class:

来源：``src/src/cpp/language/compile_time.hpp:286``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-E1F51067AB**

.. code-block:: text

   const function cannot modify members, globals or referenced values

来源：``src/src/cpp/language/compile_time.hpp:306``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-3FF309ED51**

.. code-block:: text

   const function cannot read mutable static members

来源：``src/src/cpp/language/compile_time.hpp:316``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-A11E76FA19**

.. code-block:: text

   const function may only call const functions; external resources are forbidden

来源：``src/src/cpp/language/compile_time.hpp:331``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-36E5002796**

.. code-block:: text

   handle is not available in const functions

来源：``src/src/cpp/language/compile_time.hpp:334``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-A3B6703075**

.. code-block:: text

   in const function  … :

来源：``src/src/cpp/language/compile_time.hpp:338``（``fail``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-C8E3F100A5**

.. code-block:: text

   const function cannot use free, throw or try

来源：``src/src/cpp/language/compile_time.hpp:374``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-FAC23A997A**

.. code-block:: text

   const evaluation cannot call non-const functions or external resources:

来源：``src/src/cpp/language/compile_time.hpp:399``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-8E8B5F111C**

.. code-block:: text

   const function did not return a value

来源：``src/src/cpp/language/compile_time.hpp:414``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-5E158F79BA**

.. code-block:: text

   const evaluation:  …  [auto= … ] …

来源：``src/src/cpp/language/compile_time.hpp:426``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-11ED25EA88**

.. code-block:: text

   ambiguous compile-time constructor

来源：``src/src/cpp/language/compile_time.hpp:444``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-75A5A7608C**

.. code-block:: text

   compile-time constructor is unavailable

来源：``src/src/cpp/language/compile_time.hpp:448``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-D3DA8D127F**

.. code-block:: text

   native string construction is not compile-time computable

来源：``src/src/cpp/language/compile_time.hpp:460``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-68DC597780**

.. code-block:: text

   value is not known at compile time:

来源：``src/src/cpp/language/compile_time.hpp:476``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-F82EE02B96**

.. code-block:: text

   const function may only call const functions

来源：``src/src/cpp/language/compile_time.hpp:545``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-67BEC2741B**

.. code-block:: text

   const function body is unavailable:

来源：``src/src/cpp/language/compile_time.hpp:549``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-F79257DCC5**

.. code-block:: text

   const method body is unavailable:

来源：``src/src/cpp/language/compile_time.hpp:560``（``throw SourceError``）。

原因：编译期调用的参数、接收者、函数体或可计算性不满足要求。

处理：提供可用源码与可确定的实例/参数；const 只读已有状态，init 不能声明为 const，运行时资源交给普通函数。

**DX-7A74CFE320**

.. code-block:: text

   const member receiver is not a known instance

来源：``src/src/cpp/language/compile_time.hpp:575``（``throw SourceError``）。

原因：编译期调用的参数、接收者、函数体或可计算性不满足要求。

处理：提供可用源码与可确定的实例/参数；const 只读已有状态，init 不能声明为 const，运行时资源交给普通函数。

**DX-3B3318C2C8**

.. code-block:: text

   instance member is not known at compile time:

来源：``src/src/cpp/language/compile_time.hpp:580``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-D9769A05A9**

.. code-block:: text

   unknown compile-time member:

来源：``src/src/cpp/language/compile_time.hpp:589``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-D162B82460**

.. code-block:: text

   const null body is unavailable

来源：``src/src/cpp/language/compile_time.hpp:629``（``throw SourceError``）。

原因：编译期调用的参数、接收者、函数体或可计算性不满足要求。

处理：提供可用源码与可确定的实例/参数；const 只读已有状态，init 不能声明为 const，运行时资源交给普通函数。

**DX-B2BC7F6E5C**

.. code-block:: text

   expression is not compile-time computable

来源：``src/src/cpp/language/compile_time.hpp:637``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-A6CCB9056F**

.. code-block:: text

   statement is not compile-time computable

来源：``src/src/cpp/language/compile_time.hpp:712``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-72AE2FBD59**

.. code-block:: text

   const call must be computable at compile time:  …   …    processing function:  …

来源：``src/src/cpp/language/compile_time.hpp:738``（``fail``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-345C1AFCC2**

.. code-block:: text

   unresolved compif reached optimizer

来源：``src/src/cpp/language/optimizer.cpp:350``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-FD19AC1604**

.. code-block:: text

   dimport library path must be a compile-time string literal

来源：``src/src/cpp/language/parser.cpp:287``（``error``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-64C4B61CF8**

.. code-block:: text

   init cannot be const

来源：``src/src/cpp/language/type_checker.cpp:49``（``throw SourceError``）。

原因：编译期调用的参数、接收者、函数体或可计算性不满足要求。

处理：提供可用源码与可确定的实例/参数；const 只读已有状态，init 不能声明为 const，运行时资源交给普通函数。

**DX-68C09511B8**

.. code-block:: text

   const function cannot modify str storage

来源：``src/src/cpp/language/type_checker.cpp:1717``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-AFFED8696D**

.. code-block:: text

   cannot assign const member:

来源：``src/src/cpp/language/type_checker.cpp:2720``（``throw SourceError``）。

原因：编译期调用的参数、接收者、函数体或可计算性不满足要求。

处理：提供可用源码与可确定的实例/参数；const 只读已有状态，init 不能声明为 const，运行时资源交给普通函数。

**DX-784C855A56**

.. code-block:: text

   inline asm is not allowed in const functions

来源：``src/src/cpp/language/type_checker.cpp:2887``（``throw SourceError``）。

原因：计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。

处理：使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。

**DX-C643675E47**

.. code-block:: text

   cannot assign const member:  … .

来源：``src/src/cpp/language/type_checker.cpp:2955``（``throw SourceError``）。

原因：编译期调用的参数、接收者、函数体或可计算性不满足要求。

处理：提供可用源码与可确定的实例/参数；const 只读已有状态，init 不能声明为 const，运行时资源交给普通函数。

数值运算
--------------------------------------------

**DX-7AA8D8A910**

.. code-block:: text

   invalid const floor division

来源：``src/src/cpp/language/compile_time.hpp:268``（``throw SourceError``）。

原因：除数为零，或整除/余数操作数不符合数值要求。

处理：运算前检查除数；整除和余数使用整数。对输入边界作显式校验，不依赖捕获原生保护信号继续执行。

**DX-3CB613BBBE**

.. code-block:: text

   invalid const arithmetic (overflow, division by zero or operand types)

来源：``src/src/cpp/language/compile_time.hpp:275``（``throw SourceError``）。

原因：除数为零，或整除/余数操作数不符合数值要求。

处理：运算前检查除数；整除和余数使用整数。对输入边界作显式校验，不依赖捕获原生保护信号继续执行。

**DX-8316C0C0B3**

.. code-block:: text

   floor division requires int operands

来源：``src/src/cpp/language/type_checker.cpp:2242``（``binary_error``）。

原因：除数为零，或整除/余数操作数不符合数值要求。

处理：运算前检查除数；整除和余数使用整数。对输入边界作显式校验，不依赖捕获原生保护信号继续执行。

**DX-F1785ABC4F**

.. code-block:: text

   division by zero

来源：``src/src/cpp/language/type_helpers.cpp:154``（``throw SourceError``）。

原因：除数为零，或整除/余数操作数不符合数值要求。

处理：运算前检查除数；整除和余数使用整数。对输入边界作显式校验，不依赖捕获原生保护信号继续执行。

**DX-B3015E6E7F**

.. code-block:: text

   floor division requires int operands

来源：``src/src/cpp/vm/vm_execute.cpp:528``（``throw SourceError``）。

原因：除数为零，或整除/余数操作数不符合数值要求。

处理：运算前检查除数；整除和余数使用整数。对输入边界作显式校验，不依赖捕获原生保护信号继续执行。

**DX-5EB32E9055**

.. code-block:: text

   modulo by zero

来源：``src/src/cpp/vm/vm_execute.cpp:735``（``throw SourceError``）。

原因：除数为零，或整除/余数操作数不符合数值要求。

处理：运算前检查除数；整除和余数使用整数。对输入边界作显式校验，不依赖捕获原生保护信号继续执行。

递归
--------------------------------------------

**DX-7699F2757E**

.. code-block:: text

   const evaluation exceeded recursion depth 32

来源：``src/src/cpp/language/compile_time.hpp:393``（``throw SourceError``）。

原因：函数递归深度超过执行器允许的上限。

处理：检查终止条件和输入递减是否有效；必要时改为循环或显式工作列表，跨库递归也受相同预算约束。

**DX-488AC024BA**

.. code-block:: text

   maximum function call depth exceeded

来源：``src/src/cpp/vm/vm_execute.cpp:21``（``throw SourceError``）。

原因：函数递归深度超过执行器允许的上限。

处理：检查终止条件和输入递减是否有效；必要时改为循环或显式工作列表，跨库递归也受相同预算约束。

全局常量
--------------------------------------------

**DX-E062E8FF25**

.. code-block:: text

   cyclic compile-time global initializer:

来源：``src/src/cpp/language/compile_time.hpp:467``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-F66C9D16D3**

.. code-block:: text

   global const initializer:

来源：``src/src/cpp/language/compile_time.hpp:852``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-AC869B45A2**

.. code-block:: text

   exported global const initializer must be a literal:

来源：``src/src/cpp/language/library.cpp:156``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-0B0E553F68**

.. code-block:: text

   global variable must be const

来源：``src/src/cpp/language/parser.cpp:427``（``error``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-64CB6447C4**

.. code-block:: text

   global const requires initializer

来源：``src/src/cpp/language/parser.cpp:432``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-A06A15D34A**

.. code-block:: text

   initializer must be a self-contained expression

来源：``src/src/cpp/language/type_checker.cpp:408``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-28B5EF6F71**

.. code-block:: text

   global variable must be const:

来源：``src/src/cpp/language/type_checker.cpp:490``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-9BDC1E44B8**

.. code-block:: text

   global const requires initializer:

来源：``src/src/cpp/language/type_checker.cpp:507``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-E5E33939D1**

.. code-block:: text

   global initializer type mismatch:

来源：``src/src/cpp/language/type_checker.cpp:525``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-F9C192C555**

.. code-block:: text

   cannot assign global const:

来源：``src/src/cpp/language/type_checker.cpp:2701``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

**DX-1BB51E4A00**

.. code-block:: text

   cannot free global const:

来源：``src/src/cpp/language/type_checker.cpp:2915``（``throw SourceError``）。

原因：全局声明的只读性、初始化方式或初始化表达式不符合规则。

处理：使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。

受控引用
--------------------------------------------

**DX-3DB55FFBD0**

.. code-block:: text

   @agree requires a local handle declaration

来源：``src/src/cpp/language/function.cpp:116``（``throw SourceError``）。

原因：局部引用的创建或释放位置不符合生命周期约束。

处理：使用 handle<T>(value) 创建局部 handle；成员由对象生命周期管理，free 的目标应符合语言允许的局部存储规则。

**DX-33C6714F00**

.. code-block:: text

   handle requires a target type

来源：``src/src/cpp/language/parser.cpp:150``（``error``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-1B7371D7BA**

.. code-block:: text

   @agree requires a local handle declaration

来源：``src/src/cpp/language/parser.cpp:616``（``error``）。

原因：局部引用的创建或释放位置不符合生命周期约束。

处理：使用 handle<T>(value) 创建局部 handle；成员由对象生命周期管理，free 的目标应符合语言允许的局部存储规则。

**DX-0FBA9FEAC7**

.. code-block:: text

   handle requires a non-handle, non-void target type

来源：``src/src/cpp/language/type.cpp:105``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-6802581D3B**

.. code-block:: text

   fhandle requires an explicit return type

来源：``src/src/cpp/language/type.cpp:120``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-FE7F10E8A8**

.. code-block:: text

   handle cannot be stored as a member:  … .

来源：``src/src/cpp/language/type_checker.cpp:225``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-0530FF0F42**

.. code-block:: text

   handle cannot be a method return type:

来源：``src/src/cpp/language/type_checker.cpp:289``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-C5899A6624**

.. code-block:: text

   handle cannot be stored as a global:

来源：``src/src/cpp/language/type_checker.cpp:496``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-3CE1DF20A1**

.. code-block:: text

   handle cannot be a function return type:

来源：``src/src/cpp/language/type_checker.cpp:576``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-9B83EAAEDF**

.. code-block:: text

   @agree requires an owned local handle declaration

来源：``src/src/cpp/language/type_checker.cpp:656``（``throw SourceError``）。

原因：局部引用的创建或释放位置不符合生命周期约束。

处理：使用 handle<T>(value) 创建局部 handle；成员由对象生命周期管理，free 的目标应符合语言允许的局部存储规则。

**DX-B6D9273752**

.. code-block:: text

   handle requires a known target type

来源：``src/src/cpp/language/type_checker.cpp:1385``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-DAAB15BDC3**

.. code-block:: text

   handle target type mismatch: expected

来源：``src/src/cpp/language/type_checker.cpp:1387``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-D9997A28A5**

.. code-block:: text

   dereference requires a handle

来源：``src/src/cpp/language/type_checker.cpp:1394``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-11DD723867**

.. code-block:: text

   is restricted to the handle operator

来源：``src/src/cpp/language/type_checker.cpp:1747``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-94FCBA82CE**

.. code-block:: text

   handle.agree was removed; use @agree(function) before the handle declaration

来源：``src/src/cpp/language/type_checker.cpp:1749``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-2658AFDF08**

.. code-block:: text

   handle.free takes no arguments

来源：``src/src/cpp/language/type_checker.cpp:1754``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-04E1DA8CCA**

.. code-block:: text

   handle.point requires one object

来源：``src/src/cpp/language/type_checker.cpp:1760``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-994B116C33**

.. code-block:: text

   handle.point target type mismatch

来源：``src/src/cpp/language/type_checker.cpp:1762``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-BD5B3D6774**

.. code-block:: text

   function is not allowed to write through handle:

来源：``src/src/cpp/language/type_checker.cpp:2696``（``throw SourceError``）。

原因：handle 的目标、操作者、写授权或存储位置违反引用规则。

处理：目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。

**DX-938ED49D5D**

.. code-block:: text

   local handle must be created with handle<T>(value):

来源：``src/src/cpp/language/type_checker.cpp:2864``（``throw SourceError``）。

原因：局部引用的创建或释放位置不符合生命周期约束。

处理：使用 handle<T>(value) 创建局部 handle；成员由对象生命周期管理，free 的目标应符合语言允许的局部存储规则。

**DX-E3682AFE7A**

.. code-block:: text

   cannot free a member variable:

来源：``src/src/cpp/language/type_checker.cpp:2912``（``throw SourceError``）。

原因：局部引用的创建或释放位置不符合生命周期约束。

处理：使用 handle<T>(value) 创建局部 handle；成员由对象生命周期管理，free 的目标应符合语言允许的局部存储规则。

注解
--------------------------------------------

**DX-0F6F811EE9**

.. code-block:: text

   branch annotation requires if or while

来源：``src/src/cpp/language/function.cpp:120``（``throw SourceError``）。

原因：注解名称、位置、重复项或冷热/分支提示相互冲突。

处理：只使用已支持的注解，将其放在允许的函数或语句之前；同一位置不要同时声明相反提示。

**DX-67A4ECE0D7**

.. code-block:: text

   declaration annotations require a function or class

来源：``src/src/cpp/language/parser.cpp:368``（``error``）。

原因：注解名称、位置、重复项或冷热/分支提示相互冲突。

处理：只使用已支持的注解，将其放在允许的函数或语句之前；同一位置不要同时声明相反提示。

**DX-76360B5F6A**

.. code-block:: text

   class annotation must be @database or @datamove

来源：``src/src/cpp/language/parser.cpp:372``（``throw SourceError``）。

原因：注解名称、位置、重复项或冷热/分支提示相互冲突。

处理：只使用已支持的注解，将其放在允许的函数或语句之前；同一位置不要同时声明相反提示。

**DX-0CB4298DCC**

.. code-block:: text

   unknown annotation: @

来源：``src/src/cpp/language/parser.cpp:516``（``throw SourceError``）。

原因：注解名称、位置、重复项或冷热/分支提示相互冲突。

处理：只使用已支持的注解，将其放在允许的函数或语句之前；同一位置不要同时声明相反提示。

**DX-7E6673D8A2**

.. code-block:: text

   data annotations require a function or class declaration

来源：``src/src/cpp/language/parser.cpp:607``（``throw SourceError``）。

原因：注解名称、位置、重复项或冷热/分支提示相互冲突。

处理：只使用已支持的注解，将其放在允许的函数或语句之前；同一位置不要同时声明相反提示。

**DX-304183F2FE**

.. code-block:: text

   statement annotations require if, while or a block

来源：``src/src/cpp/language/parser.cpp:619``（``error``）。

原因：注解名称、位置、重复项或冷热/分支提示相互冲突。

处理：只使用已支持的注解，将其放在允许的函数或语句之前；同一位置不要同时声明相反提示。

函数声明
--------------------------------------------

**DX-CE030063E4**

.. code-block:: text

   duplicate or conflicting function visibility:

来源：``src/src/cpp/language/function.cpp:167``（``throw SourceError``）。

原因：函数头缺少唯一返回类型，或存在重复/互斥修饰符。

处理：冒号后到参数表前允许任意顺序，但返回类型只能出现一次；public/private/override 互斥，static 不与 private/override 组合。

**DX-E9234E4564**

.. code-block:: text

   duplicate function modifier:

来源：``src/src/cpp/language/function.cpp:177``（``throw SourceError``）。

原因：函数头缺少唯一返回类型，或存在重复/互斥修饰符。

处理：冒号后到参数表前允许任意顺序，但返回类型只能出现一次；public/private/override 互斥，static 不与 private/override 组合。

**DX-E6D1128C37**

.. code-block:: text

   expected a function modifier or '(' after return type

来源：``src/src/cpp/language/function.cpp:183``（``error``）。

原因：函数头缺少唯一返回类型，或存在重复/互斥修饰符。

处理：冒号后到参数表前允许任意顺序，但返回类型只能出现一次；public/private/override 互斥，static 不与 private/override 组合。

**DX-07832BFCEE**

.. code-block:: text

   function return type is required after ':'

来源：``src/src/cpp/language/function.cpp:189``（``error``）。

原因：函数头缺少唯一返回类型，或存在重复/互斥修饰符。

处理：冒号后到参数表前允许任意顺序，但返回类型只能出现一次；public/private/override 互斥，static 不与 private/override 组合。

**DX-2113C3590B**

.. code-block:: text

   static cannot be combined with private or override

来源：``src/src/cpp/language/function.cpp:191``（``error``）。

原因：函数头缺少唯一返回类型，或存在重复/互斥修饰符。

处理：冒号后到参数表前允许任意顺序，但返回类型只能出现一次；public/private/override 互斥，static 不与 private/override 组合。

文本容量
--------------------------------------------

**DX-86BCA22611**

.. code-block:: text

   string literal exceeds compiler size limit

来源：``src/src/cpp/language/lexer.cpp:310``（``throw SourceError``）。

原因：文本长度超过 str 或该转换接口的容量。

处理：按字节数而非屏幕字符数检查长度；将大文本分块处理，遵守转换及内插构建时的容量限制。

**DX-009163403C**

.. code-block:: text

   native string length is invalid

来源：``src/src/cpp/runtime/native_stdlib.cpp:170``（``require``）。

原因：文本长度超过 str 或该转换接口的容量。

处理：按字节数而非屏幕字符数检查长度；将大文本分块处理，遵守转换及内插构建时的容量限制。

**DX-A9B8F3A4CC**

.. code-block:: text

   dynamic str result exceeds allocation limit

来源：``src/src/cpp/runtime/native_stdlib.cpp:525``（``require``）。

原因：文本长度超过 str 或该转换接口的容量。

处理：按字节数而非屏幕字符数检查长度；将大文本分块处理，遵守转换及内插构建时的容量限制。

**DX-9C4509D702**

.. code-block:: text

   str value exceeds runtime size limit

来源：``src/src/cpp/vm/vm_execute.cpp:665``（``throw SourceError``）。

原因：文本长度超过 str 或该转换接口的容量。

处理：按字节数而非屏幕字符数检查长度；将大文本分块处理，遵守转换及内插构建时的容量限制。

**DX-869B5B03E8**

.. code-block:: text

   manual instruction exceeds frame stack limit

来源：``src/src/cpp/vm/vm_execute.cpp:972``（``error``）。

原因：文本长度超过 str 或该转换接口的容量。

处理：按字节数而非屏幕字符数检查长度；将大文本分块处理，遵守转换及内插构建时的容量限制。

原生接口输入
--------------------------------------------

**DX-3E98FF4306**

.. code-block:: text

   unsupported C extension type in header:

来源：``src/src/cpp/language/library.cpp:441``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-298D16B7FE**

.. code-block:: text

   cannot open C extension header:

来源：``src/src/cpp/language/library.cpp:452``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-9924061E8A**

.. code-block:: text

   C extension header contains no AXIOM_C_EXPORT or extern "C" declarations:

来源：``src/src/cpp/language/library.cpp:486``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-73FDEDCE30**

.. code-block:: text

   C extension dynamic library missing for import:

来源：``src/src/cpp/language/library.cpp:683``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-D8A0500CDA**

.. code-block:: text

   C extension header missing for import:

来源：``src/src/cpp/language/library.cpp:686``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-F3F0D4E1D4**

.. code-block:: text

   conflicting C extension imports:

来源：``src/src/cpp/language/library.cpp:693``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-2B84F9BDCA**

.. code-block:: text

   native integer argument required

来源：``src/src/cpp/runtime/native_stdlib.cpp:153``（``require``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-64358F32A7**

.. code-block:: text

   native str is null

来源：``src/src/cpp/runtime/native_stdlib.cpp:169``（``require``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-0F07876651**

.. code-block:: text

   native str argument required

来源：``src/src/cpp/runtime/native_stdlib.cpp:175``（``require``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-46A9659D38**

.. code-block:: text

   native object argument required

来源：``src/src/cpp/runtime/native_stdlib.cpp:180``（``require``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-64115C4B9A**

.. code-block:: text

   native List argument required

来源：``src/src/cpp/runtime/native_stdlib.cpp:219``（``require``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-9129EB30EB**

.. code-block:: text

   dynamic bool argument required

来源：``src/src/cpp/runtime/native_stdlib.cpp:503``（``require``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-751EC2BC93**

.. code-block:: text

   bool argument required

来源：``src/src/cpp/runtime/native_stdlib.cpp:1195``（``require``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-123E1CCCF0**

.. code-block:: text

   argc cannot be negative

来源：``src/src/cpp/runtime/runtime.cpp:96``（``throw axiom::SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-DD733AF635**

.. code-block:: text

   argv is null

来源：``src/src/cpp/runtime/runtime.cpp:98``（``throw axiom::SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-A3525258ED**

.. code-block:: text

   argv contains a null argument

来源：``src/src/cpp/runtime/runtime.cpp:103``（``throw axiom::SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-3954D95780**

.. code-block:: text

   cannot load C extension DLL:

来源：``src/src/cpp/vm/vm.cpp:63``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-5D92D61EC4**

.. code-block:: text

   cannot load C extension shared object:

来源：``src/src/cpp/vm/vm.cpp:69``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-65566A2601**

.. code-block:: text

   invalid C extension dependency:

来源：``src/src/cpp/vm/vm.cpp:142``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-DE4AD97EBB**

.. code-block:: text

   unlinked external function:

来源：``src/src/cpp/vm/vm_execute.cpp:44``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-4011CFFD8D**

.. code-block:: text

   object value required

来源：``src/src/cpp/vm/vm_execute.cpp:153``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-51F1975DD6**

.. code-block:: text

   C extension byte argument is out of range

来源：``src/src/cpp/vm/vm_library.cpp:34``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-C90981E5CB**

.. code-block:: text

   C extension returned a null string

来源：``src/src/cpp/vm/vm_library.cpp:55``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-35CD119D6A**

.. code-block:: text

   C extension crashed during FFI call

来源：``src/src/cpp/vm/vm_library.cpp:115``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-7F2D797AB1**

.. code-block:: text

   C extensions support at most four parameters

来源：``src/src/cpp/vm/vm_library.cpp:127``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-E96A921C70**

.. code-block:: text

   unsupported C extension parameter type code

来源：``src/src/cpp/vm/vm_library.cpp:144``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-8CD3DAA1A7**

.. code-block:: text

   C extension library is not loaded:

来源：``src/src/cpp/vm/vm_library.cpp:247``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-49FBCF2A97**

.. code-block:: text

   invalid C extension symbol:

来源：``src/src/cpp/vm/vm_library.cpp:257``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-F50E9E7948**

.. code-block:: text

   C extension shorthand symbol is not exported:

来源：``src/src/cpp/vm/vm_library.cpp:267``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-98D60957A8**

.. code-block:: text

   invalid C extension signature:

来源：``src/src/cpp/vm/vm_library.cpp:270``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-250B0C1370**

.. code-block:: text

   unsupported C extension return type:

来源：``src/src/cpp/vm/vm_library.cpp:287``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

**DX-E596E6E178**

.. code-block:: text

   string object required

来源：``src/src/cpp/vm/vm_native.cpp:52``（``throw SourceError``）。

原因：宿主参数、扩展链接或运行时值布局不符合接口的输入契约。

处理：核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。

类型类别
--------------------------------------------

**DX-8E6766280E**

.. code-block:: text

   unknown type qualifier

来源：``src/src/cpp/language/parser.cpp:136``（``error``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-1786600A01**

.. code-block:: text

   type qualifier cannot prefix this type

来源：``src/src/cpp/language/parser.cpp:232``（``error``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-D90FD2BEA2**

.. code-block:: text

   custom type name is empty

来源：``src/src/cpp/language/type.cpp:25``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-51A2CB06E8**

.. code-block:: text

   type$ requires a built-in type:

来源：``src/src/cpp/language/type_checker.cpp:193``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-C5164E50D9**

.. code-block:: text

   enum$ requires an enum type:

来源：``src/src/cpp/language/type_checker.cpp:201``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-8FF7AED93A**

.. code-block:: text

   unknown type qualifier:

来源：``src/src/cpp/language/type_checker.cpp:203``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-B0290E1170**

.. code-block:: text

   member cannot have void type:  … .

来源：``src/src/cpp/language/type_checker.cpp:222``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-300814730C**

.. code-block:: text

   parameter cannot have void type:

来源：``src/src/cpp/language/type_checker.cpp:296``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-E18F74DAC2**

.. code-block:: text

   global variable cannot have void type:

来源：``src/src/cpp/language/type_checker.cpp:493``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-5AFBA3FF77**

.. code-block:: text

   non-type space cannot be used as a global value type:

来源：``src/src/cpp/language/type_checker.cpp:503``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-7B65F6E134**

.. code-block:: text

   type$ names a type and cannot be called:

来源：``src/src/cpp/language/type_checker.cpp:1445``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-E78FE373CA**

.. code-block:: text

   enum$ names an enum and cannot be called:

来源：``src/src/cpp/language/type_checker.cpp:1447``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-4EB65EA57D**

.. code-block:: text

   space is not a constructible type:

来源：``src/src/cpp/language/type_checker.cpp:1504``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-800924E3DE**

.. code-block:: text

   array element cannot have void type

来源：``src/src/cpp/language/type_checker.cpp:1936``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-1B8788C41E**

.. code-block:: text

   type$ cannot select a member:

来源：``src/src/cpp/language/type_checker.cpp:2111``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-D51193A2D8**

.. code-block:: text

   enum$ requires an enum:

来源：``src/src/cpp/language/type_checker.cpp:2115``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-5C4F21BDFB**

.. code-block:: text

   unknown type qualifier:

来源：``src/src/cpp/language/type_checker.cpp:2117``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-128C097900**

.. code-block:: text

   void expression cannot be used as an operand

来源：``src/src/cpp/language/type_checker.cpp:2247``（``binary_error``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-DBD9AC9A95**

.. code-block:: text

   variable cannot have void type:

来源：``src/src/cpp/language/type_checker.cpp:2834``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-C71733F5BA**

.. code-block:: text

   void expression cannot initialize auto variable:

来源：``src/src/cpp/language/type_checker.cpp:2843``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-5FC2E84617**

.. code-block:: text

   non-type space cannot be used as a value type:

来源：``src/src/cpp/language/type_checker.cpp:2854``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

**DX-B4ECF5643F**

.. code-block:: text

   switch value cannot be void

来源：``src/src/cpp/language/type_checker.cpp:3230``（``throw SourceError``）。

原因：void、非类型空间或类型限定符被用于不合适的位置。

处理：变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。

名称来源
--------------------------------------------

**DX-043B3C653C**

.. code-block:: text

   $ does not name a  … argv … parameter:  … local variable:

来源：``src/src/cpp/language/type_checker.cpp:840``（``throw SourceError``）。

原因：限定符选择的名称不属于所指定的参数表、局部、成员或库范围。

处理：根据实际声明选择 local$/argv$/member$/namespace$/static$/lib_名称$，不要用变量限定符选择错误类别的函数。

**DX-4E2EECEA8C**

.. code-block:: text

   $ cannot select a function:

来源：``src/src/cpp/language/type_checker.cpp:1451``（``throw SourceError``）。

原因：限定符选择的名称不属于所指定的参数表、局部、成员或库范围。

处理：根据实际声明选择 local$/argv$/member$/namespace$/static$/lib_名称$，不要用变量限定符选择错误类别的函数。

函数查找
--------------------------------------------

**DX-11B8C74A09**

.. code-block:: text

   no matching function address: :: …  for  …

来源：``src/src/cpp/language/type_checker.cpp:986``（``throw SourceError``）。

原因：当前作用域或限定空间中没有匹配的函数/方法签名。

处理：检查函数是否声明、导入以及可访问；核对完整参数数量和类型，并使用正确的调用来源限定符。

**DX-8016131750**

.. code-block:: text

   $ … no matching function for qualifier

来源：``src/src/cpp/language/type_checker.cpp:1488``（``throw SourceError``）。

原因：当前作用域或限定空间中没有匹配的函数/方法签名。

处理：检查函数是否声明、导入以及可访问；核对完整参数数量和类型，并使用正确的调用来源限定符。

**DX-DAF5C0FDB7**

.. code-block:: text

   no matching method:

来源：``src/src/cpp/language/type_checker.cpp:1661``（``throw SourceError``）。

原因：当前作用域或限定空间中没有匹配的函数/方法签名。

处理：检查函数是否声明、导入以及可访问；核对完整参数数量和类型，并使用正确的调用来源限定符。

**DX-D36BACEB21**

.. code-block:: text

   undefined function:

来源：``src/src/cpp/language/type_checker.cpp:1685``（``throw SourceError``）。

原因：当前作用域或限定空间中没有匹配的函数/方法签名。

处理：检查函数是否声明、导入以及可访问；核对完整参数数量和类型，并使用正确的调用来源限定符。

**DX-951330E6ED**

.. code-block:: text

   . … no matching method:

来源：``src/src/cpp/language/type_checker.cpp:1898``（``throw SourceError``）。

原因：当前作用域或限定空间中没有匹配的函数/方法签名。

处理：检查函数是否声明、导入以及可访问；核对完整参数数量和类型，并使用正确的调用来源限定符。

**DX-4474F14CD2**

.. code-block:: text

   dynamic library has no matching function:

来源：``src/src/cpp/vm/vm_library.cpp:233``（``throw SourceError``）。

原因：当前作用域或限定空间中没有匹配的函数/方法签名。

处理：检查函数是否声明、导入以及可访问；核对完整参数数量和类型，并使用正确的调用来源限定符。

运算类型
--------------------------------------------

**DX-F9E7B84BCB**

.. code-block:: text

   compound update result must match target type:

来源：``src/src/cpp/language/type_checker.cpp:1347``（``throw SourceError``）。

原因：运算的实际值类别或复合赋值结果与目标类型不一致。

处理：核对数值/布尔/文本类别及操作符返回值；复合赋值的结果必须能保存在原目标类型中。

**DX-E23B3B6493**

.. code-block:: text

   numeric value required

来源：``src/src/cpp/language/type_helpers.cpp:120``（``throw SourceError``）。

原因：运算的实际值类别或复合赋值结果与目标类型不一致。

处理：核对数值/布尔/文本类别及操作符返回值；复合赋值的结果必须能保存在原目标类型中。

**DX-FD7B765BA3**

.. code-block:: text

   bool operands required

来源：``src/src/cpp/vm/vm_execute.cpp:655``（``throw SourceError``）。

原因：运算的实际值类别或复合赋值结果与目标类型不一致。

处理：核对数值/布尔/文本类别及操作符返回值；复合赋值的结果必须能保存在原目标类型中。

**DX-9F971F3B6E**

.. code-block:: text

   string operands must have the same type

来源：``src/src/cpp/vm/vm_execute.cpp:660``（``throw SourceError``）。

原因：运算的实际值类别或复合赋值结果与目标类型不一致。

处理：核对数值/布尔/文本类别及操作符返回值；复合赋值的结果必须能保存在原目标类型中。

只读与权限
--------------------------------------------

**DX-633C4901BB**

.. code-block:: text

   cannot mutate const List:

来源：``src/src/cpp/language/type_checker.cpp:1808``（``throw SourceError``）。

原因：代码尝试修改只读变量、属性或受保护状态。

处理：保留 const 和只读约束；创建可变副本，或通过类型公开的合法写接口更新。

**DX-999EB84F91**

.. code-block:: text

   cannot assign const:

来源：``src/src/cpp/language/type_checker.cpp:2704``（``throw SourceError``）。

原因：代码尝试修改只读变量、属性或受保护状态。

处理：保留 const 和只读约束；创建可变副本，或通过类型公开的合法写接口更新。

**DX-C9047720A6**

.. code-block:: text

   Error.message is read-only inside catch

来源：``src/src/cpp/language/type_checker.cpp:2711``（``throw SourceError``）。

原因：代码尝试修改只读变量、属性或受保护状态。

处理：保留 const 和只读约束；创建可变副本，或通过类型公开的合法写接口更新。

**DX-89C02AC2D3**

.. code-block:: text

   container.type is read-only

来源：``src/src/cpp/language/type_checker.cpp:2714``（``throw SourceError``）。

原因：代码尝试修改只读变量、属性或受保护状态。

处理：保留 const 和只读约束；创建可变副本，或通过类型公开的合法写接口更新。

**DX-856DE4BE79**

.. code-block:: text

   cannot modify const array:

来源：``src/src/cpp/language/type_checker.cpp:2732``（``throw SourceError``）。

原因：代码尝试修改只读变量、属性或受保护状态。

处理：保留 const 和只读约束；创建可变副本，或通过类型公开的合法写接口更新。

**DX-4CB1C51E3B**

.. code-block:: text

   cannot modify const array:

来源：``src/src/cpp/language/type_checker.cpp:2965``（``throw SourceError``）。

原因：代码尝试修改只读变量、属性或受保护状态。

处理：保留 const 和只读约束；创建可变副本，或通过类型公开的合法写接口更新。

控制语句
--------------------------------------------

**DX-720D7DD13B**

.. code-block:: text

   compif condition is not compile-time computable

来源：``src/src/cpp/language/type_checker.cpp:2824``（``throw SourceError``）。

原因：条件不是 bool，或跳出/继续语句不在允许的控制结构内。

处理：显式产生布尔条件；把 break 放在循环或 switch 中，把 continue 放在循环中，并检查花括号范围。

**DX-7B3DF4763C**

.. code-block:: text

   compif condition must be bool

来源：``src/src/cpp/language/type_checker.cpp:3151``（``throw SourceError``）。

原因：条件不是 bool，或跳出/继续语句不在允许的控制结构内。

处理：显式产生布尔条件；把 break 放在循环或 switch 中，把 continue 放在循环中，并检查花括号范围。

**DX-E7E997E141**

.. code-block:: text

   if condition must be bool

来源：``src/src/cpp/language/type_checker.cpp:3182``（``throw SourceError``）。

原因：条件不是 bool，或跳出/继续语句不在允许的控制结构内。

处理：显式产生布尔条件；把 break 放在循环或 switch 中，把 continue 放在循环中，并检查花括号范围。

**DX-78F7ED8291**

.. code-block:: text

   while condition must be bool

来源：``src/src/cpp/language/type_checker.cpp:3205``（``throw SourceError``）。

原因：条件不是 bool，或跳出/继续语句不在允许的控制结构内。

处理：显式产生布尔条件；把 break 放在循环或 switch 中，把 continue 放在循环中，并检查花括号范围。

**DX-76D96479AB**

.. code-block:: text

   break outside loop or switch

来源：``src/src/cpp/language/type_checker.cpp:3223``（``throw SourceError``）。

原因：条件不是 bool，或跳出/继续语句不在允许的控制结构内。

处理：显式产生布尔条件；把 break 放在循环或 switch 中，把 continue 放在循环中，并检查花括号范围。

**DX-39F3486491**

.. code-block:: text

   continue outside loop

来源：``src/src/cpp/language/type_checker.cpp:3226``（``throw SourceError``）。

原因：条件不是 bool，或跳出/继续语句不在允许的控制结构内。

处理：显式产生布尔条件；把 break 放在循环或 switch 中，把 continue 放在循环中，并检查花括号范围。

配置文本
--------------------------------------------

**DX-93CE36CDE5**

.. code-block:: text

   unfinished INI escape

来源：``src/src/cpp/runtime/native_system.cpp:78``（``throw Error``）。

原因：配置字段或文本指针包含不被接口接受的空值或转义。

处理：提供非空有效指针，核对 INI 的转义和 NUL 限制；先以最小键值对验证输入。

**DX-DCB0411CD1**

.. code-block:: text

   invalid INI escape

来源：``src/src/cpp/runtime/native_system.cpp:93``（``throw Error``）。

原因：配置字段或文本指针包含不被接口接受的空值或转义。

处理：提供非空有效指针，核对 INI 的转义和 NUL 限制；先以最小键值对验证输入。

**DX-ED605A807B**

.. code-block:: text

   INI value contains NUL

来源：``src/src/cpp/runtime/native_system.cpp:392``（``throw Error``）。

原因：配置字段或文本指针包含不被接口接受的空值或转义。

处理：提供非空有效指针，核对 INI 的转义和 NUL 限制；先以最小键值对验证输入。

**DX-B5999520B8**

.. code-block:: text

   null text argument

来源：``src/src/cpp/runtime/native_system_abi.cpp:20``（``throw axiom::native_system::Error``）。

原因：配置字段或文本指针包含不被接口接受的空值或转义。

处理：提供非空有效指针，核对 INI 的转义和 NUL 限制；先以最小键值对验证输入。

系统界面
--------------------------------------------

**DX-9F69B9A081**

.. code-block:: text

   invalid MessageBox kind

来源：``src/src/cpp/runtime/native_system_abi.cpp:74``（``error_text assignment``）。

原因：消息框参数无效，或当前环境没有可用的图形会话/对话框后端。

处理：确认 kind 在 0 到 3 的范围内并读取 system_error()；无图形会话时使用命令行反馈，不反复启动同一失败的界面调用。

**DX-4789358C2D**

.. code-block:: text

   no graphical session or dialog backend available … MessageBox failed

来源：``src/src/cpp/runtime/native_system_abi.cpp:80``（``error_text assignment``）。

原因：消息框参数无效，或当前环境没有可用的图形会话/对话框后端。

处理：确认 kind 在 0 到 3 的范围内并读取 system_error()；无图形会话时使用命令行反馈，不反复启动同一失败的界面调用。

调试映射
--------------------------------------------

**DX-1673307CBD**

.. code-block:: text

   source has changed since compilation

来源：``src/tool/axiom_debug.cpp:587``（``throw std::runtime_error``）。

原因：源文件与编译产物不匹配，或没有可用的调试行记录。

处理：提供编译时使用的源文件，重新生成配套 AXBIN/AXDB；需要调试记录的位置使用 @debug。

**DX-E42F742BE7**

.. code-block:: text

   source line is unavailable

来源：``src/tool/axiom_debug.cpp:591``（``throw std::runtime_error``）。

原因：源文件与编译产物不匹配，或没有可用的调试行记录。

处理：提供编译时使用的源文件，重新生成配套 AXBIN/AXDB；需要调试记录的位置使用 @debug。

**DX-680C0E744C**

.. code-block:: text

   no debug records for this source

来源：``src/tool/axiom_debug.cpp:608``（``throw std::runtime_error``）。

原因：源文件与编译产物不匹配，或没有可用的调试行记录。

处理：提供编译时使用的源文件，重新生成配套 AXBIN/AXDB；需要调试记录的位置使用 @debug。
