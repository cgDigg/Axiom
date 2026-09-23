# 简记符号生成工具

该 C++20 命令行工具根据 `md/jjfh.md` 生成函数简记符号。它支持 `名称:类型`、`类型 名称` 或仅类型三种形参写法，也支持数组、自定义空间类型和 `void` 返回类型。

## 构建

```powershell
tools\build.bat
```

脚本会配置 CMake、执行 Release 构建和测试，并将最终程序安装到
`tools\dist\bin\axiom-symbol.exe`。使用 `tools\build.bat --check` 可只检查构建环境。

## 使用

不带参数启动时，程序会逐项询问函数名、形参表和返回类型：

```powershell
tools\dist\bin\axiom-symbol.exe
```

也可以直接传入三个命令行参数：

```powershell
tools\dist\bin\axiom-symbol.exe convert "a:int, text:str" int
```

输出：

```text
_Fconvertisi
```

## 受限反汇编

`axbin-info` 只显示函数名、形参类型、返回类型、首条指令地址、变量个数和
函数指令数，不显示具体指令、常量或字符串表：

```powershell
tools\dist\bin\axbin-info.exe program.axbin
```

示例输出：

```text
name=local::add parameters=(int,int) return=int address=0 variables=2 instructions=2
```

函数名包含来源和空间层级：本地函数使用 `local::函数名`，本地空间成员使用
`local::空间::成员`；库函数使用 `库名::函数名`，库空间成员使用
`库名::空间::成员`。AXBIN 本身不保存“应用或库”的身份，未带外部依赖标记的函数显示为 `local`。

地址是代码段内的指令索引。当前 AXBIN 没有独立保存完整形参类型；无法从旧版
无分隔符简记符号中唯一还原的自定义类型会显示为 `encoded[...]`，工具不会猜测。

## 完整反汇编

完整说明参见 [AXBIN 反汇编器文档](axbin-disasm.md)。

`axbin-disasm` 输出文件头、依赖表、字符串表和常量表。每条函数记录以 `:` 结尾，
该函数拥有的指令紧随其后缩进显示，不再要求用户到独立的全局代码段中按地址查找。
操作码使用可读名称，但 `symbol` 始终按字节码中的原始简记符号输出，不自动解析：

函数记录的 `kind` 会区分 `local`、`native`、`axiom-library` 和 `c-extension`；
外部函数同时显示依赖表索引。异常指令显示额外注释：`try_begin` 标注 catch 地址，
`try_end` 标注受保护区域结束，`throw_value` 标注从栈顶抛出字符串。
显式释放生成的 `free_local` 会标注被释放的局部槽位和 `lifetime=end`。

如果输入文件旁存在同名 `.symbol` 文件，反汇编器会自动增加 `[symbols]` 段，显示空间、
基类、成员和方法记录。其中空间记录的 `base` 表示直接基类，`override_member` 和
`override_method` 表示可继承成员。也可以用 `-s` 或 `--symbols` 指定其他符号表路径。

当前格式使用 `AXBIN` 文件魔数和 `.axbin` 扩展名。工具仍可识别旧版
`LANGLBC1`（zlib 压缩 JSON）格式；旧扩展名 `.mclbc` 或 `.lbc` 仅用于兼容，不参与格式判断。

```powershell
tools\dist\bin\axbin-disasm.exe program.axbin
tools\dist\bin\axbin-disasm.exe program.axbin --symbols program.symbol
```

使用 `-o` 写入文件：

```powershell
tools\dist\bin\axbin-disasm.exe program.axbin -o program.disasm.txt
```
