# 简记符号生成工具

该 C++20 命令行工具根据 `md/jjfh.md` 生成函数简记符号。它支持 `名称:类型`、`类型 名称` 或仅类型三种形参写法，也支持数组、自定义空间类型和 `void` 返回类型。

## 构建

```powershell
tools\build.bat
```

脚本会配置 CMake、执行 Release 构建和测试，并将最终程序安装到
`tools\dist\bin\mclang-symbol.exe`。使用 `tools\build.bat --check` 可只检查构建环境。

## 使用

不带参数启动时，程序会逐项询问函数名、形参表和返回类型：

```powershell
tools\dist\bin\mclang-symbol.exe
```

也可以直接传入三个命令行参数：

```powershell
tools\dist\bin\mclang-symbol.exe convert "a:int, text:str" int
```

输出：

```text
_Fconvertisi
```
