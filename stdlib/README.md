# Axiom 实体标准库

这里提供独立于编译器和虚拟机的 C++20 实体标准库。它可以单独构建并链接到原生
程序，不需要 Axiom VM。

主要接口位于 `include/axiom/entity.hpp`：

- `Axiom::Std::String`：实体字符串；
- `Axiom::Std::File`：文本和二进制文件；
- `Axiom::Std::List<T>`：强类型动态数组，编译期禁止嵌套 `List`；
- `Axiom::Std::Io`：输入输出；
- `Axiom::Std::Object`：显式类型转换；
- `Axiom::Std::Cpp`：数学与数值转换函数。

实体 C++ 接口中，Axiom 语言的 `List.new`/`List.delete` 分别写作
`List::append`/`List::erase`，以避开 C++ 关键字。

构建与测试：

```powershell
cmake -S stdlib -B stdlib/build -A x64
cmake --build stdlib/build --config Release
ctest --test-dir stdlib/build -C Release --output-on-failure
```

1.10.0 将实体类型、MessageBox、INI 配置和 AOT 原生实现统一到动态库 `AxiomStd`，不再另建 `AxiomNative` 或 `AxiomSystem`，也不提供静态标准库。Windows `.lib` 仅为导入库。

从仓库根目录执行 `pwsh -File build.ps1 -Jobs 8` 或 `bash build.sh 8`，会同时编译 C++ 库和 Axiom 的 `std` 封装、运行测试并安装。
新 C++ 接口为 `include/axiom/system.hpp`，Axiom 使用 `from std import system;`。
完整接口、平台依赖及部署方式见 [系统标准库教程](../docs/rst/system-library.rst) 和 [1.10.0 更新说明](../docs/version/1.10.0.md)。
