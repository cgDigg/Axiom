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
_C<空间名>@_F<方法名><参数类型代码...><返回类型代码>
```

例如 `Box.get():int` 对应 `_CBox@_Fgeti`。非类型空间增加 `_NI` 前缀，例如 `_NI_CTools@_Fansweri`。

## 符号表记录

公开函数使用英文类别 `function`：

```text
add|function|_Faddiii|int|int,int
```

导入器可以读取旧版本的中文类别 `函数`，但新生成的文件只写入 `function`。
