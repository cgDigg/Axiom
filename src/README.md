# Axiom：纯 C++20 实现

本目录不使用 Python、Cython或嵌入式解释器。它包含纯 C++20词法器、递归下降解析器、静态类型检查器、AST优化器、AXBIN字节码编译器、栈式虚拟机、编码/解码和反汇编工具。

`axiom-aot` 接受 `axiomc` 生成的 `.axbin` 预编译文件，并同时生成 C++20 `.cpp` 与 `.hpp`：`axiom-aot app.axbin -o app.cpp --header app.hpp`。

## 构建

```powershell
src\build.bat --check
src\build.bat
```

成功后安装到 `src/dist/`，CMake暂存目录自动删除。

类型检查完成后、字节码生成前会运行 AST 优化器。当前支持基础类型算术、比较和字符串拼接的常量折叠，以及函数内 `const` 局部变量的常量传播。优化器还会裁剪常量 `if` 分支与恒假 `while`，删除 `return`、`break`、`continue` 后的不可达语句，并迭代删除没有参与返回值、函数实参、其他有效变量或对象操作的无用局部变量。无用变量初始化中的函数、方法与构造调用会转成表达式语句以保留副作用。

优化器采用保守的控制流边界：常量可以进入分支和循环，但不会把分支或循环内部产生的事实传播到外部；除零、整数溢出、native 调用、对象与数组操作保留到运行时处理。

`cpp::sqrt`、`cpp::sin`、`cpp::cos` 同时接受 `int` 与 `float`；`cpp::pow` 接受两种数值类型的任意组合。输入输出空间推荐写作 `ioput::printf`、`ioput::input`，并保留旧名称 `oiput` 兼容已有源码。

导入原生库不会再把整套函数声明写入 AXBIN。Compiler 会扫描优化后的 AST，只保留实际被调用的 native 函数条目；未使用的数学、文件、输入输出及类型转换函数不会出现在反汇编函数表中。

词法、语法与静态检查错误采用 `line:column: error: message` 格式。Parser 会把源位置写入 AST 节点，Checker 在语句、参数、函数、空间及成员诊断中保留对应位置。

## 诊断输出

`axiomc.exe` 在报错时会把出错源码行和标记行一起输出到 stderr。标记行与源码逐字符对齐：`-` 表示正确部分，`~` 表示警告位置，`^` 表示错误位置。警告（如未使用的变量和参数）在编译成功时也会单独显示：

```text
compile error: 8:5: no matching function overload: add
  called with: add(int, str)
  candidates:
    add(int, int) -> int
    add(str, str) -> str
  call trace: main -> helper
    value x:int = add(1, "hello");
----^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
```

函数、方法、构造函数（`init`）与运算符重载不匹配时，诊断会列出当前调用的实参类型（`called with`）和全部候选签名（`candidates`），泛型模板候选以 `[generic]` 标注。错误发生在函数体内时，`call trace` 用 `->` 从入口函数回溯到出错函数（如 `main -> helper`）。

标识符采用 ASCII 命名规则：首字符为 `a-z`、`A-Z` 或 `_`，其余字符还可以使用 `0-9`。Lexer 会明确拒绝数字开头和非 ASCII 名称。

空间支持在类体内使用 `override Base;` 声明单继承。基类中标记为 `override` 的成员和方法进入派生空间名称查找；完整基类字段布局作为派生对象前缀保留。继承关系和 override 元数据也会写入 `.symbol`，供无源码库导入使用。

编译器支持递归源码库导入：

```powershell
src\dist\bin\axiomc.exe app.ax -I libs -I vendor -o app.axbin
```

`import name;` 先查找当前源文件目录中的 `name.ax`，再按 `-I` 或 `--library-path` 的顺序查找。被导入文件必须以 `export` 开头；加载器会规范化路径、去重依赖并拒绝循环导入。公开函数和 `public class` 会静态链接进最终 AXBIN，顶层 `static` 声明不会导入。

使用库模式生成独立二进制和公开符号表：

```powershell
src\dist\bin\axiomc.exe math.ax --library
```

该命令生成 `math.axbin` 和 `math.symbol`。`.axbin` 不要求 `main`，保留库内部 static 函数；`.symbol` 记录根库公开函数、公开空间、成员布局、public init 及可访问方法。

新生成的顶层函数符号记录使用英文类别 `function`，例如 `add|function|_Faddiii|int|int,int`。导入器仍接受旧类别 `函数`，用于兼容已有 `.symbol` 文件。

应用编译时优先查找 `.symbol + .axbin`；找到后只解析符号表，不读取库源码。Compiler 在应用 AXBIN 中写入 dependencies 节和 external 函数占位。`axiom.exe` 以应用字节码所在目录为根递归加载 `.axbin`，检测缺失或循环依赖，重定位字符串、常量、函数、代码、跳转和 static 槽索引，并按正式简记符号绑定调用。C 动态扩展同样按可移植的 `_F...` 简记符号导出解析，不再按源码函数名解析。未解析或重复定义的外部符号会在程序开始执行前报错。

`main` 返回的 `int` 或 `byte` 会作为 `axiom.exe` 的进程退出码，`void` 对应退出码 `0`。其他返回类型会产生运行时错误。

`import std;` 与 `import cpp;` 不读取外部源码。编译器安装带固定签名和 native ID 的符号，VM 分别使用 `std::string`、`std::filesystem`、`std::fstream`、`std::cin/std::cout`、数值转换和 `<cmath>` 实现。实例调用使用 `.`，空间或静态调用使用 `::`。

## AXBIN格式

所有整数使用小端编码。文件由40字节固定文件头、32字节定长节表项和若干节组成。8 字节魔数为 `AXIOM\0\1\0`。标准节包括字符串、依赖、类型、常量、函数、代码和可选调试信息。

文件头依次保存主/次版本、文件标志、文件总长度、节表偏移、节数量和入口函数索引。节表项保存类型、标志、偏移、长度、元素数量与 CRC32。

指令固定为16字节：`opcode:u16`、`format:u8`、`flags:u8`、`a:u32`、`b:u32`、`c:u32`。分支目标使用代码段中的绝对指令索引；常量、函数、类型和局部变量全部使用索引，不保存进程指针。

读取器验证魔数、版本、节边界、节重叠、CRC32、入口函数、字符串索引、函数代码范围和操作码。

当前原生前端支持函数、`int/float/bool/str`、参数、局部变量、`const`、变量/数组索引/对象成员赋值、函数与实例方法调用、算术/比较和完整语句层：`if/elif/else`、`loop`、`while`、`break`、`continue`、`switch/case/default`、表达式语句及 `return`。检查器会拒绝循环外的 `continue` 以及循环或 switch 外的 `break`。

类型层使用原生 `Type`值对象，能够表示 `int/float/bool/str/byte`、自定义空间名和 `T[N]`定长数组，并提供规范化名称、元素类型和长度。源码中的数组长度必须显式给出；缺失长度、长度为零或超出 `uint32`范围都会在解析时被拒绝。导入符号内部仍可保留未知长度，用于表示文件读取等运行时数组结果。

简记符号由纯 C++统一生成：函数使用 `_F<名称><参数类型代码...><返回类型代码>`，空间使用 `_C<名称>`，成员方法增加 `_C空间@`前缀，非类型空间方法增加 `_NI`前缀。数组类型在元素类型代码后追加 `a`。正式符号会写入 AXBIN函数表并由反汇编器显示。

VM的递归 `Value`可保存基础值、`shared_ptr<ArrayValue>`和 `shared_ptr<ObjectValue>`；数组元素与对象成员可以继续保存数组或对象。AXBIN提供 `make_array/load_index/store_index/array_size`、`new_object/load_member/store_member` 和 `load_static/store_static` 指令，所有索引均在 VM中执行边界检查。

## 空间调用约定

实例方法在 AXBIN 函数表中的参数数量包含隐式接收对象，`self` 固定占用局部变量槽 0，显式参数依次从槽 1 开始。实例调用复用 `call` 指令：调用方先压入接收对象，再按源码顺序压入显式参数，`call.b` 记录包含接收对象在内的参数总数。

构造表达式先用 `new_object` 分配并暂存对象，然后将同一对象作为 `self` 调用已匹配的公共 `init`。`init` 返回后丢弃其返回值，再把暂存对象作为构造表达式结果压栈。因此 `init` 中的 `self.member = value` 通过 `store_member` 修改的对象与调用方最终取得的对象具有同一共享身份。

静态成员使用模块级静态槽，不进入对象布局。`load_static/store_static` 的 `a` 操作数是静态槽索引。静态方法不接收隐式 `self`，只能使用 `Space.method(...)` 调用。AXBIN 1.2 使用统一的 `RET` 指令：`a=0` 返回 `void`（VM 中为 `monostate`），`a=1` 从栈顶返回值。条件分支使用双目标 `BR`：`a` 是条件为 `true` 时的目标，`b` 是条件为 `false` 时的目标。构造调用统一丢弃 `init` 的返回值，因此有值和 `void` 的初始化函数采用同一构造序列。
