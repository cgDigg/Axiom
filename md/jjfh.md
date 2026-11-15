# 简记符号

简记符号用于唯一标识函数重载、空间和空间方法。它们写入 AXBIN 函数表与 `.symbol` 文件，通常不直接出现在 Axiom 源码中。

## 类型代码

| 类型 | 代码 |
| --- | --- |
| `int` | `i` |
| `float` | `f` |
| `str` | `s` |
| `bool` | `b` |
| `byte` | `y` |
| `void` | `v` |
| `T[N]` | 元素类型代码后追加 `a` |
| 自定义空间 | 规范化空间名称 |

访问权限与 `const` 属于元数据，不参与函数重载签名。

## 函数

格式为 `_F<函数名><参数类型代码...><返回类型代码>`。例如：

```text
func add:int(int left, int right) { return left + right; }
```

对应 `_Faddiii`：函数名 `add`、两个 `int` 参数和一个 `int` 返回值。

## 空间与方法

空间符号为 `_C<空间名>`。方法符号为：

```text
_C<空间名>____<函数简记符号>
```

分隔符固定为四个下划线 `____`（`symbol_separator`），可安全用于所有目标的符号名：
ELF 链接器把 `@` 当作符号版本，MSVC 链接器同样不接受 `@`。

例如 `Box.get():int` 对应 `_CBox_____Fgeti`（`_CBox` + `____` + `_Fgeti`）。
非类型空间增加 `_NI` 前缀，例如 `_NI_CTools_____Fansweri`。

成员变量符号使用同一分隔符，形式为 `_C<空间名>____V<成员名>`，例如
`Box.count` 对应 `_CBox____Vcount`。

## 符号表记录

公开函数使用英文类别 `function`：

```text
add|function|_Faddiii|int|int,int
```

导入器可以读取旧版本的中文类别 `函数`，但新生成的文件只写入 `function`。

## 符号生成工具

`src/src/axiom/name.ax` 是一个交互式小工具，按上述规则自动生成完整简记符号：
依次输入命名空间、类名（留空表示自由函数）、是否为空类（无 public `init` 的
非类型空间，仅类名非空时询问）、函数名、逗号分隔的参数类型和返回类型，
随后打印符号。

```text
axiomc src/src/axiom/name.ax -o name.axbin
axiom name.axbin
```

类型输入支持 `int`、`float`、`str`、`bool`、`byte`、`void`、自定义空间名
（`math::Box` 会改写为 `nsp_math_Box`）、`T[N]` 数组、`List<T>` 和 `handle<T>`；
`fhandle`、`container` 与 `auto<...>` 没有简记符号，输入后会报运行时错误。

## C 扩展导出

C 扩展在 Axiom 源码中仍使用 `库名::函数名(...)` 调用，但 VM 和 AOT 后端会调用
函数简记符号的 `_F...` 部分。例如 `sample::add(int,int):int` 对应的 DLL/共享库导出名为
`_Faddiii`。非类型空间前缀 `_NI_Csample____` 只用于 Axiom 内部的完整符号，不进入 C ABI。
整套简记符号只使用字母、数字和下划线，因此可以直接传给 `dlsym`、`GetProcAddress`
或写入 ELF 动态符号表，不需要符号版本或名称转换。
