# 原生 C++ 构建

本目录使用 Cython 的 C++ 后端把 `src/` 中的 Python实现转换为 `.cpp`，再由 CMake以 C++20 模式编译。它不是调用 Python脚本的外壳：`lang.py` 与 `compiler.py` 会成为原生扩展模块，三个命令行入口会成为本机可执行文件。

## 构建要求

- CMake 3.24或更高版本；
- Python 3.13开发文件；
- Cython；
- 支持 C++20的 MSVC工具链。

检查环境：

```powershell
cpp\build.bat --check
```

构建：

```powershell
cpp\build.bat
```

成功后仅保留 `cpp/dist/`，CMake生成目录会被自动清理。输出包括：

- `langcl.exe`：字节码编译器；
- `lang.exe`：字节码运行器；
- `langc.exe`：C++转译器；
- `lang.pyd`、`compiler.pyd`：Cython原生模块；
- `python313.dll`：嵌入式 Python运行时；
- `Lib/`、`DLLs/`：不包含第三方 `site-packages` 的 Python标准运行时；
- `header.zip`：C++转译器运行时头文件。

也可以手动使用 CMake：

```powershell
cmake -S cpp -B cpp/build -A x64
cmake --build cpp/build --config Release --parallel
```
