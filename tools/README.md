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

## 受限反汇编

`mclbc-info` 只显示函数名、形参类型、返回类型、首条指令地址、变量个数和
函数指令数，不显示具体指令、常量或字符串表：

```powershell
tools\dist\bin\mclbc-info.exe program.mclbc
```

示例输出：

```text
name=add parameters=(int,int) return=int address=0 variables=2 instructions=2
```

地址是代码段内的指令索引。当前 MCLBC 没有独立保存完整形参类型；无法从旧版
无分隔符简记符号中唯一还原的自定义类型会显示为 `encoded[...]`，工具不会猜测。
