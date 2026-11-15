源码实验：从错误到修复
============================================

实验约定
--------------------

本章包含 21 组、42 个完整 UTF-8 源文件，位于 ``docs/labs``。每组分别提供错误版和修复版。
错误版用于观察诊断，不应作为正确用法复制到生产代码中；修复版注明预期退出码。
阅读顺序是：先预测结果，再运行错误版，记录第一条诊断，最后比较修复版。

从仓库根目录运行自动实验（需要 Python 3 和已构建的 SDK；Python 只用于测试，不是 SDK 运行依赖）：

.. code-block:: console

   python tools/docs/run_labs.py --bin src/dist/bin --mode vm
   python tools/docs/run_labs.py --bin src/dist/bin --mode mixed
   python tools/docs/run_labs.py --bin src/dist/bin --mode mixed --aot-assembly
   python tools/docs/run_labs.py --bin src/dist/bin --case R03

测试器使用临时输出目录，检查编译/运行阶段、诊断片段和退出码；编译失败后不运行旧产物。
每个子进程有超时限制。退出码 42 是这些实验的成功结果，不是工具失败。
``--aot-assembly`` 另外检查清单中允许的 19 个修复版能否生成原生汇编；
它不执行汇编器或链接器，也不代表已运行原生程序。含 catch 的两个修复版按当前后端限制跳过该阶段。

不用 Python 也可手动复现。以下命令按仓库根目录执行：

.. code-block:: powershell

   ./src/dist/bin/axiomc.exe docs/labs/C01_bad.ax -o C01.axbin
   $LASTEXITCODE  # 预期为 1；此时停止，不执行 C01.axbin
   ./src/dist/bin/axiomc.exe docs/labs/C01_fixed.ax -o C01.axbin
   if ($LASTEXITCODE -eq 0) { ./src/dist/bin/axiom.exe --vm C01.axbin }
   $LASTEXITCODE  # 预期为 42

Linux/macOS 使用同名无 .exe 后缀工具，并在每次命令后用 ``echo $?`` 查看状态。
本章默认使用 VM 观察可捕获的语言错误。AOT 的保护终止与 catch 限制见 :doc:`errors`；
不能将 VM 的错误实验直接当作原生 AOT 必须接受的程序。

C01：赋值类型不一致
----------------------------------------------------------------

bool 不能直接赋给 int。

处理：让初始化表达式和声明类型一致。

错误版：``docs/labs/C01_bad.ax``。预期编译失败，退出码 1；诊断片段：``initializer type mismatch``。

.. code-block:: text

   // C01 赋值类型不一致 — 错误版：预期失败。
   func main:int() {
       value answer:int=true;
       return answer;
   }

修复版：``docs/labs/C01_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C01 赋值类型不一致 — 修复版：按 manifest.json 核对退出码。
   func main:int() {
       value answer:int=42;
       return answer;
   }

C02：名称不在作用域内
----------------------------------------------------------------

当前函数没有定义或导入 answer。

处理：在使用前声明变量，或使用正确的来源限定符。

错误版：``docs/labs/C02_bad.ax``。预期编译失败，退出码 1；诊断片段：``undefined variable``。

.. code-block:: text

   // C02 名称不在作用域内 — 错误版：预期失败。
   func main:int() {
       return answer;
   }

修复版：``docs/labs/C02_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C02 名称不在作用域内 — 修复版：按 manifest.json 核对退出码。
   func main:int() {
       value answer:int=42;
       return answer;
   }

C03：读取未初始化变量
----------------------------------------------------------------

类型声明不等于已经写入有效值。

处理：保证所有读取路径先完成赋值。

错误版：``docs/labs/C03_bad.ax``。预期编译失败，退出码 1；诊断片段：``uninitialized``。

.. code-block:: text

   // C03 读取未初始化变量 — 错误版：预期失败。
   func main:int() {
       value answer:int;
       return answer;
   }

修复版：``docs/labs/C03_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C03 读取未初始化变量 — 修复版：按 manifest.json 核对退出码。
   func main:int() {
       value answer:int;
       answer=42;
       return answer;
   }

C04：修改只读变量
----------------------------------------------------------------

const 禁止对变量重新赋值。

处理：确实需要更新时使用可变局部变量，或创建新常量。

错误版：``docs/labs/C04_bad.ax``。预期编译失败，退出码 1；诊断片段：``cannot assign const``。

.. code-block:: text

   // C04 修改只读变量 — 错误版：预期失败。
   func main:int() {
       value answer:const int=40;
       answer=42;
       return answer;
   }

修复版：``docs/labs/C04_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C04 修改只读变量 — 修复版：按 manifest.json 核对退出码。
   func main:int() {
       value answer:int=40;
       answer=42;
       return answer;
   }

C05：可空值直接赋给非可空类型
----------------------------------------------------------------

即使当前有值，int? 仍不能隐式变成 int。

处理：检查 has_value 后显式读取 value。

错误版：``docs/labs/C05_bad.ax``。预期编译失败，退出码 1；诊断片段：``initializer type mismatch``。

.. code-block:: text

   // C05 可空值直接赋给非可空类型 — 错误版：预期失败。
   func main:int() {
       value maybe:int?=42;
       value answer:int=maybe;
       return answer;
   }

修复版：``docs/labs/C05_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C05 可空值直接赋给非可空类型 — 修复版：按 manifest.json 核对退出码。
   func main:int() {
       value maybe:int?=42;
       if maybe.has_value; {
           return maybe.value;
       }
       return 0;
   }

C06：没有匹配的重载
----------------------------------------------------------------

choose 只声明了整数形参。

处理：对照 selected/candidates 调整实参，或声明所需重载。

错误版：``docs/labs/C06_bad.ax``。预期编译失败，退出码 1；诊断片段：``no matching function overload``。

.. code-block:: text

   // C06 没有匹配的重载 — 错误版：预期失败。
   func choose:int(value:int) {
       return value;
   }
   func main:int() {
       return choose(true);
   }

修复版：``docs/labs/C06_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C06 没有匹配的重载 — 修复版：按 manifest.json 核对退出码。
   func choose:int(value:int) {
       return value;
   }
   func main:int() {
       return choose(42);
   }

C07：const 调用外部资源
----------------------------------------------------------------

平台查询是运行时资源，不可在 const 函数中调用。

处理：把依赖环境的函数声明为普通函数。

错误版：``docs/labs/C07_bad.ax``。预期编译失败，退出码 1；诊断片段：``const function may only call const functions``。

.. code-block:: text

   // C07 const 调用外部资源 — 错误版：预期失败。
   import os;
   func platform:const str() {
       return os::platform();
   }
   func main:int() {
       value name:str=platform();
       return 42;
   }

修复版：``docs/labs/C07_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C07 const 调用外部资源 — 修复版：按 manifest.json 核对退出码。
   import os;
   func platform:str() {
       return os::platform();
   }
   func main:int() {
       value name:str=platform();
       return 42;
   }

C08：泛型约束不匹配
----------------------------------------------------------------

auto<int> 的允许集合不包含 bool。

处理：传入允许的类型，或依据实际设计扩展约束。

错误版：``docs/labs/C08_bad.ax``。预期编译失败，退出码 1；诊断片段：``no matching function overload``。

.. code-block:: text

   // C08 泛型约束不匹配 — 错误版：预期失败。
   func identity:auto<int>(value:auto<int>) {
       return value;
   }
   func main:int() {
       value result:bool=identity(true);
       return 0;
   }

修复版：``docs/labs/C08_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C08 泛型约束不匹配 — 修复版：按 manifest.json 核对退出码。
   func identity:auto<int>(value:auto<int>) {
       return value;
   }
   func main:int() {
       return identity(42);
   }

C09：抛出的不是错误对象
----------------------------------------------------------------

throw 只接受 Error 或派生类实例。

处理：创建错误对象，并在适当边界捕获。

错误版：``docs/labs/C09_bad.ax``。预期编译失败，退出码 1；诊断片段：``throw expression must be Error``。

.. code-block:: text

   // C09 抛出的不是错误对象 — 错误版：预期失败。
   func main:int() {
       throw "failed";
   }

修复版：``docs/labs/C09_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C09 抛出的不是错误对象 — 修复版：按 manifest.json 核对退出码。
   func main:int() {
       try {
           throw Error("expected");
       }
       catch(Error) {
           return 42;
       }
       return 0;
   }

C10：访问私有成员
----------------------------------------------------------------

外部函数不能直接读取 Box 的私有成员。

处理：通过公开方法读取，不移除封装边界。

错误版：``docs/labs/C10_bad.ax``。预期编译失败，退出码 1；诊断片段：``private member access``。

.. code-block:: text

   // C10 访问私有成员 — 错误版：预期失败。
   class Box {
       value number:private int=42;
       func init:public void() {
       }
   }
   func main:int() {
       value box:Box=Box();
       return box.number;
   }

修复版：``docs/labs/C10_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C10 访问私有成员 — 修复版：按 manifest.json 核对退出码。
   class Box {
       value number:private int=42;
       func init:public void() {
       }
       func get:public int() {
           return self.number;
       }
   }
   func main:int() {
       value box:Box=Box();
       return box.get();
   }

C11：内插花括号不完整
----------------------------------------------------------------

文字右花括号必须用 }} 转义。

处理：用双花括号表示文字，用单花括号包住表达式。

错误版：``docs/labs/C11_bad.ax``。预期编译失败，退出码 1；诊断片段：``unescaped``。

.. code-block:: text

   // C11 内插花括号不完整 — 错误版：预期失败。
   func main:int() {
       value text:str=$"answer=}";
       return 0;
   }

修复版：``docs/labs/C11_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C11 内插花括号不完整 — 修复版：按 manifest.json 核对退出码。
   func main:int() {
       value answer:int=42;
       if $"{{{answer}}}"=="{42}"; {
           return 42;
       }
       return 0;
   }

C12：重复修饰符
----------------------------------------------------------------

顺序可以变化，但 inline 不能重复出现。

处理：每个修饰符只声明一次，保留唯一返回类型。

错误版：``docs/labs/C12_bad.ax``。预期编译失败，退出码 1；诊断片段：``duplicate function modifier``。

.. code-block:: text

   // C12 重复修饰符 — 错误版：预期失败。
   func digit:const public inline inline str() {
       return "0123456789";
   }
   func main:int() {
       return 0;
   }

修复版：``docs/labs/C12_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C12 重复修饰符 — 修复版：按 manifest.json 核对退出码。
   func digit:const public inline str() {
       return "0123456789";
   }
   func main:int() {
       if $"{digit()}"=="0123456789"; {
           return 42;
       }
       return 0;
   }

C13：返回类型不一致
----------------------------------------------------------------

文本字面量不是整数值。

处理：返回所声明的类型，或显式执行受支持的转换。

错误版：``docs/labs/C13_bad.ax``。预期编译失败，退出码 1；诊断片段：``return type mismatch``。

.. code-block:: text

   // C13 返回类型不一致 — 错误版：预期失败。
   func answer:int() {
       return "42";
   }
   func main:int() {
       return answer();
   }

修复版：``docs/labs/C13_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C13 返回类型不一致 — 修复版：按 manifest.json 核对退出码。
   func answer:int() {
       return 42;
   }
   func main:int() {
       return answer();
   }

C14：缺少分号
----------------------------------------------------------------

变量声明没有以分号结束。

处理：先检查定位处的前一条语句，补齐分号。

错误版：``docs/labs/C14_bad.ax``。预期编译失败，退出码 1；诊断片段：``expected``。

.. code-block:: text

   // C14 缺少分号 — 错误版：预期失败。
   func main:int() {
       value answer:int=42 return answer;
   }

修复版：``docs/labs/C14_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C14 缺少分号 — 修复版：按 manifest.json 核对退出码。
   func main:int() {
       value answer:int=42;
       return answer;
   }

C15：嵌套 List
----------------------------------------------------------------

当前语言禁止直接嵌套 List。

处理：使用单层 List，或用类显式组织一组元素。

错误版：``docs/labs/C15_bad.ax``。预期编译失败，退出码 1；诊断片段：``nested List``。

.. code-block:: text

   // C15 嵌套 List — 错误版：预期失败。
   import cpp;
   func main:int() {
       value items:List<List<int>>=List<List<int>>();
       return 0;
   }

修复版：``docs/labs/C15_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // C15 嵌套 List — 修复版：按 manifest.json 核对退出码。
   import cpp;
   func main:int() {
       value items:List<int>=List<int>();
       items.new(42);
       return items[0];
   }

R01：除数为零
----------------------------------------------------------------

编译时类型正确不代表运行时除数必定非零。

处理：在运算前检查除数。

错误版：``docs/labs/R01_bad.ax``。预期运行失败，退出码 1；诊断片段：``division by zero``。

.. code-block:: text

   // R01 除数为零 — 错误版：预期失败。
   func divide:float(value:int) {
       return 10/value;
   }
   func main:int() {
       value result:float=divide(0);
       return 0;
   }

修复版：``docs/labs/R01_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // R01 除数为零 — 修复版：按 manifest.json 核对退出码。
   func divide:float(value:int) {
       return 10/value;
   }
   func main:int() {
       if divide(2)==5.0; {
           return 42;
       }
       return 0;
   }

R02：数组越界
----------------------------------------------------------------

长度为 2 的数组只有下标 0 和 1。

处理：采用从零开始的索引，并校验 index < size。

错误版：``docs/labs/R02_bad.ax``。预期运行失败，退出码 1；诊断片段：``array index out of bounds``。

.. code-block:: text

   // R02 数组越界 — 错误版：预期失败。
   func read:int(index:int) {
       value items:int[2]= {
           20,22
       };
       return items[index];
   }
   func main:int() {
       return read(2);
   }

修复版：``docs/labs/R02_fixed.ax``。预期正常运行，退出码 22。

.. code-block:: text

   // R02 数组越界 — 修复版：按 manifest.json 核对退出码。
   func read:int(index:int) {
       value items:int[2]= {
           20,22
       };
       return items[index];
   }
   func main:int() {
       return read(1);
   }

R03：读取 None
----------------------------------------------------------------

可空值的基础值在当前路径上不存在。

处理：先检查 has_value，或在 VM 中捕获 NullReferenceException。

错误版：``docs/labs/R03_bad.ax``。预期运行失败，退出码 1；诊断片段：``NullReferenceException``。

.. code-block:: text

   // R03 读取 None — 错误版：预期失败。
   func main:int() {
       value answer:int?=None;
       return answer.value;
   }

修复版：``docs/labs/R03_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // R03 读取 None — 修复版：按 manifest.json 核对退出码。
   func main:int() {
       value answer:int?=None;
       if answer.has_value; {
           return answer.value;
       }
       return 42;
   }

R04：整数结果越界
----------------------------------------------------------------

int 的最大值加一超出语言范围。

处理：约束输入并在边界处采用明确的替代处理。

错误版：``docs/labs/R04_bad.ax``。预期运行失败，退出码 1；诊断片段：``int value out of range``。

.. code-block:: text

   // R04 整数结果越界 — 错误版：预期失败。
   func next:int(value:int) {
       return value+1;
   }
   func main:int() {
       return next(4294967296);
   }

修复版：``docs/labs/R04_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // R04 整数结果越界 — 修复版：按 manifest.json 核对退出码。
   func next:int(value:int) {
       return value+1;
   }
   func main:int() {
       return next(41);
   }

R05：运行时文本超过容量
----------------------------------------------------------------

两个合法的 300 字节片段拼接成了超长 str。

处理：分块处理文本，检查拼接后的总字节数。

错误版：``docs/labs/R05_bad.ax``。预期运行失败，退出码 1；诊断片段：``str value exceeds 512``。

.. code-block:: text

   // R05 运行时文本超过容量 — 错误版：预期失败。
   func repeat:str(count:int) {
       value result:str = "";
       while count > 0; {
           result = result + "x";
           count--;
       }
       return result;
   }
   func join:str(a:str, b:str) {
       return a + b;
   }
   func main:int() {
       value part:str = repeat(300);
       value result:str = join(part, part);
       return 0;
   }

修复版：``docs/labs/R05_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // R05 运行时文本超过容量 — 修复版：按 manifest.json 核对退出码。
   func join:str(a:str,b:str) {
       return a+b;
   }
   func main:int() {
       if join("Ax","iom")=="Axiom"; {
           return 42;
       }
       return 0;
   }

R06：错误沿调用链传播
----------------------------------------------------------------

错误没有在内部函数处理，逐层传播到入口。

处理：在能够决定恢复策略的边界捕获，并用 Error.message 读取消息。

错误版：``docs/labs/R06_bad.ax``。预期运行失败，退出码 1；诊断片段：``lab failure``。

.. code-block:: text

   // R06 错误沿调用链传播 — 错误版：预期失败。
   func fail:void() {
       throw Error("lab failure");
   }
   func middle:void() {
       fail();
   }
   func main:int() {
       middle();
       return 0;
   }

修复版：``docs/labs/R06_fixed.ax``。预期正常运行，退出码 42。

.. code-block:: text

   // R06 错误沿调用链传播 — 修复版：按 manifest.json 核对退出码。
   func fail:void() {
       throw Error("lab failure");
   }
   func middle:void() {
       fail();
   }
   func main:int() {
       try {
           middle();
       }
       catch(Error) {
           if Error.message=="lab failure"; {
               return 42;
           }
           return 1;
       }
       return 0;
   }
