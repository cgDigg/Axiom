# inline 与 const 函数教程

`inline` 在编译时展开函数体，允许运行时实参；`const` 必须在编译期算出调用结果，不能退回运行时。这两个概念不能混用。本章所有完整程序的 `main` 都返回 42。

## 声明位置

修饰符放在冒号后、返回类型前，可见性修饰符写在最前。例如 `func add:public inline int(...)`、`func sum:const int(...)`、`func get:public const int(...)`。可组合 `inline const`，不能重复同一修饰符。`function` 和 `int number` 参数形式也可用。

- `inline` 支持自由函数、命名空间函数、成员函数和操作符；实例成员函数可以使用 `self`。
- `const` 可用于自由函数、类方法、静态方法及非类型空间方法，但不能用于 `main`、`init`。
- 变量上的 `const` 只是只读，不保证初值可编译期计算；函数上的 `const` 要求每次调用都能编译期求值。

## inline：展开而不是预先算出结果

成员函数的接收者只求值一次，然后从左到右求值实参；展开体保留定义处的私有访问权限。静态成员、初始化方法和成员操作符也可以展开。递归和展开数量限制仍适用。导出含内联成员的库时，调用端需要配套源码。

```text
class Counter {
    value count:private int = 40;
    func init:public void() { return; }
    func add:public inline int(n:int) { return self.count + n; }
}
func main:int() {
    value counter:Counter = Counter();
    return counter.add(2);
}
```

```text
func twice:inline int(number:int) {
    return number + number;
}

func calculate:int(number:int) {
    return twice(number);
}

func main:int() {
    return calculate(21);
}
```

编译 `calculate` 时，`number` 可以是运行时参数。编译器展开 `twice`，不要求预先知道它的值，该调用不生成对 `twice` 的 `CALL` / `LCALL`。VM 和汇编 AOT 共用展开结果。

实参从左到右各求值一次，例如 `twice(number++)` 不会执行两次自增。参数和局部变量使用独立槽，不覆盖调用者的同名变量；展开中的 `return` 只结束本次展开。函数体仍可调用普通函数或外部资源，这些调用不会自动变为 `const`。

支持重载、`auto`、控制流、自由操作符和 `void`：

```text
func observe:inline void(number:int) {
    if number > 0; {
        return;
    }
}

func main:int() {
    observe(1);
    return 42;
}
```

内联可能增大代码体积，不保证更快。函数表可能保留函数本身，函数体中的其他调用也可能仍是 `CALL`；反汇编应检查具体调用处。`try` / `catch` 可以在 VM 中内联，但原生 AOT 目前仍拒绝异常处理指令。

## const：调用必须在编译期完成

```text
func sum:const int(count:int) {
    value total:int = 0;
    while count > 0; {
        total = total + count;
        count = count - 1;
    }
    return total;
}

value answer:const int = sum(8);

func main:int() {
    compif sum(2) == 3; {
        return answer + 6;
    } else {
        return 0;
    }
}
```

编译器将 `sum(8)` 算成 36，并选择 `compif` 的真分支。结果替换为常量，`const` 函数体不写入运行时字节码。全局常量的原始调用仍检查重载和类型，不能绕过语言规则。

支持局部标量赋值、自增减、分支、循环、`switch`、递归和重载；可以改变自己的局部标量及按值传入的标量参数。结果可物化为 `int`、`byte`、`float`、`bool`、`str`、数组和 `List`。暂不能返回自定义对象常量，也不在编译期执行原生 `string` 构造或成员函数。

### 调用限制

- 只能调用有源码的其他 `const` 函数，包括相应的操作符重载。普通函数看起来没有副作用也不能调用。
- 禁止文件、IO、OS、C/C++ 扩展等外部资源，包括 `os::argv`、`os::platform`、`os::command`、`os::radom`、`os::sleep`。
- 禁止修改实例成员、静态成员、全局变量、数组元素或引用指向的值，不能读取可变静态成员。
- 禁止 `handle`、`free`、`throw`、`try`。
- 未调用的非泛型 `const` 函数也会检查限制，泛型在实例化后检查。

参数、所依赖的局部值、全局常量及读取的实例状态必须在调用处确定。例如普通函数的运行时参数 `number` 不能传给 `sum(number)`，不能因为目前某个调用者传了字面量就满足编译期要求。

## const 类方法：允许读取，不允许修改

```text
class Box {
    value base:private int = 0;

    func init:public void(number:int) {
        member$base = number;
    }

    func add:public const int(number:int) {
        return member$base + number;
    }
}

func main:int() {
    value box:Box = Box(40);
    return box.add(2);
}
```

`add` 按普通访问权限读取私有成员 `base`，不能赋值、自增、通过别名修改它，或调用非 `const` 方法间接修改。这不是仅保证“运行时只读”的方法，调用仍必须在编译期求值。

编译器可依据已知构造实参、成员初值及构造方法对 `self` 的初始化确定实例状态，不会执行外部代码。实例来自运行时输入、构造需要外部资源、实例被修改或传给可能修改它的普通函数后，不能再视为已知。运行时分支和循环会保守清除局部已知值，无法证明时报错。`init` 本身不是 `const`；类型空间的 `static const` 方法和非类型空间方法也受相同限制。

## auto 泛型与组合修饰符

泛型先根据实际类型生成具体代码，再做检查和编译期求值：

```text
func square:const auto(number:auto) {
    return number * number;
}

func main:int() {
    value floating:float = square(2.);
    return square(6) + 6;
}
```

这里分别实例化 `float` 和 `int` 版本；求值诊断显示实际参数类型和 `auto` 绑定。`inline` 泛型同样在具体化后展开。

```text
func answer:inline const int() {
    return 42;
}

func main:int() {
    return answer();
}
```

`inline const` 优先遵守 `const`，必须算出常量，不能保留运行时代码。在普通或 `inline` 函数体内调用 `const` 时，也必须在该处确定实参，不能依赖日后的内联调用者传值。

## 限制和常见报错

内联深度最多 32，每个被编译函数最多展开 4096 次；展开链直接或间接循环会报错。每次编译期求值最多 100000 步，递归深度最多 32。死循环、超深递归、除零、越界或整数溢出在编译时报告。

- `inline is only supported on free functions`：在类方法上声明了 `inline`。
- `const call must be computable at compile time`：实参/实例状态未知，或结果不能物化；查看后续原因和求值链。
- `const function may only call const functions`：调用普通函数或外部资源。
- `const function cannot modify members, globals or referenced values`：修改成员、全局或引用数据。
- `recursive inline expansion or expansion limit exceeded`：内联循环或展开超限。
- `const evaluation exceeded 100000 steps` / `const evaluation exceeded recursion depth 32`：编译期计算超限。

错误会指出处理中的函数和调用位置；求值链包含具体参数、返回类型及泛型绑定。应检查输入是否编译期已知，而不是仅把变量改成只读。

## 库、反汇编和验证

含这些修饰符的库在 `.symbol` 中写入 `__compile_time__|source_required||void|`，导入需要同目录 `.ax` 来读取函数体和泛型。缺少源码会报错，不会降级为运行时调用；普通二进制库导入不变。

```console
axiomc demo.ax -o demo.axbin
axbin-dump demo.axbin
axiom demo.axbin
axiom-aot demo.axbin -o demo.exe
```

仓库示例为 `src/examples/compile_time.ax`。`inline_and_const_functions` 和 `compile_time_aot_execution` 验证语义及真实 AOT；`inline_const_documentation` 编译运行本章完整示例，并检查 RST / Markdown 代码一致。

相关章节：[函数](函数.md)、[泛型](../docs/rst/generics.rst)、[类](空间.md)、[库](库.md)。
