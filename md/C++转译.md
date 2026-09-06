# C++20 转译设计

`Axiom-AOT` 把已经通过前端检查的 AXBIN 预编译程序生成成可构建的 C++20 源文件和公开头文件。

## 基本用法

```powershell
axiomc input.ax -o input.axbin
axiom-aot input.axbin -o output.cpp --header output.hpp
```

语法、类型、访问控制和重载检查由 `axiomc` 完成。AOT 只接受 `.axbin`，并再次验证其版本、CRC、索引和控制流边界。头文件公开 `axiom_aot::run()`，源文件同时提供标准 C++ `main()` 入口。

库模式使用 `--library` 或 `-LIB`。它要求 `.axbin` 旁存在同名 `.symbol`，不会生成 `main()`，而是在以输出文件名隔离的命名空间中导出公开符号查询、动态调用、基础值转换和释放接口：

```powershell
axiom-aot math.axbin --library -o math.cpp --header math.hpp
cl /EHsc /c math.cpp /I.
```

对于可以用稳定 C++ 基础类型表达的顶层公开函数，生成器还会按照 `.symbol` 中的正式简记符号产生真实的 `extern "C"` 导出。例如 `ms|function|_Fmsi|int|` 会生成并导出：

```cpp
extern "C" AXIOM_AOT_EXPORT long long _Fmsi();
```

如果 `.axbin` 旁存在同名 `.symbol` 却没有指定 `--library`/`-LIB`，生成器会停止并提示使用库模式，避免误生成带 `main()` 的可执行文件。

## 语言库

转译器应当支持与 `axiomc` 相同的 `import` 和库搜索规则：

```powershell
axiomc app.ax -I libs -I vendor -o app.axbin
axiom-aot app.axbin -o app.cpp -I header -I vendor/include
```

语言库在 AOT 阶段表现为 C++ 头文件导入。`-I`/`--header-dir` 可重复使用，目录中的 `.h`、`.hh`、`.hpp`、`.hxx` 会递归写成生成源文件的 `#include`。`std` 功能直接使用 C++ 标准库实现。

生成器不仅包含头文件，还会绑定 AXBIN 中的外部调用：

- `.axbin` 依赖优先直接调用同名 AOT 库头文件声明的简记符号（例如 `_Faddiii`），不再为基础类型函数绕经字符串查询和 `invoke()`；应用最终需要与该库生成的 `.cpp`、静态库或动态库一起链接。
- `.dll`/`.so` C 扩展根据 AXBIN 保存的签名直接调用头文件中的 `extern "C"` 符号，不再在运行时通过 Axiom VM 加载。
- 跨 AOT 库边界目前支持 `int`、`float`、`bool`、`byte`、`str` 和 `string`；数组、`List` 和自定义对象仍需后续的稳定 ABI。

生成的库源文件会自行定义 `AXIOM_AOT_BUILD_LIBRARY` 来启用导出属性；调用方只包含头文件，不会错误地把导入的简记符号再次标记为 `dllexport`。

所有非标准库头文件都使用双引号形式，例如：

```cpp
#include "math.hpp"
#include "sample.hpp"
```

## 自定义头文件

自定义 C++ 类型、空间和辅助函数放在 `header/` 文件夹中。转译器会递归查找并自动导入以下扩展名：

- `.h`
- `.hh`
- `.hpp`
- `.hxx`

生成文件使用相对于输出目录的 `#include` 路径，因此移动整个工作目录后仍可编译。

可以显式指定头文件目录：

```powershell
axiom-cpp input.ax --header-dir path/to/header
```

## `header.zip`

如果当前目录或转译器所在目录存在 `header.zip`，转译器应当：

1. 将压缩包移动到工作目录；
2. 创建工作目录中的 `header/`；
3. 验证所有压缩条目；
4. 拒绝绝对路径、`..` 路径穿越和符号链接；
5. 安全解压到 `header/`；
6. 自动导入解压后的头文件。

工作目录默认为 C++ 输出文件所在目录，也可以显式指定：

```powershell
axiom-cpp input.ax --work-dir build
```

## C++ 类型映射

| 语言类型 | C++ 类型 |
| --- | --- |
| `int` | `long long` |
| `float` | `long double` |
| `str` | `std::string` |
| `bool` | `bool` |
| `byte` | `std::uint8_t` |
| `T[n]` | `std::array<T, n>` |
| `string` | `axiom::string_value` |
| 自定义空间 | 同名 C++ 类或命名空间 |

具有公共 `init` 的空间生成 C++ 类和对应构造函数；非类型空间生成 C++ 命名空间。

## 默认运行库

仓库提供 `src/header/axiom_runtime.hpp`，实现 C++ 目标所需的标准库空间，包括：

- `string`
- `file`
- `oiput`
- `object`

其中 `file` 生成保存独立路径状态的 C++ 类型；`oiput` 和 `object` 仍生成非类型空间。

用户头文件可以继续添加新的 C++ 类型和空间，转译器会自动包含它们。
