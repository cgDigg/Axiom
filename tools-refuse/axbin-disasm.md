# AXBIN 反汇编器

`axbin-disasm` 是 Axiom 字节码的完整反汇编工具。它读取 `.axbin` 文件，显示文件头、依赖、字符串、常量、函数元数据和每个函数拥有的指令。工具只分析文件，不执行其中的代码。

## 程序位置

构建后的程序位于：

```text
tools\dist\bin\axbin-disasm.exe
```

项目的 `test` 和 `src/examples` 目录也可以放置该程序的副本，方便直接检查示例文件。

## 基本用法

将结果输出到控制台：

```powershell
axbin-disasm.exe program.axbin
```

将结果写入文件：

```powershell
axbin-disasm.exe program.axbin -o program.disasm.txt
```

显式指定符号表：

```powershell
axbin-disasm.exe library.axbin --symbols library.symbol
axbin-disasm.exe library.axbin -s library.symbol -o library.disasm.txt
```

参数说明：

| 参数 | 含义 |
| --- | --- |
| `<input.axbin>` | 要反汇编的 AXBIN 文件 |
| `-o <文件>` | 将反汇编结果写入指定文件 |
| `-s <文件>` | 指定配套 `.symbol` 文件 |
| `--symbols <文件>` | `-s` 的完整写法 |

如果没有使用 `-s`，工具会自动查找输入文件旁边的同名符号表。例如读取 `math.axbin` 时会查找 `math.symbol`。符号表不存在不影响字节码反汇编。

## 先编译源码

`.ax` 是 Axiom 源文件，不能直接反汇编。先使用编译器生成 `.axbin`：

```powershell
axiomc.exe example.ax
axbin-disasm.exe example.axbin
```

误传 `.ax` 时，工具会输出包含正确编译命令的提示，而不是笼统地报告魔数错误。

## 输出结构

### 文件头

```text
axbin version=1.0 flags=0 entry=1
```

- `version`：AXBIN 主版本和次版本。
- `flags`：程序级标志。
- `entry`：入口函数在函数表中的索引。

### 依赖表

```text
[dependencies] count=2
0 = "math.axbin"
1 = "sample.dll"
```

依赖既可能是 Axiom 二进制库，也可能是动态 C 扩展。函数记录中的 `dependency` 是这里的索引。

### 字符串与常量表

```text
[strings] count=2
0 = "main"
1 = "_Fmaini"

[constants] count=1
0 = 42
```

字符串使用转义形式输出。常量支持空值、布尔值、整数、浮点数和字符串。

### 函数与指令

每条函数记录以 `:` 结尾，该函数拥有的指令紧随其后缩进显示：

```text
[functions] count=2
function 0 name="nsp_a_add" symbol=_Fnsp_a_addiii return_type=0 parameters=2 variables=2 max_stack=64 address=0 instructions=4 flags=0 kind=local:
  00000000  load_local         format=0 flags=0 a=0 b=0 c=0
  00000001  load_local         format=0 flags=0 a=1 b=0 c=0
  00000002  add                format=0 flags=0 a=0 b=0 c=0
  00000003  return_value       format=0 flags=0 a=0 b=0 c=0
```

函数字段：

| 字段 | 含义 |
| --- | --- |
| `name` | AXBIN 中保存的函数名称 |
| `symbol` | 原始简记符号，不自动解析或改写 |
| `return_type` | 返回类型的内部编号 |
| `parameters` | 调用参数数量；实例方法包含 `self` |
| `variables` | 局部变量槽位数量 |
| `max_stack` | 编译器记录的最大栈容量 |
| `address` | 第一条指令在全局代码段中的绝对索引 |
| `instructions` | 该函数拥有的指令数量 |
| `flags` | 原始函数标志值 |
| `kind` | 函数实现来源 |

`kind` 的可能值：

| 值 | 含义 |
| --- | --- |
| `local` | 当前 AXBIN 中具有实现的函数 |
| `native` | Axiom 运行时原生函数，同时显示 `native_id` |
| `axiom-library` | 来自外部 Axiom 库，同时显示 `dependency` |
| `c-extension` | 来自 DLL 或共享对象，同时显示 `dependency` |

没有 AXBIN 指令体的函数会显示：

```text
  <no bytecode>
```

## 指令格式

```text
00000006  call  format=0 flags=0 a=0 b=2 c=0 ; function="add" symbol=_Faddiii
```

- 左侧八位数字是全局绝对指令地址。
- `format` 和 `flags` 是指令自身的原始元数据。
- `a`、`b`、`c` 是三个未改写的操作数。
- 分号后的内容是反汇编器根据表索引添加的辅助注释。

常见辅助注释：

| 操作码 | 注释 |
| --- | --- |
| `constant` | 显示对应常量值 |
| `call` | 显示目标函数名称和原始简记符号 |
| `new_object` | 显示对象类型名称 |
| `jump`、`jump_if_false` | 显示跳转目标地址 |
| `try_begin` | 显示 `catch_address` |
| `try_end` | 标记受保护区域结束 |
| `throw_value` | 标记从栈顶取得并抛出字符串 |
| `free_local` | 显示局部槽位以及 `lifetime=end` |

## 符号表与继承

读取到 `.symbol` 文件时，输出开头会增加 `[symbols]` 段：

```text
[symbols] count=2
symbol name="Base" kind="空间" mangled=_CBase type="Base" base=<none>
symbol name="Child" kind="空间" mangled=_CChild type="Child" base="Base"
```

- `base` 是空间的直接基类。
- `override_member` 表示派生空间可访问的成员。
- `override_method` 表示派生空间可访问的方法。
- `metadata` 保留访问属性和常量属性等原始信息。

## 命名空间名称

Axiom 编译器会把源码限定名称改写成内部名称，例如：

```text
a::add  ->  nsp_a_add
```

反汇编器忠实显示 AXBIN 中保存的 `name` 和 `symbol`，不会猜测还原命名空间。原因是下划线也可以出现在源码标识符中，仅凭 `nsp_a_add` 无法确定原名称究竟如何分层。

## 错误与退出码

| 退出码 | 含义 |
| --- | --- |
| `0` | 反汇编成功 |
| `1` | 文件、格式、符号表或输出错误 |
| `2` | 命令行参数错误 |

常见错误：

- `input file does not exist`：输入路径不存在。
- `input is Axiom source, not AXBIN bytecode`：传入了 `.ax` 源码。
- `invalid AXBIN magic`：文件存在，但不是当前 AXBIN 格式。
- `cannot open symbol file`：显式指定的符号表无法读取。
- `invalid symbol record`：符号表记录不是五字段格式。
- `cannot open output file`：`-o` 指定的位置无法写入。

## 兼容格式

工具仍能按照文件魔数识别旧版 `LANGLBC1`（zlib 压缩 JSON）字节码。`.lbc` 或 `.mclbc` 扩展名本身不决定格式；当前 Axiom 文件应使用 `.axbin`。

## 构建

在仓库根目录运行：

```powershell
tools\build.bat
```

脚本会执行 CMake Release 构建、运行测试，并把工具安装到 `tools\dist\bin`。
