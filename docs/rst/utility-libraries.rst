实用标准库（1.13.0）
====================

本章保留 SDK 1.13.0 的历史接口说明。当前默认打包模块的接口请参阅 Python 风格实用标准库教程。先阅读函数约定，再确认导入的源码、字节码、符号表和本机共享库版本一致。

四个模块均用 Axiom 实现，位于 std 命名空间。pathlib 的系统功能放在唯一的 AxiomStd
动态库中。Debug/Release 总构建和安装包含每个模块的 .ax、.axbin、.symbol，
不需额外执行脚本，支持 VM、混合 JIT 和原生 AOT。
VM/混合模式的 Error 可以由 catch 捕获；原生 AOT 当前仍不支持 catch，
非法输入走原有原生 trap 路径，不回退 VM。有效输入的原生执行有回归测试。

.. code-block:: text

   from std import text;
   from std import encoding;
   from std import hash;
   import std;
   func main:int(){
       value data:string=std::text::trim("  hello\n"S);
       value encoded:string=std::encoding::hex_encode(data.bytes());
       return std::hash::crc32(std::encoding::hex_decode(encoded));
   }

numbers
-------

通过 ``from std import numbers;`` 导入，调用 ``std::numbers::函数``。

* ``clamp(value:int,low:int,high:int):int``：限制到闭区间；low>high 抛出 Error。
* ``gcd(a:int,b:int):int``：非负最大公约数，使用欧几里得算法，接受负参数，gcd(0,0)=0。
* ``is_power_of_two(value:int):bool``：正整数是否为二次幂；0、负数返回 false。

保持 int 的 完整有符号 64 位范围，不隐式接受 float。

text
----

* ``std::text::find(value:string,pattern:string,start:int):int``：返回零起始字节偏移，
  未找到返回 -1。start 在 0～size() 之外抛出 Error；空 pattern 返回 start。
* ``contains(value:string,pattern:string):bool``：是否包含指定字节序列。
* ``starts_with(value:string,prefix:string):bool``、``ends_with(value:string,suffix:string):bool``：
  前后缀检查；空前后缀返回 true。
* ``trim(value:string):string``：去除两端 ASCII 空格、tab、CR、LF，返回新对象。
* ``slice(value:string,first:int,last:int):string``：复制半开区间 [first,last)，
  要求 0<=first<=last<=size()，否则抛出 Error。

按 UTF-8 原始字节处理，保留 NUL，不做 Unicode 规范化。find 使用 KMP，
最坏 O(n+m) 时间和 O(m) 辅助空间，不是正则表达式实现。
前后缀只比较对应区域；trim 使用分块平衡拼接，避免每次追加都复制整个输出。

encoding
--------

* ``std::encoding::hex_value(ch:byte):int``：十六进制数字转 0～15，非法字节返回 -1。
* ``hex_encode(data:List<byte>):string``：编码为小写十六进制，输入最多 32768 字节，
  输出最多 65536 字节，超限抛出 Error；空列表得到空串。
* ``hex_decode(value:string):List<byte>``：接受大小写，空串得到空列表。
  奇数长度、空格、0x 前缀、非法数字均抛出 Error。
* ``hex_range(data:List<byte>,first:int,last:int):string``：编码半开区间，
  要求 0<=first<=last<=size() 且长度不超过 32768，否则抛出 Error。

编解码保留全部 256 种字节；不把任意二进制数据隐式当成 UTF-8。编码使用平衡拼接，
解码返回独立列表。本模块不提供 Base64、Unicode 规范化或字符集猜测。

hash
----

* ``std::hash::crc32(data:List<byte>):int``：CRC-32/IEEE，与 cpp::crc32 相同。
  空列表为 0；123456789 为 3421780262。
* ``adler32(data:List<byte>):int``：Adler-32，模数 65521；空列表为 1，
  123456789 为 152961502。

输入最多 65536 字节，返回无符号 32 位结果的 int 表示。仅用于差错检测，
不是密码学哈希、签名或密码存储算法，不提供抗碰撞安全保证。

性能与部署
----------

这些语言实现不声称比成熟 C++ 库快，VM 中的 List 访问仍有类型检查。
需要吞吐率时应使用原生 AOT 并测量真实工作负载；不能从标量微基准推断完整模块速度。
运行时实现的选择见 :doc:`performance-runtime-kernels-20261024`，路径功能见 :doc:`pathlib`。
