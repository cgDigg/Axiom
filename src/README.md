# 实现说明

`Lang.g4` 是 ANTLR4 正式语法；`lang.py` 集中提供解析、静态类型检查、二进制编码和栈式虚拟机，不再依赖单独的 `bytecode` 模块。`compiler.py` 把源文件编译为 `.lbc`，`runner.py` 执行它。二进制包含格式标记、版本、长度和 CRC32 校验，不会在运行阶段重新读取源代码。

语句使用分号结尾。当前文档没有空类型，所以所有已声明返回类型的函数必须 `return <表达式>;`。`byte` 的简记符号暂定为 `y`。

已支持：

- `value name:const int=1;` 常量（初始化后不能作为左值）；
- `int[4]` 定长数组、`{1,2,3,4}`、下标读取/写入和 `array.size()`；
- `class` 空间、自定义空间类型及 `Space(...)` 初始化；
- `func` 和文档示例中的 `function` 两种函数关键字；
- `public/private` 成员变量与成员函数访问检查；
- 空间简记符号 `_C空间名@_F函数...`，数组类型简记符号追加 `a`。
- 空间变量可以先声明，再以 `a=(3,"4");` 调用其 `init(int,str)` 完成赋值；
- 参数同时支持 `a:int` 和 `int a`；
- `//` 表示行注释。为兼容旧文档，只有无空格紧邻操作数的 `7//4` 仍表示取模；建议新代码把注释与前文隔开。
- `import`/`export`、`public/static` 顶层库边界、`.symbol` 符号表和 `-I` 库搜索路径；
- `import std;` 提供原生 `string` 与 `file` 空间。
- 比较与逻辑表达式，以及 `if/elif/else`、`loop`、`while`、`break`、`continue`、`switch/case default`；
- 非类型空间及 `_NI` 简记符号；
- 扩展标准库：`string.paste/int_str`、`oiput` 输入输出、`object` 类型转换。
- `mclang.py` 可生成 C++20，自动安全解压 `header.zip` 并包含 `header/` 下的自定义头文件。

```text
func add:int(a:int,b:int) {
    value result:int = a+b;
    return result;
}
```

```powershell
# 编译：生成 program.lbc
python src/compiler.py program.lang

# 运行 main()，或指定入口和 JSON 参数
python src/runner.py program.lbc
python src/runner.py program.lbc --entry add 2 3

# 包含空间和数组的完整示例
python src/compiler.py src/features.lang
python src/runner.py src/features.lbc

# 测试
python -m unittest discover -s src -p "test_*.py"
```
