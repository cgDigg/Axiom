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

生成的动态库名为 `AxiomStd`。原有 `Win` 动态扩展仍作为单独目标构建。
