# 项目长期记忆

## 编译器行为（实测，非文档）

- **List API**：只有 `new(value)` / `delete(index)` / `size()`，**没有 `push`**。对 List 调用未定义方法 → 报 `method call requires a space object`（空 `()` 漏写也一样：`x.size` → `member access requires a space object`）。
- **成员默认初始化表达式不生效**：类成员写 `=List<string>()` 能编译但运行时报 `use of uninitialized object member`。文档只支持字面量/数组字面量；规避：在 `init` 里赋值。
- **`try` + 跨库类方法 = 编译器崩溃**：库(.axbin/.symbol)导出的类，其方法在 `try` 块内被调用时报内部错误 `invalid unordered_map<K, T> key`。try 外正常；库内自由函数正常。
- 类必须有 public `init` 才是类型空间；否则方法里用 `self` 报 `member$ requires an instance space method`。
- 运算符重载**可以**返回自定义空间类型（返回表达式类型需匹配）。运算符必须恰好一个 `self`（不带类型）+ 一个值参数；`+=` 等多字符运算符不支持。
- 调用库：`import <lib>;` + `import std;`，类型名要写全限定 `std::Xxx`。
- 泛型：逐参数可混合绑定（`a(6,.7)` 允许）；返回类型 `auto` 跟随第一个参数类型，混合绑定下返回 `auto` 会报 `return type mismatch`。
- `//` 是行注释（取模用 `%`）；`"..."` 支持 `\n` 转义；字符串字面量赋给 `string` 变量可以，但方法参数需要 `string("...")` 包装。
- `ioput::nextline()` 存在但 md 文档未收录。

## 工程约定

- AGENTS.md：每次修改必须写测试 + 更新 `docs/rst`、`md` 文档 + git 提交；代码不能写成 `int a=8;a++;` 这种粘连形式。
- std 库测试：`src/tools/tests/*.ax`（如 `std_entity.ax`），由 `src/tools/tests/*_tests.cpp` 读取并执行。
- 工具链构建：`src/build.bat`（CMake 3.24+ / C++20 / VS2022）。各目录下的 `axiomc.exe`、`axiom.exe` 是本地构建产物。
- 语言新写法：`from std import core;`、`"Ax"s` str 字面量（见 `src/tools/tests/std_entity.ax`）。
- **简记符号分隔符 = `____`（`axiom::symbol_separator`，2026-10-03 起）**，替代旧的 `@`。方法符号 `_C空间____F名称<类型码...><返回码>`，成员 `_C空间____V成员名`。不要再往符号里引入 `@`：GNU ld 会当成 ELF 符号版本，MSVC 链接器也不接受。
- **构建注意**：从 bash 构建时 CMake 的 `find_program(link.exe)` 会撞上 Git for Windows 的 GNU `link.exe`（AOT 测试报 `/usr/bin/link: extra operand '/DLL'`）；CMakeLists 已用 `HINTS ${CMAKE_CXX_COMPILER}` 目录修正。另需清掉冲突的 `http_proxy`/`HTTP_PROXY`（否则 MSBuild MSB6001）。
