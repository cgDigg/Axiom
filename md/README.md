# Axiom 语言与工具链文档

Axiom 是一门静态类型语言。源文件使用 `.ax`，编译器生成 `.axbin` 字节码，虚拟机直接执行字节码而不依赖源文件。

## 快速开始

```powershell
src\build.bat
src\dist\bin\axiomc.exe program.ax -o program.axbin
src\dist\bin\axiom.exe program.axbin
src\dist\bin\axbin-dump.exe program.axbin
```

`main` 返回的 `int` 或 `byte` 会成为运行器的进程退出码；`void` 对应退出码 `0`。

## 语言规范

- [类型系统](类型.md)：内置类型、空间类型、数组与 `const`。
- [命名规范](命名规范.md)：ASCII 标识符和大小写规则。
- [变量](变量.md)：声明、赋值、确定初始化与 `free`。
- [全局常量](../docs/rst/global-constants.rst)：模块级只读变量及初始化规则。
- [数组](数组.md)：定长数组、逐元素初始化、索引与 `.size()`。
- [运算规则](运算规则.md)：算术、字符串拼接、优先级与注释。
- [条件式](条件式.md)：比较、逻辑运算和短路求值。
- [语句](语句.md)：分支、循环、选择、异常和返回。
- [函数](函数.md)：声明、调用、重载、`void` 和入口函数。
- [inline 与 const 函数](inline和const.md)：内联、编译期求值、只读类方法、泛型、限制和常见报错。
- [调用者限定符](../docs/rst/caller-qualifiers.rst)：使用 `local$`、`member$`、`namespace$`、`static$`、`lib_x$` 与 `argv$` 消除名称二义性。
- [空间](空间.md)：成员、方法、`init`、权限、静态成员和继承。
- [命名空间](命名空间.md)：限定名称与内部名称改写。

## 编译与链接

- [库与标准库](库.md)：`import/export`、`.symbol`、原生库和 C 扩展。
- [实体标准库](实体标准库.md)：`std::Int`、`std::File`、`std::List<T>` 及系统包装。
- [实用标准库](实用标准库.md)：文本、数值、栈与队列、独立 C++ 进程扩展及构建脚本。
- [os 虚拟标准库](os库.md)：命令执行、程序参数和平台信息，支持 VM 与原生 AOT。
- [简记符号](jjfh.md)：函数、空间和非类型空间的正式符号。
- [AXBIN 字节码](字节码.md)：1.2 文件结构、指令结构与分支约定。
- [构建要求](构建要求.md)：C++20、CMake、测试和发布目录。
- [汇编 AOT 设计](汇编转译.md)：构建时语法选择、工具链调用和当前边界。
- [性能测试与分析](性能测试.md)：发布版编译、VM、AOT 与反汇编基线。

## 源码约定

- 文件采用 UTF-8 编码。
- 标识符区分大小写，并遵循 ASCII 命名规范。
- 普通语句以分号 `;` 结束。
- 代码块由 `{` 和 `}` 包围。
- `//` 开始行注释。
- 编译错误使用 `line:column: error: message` 格式。

```text
func main:int() {
    value answer:int = 40 + 2;
    return answer;
}
```
