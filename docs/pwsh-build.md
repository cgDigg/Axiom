# PowerShell 7 构建入口

1.10.0 总构建也可从根目录运行 `pwsh -File build.ps1 -Jobs 8`，Linux/macOS 提供 `bash build.sh 8`。
两者都自动构建单个 `AxiomStd` 共享库，再调用 `src/std/compile.ps1` 编译 Axiom 封装，然后测试、安装、清理缓存。Linux/macOS 也需要 PowerShell 7（`pwsh`）。
封装源文件列表只由 `compile.ps1` 管理，CMake 不再硬编码 `system.ax` 或 `string.ax`。总构建传入本次生成的编译器、独立产物目录和 C++ 头文件目录；脚本失败会中止构建，不会静默跳过源码错误。安装收集产物目录中的 `.axbin`、`.symbol` 和 `.axdb` 文件。独立运行脚本仍默认输出到 `src/std`。
`system.ax` 不存在时，不注册依赖它的 VM/AOT 专属测试；其他标准库测试继续运行。
构建顺序为：全部原生 SDK、工具和测试程序编译链接完成，再调用标准库脚本，最后运行测试和安装。原生目标仍可并行构建，但标准库不会与它们交错执行；直接构建 `axiom_system_library` 目标也遵循此顺序。
详细平台依赖与部署见 [系统标准库教程](rst/system-library.rst)。下面保留早期入口的背景说明。

运行 `pwsh -NoProfile -File src/build.ps1` 构建语言工具，`-Jobs 8` 指定并行数，`-Check` 仅检查环境。
工具工程使用 `tools-refuse/build.ps1`；当前 `src/std/build.bat` 对应的新入口是 `src/std/compile.ps1`。
文档使用 `pwsh -File docs/make/docs/make.ps1 html`，支持 `-SphinxOptions` 参数数组。

按本次“只添加、不恢复、不提交”的要求，旧 BAT 保留不变，已删除的 BAT 不恢复。
新增入口不清空 dist，使用独立 `build-pwsh` 缓存，并通过独占锁防止并发清理；失败保留缓存供诊断，成功安装后删除缓存。
不会自动编译已经删除的实体标准库文件，也不会执行旧 BAT 中的 `axiomec` 拼写错误命令。

缺少 `axiom_process` 目标时不注册进程扩展测试；标准库打包测试还要求其构建脚本存在。
缺少 text/numbers/collections 源码时，两个实体标准库测试明确标记为禁用，不计为通过。
其余编译器、VM、AOT 测试仍正常执行。虚拟 std 库不受实体包装源码缺失影响。

检查脚本：`pwsh -File src/tools/tests/pwsh_build_test.ps1`。
