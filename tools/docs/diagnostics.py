"""Build the source-backed diagnostic reference; --check detects stale coverage.

This is a lexical inventory, not a C++ preprocessor or an execution-coverage claim.
Comments and literals are tokenized before diagnostic call sites are identified.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
ROOTS = ("src/src/cpp", "src/apps", "src/tool", "src/include", "src/Clib/include")
HELPERS = {"error", "fail", "binary_error", "require", "write_error"}
OUTPUT = ROOT / "docs/diagnostics.json"
REFERENCE = ROOT / "docs/rst/diagnostic-reference.rst"
RAW = re.compile(r'(?:u8|u|U|L)?R"([^ ()\\\t\r\n]{0,16})\(')
QUOTED = re.compile(r'(?:u8|u|U|L)?(["\'])')
WORD = re.compile(r'[A-Za-z_]\w*')


def tokens(text):
    """Return (spelling, start, end, kind), preserving positions in UTF-8 source text."""
    result = []
    position = 0
    while position < len(text):
        if text[position].isspace():
            position += 1
            continue
        if text.startswith("//", position):
            end = text.find("\n", position)
            position = len(text) if end < 0 else end
            continue
        if text.startswith("/*", position):
            end = text.find("*/", position + 2)
            if end < 0:
                raise ValueError("unterminated C++ comment")
            position = end + 2
            continue
        start = position
        raw = RAW.match(text, position)
        if raw:
            terminator = ")" + raw[1] + '"'
            end = text.find(terminator, raw.end())
            if end < 0:
                raise ValueError("unterminated C++ raw string")
            position = end + len(terminator)
            result.append((text[start:position], start, position, "string"))
            continue
        quoted = QUOTED.match(text, position)
        if quoted:
            quote = quoted[1]
            position = quoted.end()
            while position < len(text):
                char = text[position]
                position += 1
                if char == "\\":
                    position += 1
                elif char == quote:
                    break
            else:
                raise ValueError("unterminated C++ string")
            result.append((text[start:position], start, position, "string" if quote == '"' else "char"))
            continue
        word = WORD.match(text, position)
        if word:
            position = word.end()
            kind = "word"
        else:
            position += 2 if text.startswith("::", position) else 1
            kind = "symbol"
        result.append((text[start:position], start, position, kind))
    return result


def arguments(items, opening):
    close = {"(": ")", "{": "}", "[": "]"}
    stack = [close[items[opening][0]]]
    result, begin = [], opening + 1
    for index in range(begin, len(items)):
        token = items[index][0]
        if items[index][3] in ("string", "char"):
            continue
        if token in close:
            stack.append(close[token])
        elif token == stack[-1]:
            stack.pop()
            if not stack:
                result.append(items[begin:index])
                return result, index
        elif token == "," and len(stack) == 1:
            result.append(items[begin:index])
            begin = index + 1
    raise ValueError("unclosed diagnostic call")


def expression(items):
    return " ".join(item[0] for item in items)


def string_text(token):
    raw = re.match(r'(?:u8|u|U|L)?R"([^ (]*)\((.*)\)\1"$', token, re.S)
    if raw:
        return raw[2]
    text = re.sub(r'^(?:u8|u|U|L)?"|"$', '', token)
    return re.sub(r'\\([nrt"\\])', lambda match: {"n": " ", "r": " ", "t": " ", '"': '"', "\\": "\\"}[match[1]], text)


RULES = [
    (r"MessageBox|graphical session|dialog backend", "系统界面", "消息框参数无效，或当前环境没有可用的图形会话/对话框后端。", "确认 kind 在 0 到 3 的范围内并读取 system_error()；无图形会话时使用命令行反馈，不反复启动同一失败的界面调用。"),
    (r"unknown.*failure|unknown system library error", "传播与动态消息", "捕获边界没有获得标准异常的详细消息，只能报告通用失败。", "保存原始输入、SDK/扩展版本、调用位置和 C ABI 错误缓冲区；从更靠近故障的日志定位原因，不把此提示当作完整根因。"),
    (r"binary bool|binary float|bool text", "二进制与布尔转换", "二进制标量的标签、长度或布尔表示不符合接口约定。", "按声明类型编码和解码；二进制 bool 仅使用 0/1，文本 bool 使用 true/false，并保留正确的字节数。"),
    (r"argument contains (a null byte|a quote)", "工具链路径", "传给子进程的路径或参数含协议禁止的 NUL 或引号。", "使用真实工具路径和不含这些字符的参数；不要通过拼接 shell 转义来掩盖参数验证。"),
    (r"failed with exit code|system ELF interpreter|placeholder object|does not exist", "工具链", "外部阶段未完成，或执行所需的文件/系统装载器不存在。", "检查前一阶段的完整输出、工具路径和目标架构；占位 object 只能验证流程，不能作为真实程序运行。"),
    (r"operand slots.*merge|stack frame|empty stack|stack exceeds|control.flow target|overlapping function code|outside the 16.slot", "栈与控制流", "指令的局部槽、栈深度或控制流布局不满足后端或校验器约束。", "逐条核算槽号和栈效果；分支合流使用一致的类型与深度，目标位于当前函数内，避免超出帧或 16 槽指令窗口。"),
    (r"asm line|axasm line|expects .* operands|assembly program supports", "字节码汇编", "汇编行、操作数个数或可用槽数量不符合文本格式。", "从诊断中的 asm 行号开始，核对指令拼写、命名操作数和局部槽数量；继续阅读后接的具体消息。"),
    (r"program has no functions|module contains no functions", "返回值与入口", "输入没有可执行的函数表或入口。", "编译完整的带 main 的应用；库与接口声明应按库模式处理，不能作为普通程序直接运行。"),
    (r"global.*const|global.*initializer|initializer must be a self.contained|cannot free global", "全局常量", "全局声明的只读性、初始化方式或初始化表达式不符合规则。", "使用 value 名称:const 类型并立即初始化；不修改或 free 全局常量，初始化只依赖允许的自包含/编译期表达式。"),
    (r"cannot have void|cannot be void|void expression|switch value cannot|non.type space|constructible type|type qualifier|custom type name|type\$|enum\$", "类型类别", "void、非类型空间或类型限定符被用于不合适的位置。", "变量和形参使用可存储的具体类型；void 用于无返回值函数；type$/class$/enum$ 必须匹配内置类型、类或枚举。"),
    (r"enum value|enum operands|enum values|enum cannot", "枚举", "枚举取值、比较类型或继承方式不符合枚举规则。", "使用合法枚举成员和整数取值范围；比较同一枚举类型，不把枚举当作可继承类或普通算术数值。"),
    (r"no matching method|no matching function|undefined function", "函数查找", "当前作用域或限定空间中没有匹配的函数/方法签名。", "检查函数是否声明、导入以及可访问；核对完整参数数量和类型，并使用正确的调用来源限定符。"),
    (r"\$ does not name|\$ cannot select", "名称来源", "限定符选择的名称不属于所指定的参数表、局部、成员或库范围。", "根据实际声明选择 local$/argv$/member$/namespace$/static$/lib_名称$，不要用变量限定符选择错误类别的函数。"),
    (r"local handle|cannot free a member", "受控引用", "局部引用的创建或释放位置不符合生命周期约束。", "使用 handle<T>(value) 创建局部 handle；成员由对象生命周期管理，free 的目标应符合语言允许的局部存储规则。"),
    (r"if condition|while condition|break outside|continue outside", "控制语句", "条件不是 bool，或跳出/继续语句不在允许的控制结构内。", "显式产生布尔条件；把 break 放在循环或 switch 中，把 continue 放在循环中，并检查花括号范围。"),
    (r"argument count mismatch|CALL argument count|signature.*count|assembly signature|\.signature", "调用签名", "调用参数数量或汇编声明的完整签名与目标函数元数据不一致。", "逐项核对返回类型、形参顺序与数量；.signature 紧跟对应 .function，成员调用还需计入接收者。"),
    (r"C extension|C extensions|unlinked external|native str is null|object value required|string object required|argument required|argc|argv", "原生接口输入", "宿主参数、扩展链接或运行时值布局不符合接口的输入契约。", "核对 C ABI 签名、参数标签、指针与生命周期；标量扩展最多四个参数，保留具体加载错误；合法源码仍触发时记录完整产物。"),
    (r"source has changed|source line is unavailable|no debug records", "调试映射", "源文件与编译产物不匹配，或没有可用的调试行记录。", "提供编译时使用的源文件，重新生成配套 AXBIN/AXDB；需要调试记录的位置使用 @debug。"),
    (r"numeric value required|bool operands required|string operands.*same type|compound update result", "运算类型", "运算的实际值类别或复合赋值结果与目标类型不一致。", "核对数值/布尔/文本类别及操作符返回值；复合赋值的结果必须能保存在原目标类型中。"),
    (r"! operand", "位运算", "位取反输入不是已初始化的整数或 byte。", "逻辑取反使用 not；! 用于整数/字节位模式，先完成初始化并核对实际类型。"),
    (r"const argument|const method|const member|const null|init cannot be const", "编译期计算", "编译期调用的参数、接收者、函数体或可计算性不满足要求。", "提供可用源码与可确定的实例/参数；const 只读已有状态，init 不能声明为 const，运行时资源交给普通函数。"),
    (r"65536|List.*capacity", "集合容量", "请求超过列表或字节列表的容量。", "将输入拆成允许大小的批次；字节列表上限按接口规定核对，不要把动态 str 的内存预算与 List 的元素上限混淆。"),
    (r"INI.*NUL|INI escape|null text argument", "配置文本", "配置字段或文本指针包含不被接口接受的空值或转义。", "提供非空有效指针，核对 INI 的转义和 NUL 限制；先以最小键值对验证输入。"),
    (r"absolute value.*range", "数值范围", "最小负值的绝对值不能由当前目标类型安全表示。", "在调用 abs 前检查极值，选择可表示的输入域或显式处理该边界。"),
    (r"duplicate function modifier|conflicting function visibility|function return type is required|after return type|static cannot be combined", "函数声明", "函数头缺少唯一返回类型，或存在重复/互斥修饰符。", "冒号后到参数表前允许任意顺序，但返回类型只能出现一次；public/private/override 互斥，static 不与 private/override 组合。"),
    (r"maximum function call depth|maximum call depth|recursion depth", "递归", "函数递归深度超过执行器允许的上限。", "检查终止条件和输入递减是否有效；必要时改为循环或显式工作列表，跨库递归也受相同预算约束。"),
    (r"nested List|nested.*List", "集合与存储", "类型声明产生了当前不允许的嵌套 List。", "使用单层 List 和显式索引，或把一组元素封装进具有明确成员的类，再保存类实例。"),
    (r"init.*inherit|inherit.*init|inheritance|inherit.*base|cyclic.*inherit|base.*space|base class", "类与继承", "继承结构、基类或初始化方法不符合类模型。", "使用 extends 声明已存在的单一基类，消除继承环；派生类声明自己的 init，不依赖继承 init。"),
    (r"interpolat", "字符串内插", "内插的表达式、花括号或文本容量不符合要求。", "先用 {{/}} 表示文字花括号；每对单花括号只放一个表达式，插入支持的类型，并核对实际后端的内存预算。"),
    (r"None|nullable|NullReference", "可空值", "空值上下文、可空赋值方向或空值读取不合法。", "使用 T? 保存 None；读取前检查 has_value 或与 None 比较，再按需要显式读取 value；T? 不能直接传给 T。"),
    (r"uninitialized|initializ.*before|freed|use after|undefined variable", "变量与生命周期", "当前作用域没有可用、已初始化且尚未释放的值。", "检查拼写与作用域；在所有分支先赋值再读取，free 后重新声明并初始化。"),
    (r"const evaluation|const call|compile.time|compif|const condition|const result|const function|in const|const .*exceed", "编译期计算", "计算依赖运行时状态、外部资源、不受支持的操作，或超出编译期预算。", "使参数和读取的状态在编译期可确定；仅调用 const 函数，避免修改引用状态；运行时逻辑改用普通或 inline 函数。"),
    (r"cannot assign const|cannot assign global|cannot modify const|cannot mutate const|read.only|readonly", "只读与权限", "代码尝试修改只读变量、属性或受保护状态。", "保留 const 和只读约束；创建可变副本，或通过类型公开的合法写接口更新。"),
    (r"private|friend|visibility|access|static cannot|instance.*requires|requires.*instance|space access|member\$", "访问范围", "可见性、实例/静态访问方式或友元声明与目标不匹配。", "检查声明的访问范围；实例使用点号，空间使用 ::；友元使用从根开始的绝对名称，不通过删除权限检查规避问题。"),
    (r"handle\.agree|handle\.point|handle\.free|handle operator|through handle|handle target|handle cannot|handle requires|dereference", "受控引用", "handle 的目标、操作者、写授权或存储位置违反引用规则。", "目标类型保持一致；仅由操作者执行 point/free；通过 agree 授权实际写函数，避免返回或非法保存 handle。"),
    (r"fhandle|function address|indirect call|function pointer", "函数句柄", "函数地址、完整签名、参数或目标索引不匹配。", "声明 fhandle<返回类型,参数类型...>，使用绝对函数名取得地址，并按该签名调用 call。"),
    (r"overload|ambiguous|template|generic|specializ|auto |auto<|binding|candidate", "重载与泛型", "当前实参无法选出唯一匹配项，或泛型约束与实例化类型不一致。", "对照 selected 与 candidates 逐一检查参数数量、实际类型和约束；使用限定名称消除二义性，避免只靠返回类型区分重载。"),
    (r"operator|null return|null operator|self parameter", "操作符", "操作符的返回标记、参数数量、self 位置或 null 生成约定不符合声明规则。", "检查 operator 标记和所需参数个数；成员 self 的位置要与运算方向一致，null 生成函数不读取 self。"),
    (r"divide|division|modulo|divisor", "数值运算", "除数为零，或整除/余数操作数不符合数值要求。", "运算前检查除数；整除和余数使用整数。对输入边界作显式校验，不依赖捕获原生保护信号继续执行。"),
    (r"overflow|int.*range|integer.*range|not finite|finite|radom|random|sleep", "数值范围", "数值、计数或计算结果超出该接口允许的范围。", "按诊断中的上下界验证输入；int 的语言范围为 -9223372036854775808 到 9223372036854775807，byte 为 0 到 255；不要关闭检查来掩盖非法数据。"),
    (r"byte.*range|byte value|0\.\.255|byte literal", "字节转换", "输入不能表示为一个有效字节。", "先确认输入是整数且在 0 到 255 之间，再进行 byte 转换；不要将数值字节与文本字符混为一谈。"),
    (r"shift|BITNOT|bitwise|bitnot", "位运算", "操作数类别、位宽标记或移位计数不符合指令约定。", "核对整数/字节与浮点位模式的区别；移位计数使用非负整数，逻辑取反使用 not，位取反使用 !。"),
    (r"index|bounds|subscript|out_of_range", "下标与边界", "下标、槽索引或目标位置不在当前对象/表的有效范围内。", "采用从零开始的索引；读写前检查 index < size，元数据索引还须小于相应表项数量。"),
    (r"UTF|utf|separator|single.*character", "文本与编码", "文本编码或切分分隔符不符合接口所要求的字符边界。", "使用合法 UTF-8；需要单个字符的接口传一个 Unicode 字符，不传空文本或多个字符。"),
    (r"512|str.*exceed|str.*length|string.*length|string.*capacity", "文本容量", "文本长度超过 str 或该转换接口的容量。", "按字节数而非屏幕字符数检查长度；将大文本分块处理，遵守转换及内插构建时的容量限制。"),
    (r"List|array|list |element|container", "集合与存储", "元素类型、初始化状态、长度或容器存储方式不符合约定。", "核对元素类型与固定数组长度；读取前初始化元素，List 使用 new/delete 更新长度，并检查空集合和容量。"),
    (r"throw|catch|Error\.message|Error object|exception handler", "异常处理", "抛出值、catch 类型、消息访问位置或处理器结构不合法。", "只抛出 Error 或其派生对象；catch 按顺序匹配，消息统一用分支内只读 Error.message；原生 AOT 的 catch 限制另行处理。"),
    (r"return|main|entry function", "返回值与入口", "入口、返回路径、返回类型或进程退出值不符合要求。", "为可执行程序提供唯一无参数 main；完成非 void 函数的返回路径，运行器入口返回 int、byte 或 void。"),
    (r"duplicate|conflict|already|redefin", "重复声明", "同一位置出现重复或相互冲突的声明、标志或名称。", "保留一份明确的声明；检查导入重复、修饰符重复及 public/private/override 等互斥组合。"),
    (r"unknown.*type|type mismatch|operand type|type required|type must|invalid.*type|requires.*type|unknown parameter|unknown member", "类型检查", "名称、参数、赋值或运算的实际类型与声明不一致。", "先确认类型已声明或导入，再按报错位置检查左右两侧；使用显式且受支持的转换，不将不同静态类型直接互赋。"),
    (r"annotation|@hot|@unhot|@like|@unlike|@debug", "注解", "注解名称、位置、重复项或冷热/分支提示相互冲突。", "只使用已支持的注解，将其放在允许的函数或语句之前；同一位置不要同时声明相反提示。"),
    (r"protection|snapshot|stack underflow|stack.*depth|stack.*merge|stack.*limit|max_stack", "栈与控制流", "操作数栈或保护栈在读写、分支合流或元数据容量方面不一致。", "对照字节码教程逐条核算入栈/出栈；所有合流路径保持相同深度，push/pop 局部槽成对并遵守函数边界。"),
    (r"jump|label|block|branch|control flow|instruction|opcode|local slot|local count", "指令与代码块", "指令名、操作数、代码块目标或局部槽布局不满足校验规则。", "使用 axbin-as 的命名代码块和规定的操作数；检查目标是否在同一函数内，槽号、指令范围和分支栈状态是否正确。"),
    (r"AXBIN|AXDB|checksum|CRC|section|truncat|magic|fingerprint|bytecode|version|payload|format", "文件格式", "字节码/调试文件不完整、版本不兼容，或元数据与内容不一致。", "用同一套 SDK 重新生成产物；不要手改版本号或将占位工具输出当作真实二进制，使用 dump 验证输入。"),
    (r"JIT|jit|AsmJit|asmjit", "JIT 后端", "当前架构、函数或指令不在 JIT 支持范围，或机器码生成失败。", "先以 --vm 在文件名前运行作对照；允许回退时使用默认混合模式，严格 JIT 需只使用受支持的函数和指令。"),
    (r"AOT|native.*signature|native.*type|native.*argument|native.*member|native.*result|native.*conversion|native.*store|ABI|C ABI", "原生后端与 ABI", "当前原生后端、宿主签名或存储布局不能安全执行该操作。", "逐项核对原生支持范围、完整签名与参数标签；先验证 VM 结果，再按 ABI 编写扩展，不把后端未支持误当作源码必然非法。"),
    (r"assembler|linker|MSVC|MASM|toolchain|object file|shared librar", "工具链", "汇编器、链接器、架构或原生依赖不符合本阶段的调用协议。", "使用同一架构的真实工具链；核对工具路径、MSVC/GAS 参数和 AxiomStd 部署；占位工具只用于流程验证。"),
    (r"import|library|symbol|dependency|export|dynamic|\.axi|AXI|shorthand", "导入与链接", "声明、搜索路径、导出符号、完整签名或动态别名与实际库不一致。", "核对 from local/std/file、-I 和运行目录；AXI/dimport 可延迟检查，但运行时仍需正确库及公开签名；保持调用端与库版本一致。"),
    (r"file|directory|path|stream|input|output|read|write|open|command|process|platform|dialog|config", "文件与系统资源", "路径、访问权限、输入格式或外部资源状态不能满足请求。", "检查工作目录、绝对路径、权限和资源是否存在；通过最小输入重试，保留操作系统返回的具体原因。"),
    (r"allocation|memory|capacity|limit|depth|budget|too (large|many)", "资源与预算", "请求超过内存、容量、递归深度或执行预算。", "减少单次数据规模或递归，分批处理；检查死循环与意外增长，保留安全上限。"),
    (r"invalid hexadecimal integer literal", "语法与约定", "十六进制整数在 0x 或 0X 后缺少数字，或含有不属于十六进制的字符。", "在前缀后填写至少一位 0–9、a–f 或 A–F，例如 0x2A。"),
    (r"invalid octal integer literal", "语法与约定", "带前导零的多位整数按八进制读取，但字面量含有 8 或 9。", "八进制整数只能使用 0–7。若要表示十进制，去掉前导零。"),
    (r"expected|unterminated|unexpected|identifier|literal|syntax|parse|requires|invalid|unknown|unsupported", "语法与约定", "输入不符合诊断中明确指出的语法、名称或接口约定。", "逐字核对诊断中的期望项，先修正第一处错误及其前一行，再对照相应章节的完整实验缩小问题。"),
]


def advice(message, path):
    if path.startswith(('src/apps/', 'src/tool/')) and re.search(r'option|argument|--|input file|requires an? |specify|usage', message, re.I):
        return "命令行", "工具没有收到符合其命令行协议的输入、选项或输出目标。", "核对工具名称和 usage；运行模式写在 axbin 文件之前，-o/--file 等选项紧跟路径，不混用互斥阶段，先确认输入扩展名。"
    for pattern, category, reason, fix in RULES:
        if re.search(pattern, message, re.I):
            return category, reason, fix
    if not message:
        return "传播与动态消息", "此处接收上游生成的错误文本，而不是一条固定消息。", "沿调用链查找最早的具体原因；同时保留系统/扩展返回的原始文本和完整输入，固定错误可在本章其他条目中检索。"
    return "校验与状态", "该位置拒绝了不满足约束的输入或内部状态，具体约束见原文。", "结合相邻源码判断触发条件；从最小可复现输入开始，核对对应类型、资源和工具版本；合法输入仍失败时保留产物与调用链。"


def diagnostic_source_identity(relative, text, start):
    """Resolve a relocated implementation to its published diagnostic identity."""
    prefix = "src/src/cpp/"
    if not relative.startswith(prefix):
        return relative.replace('src/tool/', 'src/tools/', 1)
    suffix = relative[len(prefix):]
    if '/' not in suffix:
        return relative
    folder, name = suffix.split('/', 1)
    if name in ('compile_time.hpp', 'model_classes.hpp'):
        return prefix + name.replace('.hpp', '.inc')
    if name == 'class.cpp' and start >= text.index('namespace language_detail {'):
        return prefix + 'declaration_moves.inc'
    if folder == 'vm' or name == 'diagnostic.cpp' or (
            folder == 'language' and name not in ('library_paths.cpp', 'lto.cpp')):
        return prefix + 'language.cpp'
    return prefix + name


def inventory(root=ROOT):
    entries, seen, files = [], set(), []
    for directory in ROOTS:
        files += [path for path in (root / directory).rglob('*')
                  if path.is_file() and path.suffix in ('.cpp', '.hpp', '.h', '.inc')
                  and not any(part in ('tests', 'benchmarks') for part in path.relative_to(root).parts)]
    for path in sorted(set(files)):
        relative = path.relative_to(root).as_posix()
        text = path.read_text(encoding='utf-8-sig')
        items = tokens(text)
        for index, item in enumerate(items):
            name, start, _, kind = item
            if kind != 'word':
                continue
            emitter, opening = None, index + 1
            assignment = name == 'error_text' and opening < len(items) and items[opening][0] == '='
            if name == 'throw':
                while opening < len(items) and items[opening][0] not in ('(', '{', ';'):
                    opening += 1
                if opening == len(items) or items[opening][0] == ';':
                    continue  # Rethrows do not create a new diagnostic.
                emitter = 'throw ' + ''.join(token[0] for token in items[index + 1:opening])
            elif name in HELPERS and opening < len(items) and items[opening][0] == '(':
                emitter = name
            elif name in ('fputs', 'fprintf') and opening < len(items) and items[opening][0] == '(':
                emitter = name
            elif assignment:
                emitter = 'error_text assignment'
            if emitter is None:
                continue
            if assignment:
                end = opening + 1
                while end < len(items) and items[end][0] != ';':
                    end += 1
                args = [items[opening + 1:end]]
            else:
                args, end = arguments(items, opening)
            if (not emitter.startswith('throw ') and end + 1 < len(items)
                    and items[end + 1][0] in ('{', 'noexcept', ':', 'const', 'override', 'final')):
                continue  # Function/constructor definitions.
            if not args or not args[0]:
                continue
            if name in ('require', 'write_error'):
                message = args[-1]
            elif name == 'fail':
                message = next((arg for arg in args if any(token[3] == 'string' for token in arg)), args[-1])
            elif name == 'fprintf':
                message = args[1] if len(args) > 1 else args[0]
            else:
                message = args[0]
            fragments = [string_text(token[0]) for token in message if token[3] == 'string']
            pattern = ' … '.join(fragments).strip()
            if name in ('fputs', 'fprintf') and not re.search(r'error|failure|Exception|fatal', pattern, re.I):
                continue
            expr = expression(message)
            key = (diagnostic_source_identity(relative, text, start), emitter, expr)
            if key in seen:
                continue
            seen.add(key)
            category, reason, fix = advice(pattern, relative)
            # Keep published diagnostic identifiers stable across the SDK source rename.
            identity_key = key
            identity = hashlib.sha256('\0'.join(identity_key).encode()).hexdigest()[:10].upper()
            entries.append(dict(id='DX-' + identity, source=relative,
                                line=text.count('\n', 0, start) + 1, emitter=emitter,
                                expression=expr, pattern=pattern, category=category,
                                reason=reason, fix=fix))
    return entries


def render(entries):
    lines = ['编译与运行诊断逐条索引', '=' * 44, '',
             '阅读方法', '-' * 20, '',
             '先按 :doc:`errors` 识别失败阶段，再用本章的英文原文片段搜索。每条包含来源、原因和处理方法；',
             '动态名称、数值和路径在实际输出中会变化，``…`` 表示消息由多段文本或表达式组成。',
             '``DX-`` 是本教程的稳定索引编号，不是 SDK 已实现的错误码。', '',
             f'当前索引包含 {len(entries)} 个去重后的显式诊断发出点。覆盖编译器、VM、JIT、AOT、',
             '字节码/汇编工具、公开 SDK 头文件和实体标准库中的 throw、error、binary_error、fail、require、write_error，',
             '系统 C ABI 的 error_text 赋值，',
             '以及直接输出的原生错误文本；重复的同文件、同发出方式和同消息表达式合并。',
             '只枚举项目自有 C++/头文件/inc 源码，不枚举测试代码、第三方库、构建脚本和操作系统',
             '可能返回的无限种文本。宏的不同平台分支都参与索引，因此出现条目不代表当前平台能触发它。',
             '传播条目没有固定原文时，保留生成消息的源码表达式，继续查最早的具体原因。', '',
             '普通源码实验不能安全触发所有损坏文件、ABI 和内部状态错误；:doc:`source-labs` 提供',
             '可执行的常见错误及修复对照。索引覆盖检查不等于已执行每条故障路径。', '',
             '维护命令：``python tools/docs/diagnostics.py`` 重新生成；',
             '``python tools/docs/diagnostics.py --check`` 检查源码是否新增或改变了诊断。', '']
    categories = list(dict.fromkeys(entry['category'] for entry in entries))
    for category in categories:
        lines += [category, '-' * 44, '']
        for entry in entries:
            if entry['category'] != category:
                continue
            lines += [f"**{entry['id']}**", '', '.. code-block:: text', '',
                      '   ' + (entry['pattern'] or '[动态消息] ' + entry['expression']).replace('\n', ' '), '',
                      f"来源：``{entry['source']}:{entry['line']}``（``{entry['emitter']}``）。", '',
                      '原因：' + entry['reason'], '', '处理：' + entry['fix'], '']
    return '\n'.join(lines).rstrip() + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    entries = inventory()
    document = json.dumps({'schema': 1, 'entries': entries}, ensure_ascii=False, indent=2) + '\n'
    rst = render(entries)
    if args.check:
        if OUTPUT.read_text(encoding='utf-8') != document or REFERENCE.read_text(encoding='utf-8') != rst:
            raise SystemExit('Diagnostic coverage is stale: run python tools/docs/diagnostics.py')
        print(f'Diagnostic source coverage passed: {len(entries)} entries')
    else:
        OUTPUT.write_text(document, encoding='utf-8')
        REFERENCE.write_text(rst, encoding='utf-8')
        print(f'Generated {len(entries)} source-backed diagnostic entries')


if __name__ == '__main__':
    main()
