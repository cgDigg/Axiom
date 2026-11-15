# Axiom

当前版本：**1.23.0**。参见 [版本说明](docs/version/1.11.0.md)、[字节码汇编教程](docs/rst/bytecode-assembly.rst) 和 [跨平台系统标准库教程](docs/rst/system-library.rst)。
总构建：`pwsh -File build.ps1 -Jobs 8` 或 `bash build.sh 8`。

Axiom 是一个使用 C++20 实现的静态类型语言工具链。仓库包含编译器前端、
Axiom 字节码格式与虚拟机、命令行程序、字节码检查工具、语言文档和 Windows
安装包生成脚本。

## 目录

| 路径 | 内容 |
| --- | --- |
| `src/` | 编译器、字节码库、虚拟机、命令行程序和测试 |
| `stdlib/` | 不依赖 VM 的 C++20 实体标准库与平台扩展 |
| `tools/` | 符号生成、字节码信息查看和反汇编工具 |
| `md/` | 语言规范、语法和构建文档 |
| `src/examples/` | 可直接阅读和运行的示例程序 |
| `wix/` | WiX v3 安装包配置与生成脚本 |

`src/dist/`、`tools/dist/`、各级 `build/` 以及生成的二进制文件都是本地构建
产物，不应提交到版本库。

## 环境要求

- CMake 3.24 或更高版本
- 支持 C++20 的编译器（Windows 推荐 Visual Studio 2022 Build Tools）
- Python 3（仅生成 WiX 安装描述时需要）
- WiX Toolset v3（仅构建 MSI 时需要）

完整要求见 [构建要求](md/构建要求.md)。

## 构建编译器

在仓库根目录运行：

```powershell
src\build.bat --check
src\build.bat
```

构建脚本会运行测试，并把可用文件安装到 `src/dist/`。主要程序为：

- `langcl.exe`：将 `.lang` 源文件编译为 Axiom程序；
- `lang.exe`：运行 Axiom 程序；
- `mclbc-dump.exe`：输出 Axiom 文件内容。

更详细的编译器说明见 [src/README.md](src/README.md)。

## 构建配套工具

```powershell
tools\build.bat --check
tools\build.bat
```

构建结果位于 `tools/dist/bin/`，包含 `axiom-symbol.exe`、`axiom-info.exe` 和
`axiom-disasm.exe`。使用方式见 [tools/README.md](tools/README.md)。

## 快速使用

```powershell
src\dist\bin\axiomc.exe src\examples\basic.ax -o basic.axbin
src\dist\bin\axiom.exe basic.axbin
tools\dist\bin\axiom-dump.exe basic.axiom
```

语言文档从 [md/README.md](md/README.md) 开始阅读。

## 开发约定

- 源代码使用 C++20；
- 可提交的示例以 `.ax` 源文件为主，生成的 `.ax`、`.axbin`、`.symbol`、
  `.exe` 和 `.lib` 文件由构建流程产生；
- 修改 `src/` 后运行 `src\build.bat`；修改 `tools/` 后运行
  `tools\build.bat`，两个脚本都会执行对应测试。
- 在编译中一旦出现警告必须消除。

## 教程

看教程可以到这两个地方：
- [html版](docs/html/index.html)
- [rst版](docs/rst/index.rst)

## 许可证

Axiom 按 GNU Lesser General Public License v3.0（LGPLv3）发布。完整的
LGPLv3 附加条款及其并入的 GNU General Public License v3.0 正文见
[LICENSE](LICENSE)。
