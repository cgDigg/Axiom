# AsmJit 源码依赖

`src/cmake/AsmJit.cmake` 直接编译 `src/libs/asmjit` 中的实现并建立静态目标
`axiom_asmjit`，不使用旁边已有的 `asmjit.dll` 或导入库。头文件和实现始终配套，
未来运行器不需要额外部署 AsmJit DLL。

`asmjit_source_execution` 在 x86/x64 上生成并执行 `mov/add/ret`，检查结果 42，
并释放可执行内存；它不调用 Axiom VM。非 x86 平台会明确跳过此 x86 冒烟测试。

已增加混合执行器和五种注解。支持的无参数标量函数使用真实机器码，其他函数整体回退 VM。
`axiom-debug input.axbin --source source.ax` 解析同名 `.axdb`，显示源码与字节码映射。
支持范围和限制见 `docs/rst/annotations-and-jit.rst`；库冒烟测试并不代表所有字节码都已支持 JIT。

Windows 原生 AOT 测试通过调试事件观察故意触发的异常，避免系统崩溃对话框导致超时。
第一次机会异常仍交给程序处理；只有未处理异常才按原异常码结束测试进程，正常程序仍检查实际返回值。
