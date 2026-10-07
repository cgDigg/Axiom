# AGENTS.md

Axiom是一种强安全性的静态类型语言，它的*SDK*非常轻量，适合想要可以得到原生机器码或者沙盒运行而不用安装数百**MB**甚至数**GB**的用户，

用户只要安装后就可以用，不需要~~.NET~~,~~Python~~,~~Java~~.

## 协作要求

1. 每次任务完成后必须使用git提交，提交名称要准确描述修改点。
2. 如果有修改必须写文档。
3. 重大的使用tag升级版本，并且写文档说明修改点。
4. 每次更新文档必须把docs/rst的所有文件搬移到docs/make/docs/source里（覆盖），之后运行docs/make/docs/make.bat,把docs/make/docs/build/html的全部文件搬移到docs/html里；并且运行命令docs/fts.exe --batch docs/fts/batch.txt。
5. 每次修改必须写测试文件，只有全部通过才能提交。
6. 修改也要写入此文件
7. 构建完成后，任务完成后，删除构建缓存

## 内容

- 1.5.0：将 `!` 改为 int/byte 单目位取反并支持独立重载，逻辑取反使用 `not`；新增 AXBIN 1.6 的 BITNOT/LBITNOT 及 8 位 byte 标记，更新 VM/AOT/编译期测试和优先级教程。

- 1.4.0：增加 `&`、`|`、`^` 的 int/byte 按位运算、符号重载和 AXBIN 1.5 栈/16 槽指令；按组设置优先级，位运算及 `and/or` 同级左结合，函数保留括号边界，更新教程和 VM/AOT/编译期回归测试。

- 增加 `string(int)` 整数初始化重载及 VM/原生 AOT 实现，使用十进制文本，保持 `string(str)` 兼容，并补充教程和回归测试。
- 新增 `ioput::byte_int(byte):int` 和 `ioput::int_byte(int):byte`，兼容 `oiput`；保持原生函数编号，VM 和 AOT 都检查字节数值范围，并更新教程及测试。
- 1.3.0：增加显式签名 `fhandle<返回类型,参数类型...>`、绝对函数地址、可变指向和 `.call()`；VM 与汇编 AOT 支持间接调用，字节码新增 AXBIN 1.4 指令，并增加回归测试和教程。
