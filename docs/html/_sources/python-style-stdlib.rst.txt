Python 风格实用标准库（第一批）
=================================

本批模块参考 Python 3.13 标准库常用接口，采用 Axiom 静态类型、List、类和 std 命名空间。
源码与符号表随 SDK 分发。数值、集合、CSV、二进制打包和哈希封装使用 Axiom；
JSON 解析、数学检查及基础算法由 Axiom 源码实现。复杂数学函数和时间戳使用内置 cpp/os 虚拟库，文件系统、系统操作和正则仍使用 AxiomStd 的 C ABI。
运行程序不需要安装 Python。

导入与使用
----------

.. code-block:: text

   from std import math;
   from std import json;
   from std import csv;

   func main:int() {
       value doc:std::json::Document = std::json::loads("{\"answer\":42}");
       value row:List<str> = std::csv::parse("a,\"b,c\"");
       if std::math::sqrt(81.0) == 9.0 and row.size() == 2; {
           return doc.get("answer").as_int();
       }
       return 0;
   }

预期退出码为 42。用 axiomc 编译，再用 axiom --vm 或默认运行模式执行。
原生 AOT 可以通过 axiomc --source-first --lto 合并源实现，再生成真实机器码。
原生错误处理继续采用 SDK 已有的保护机制；VM 与混合 JIT 支持 catch。

math
----

位于 std::math。pi()、e()、tau() 返回数学常量。以下函数输入 float 并返回 float。

* sqrt、cbrt、exp、expm1、log、log10、log2、log1p。
* sin、cos、tan、asin、acos、atan、sinh、cosh、tanh、asinh、acosh、atanh。
* floor、ceil、trunc、fabs、erf、erfc、gamma、lgamma、radians、degrees。
* pow、atan2、hypot、fmod、copysign、remainder 接收两个 float。
* isfinite、isnan、isinf 返回 bool；isclose 支持相对和绝对容差，默认相对容差 1e-9。

gcd(a:int,b:int)、lcm(a:int,b:int)、factorial(n:int) 返回 int，遵循 Axiom 的
64 位有符号范围检查。域错误和非有限计算结果抛出 Error。floor、ceil、trunc
在本接口保留 float 返回类型。isfinite、isnan、isinf、floor、ceil、trunc、fabs、hypot 由 Axiom 实现；超越函数调用宿主数学内核以保持精度。REPL 可直接导入 math 并调用 isfinite(1.0)，无需 AxiomStd 头文件。

pathlib 与 os_tools
-------------------

from std import pathlib 提供 std::pathlib 的 exists、is_file、is_dir、filename、
parent、join、extension、stem、absolute、is_absolute 和 error。Path 类支持
name、suffix、stem、parent、joinpath、absolute、exists、is_file、is_dir、
read_text、write_text、as_str 和 is_absolute。

原有 import os 保留虚拟库接口。from std import os_tools 提供 std::os 的
getcwd、getenv（可传默认值）、mkdir、makedirs、remove、rename、exists、
listdir、error、platform 和 argv。listdir 返回排序后的 List<str>；
remove 一次删除一个文件或空目录，相对路径以当前工作目录为准。
系统操作失败时可读取 error()，路径及环境变量遵循宿主平台的编码和权限规则。

datetime
--------

std::datetime::timestamp() 通过虚拟 os::timestamp() 返回 Unix 时间戳秒数。isleap(year) 和
days_in_month(year,month) 使用公历。Date(year,month,day) 校验 1 至 9999
年之间的有效日期，提供 get_year、get_month、get_day、toordinal、
weekday、isoformat。weekday 从周一的 0 开始。

collections
-----------

std::collections::Deque<T> 支持 append、appendleft、extend、pop、popleft、
size、empty、clear 和 to_list，所有元素使用一致的 T。to_list 创建独立列表，
appendleft、popleft 的时间成本随元素数增长。
std::collections::Counter 接收 str 键，支持 add(key,amount)、update(List<str>)、
get(key)、total、unique、clear；缺少的键返回零。空双端队列的删除操作抛出 Error。

csv
---

std::csv::parse(record:str[,delimiter:str]) 返回单条记录的 List<str>，
std::csv::format(fields:List<str>[,delimiter:str]) 返回对应记录文本。
默认逗号分隔，支持双引号、引号内的逗号和换行、双引号转义以及末尾空字段。
未闭合的引号、未加引号的换行和非法分隔符抛出 Error。批量文件可由应用逐记录读取。

struct
------

std::struct::pack_uint(number:int,width:int,little_endian:bool) 与
pack_int(...) 返回 List<byte>；unpack_uint(bytes:List<byte>,little_endian:bool)
与 unpack_int(...) 返回 int。width 为 1 至 8 字节，按显式字节序处理，
有符号使用补码；无符号输入和解码结果目前限定于非负 int 范围。
超出指定宽度或 int 范围时抛出 Error。

hashlib
-------

std::hashlib 提供 md5、sha1、sha256、sha512，每种函数接收 str 或 List<byte>，
返回小写十六进制摘要。复用 hash 模块，适合完整性校验和现有格式兼容。
底层 32 位散列运算使用 64 位 int 保存中间值，SHA-512 的循环移位使用原生
64 位位运算，模加法按两个 32 位分量处理并避免有符号溢出。
密码存储需使用专门的带盐密码派生算法。

re
--

std::re::valid(pattern) 检查表达式；search(pattern,text) 返回首个匹配的
字节下标（无匹配返回 -1）；match 和 fullmatch 返回 bool。
findall 返回匹配文本列表，sub(pattern,replacement,text) 替换所有匹配。
后端使用 C++ ECMAScript 正则语法，替换中的捕获组采用美元符号编号。
无效正则由包装函数报告 Error；正则语法和 Unicode 行为遵循该后端。

json
----

std::json::loads(text) 创建 Document，valid(text) 校验 JSON 文档。
Document.kind() 返回 string、number、bool、null、array 或 object。
get(key) 和 at(index) 返回子 Document；size() 返回数组元素或对象成员数。
as_str、as_int、as_float、as_bool 根据显式类型读取值；is_null 检查 null。
dumps 支持 Document、str、int、bool；Document 保留原始数值拼写及内部空白。
支持标准 JSON 数字、字符串转义、UTF-8、Unicode 代理对、嵌套数组和对象，
最大嵌套深度 128。对象重复键检索使用最后一次出现的值。
JSON 扫描器在 Axiom 中使用显式容器栈，支持转义 NUL，缓存直接子项的字节区间；
查询子项只解析对应区间。输入受 List<byte> 的 65536 字节容量限制；复杂文档反复查询时可将所需子值保存在局部变量。

构建与部署
----------

AXFILE 列出模块和项目依赖，标准库由 axbuild 在全部 SDK 原生工具构建后统一编译。
CMake、GNU Make、NMake 均编译 portable_stdlib.c 并链接同一个 AxiomStd 的
DLL、so 或 dylib；JSON、正则及平台操作同样在该动态库中。
源文件、AXBIN、符号表和 C ABI 头文件纳入 SDK 安装。
仅使用 math、datetime 和 json 的程序在 VM 或混合 JIT 中可直接运行，无需部署 AxiomStd 头文件或动态库。原生 AOT 仍通过 AxiomStd 提供字符串、集合及宿主数学等运行时 ABI。既有 C ABI 继续可用。

这一批覆盖常用基础操作；后续批次可以继续添加日期时间时区、CSV 文件迭代、
struct 格式串、JSON 对象构造、正则捕获分组、网络、并发及压缩接口。
