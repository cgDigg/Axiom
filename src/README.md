# 实现说明

`Lang.g4` 是 ANTLR4 正式语法；`lang.py` 负责解析和静态类型检查。`compiler.py` 把源文件编译为 `.lbc` 二进制字节码，`runner.py` 通过栈式虚拟机执行它。二进制包含格式标记、版本、长度和 CRC32 校验，不会在运行阶段重新读取源代码。

语句使用分号结尾。当前文档没有空类型，所以所有已声明返回类型的函数必须 `return <表达式>;`。`byte` 的简记符号暂定为 `y`。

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

# 测试
python -m unittest discover -s src -p "test_*.py"
```
