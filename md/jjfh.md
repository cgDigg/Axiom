# 简记符号

编译器使用简记符号为变量、函数重载和空间成员生成唯一名称。

## 类型代码

| 类型或修饰符 | 代码 |
| --- | --- |
| `int` | `i` |
| `float` | `f` |
| `str` | `s` |
| `bool` | `b` |
| `byte` | `y` |
| 数组 | 在元素类型代码后追加 `a` |
| 自定义空间 | 空间名称 |
| `public` | `p` |
| `private` | `pr` |
| `const` | `c` |

访问修饰符和 `const` 的代码供元数据使用，不参与当前函数重载签名。

## 变量

变量符号格式为 `_V<变量名><类型代码>`。

```text
value ant:int;
```

对应：

```text
_Vanti
```

## 函数

函数符号格式为 `_F<函数名><参数类型代码...><返回类型代码>`。

```text
func convert:int(a:int, text:str) {
    return a;
}
```

对应：

```text
_Fconvertisi
```

## 空间

空间符号格式为 `_C<空间名>`。空间成员函数符号格式为：

```text
_C<空间名>@_F<函数名><参数类型代码...><返回类型代码>
```

例如 `Box.get():int` 对应：

```text
_CBox@_Fgeti
```
对于一个非类型空间，简记符号会使用`_NI`作为标记

如 `Box.get():int` 表达成:
```text
NI_CBox@_Fgeti