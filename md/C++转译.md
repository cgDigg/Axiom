# C++ 转译

项目必须提供 `src/mclang.py`，用于将语言源文件转译为可编译的 C++20 源代码。

## 基本用法

```powershell
python src/mclang.py input.lang -o output.cpp
```

转译器必须先执行与字节码编译器相同的语法分析和静态检查。存在语法、类型、访问控制或重载错误时，不得生成不完整的 C++ 文件。

## 语言库

转译器支持与 `compiler.py` 相同的 `import` 和库搜索规则：

```powershell
python src/mclang.py app.lang -o app.cpp -I libs -I vendor
```

导入的语言库会参与静态检查并合并到生成结果中。`std` 由 C++ 运行库头文件提供。

## 自定义头文件

自定义 C++ 类型、空间和辅助函数放在 `header/` 文件夹中。转译器会递归查找并自动导入以下扩展名：

- `.h`
- `.hh`
- `.hpp`
- `.hxx`

生成文件使用相对于输出目录的 `#include` 路径，因此移动整个工作目录后仍可编译。

可以显式指定头文件目录：

```powershell
python src/mclang.py input.lang --header-dir path/to/header
```

## `header.zip`

如果当前目录或 `mclang.py` 所在目录存在 `header.zip`，转译器必须：

1. 将压缩包移动到工作目录；
2. 创建工作目录中的 `header/`；
3. 验证所有压缩条目；
4. 拒绝绝对路径、`..` 路径穿越和符号链接；
5. 安全解压到 `header/`；
6. 自动导入解压后的头文件。

工作目录默认为 C++ 输出文件所在目录，也可以显式指定：

```powershell
python src/mclang.py input.lang --work-dir build
```

## C++ 类型映射

| 语言类型 | C++ 类型 |
| --- | --- |
| `int` | `std::int64_t` |
| `float` | `double` |
| `str` | `std::string` |
| `bool` | `bool` |
| `byte` | `std::uint8_t` |
| `T[]` / `T[n]` | `std::vector<T>` |
| `string` | `mclang::string_value` |
| 自定义空间 | 同名 C++ 类或命名空间 |

具有公共 `init` 的空间生成 C++ 类和对应构造函数；非类型空间生成 C++ 命名空间。

## 默认运行库

仓库提供 `src/header/mclang_runtime.hpp`，实现 C++ 目标所需的标准库空间，包括：

- `string`
- `file`
- `oiput`
- `object`

用户头文件可以继续添加新的 C++ 类型和空间，转译器会自动包含它们。
